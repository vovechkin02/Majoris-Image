namespace ImageKit {
    /** Selects compatible sandboxed decoders and opens documents or pixels. */
    public sealed class DecoderRegistry : Object {
        /** Maximum worker execution duration in seconds. */
        public uint timeout_seconds { get; set; default = 120; }
        private Gee.ArrayList<DecoderBackend> custom_workers = new Gee.ArrayList<DecoderBackend> ();

        /** Register a trusted executable. Its parsers still run inside Bubblewrap. */
        public void register_backend (DecoderBackend backend) throws IOError {
            if (!Path.is_absolute (backend.executable) || backend.id == "") {
                throw new IOError.INVALID_ARGUMENT ("Decoder workers require an ID and an absolute executable path");
            }
            var duplicate = false;
            lock (custom_workers) {
                foreach (var existing in custom_workers) {
                    if (existing.id == backend.id) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) {
                    custom_workers.add (backend);
                }
            }
            if (duplicate) {
                throw new IOError.EXISTS ("Decoder ID already registered");
            }
        }

        /** Selects and configures the worker backend matching source signature and capabilities. */
        private async WorkerClient select (ImageSource source, ImageCapabilities required,
            Cancellable stop, bool preload = false) throws Error {
            int64 started = OperationProfile.begin ();
            DecoderBackend[] snapshot;
            lock (custom_workers) {
                snapshot = custom_workers.to_array ();
            }
            if (snapshot.length > 0) {
                yield source.validate_regular (stop);
                int priority = preload ? Priority.LOW : Priority.DEFAULT;
                var stream = yield source.file.read_async (priority, stop);
                int64 header_read = OperationProfile.begin ();
                var bytes = yield read_sniff_stream (stream, 65536, priority, stop);
                OperationProfile.record ("source-header-read", header_read, bytes.get_size ());
                bool uncertain;
                var content_type = ContentType.guess (null, bytes.get_data (), out uncertain);
                string mime = ContentType.get_mime_type (content_type);
                foreach (var backend in snapshot) {
                    if ((backend.capabilities & required) == required && backend.accepts (mime, bytes)) {
                        OperationProfile.record ("backend-selection", started);
                        return new WorkerClient (backend.executable, timeout_seconds);
                    }
                }
            }
            OperationProfile.record ("backend-selection", started);
            return new WorkerClient (null, timeout_seconds);
        }

        /** Runtime catalog produced using the same codec stack as decoding. */
        public async string installed_codecs (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var output = yield new WorkerClient ().run (null, "codecs", null, stop);
            try {
                var catalog = yield WorkerClient.read_text (output, stop);
                var parser = new Json.Parser ();
                parser.load_from_data (catalog);
                var root = parser.get_root ();
                if (root == null || root.get_node_type () != Json.NodeType.ARRAY) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid codec catalog");
                }
                var entries = root.get_array ();
                var mimes = GlycinFallback.installed ();
                if (mimes.length == 0) {
                    return catalog;
                }
                var backend = new Json.Object ();
                backend.set_string_member ("operation", "glycin");
                backend.set_boolean_member ("encoder", false);
                backend.set_boolean_member ("thumbnail", true);
                backend.set_boolean_member ("conditional", true);
                backend.set_int_member ("capability-flags", ImageCapabilities.STILL |
                    ImageCapabilities.THUMBNAIL | ImageCapabilities.METADATA | ImageCapabilities.HIGH_DEPTH);
                backend.set_string_member ("capabilities",
                    "Still, thumbnail, dimensions, alpha and decoded sample depth; no source ICC or HDR guarantees");
                var supported = new Json.Array ();
                foreach (var mime in mimes) {
                    supported.add_string_element (mime);
                }
                backend.set_array_member ("mime-types", supported);
                entries.add_object_element (backend);
                var generator = new Json.Generator ();
                generator.set_root (parser.get_root ());
                return generator.to_data (null);
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /**
         * MIME types with a configured thumbnail backend; individual inputs still require
         * validation.
         */
        public async string[] thumbnail_mime_types (Cancellable? cancel = null) throws Error {
            var formats = yield input_formats (cancel);
            string[] result = {};
            foreach (var format in formats) {
                if ((format.capabilities & ImageCapabilities.THUMBNAIL) != 0) {
                    result += format.mime_type;
                }
            }
            return result;
        }

        /** Shares validated decoder discovery between desktop registration and typed consumers. */
        internal async InputFormatInfo[] input_formats (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var response = yield installed_codecs (stop);
            stop.set_error_if_cancelled ();
            return DecoderCatalog.read (response);
        }

        /**
         * Inspects a source without opening or materializing the full image. Errors propagate to
         * the caller.
         */
        public async ImageProbe inspect (ImageSource source, Cancellable? cancel = null) throws Error {
            int64 started = OperationProfile.begin ();
            try {
                return yield inspect_internal (source, cancel ?? new Cancellable (), false);
            } finally {
                OperationProfile.record ("source-inspection", started);
            }
        }

        /** Runs the selected native inspection operation with fallback policy. */
        private async ImageProbe inspect_internal (ImageSource source, Cancellable stop,
            bool preload) throws Error {
            var worker = yield select (source, ImageCapabilities.METADATA, stop, preload);
            try {
                var output = yield worker.run (source.file, "probe", null, stop, 0, null, null, preload);
                try {
                    return ImageProbe.deserialize (yield WorkerClient.read_text (output, stop));
                } finally {
                    WorkerClient.cleanup (output);
                }
            } catch (Error error) {
                if (!GlycinFallback.eligible (error)) {
                    throw error;
                }
                var options = new DecodeOptions ();
                options.preview_size = 1;
                return (yield GlycinFallback.open (source, options, stop, error, timeout_seconds,
                    null, null, preload)).probe;
            }
        }

        /**
         * Opens a source image using the requested decoding preferences. Errors propagate to the
         * caller.
         */
        public async ImageDocument open (ImageSource source, DecodeOptions? options = null,
                                         Cancellable? cancel = null) throws Error {
            int64 started = OperationProfile.begin ();
            try {
                return yield open_internal (source, (options ?? new DecodeOptions ()).copy (),
                    cancel ?? new Cancellable (), false);
            } finally {
                OperationProfile.record ("image-open", started);
            }
        }

        /** Opens the image with native decoding and allowed Glycin recovery. */
        internal async ImageDocument open_internal (ImageSource source, DecodeOptions request,
                                                     Cancellable stop, bool preload) throws Error {
            if (request.preview_size < 1 || request.preview_size > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Preview edge must be between 1 and 4096");
            }
            var worker = yield select (source, request.required_capabilities, stop, preload);
            try {
                return yield open_with (worker, source, request, stop, preload);
            } catch (Error error) {
                if (!GlycinFallback.eligible (error)) {
                    throw error;
                }
                ImageProbe? animation = null;
                if (request.page > 0) {
                    try {
                        var header = yield inspect_internal (source, stop, preload);
                        if (header.animated && header.mime == "image/apng") {
                            if (request.page >= header.pages) {
                                throw new IOError.INVALID_ARGUMENT ("Frame is outside the animation");
                            }
                            animation = header;
                        }
                    } catch (Error probe_error) {
                        if (probe_error is IOError.CANCELLED || probe_error is IOError.INVALID_ARGUMENT) {
                            throw probe_error;
                        }
                    }
                }
                return yield GlycinFallback.open (source, request, stop, error, timeout_seconds,
                    animation, null, preload);
            }
        }

        /** Constructs an image document from validated worker probe and preview output. */
        internal static async ImageDocument open_with (WorkerClient worker, ImageSource source,
            DecodeOptions request, Cancellable stop, bool preload = false,
            string? verified_identity = null) throws Error {
            if (request.preview_size < 1 || request.preview_size > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Preview edge must be between 1 and 4096");
            }
            var identity = verified_identity ?? (yield source.stamp (stop));
            var output = yield worker.run (source.file, "decode", null, stop,
                request.preview_size, request, null, preload);
            try {
                var manifest = Path.build_filename (Path.get_dirname (output), "image.json");
                var probe = ImageProbe.deserialize (yield WorkerClient.read_text (manifest, stop));
                if ((probe.capabilities & request.required_capabilities) != request.required_capabilities) {
                    throw new ImageError.UNSUPPORTED ("Image does not meet the requested decoder capabilities");
                }
                var preview = yield WorkerClient.read_pixels (output, stop);
                if (preview.width > request.preview_size || preview.height > request.preview_size) {
                    throw new ImageError.INVALID_RESPONSE ("Decoder exceeded the requested image size");
                }
                if (identity != "" && identity != (yield source.stamp (stop))) {
                    OperationProfile.event ("source-validation-failure");
                    throw new ImageError.SOURCE_CHANGED ("Image source changed during decoding");
                }
                return new ImageDocument (source, probe, preview, request, worker, identity);
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /**
         * Processes an individual decoded media frame in isolation, keeping timing and the
         * declared dynamic range. An SDR presentation explicitly tone-maps an HDR input.
         * A zero edge requests original dimensions, subject to the PixelBuffer size budget.
         */
#if PRIVATE_CODEC_TESTS
        /** Private geometry operation used by the component and codec regression tests. */
        public async MediaFrame render_media_frame (MediaFrame frame, RenderOptions transform,
                                                    int edge = 0, bool sdr = false,
                                                    Cancellable? cancel = null) throws Error {
            if (edge < 0 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid media frame output edge");
            }
            transform.validate ();
            var recipe = transform.copy ();
            var stop = cancel ?? new Cancellable ();
            var options = new DecodeOptions ();
            options.source_hdr = frame.hdr ? 1 : 0;
            options.sdr_presentation = sdr && frame.hdr;
            var staged = yield WorkerClient.stage_pixels (frame.pixels, stop);
            var output = yield new WorkerClient ().run (staged.file, "render-media-frame",
                recipe, stop, edge, options);
            try {
                var pixels = yield WorkerClient.read_pixels (output, stop);
                if (edge != 0 && (pixels.width > edge || pixels.height > edge)) {
                    throw new ImageError.INVALID_RESPONSE ("Media frame exceeded render edge");
                }
                stop.set_error_if_cancelled ();
                pixels.record_color_provenance (frame.pixels.color_provenance);
                return new MediaFrame (pixels, frame.hdr && !sdr,
                    frame.timestamp_us, frame.duration_us);
            } finally {
                WorkerClient.cleanup (output);
            }
        }
#endif

        /** Renders a file-backed media frame to a bounded in-memory preview, retaining timing. */
#if PRIVATE_CODEC_TESTS
        /** Private geometry operation used by the component and codec regression tests. */
        public async MediaFrame render_media_source (MediaFrameSource frame,
                                                     RenderOptions transform, int edge = 4096,
                                                     bool sdr = false,
                                                     Cancellable? cancel = null) throws Error {
            if (edge < 1 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid media preview edge");
            }
            transform.validate ();
            var recipe = transform.copy ();
            var stop = cancel ?? new Cancellable ();
            var options = new DecodeOptions ();
            options.source_hdr = frame.hdr ? 1 : 0;
            options.sdr_presentation = sdr && frame.hdr;
            var output = yield new WorkerClient ().run (frame.source.file,
                "render-media-source", recipe, stop, edge, options);
            try {
                var pixels = yield WorkerClient.read_pixels (output, stop);
                if (pixels.width > edge || pixels.height > edge) {
                    throw new ImageError.INVALID_RESPONSE ("Media frame exceeded render edge");
                }
                stop.set_error_if_cancelled ();
                return new MediaFrame (pixels, frame.hdr && !sdr,
                    frame.timestamp_us, frame.duration_us);
            } finally {
                WorkerClient.cleanup (output);
            }
        }
#endif

        /** Render a transformed source without modifying it. */
#if PRIVATE_CODEC_TESTS
        /** Private geometry operation used by the component and codec regression tests. */
        public async PixelBuffer render (ImageSource source, RenderOptions transform, int edge,
                                         DecodeOptions? options = null,
                                             Cancellable? cancel = null) throws Error {
            if (edge < 1 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid output edge");
            }
            var request = (options ?? new DecodeOptions ()).copy ();
            var stop = cancel ?? new Cancellable ();
            var worker = yield select (source, request.required_capabilities, stop);
            transform.validate ();
            request.preview_size = edge;
            var identity = yield source.stamp (stop);
            try {
                var output = yield worker.run (source.file, "decode", transform, stop, edge, request);
                try {
                    var path = Path.build_filename (Path.get_dirname (output), "image.json");
                    var probe = ImageProbe.deserialize (yield WorkerClient.read_text (path, stop));
                    if ((probe.capabilities & request.required_capabilities) != request.required_capabilities) {
                        throw new ImageError.UNSUPPORTED ("Image does not meet the requested render capabilities");
                    }
                    var pixels = yield WorkerClient.read_pixels (output, stop);
                    string current;
                    try {
                        current = yield source.stamp (stop);
                    } catch (IOError.NOT_FOUND error) {
                        // A source deleted after decoding is also a detectable change.
                        OperationProfile.event ("source-validation-failure");
                        throw new ImageError.SOURCE_CHANGED ("Image source changed during rendering");
                    }
                    if (identity != "" && identity != current) {
                        OperationProfile.event ("source-validation-failure");
                        throw new ImageError.SOURCE_CHANGED ("Image source changed during rendering");
                    }
                    return pixels;
                } finally {
                    WorkerClient.cleanup (output);
                }
            } catch (Error error) {
                if (!GlycinFallback.eligible (error)) {
                    throw error;
                }
                return yield GlycinFallback.render (source, request, transform, stop, error, timeout_seconds);
            }
        }
#endif
    }
}
