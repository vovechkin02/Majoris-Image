namespace ImageKit {
    /** Launches sandboxed decoder operations and validates their bounded outputs. */
    internal sealed class WorkerClient : Object {
        /** Resolves the worker executable installed for the supported ImageKit version. */
        [CCode (cname = "image_worker_path")]
        private extern static unowned string installed_worker ();

        private uint timeout_seconds;
        /** Configures the bundled worker execution timeout. */
        internal WorkerClient (uint timeout_seconds = 120) {
            this.timeout_seconds = timeout_seconds.clamp (1, 120);
        }

        /** Resolves a trusted backend executable without accepting arbitrary paths. */
        private string resolve_executable () {
            return Environment.get_variable ("MAJORIS_IMAGE_WORKER") ?? installed_worker ();
        }

        /** Reads worker diagnostic output into a bounded error description. */
        private async string read_diagnostics (InputStream stream, Cancellable stop) throws Error {
            var log = new ByteArray ();
            while (true) {
                var bytes = yield stream.read_bytes_async (16384, Priority.DEFAULT, stop);
                if (bytes.get_size () == 0) {
                    break;
                }
                log.append (bytes.get_data ());
                if (log.len > 65536) {
                    log.remove_range (0, log.len - 65536);
                }
            }
            log.append ({0});
            return ((string) log.data).make_valid ();
        }

        /** Duplicates the verified local source descriptor for isolated export. */
        [CCode (cname = "image_export_source_dup", cheader_filename = "export-transfer.h")]
        private static extern int duplicate_export_source (void* protected_source) throws Error;

        /**
         * Starts the requested sandboxed worker operation with cancellation and resource limits.
         */
        internal async string run (File? source, WorkerOperation operation, RenderOptions? transform,
                                   Cancellable cancel, int size = 0, DecodeOptions? options = null,
                                   EncoderSettings? encoding = null,
                                   void* protected_source = null,
                                   ExportSelection export_selection = ExportSelection.NONE,
                                   File? metadata_source = null,
                                   WorkerInput input_kind = WorkerInput.SOURCE,
                                   bool stage_frame = false, bool heif_timing = false) throws Error {
            if (encoding != null && (encoding.uses_conversion_policy () ||
                encoding.range_mode () == ExportRangeMode.INVALID ||
                (encoding.hdr && encoding.representation_mode () == HdrRepresentation.NONE) ||
                (!encoding.hdr && encoding.representation_mode () != HdrRepresentation.NONE))) {
                throw new ImageError.EXPORT ("Conversion policy must be resolved before dispatch");
            }
            if (size < 0 || size > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Image output edge must be at most 4096 pixels");
            }
            var geometry = (transform ?? new RenderOptions ()).copy ();
            geometry.validate ();
            var request = new WorkerRequest ();
            request.transform = geometry;
            request.options = (options ?? new DecodeOptions ()).copy ();
            request.options.validate ();
            request.processing_options = encoding ?? new EncoderSettings ();
            request.set_selection_mode (export_selection);
            request.input_kind = input_kind.token ();
            request.stage_frame = stage_frame;
            request.heif_timing = heif_timing;
            request.validate_route (operation, metadata_source != null);
            if (operation.is_export () && size != 0) {
                throw new ImageError.EXPORT ("Conversion requires original pixels");
            }
            int priority = operation == WorkerOperation.THUMBNAIL ? JobScheduler.THUMBNAIL_PRIORITY
                : operation == WorkerOperation.TILE ? JobScheduler.TILE_PRIORITY
                : JobScheduler.FOREGROUND_PRIORITY;
            var scheduler = JobScheduler.shared ();
            int64 admission = OperationProfile.begin ();
            try {
                yield scheduler.acquire (priority, cancel);
            } finally {
                OperationProfile.record ("scheduler-admission", admission);
            }
            try {
                return yield execute (source, operation, request, cancel, size, protected_source,
                    metadata_source);
            } finally {
                scheduler.release ();
            }
        }

        /** Executes the configured worker process and classifies its result. */
        private async string execute (File? source, WorkerOperation operation, WorkerRequest request,
                                      Cancellable cancel, int size, void* protected_source,
                                      File? metadata_source)
            throws Error {
            int64 started = OperationProfile.begin ();
            var job = DirUtils.make_tmp ("majoris-image-XXXXXX");
            OperationProfile.record ("job-directory", started);
            var output = Path.build_filename (job, "output");
            var request_path = Path.build_filename (job, "request.json");
            try {
                string? input = null;
                var thumbnail = operation == WorkerOperation.THUMBNAIL;
                var mtime = "";
                if (source != null && protected_source == null) {
                    input = source.get_path ();
                    started = OperationProfile.begin ();
                    FileInfo info = null;
                    try {
                        var attributes = thumbnail ? "standard::type,time::modified"
                            : FileAttribute.STANDARD_TYPE;
                        info = yield source.query_info_async (attributes, 0, Priority.DEFAULT,
                            cancel);
                    } finally {
                        OperationProfile.record ("source-query", started);
                    }
                    if (info.get_file_type () != FileType.REGULAR) {
                        throw new IOError.INVALID_ARGUMENT ("The image source must be a regular file");
                    }
                    if (thumbnail && info.has_attribute (FileAttribute.TIME_MODIFIED)) {
                        mtime = info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string ();
                    }
                    if (input == null) {
                        input = Path.build_filename (job, "input");
                        yield stage_remote_source (source, File.new_for_path (input), cancel);
                    }
                }
                started = OperationProfile.begin ();
                if (thumbnail && source != null) {
                    request.thumbnail_uri = source.get_uri ();
                    request.thumbnail_mtime = mtime;
                }
                FileUtils.set_contents (request_path, request.serialize ());

                string[] argv = { "bwrap", "--unshare-all", "--die-with-parent", "--new-session",
                    "--cap-drop", "ALL",
                    "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib", "--symlink",
                        "usr/lib64", "/lib64",
                    "--proc", "/proc", "--dev", "/dev", "--tmpfs", "/tmp", "--dir", "/etc",
                    "--ro-bind-try", "/etc/ld.so.cache", "/etc/ld.so.cache", "--ro-bind-try",
                        "/etc/fonts", "/etc/fonts",
                    "--ro-bind", resolve_executable (), "/worker", "--bind", job, "/job", "--chdir", "/job",
                        "--clearenv",
                    "--setenv", "PATH", "/usr/bin", "--setenv", "HOME", "/tmp",
                    "--setenv", "OMP_NUM_THREADS", "2", "--setenv", "OMP_THREAD_LIMIT", "2" };
                if (protected_source != null) {
                    argv += "--ro-bind-fd";
                    argv += "3";
                    argv += "/source";
                } else if (input != null) {
                    argv += "--ro-bind";
                    argv += input;
                    argv += "/source";
                }
                if (metadata_source != null) {
                    var metadata_path = metadata_source.get_path ();
                    if (metadata_path == null) {
                        throw new IOError.INVALID_ARGUMENT ("Invalid fallback metadata source");
                    }
                    argv += "--ro-bind";
                    argv += metadata_path;
                    argv += "/metadata-source";
                }
                foreach (var arg in new string[] {
                    "/usr/bin/prlimit", "--as=2147483648", "--cpu=90",
                          "--nofile=128", "--fsize=1073741824", "--core=0",
                          "/worker", operation.token (), "/source", "/job/output", "/job/request.json", size.to_string ()
                }) {
                    argv += arg;
                }
                OperationProfile.record ("request-preparation", started);
                started = OperationProfile.begin ();
                Subprocess process;
                var flags = SubprocessFlags.STDOUT_SILENCE | SubprocessFlags.STDERR_PIPE;
                cancel.set_error_if_cancelled ();
                try {
                    if (protected_source == null) {
                        process = new Subprocess.newv (argv, flags);
                    } else {
                        // Bind the inode checked by export even if its pathname changes.
                        var launcher = new SubprocessLauncher (flags);
                        launcher.take_fd (duplicate_export_source (protected_source), 3);
                        process = launcher.spawnv (argv);
                    }
                } catch (Error e) {
                    throw new ImageError.SANDBOX ("Cannot start sandbox: %s", e.message);
                }
                OperationProfile.record ("sandbox-launch", started);
                started = OperationProfile.begin ();
                // A launch helper can still hold the stderr pipe after the direct child exits.
                var diagnostic_stop = new Cancellable ();
                ulong handler = cancel.connect (() => {
                    process.force_exit ();
                    diagnostic_stop.cancel ();
                });
                var timed_out = false;
                var timeout = new TimeoutSource.seconds (timeout_seconds);
                timeout.set_callback (() => {
                    timed_out = true;
                    process.force_exit ();
                    diagnostic_stop.cancel ();
                    return Source.REMOVE;
                });
                timeout.attach (MainContext.get_thread_default ());
                var diagnostic = "";
                try {
                    try {
                        diagnostic = yield read_diagnostics (process.get_stderr_pipe (),
                            diagnostic_stop);
                    } catch (IOError.CANCELLED error) {
                        if (!diagnostic_stop.is_cancelled ()) {
                            throw error;
                        }
                    }
                    yield process.wait_async (null);
                } catch (Error e) {
                    process.force_exit ();
                    yield process.wait_async (null);
                    throw e;
                } finally {
                    cancel.disconnect (handler);
                    timeout.destroy ();
                    OperationProfile.record ("sandbox-runtime", started);
                }
                cancel.set_error_if_cancelled ();
                if (timed_out) {
                    throw new ImageError.TIMEOUT ("Image decoder exceeded its time limit");
                }
                if (process.get_if_signaled ()) {
                    throw new ImageError.DECODER_CRASH ("Image decoder stopped unexpectedly");
                }
                if (!process.get_successful ()) {
                    int status = process.get_exit_status ();
                    if (status == 139 || status == 134) {
                        throw new ImageError.DECODER_CRASH ("Image decoder stopped unexpectedly");
                    }
                    if (status == 137 || status == 152 || status == 153) {
                        throw new ImageError.MEMORY ("Decoder exceeded its resource budget");
                    }
                    if (status == 127 && diagnostic.contains ("shared libraries")) {
                        throw new ImageError.CODEC_MISSING ("A required decoder library is missing");
                    }
                    if (diagnostic.has_prefix ("bwrap:") || diagnostic.has_prefix ("prlimit:")) {
                        throw new ImageError.SANDBOX ("%s", diagnostic.strip ());
                    }
                    throw WorkerFailure.deserialize (diagnostic, request.allows_source_fallback (operation));
                }
                if (started != 0) {
                    // Diagnostics may precede the profiling lines. Forward only the
                    // machine-readable records, never unrelated decoder output.
                    foreach (var line in diagnostic.split ("\n")) {
                        if (line.has_prefix ("ImageKit-profile ") ||
                            line.has_prefix ("ImageKit-worker-memory ")) {
                            stderr.printf ("%s\n", line);
                        }
                    }
                }
                return output;
            } catch (Error e) {
                cleanup (output);
                throw e;
            }
        }

        // The job unlinks its private file after both streams close.
        /** Copies a remote source into verified local staging for isolated decoding. */
        private static async void stage_remote_source (File source, File target,
            Cancellable cancel) throws Error {
            int64 started = OperationProfile.begin ();
            var input = yield source.read_async (Priority.DEFAULT, cancel);
            FileOutputStream? output = null;
            size_t total = 0;
            try {
                output = yield target.create_async (FileCreateFlags.PRIVATE, Priority.DEFAULT,
                    cancel);
                while (true) {
                    var bytes = yield input.read_bytes_async (256 * 1024, Priority.DEFAULT, cancel);
                    size_t length = bytes.get_size ();
                    if (length == 0) {
                        break;
                    }
                    if (length > 1073741824 - total) {
                        throw new ImageError.MEMORY ("Remote source exceeds 1 GiB");
                    }
                    size_t written;
                    yield output.write_all_async (bytes.get_data (), Priority.DEFAULT, cancel,
                        out written);
                    total += written;
                }
                cancel.set_error_if_cancelled ();
                yield output.close_async (Priority.DEFAULT, null);
            } finally {
                if (output != null && !output.is_closed ()) {
                    try {
                        yield output.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close remote staging output: %s", error.message);
                    }
                }
                try {
                    yield input.close_async (Priority.DEFAULT, null);
                } catch (Error error) {
                    debug ("Cannot close remote staging input: %s", error.message);
                }
                OperationProfile.record ("remote-staging", started, total);
            }
            cancel.set_error_if_cancelled ();
        }

        /** Removes operation-specific staging outputs after the response is consumed. */
        internal static void cleanup (string output) {
            int64 started = OperationProfile.begin ();
            var dir = Path.get_dirname (output);
            try {
                var files = Dir.open (dir);
                string? name;
                while ((name = files.read_name ()) != null) {
                    remove_tree (Path.build_filename (dir, name));
                }
            } catch (Error e) {
                debug ("Decoder directory cleanup: %s", e.message);
            }
            DirUtils.remove (dir);
            OperationProfile.record ("job-cleanup", started);
        }

        /** Recursively removes the owned temporary worker directory. */
        private static void remove_tree (string path) {
            if (FileUtils.remove (path) == 0 || FileUtils.test (path, FileTest.IS_SYMLINK)) {
                return;
            }
            if (!FileUtils.test (path, FileTest.IS_DIR)) {
                return;
            }
            try {
                var entries = Dir.open (path);
                string? name;
                while ((name = entries.read_name ()) != null) {
                    remove_tree (Path.build_filename (path, name));
                }
                DirUtils.remove (path);
            } catch (Error e) {
                debug ("Cannot clean decoder output: %s", e.message);
            }
        }

        /** Checks output provenance, bounds and file type before consuming bytes. */
        [CCode (cname = "worker_output_read_async", finish_name = "worker_output_read_finish",
                cheader_filename = "worker-output-reader.h")]
        private static extern async Bytes read_validated_output (string path, int64 limit,
                                                                  Cancellable stop) throws Error;

        /** Reads a bounded worker output file after validation. */
        internal static async Bytes read_output (string path, int64 limit, Cancellable stop) throws Error {
            int64 started = OperationProfile.begin ();
            var bytes = yield read_validated_output (path, limit, stop);
            OperationProfile.record ("output-read", started, bytes.get_size ());
            return bytes;
        }

        /** Appends a validated, bounded worker frame directly to private sequence storage. */
        [CCode (cname = "worker_output_append_frame_async",
                finish_name = "worker_output_append_frame_finish",
                cheader_filename = "worker-output-reader.h")]
        internal static extern async ssize_t append_sequence_frame (string path,
            OutputStream stream, int64 limit, uint32 delay_record, Cancellable stop) throws Error;

        /** Reads and validates a worker text manifest or response. */
        internal static async string read_text (string path, Cancellable stop) throws Error {
            var bytes = yield read_output (path, 1024 * 1024, stop);
            unowned uint8[] data = bytes.get_data ();
            uint8[] text = new uint8[data.length + 1];
            Memory.copy (text, data, data.length);
            if (!((string) text).validate (data.length)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid decoder UTF-8 response");
            }
            return (string) text;
        }

        /** Stages immutable linear RGBA samples using the existing bounded MIF1 transport. */
        internal static async ImageSource stage_pixels (PixelBuffer pixels, Cancellable stop)
            throws Error {
            uint8[] header = { 'M', 'I', 'F', '1', 0, 0, 0, 0, 0, 0, 0, 0 };
            for (int n = 0; n < 4; n++) {
                header[4 + n] = (uint8) ((uint) pixels.width >> (24 - n * 8));
                header[8 + n] = (uint8) ((uint) pixels.height >> (24 - n * 8));
            }
            var stream = new MemoryInputStream ();
            stream.add_bytes (new Bytes (header));
            stream.add_bytes (pixels.bytes);
            return yield ImageSource.from_stream (stream, stop);
        }

        /** Stages a stable mutable rectangle in bounded MIF2 strips without a full canonical copy. */
        internal static async ImageSource stage_mutable_pixels (MutablePixelBuffer buffer,
            PixelRegion region, uint64 revision, Cancellable stop) throws Error {
            if (!region.is_within (buffer.width, buffer.height)) {
                throw new IOError.INVALID_ARGUMENT ("Export region is outside the mutable raster");
            }
            stop.set_error_if_cancelled ();
            int64 started = OperationProfile.begin ();
            FileIOStream storage;
            var source = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-pixels-XXXXXX", out storage));
            try {
                uint8[] header = { 'M', 'I', 'F', '2', 0, 0, 0, 0, 0, 0, 0, 0 };
                for (int index = 0; index < 4; index++) {
                    header[4 + index] = (uint8) ((uint) region.width >> (24 - index * 8));
                    header[8 + index] = (uint8) ((uint) region.height >> (24 - index * 8));
                }
                size_t written;
                if (!(yield storage.output_stream.write_all_async (header, Priority.DEFAULT, stop,
                    out written)) || written != header.length) {
                    throw new IOError.FAILED ("Incomplete mutable export header write");
                }
                int strip_height = int.max (1, (512 * 1024) / (region.width * 16));
                for (int y = 0; y < region.height; y += strip_height) {
                    stop.set_error_if_cancelled ();
                    if (buffer.revision != revision) {
                        throw new IOError.BUSY ("Mutable raster changed during export staging");
                    }
                    int rows = int.min (strip_height, region.height - y);
                    int64 snapshot_started = OperationProfile.begin ();
                    var strip = buffer.snapshot_region (PixelRegion (region.x, region.y + y,
                        region.width, rows), stop);
                    OperationProfile.record ("mutable-export-snapshot", snapshot_started,
                        strip.bytes.get_size ());
                    int64 write_started = OperationProfile.begin ();
                    if (!(yield storage.output_stream.write_all_async (strip.bytes.get_data (),
                        Priority.DEFAULT, stop, out written)) || written != strip.bytes.get_size ()) {
                        throw new IOError.FAILED ("Incomplete mutable export row write");
                    }
                    OperationProfile.record ("mutable-export-write", write_started, written);
                }
                yield storage.close_async (Priority.DEFAULT, stop);
                stop.set_error_if_cancelled ();
                if (buffer.revision != revision) {
                    throw new IOError.BUSY ("Mutable raster changed during export staging");
                }
                OperationProfile.record ("mutable-export-staging", started,
                    (uint64) region.width * region.height * 16);
                return source;
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        yield storage.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close mutable export storage: %s", error.message);
                    }
                }
            }
        }

        /** Renders transported pixels in the isolated worker, without a source codec. */
        internal async PixelBuffer render_pixels (PixelBuffer pixels, RenderOptions? transform,
                                                  int edge, DecodeOptions options, Cancellable stop)
            throws Error {
            var staged = yield stage_pixels (pixels, stop);
            var output = yield run (staged.file,
                WorkerOperation.RENDER_BUFFER, transform, stop, edge, options);
            try {
                var result = yield WorkerClient.read_pixels (output, stop);
                result.record_color_provenance (pixels.color_provenance);
                return result;
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Reads and validates the pixel-buffer transport payload. */
        internal static async PixelBuffer read_pixels (string path, Cancellable stop,
                                                       int64 limit = 268435468) throws Error {
            var bytes = yield read_output (path, limit, stop);
            unowned uint8[] data = bytes.get_data ();
            if (data.length < 12 || data[0] != 'M' || data[1] != 'I' || data[2] != 'F' || data[3] != '1') {
                throw new ImageError.INVALID_RESPONSE ("Invalid decoder pixel header");
            }
            uint w = 0, h = 0;
            for (int i = 0; i < 4; i++) {
                w = (w << 8) | data[4 + i];
                h = (h << 8) | data[8 + i];
            }
            return new PixelBuffer ((int) w, (int) h, new Bytes.from_bytes (bytes, 12, bytes.get_size () - 12));
        }
    }
}
