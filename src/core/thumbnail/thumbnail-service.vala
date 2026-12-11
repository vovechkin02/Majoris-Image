namespace ImageKit {
    /** Headless PNG generation with private preview and shared desktop caches. */
    public sealed class ThumbnailService : Object {
        internal const string STAMP_ATTRIBUTES = "standard::type,standard::size,etag::value,id::file,time::modified,time::modified-usec,time::changed,time::changed-usec";
        private const int MAX_PNG = 8 * 1024 * 1024;
        private static int64 next_eviction;
        private WorkerClient worker = new WorkerClient ();

        /**
         * Generates or retrieves a validated thumbnail for the source. Errors propagate to the
         * caller.
         */
        public async Bytes generate (ImageSource source, int edge, Cancellable? cancel = null) throws Error {
            return yield generate_page (source, edge, 0, cancel);
        }

        /**
         * Generates a thumbnail for a specified zero-based document page. Errors propagate to
         * the caller.
         */
        public async Bytes generate_page (ImageSource source, int edge, int page,
                                          Cancellable? cancel = null) throws Error {
            return yield generate_internal (source, edge, page, true, cancel);
        }

        /** Generates a PNG without reading or writing the private preview cache. */
        public async Bytes generate_uncached (ImageSource source, int edge,
                                               Cancellable? cancel = null) throws Error {
            return yield generate_internal (source, edge, 0, false, cancel);
        }

        /** Shares validation, isolated decoding and publication between thumbnail consumers. */
        private async Bytes generate_internal (ImageSource source, int edge, int page,
                                                bool use_cache, Cancellable? cancel) throws Error {
            if (edge < 1 || edge > 1024 || page < 0) {
                throw new IOError.INVALID_ARGUMENT ("Invalid thumbnail size or page");
            }
            var stop = cancel ?? new Cancellable ();
            int64 started = OperationProfile.begin ();
            var info = yield source.file.query_info_async (STAMP_ATTRIBUTES, 0, Priority.LOW, stop);
            OperationProfile.record ("source-query", started);
            started = OperationProfile.begin ();
            var key = source_stamp (source.file, info);
            OperationProfile.record ("source-stamp", started);
            var directory = File.new_for_path (Path.build_filename (Environment.get_user_cache_dir (), "majoris-image", "thumbnails-v2"));
            File? saved = null;
            if (use_cache && key != "" && DirUtils.create_with_parents (directory.get_path (), 0700) == 0) {
                var cache_key = Checksum.compute_for_string (ChecksumType.SHA256,
                    "%s:%d:%d".printf (key, edge, page));
                saved = directory.get_child (cache_key + ".png");
                var cached = yield read_cached (saved, edge, stop);
                if (cached != null) {
                    if (key != (yield source.stamp (stop))) {
                        throw new ImageError.SOURCE_CHANGED ("Image changed while reading its thumbnail");
                    }
                    return cached;
                }
            }

            int fd = -1;
            try {
                if (saved != null) {
                    // Stable striped lock files avoid unbounded inode growth and unlink races.
                    var lock_path = Path.build_filename (directory.get_path (),
                        saved.get_basename ().substring (0, 3) + ".lock");
                    while ((fd = try_lock (lock_path)) == -2) {
                        stop.set_error_if_cancelled ();
                        var wait = new TimeoutSource (25);
                        wait.set_callback (() => {
                            generate_internal.callback ();
                            return Source.REMOVE;
                        });
                        wait.attach (MainContext.get_thread_default ());
                        yield;
                    }
                    stop.set_error_if_cancelled ();
                    if (fd < 0) {
                        saved = null;
                    } else {
                        if (key != (yield source.stamp (stop))) {
                            throw new ImageError.SOURCE_CHANGED ("Image changed while waiting for its thumbnail");
                        }
                        var cached = yield read_cached (saved, edge, stop);
                        if (cached != null) {
                            if (key != (yield source.stamp (stop))) {
                                throw new ImageError.SOURCE_CHANGED ("Image changed while reading its thumbnail");
                            }
                            return cached;
                        }
                    }
                }

                var options = new DecodeOptions ();
                options.page = page;
                Bytes? png = null;
                try {
                    var output = yield worker.run (source.file, "thumbnail", null, stop, edge, options);
                    try {
                        png = yield WorkerClient.read_output (output + ".png", MAX_PNG, stop);
                    } finally {
                        WorkerClient.cleanup (output);
                    }
                } catch (Error error) {
#if HAVE_GLYCIN
                    if (!GlycinFallback.eligible (error)) {
                        throw error;
                    }
                    options.preview_size = edge;
                    var fallback = yield GlycinFallback.open (source, options, stop, error);
                    var mtime = info.has_attribute (FileAttribute.TIME_MODIFIED) ?
                        info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string () : "";
                    png = encode_srgb_png (fallback.preview.bytes, fallback.preview.width,
                        fallback.preview.height,
                        source.file.get_uri (), mtime, stop);
#else
                    throw error;
#endif
                }
                if (png == null || !valid_png (png, edge)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid PNG thumbnail");
                }

                if (key != "" && key != (yield source.stamp (stop))) {
                    throw new ImageError.SOURCE_CHANGED ("Image changed during thumbnail generation");
                }
                stop.set_error_if_cancelled ();
                if (saved != null) {
                    try {
                        yield publish (saved.get_path (), png, stop);
                    } catch (IOError.CANCELLED e) {
                        throw e;
                    } catch (Error e) {
                        debug ("Thumbnail cache write: %s", e.message);
                    }
                    var maintain = false;
                    lock (next_eviction) {
                        if (next_eviction <= get_monotonic_time ()) {
                            next_eviction = get_monotonic_time () + 5 * TimeSpan.MINUTE;
                            maintain = true;
                        }
                    }
                    if (maintain) {
                        evict.begin (directory);
                    }
                }
                return png;
            } finally {
                if (fd >= 0) {
                    release_lock (fd);
                }
            }
        }

        /** Resolves the standard directory name without accepting arbitrary path components. */
        internal static string desktop_directory (ThumbnailSize size) throws Error {
            switch (size) {
                case ThumbnailSize.NORMAL:
                    return "normal";
                case ThumbnailSize.LARGE:
                    return "large";
                case ThumbnailSize.EXTRA_LARGE:
                    return "x-large";
                case ThumbnailSize.DOUBLE_EXTRA_LARGE:
                    return "xx-large";
                default:
                    throw new IOError.INVALID_ARGUMENT ("Unknown desktop thumbnail size");
            }
        }

        /** Resolves the user cache root for standard desktop thumbnails. */
        private static File desktop_root () {
            return File.new_for_path (Path.build_filename (Environment.get_user_cache_dir (),
                "thumbnails"));
        }

        /** Returns whether source identity is suitable for persistent desktop caching. */
        private static bool desktop_eligible (ImageSource source, FileInfo info) {
            var root = desktop_root ();
            return !source.is_temporary () && !source.file.equal (root) &&
                !source.file.has_prefix (root) &&
                info.has_attribute (FileAttribute.ACCESS_CAN_READ) &&
                info.get_attribute_boolean (FileAttribute.ACCESS_CAN_READ) &&
                info.has_attribute (FileAttribute.TIME_MODIFIED) &&
                info.has_attribute (FileAttribute.STANDARD_SIZE) &&
                source_stamp (source.file, info) != "";
        }

        /** Queries source identity and checks read access before disclosing cached pixels. */
        private static async FileInfo desktop_info (ImageSource source, Cancellable stop)
            throws Error {
            var info = yield source.file.query_info_async (
                STAMP_ATTRIBUTES + ",access::can-read", 0, Priority.LOW, stop);
            if (info.get_file_type () != FileType.REGULAR) {
                throw new IOError.INVALID_ARGUMENT ("The image source must be a regular file");
            }
            if (info.has_attribute (FileAttribute.ACCESS_CAN_READ) &&
                !info.get_attribute_boolean (FileAttribute.ACCESS_CAN_READ)) {
                throw new IOError.PERMISSION_DENIED ("Cannot read the thumbnail source");
            }
            stop.set_error_if_cancelled ();
            return info;
        }

        /** Resolves a URI-derived standard cache filename for one desktop size. */
        private static File desktop_entry (ImageSource source, string directory) {
            var key = Checksum.compute_for_string (ChecksumType.MD5, source.file.get_uri ());
            return desktop_root ().get_child (directory).get_child (key + ".png");
        }

        /** Rejects obsolete or foreign cache identity, including optional source size and stamp. */
        private static async Bytes? read_desktop (File saved, int edge, ImageSource source,
                                                   FileInfo info, Cancellable stop) throws Error {
            if (!safe_directory (desktop_root ().get_path ()) ||
                !safe_directory (saved.get_parent ().get_path ())) {
                return null;
            }
            var png = yield read_cache_bytes (saved, stop);
            if (png == null) {
                return null;
            }
            var stamp = source_stamp (source.file, info);
            var digest = Checksum.compute_for_string (ChecksumType.SHA256, stamp);
            if (!matches_desktop (png, edge, source.file.get_uri (),
                info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string (),
                info.get_size ().to_string (), digest)) {
                return null;
            }
            yield check_desktop_source (source, stamp, stop);
            return png;
        }

        /** Revalidates source identity and readability immediately before returning pixels. */
        private static async void check_desktop_source (ImageSource source, string stamp,
                                                         Cancellable stop) throws Error {
            var current = yield desktop_info (source, stop);
            if (!desktop_eligible (source, current) || stamp != source_stamp (source.file, current)) {
                throw new ImageError.SOURCE_CHANGED ("Image changed during desktop thumbnail access");
            }
        }

        /** Looks up a standard cached PNG without creating cache directories or launching a worker. */
        internal async Bytes? lookup_desktop (ImageSource source, ThumbnailSize size,
                                              Cancellable? cancel) throws Error {
            var directory = desktop_directory (size);
            var stop = cancel ?? new Cancellable ();
            var info = yield desktop_info (source, stop);
            if (!desktop_eligible (source, info)) {
                return null;
            }
            return yield read_desktop (desktop_entry (source, directory), (int) size,
                source, info, stop);
        }

        /** Reuses the nearest larger valid entry, reducing pixels only inside the worker. */
        private async Bytes? reuse_larger (ImageSource source, ThumbnailSize size,
                                           FileInfo info, Cancellable stop) throws Error {
            ThumbnailSize[] tiers = { ThumbnailSize.LARGE, ThumbnailSize.EXTRA_LARGE,
                ThumbnailSize.DOUBLE_EXTRA_LARGE };
            foreach (var tier in tiers) {
                if ((int) tier <= (int) size) {
                    continue;
                }
                var candidate = yield read_desktop (desktop_entry (source, desktop_directory (tier)),
                    (int) tier, source, info, stop);
                if (candidate == null) {
                    continue;
                }
                // Small originals can already fit the requested tier. Never upscale them.
                if (valid_png (candidate, (int) size)) {
                    return candidate;
                }
                try {
                    // Stage the validated bytes, not the potentially replaced cache filename.
                    var staged = yield ImageSource.from_bytes (candidate, stop);
                    var reduced = yield generate_uncached (staged, (int) size, stop);
                    var digest = Checksum.compute_for_string (ChecksumType.SHA256,
                        source_stamp (source.file, info));
                    return inherit_desktop_identity (reduced, (int) size, candidate,
                        source.file.get_uri (),
                        info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string (),
                        info.get_size ().to_string (), digest);
                } catch (IOError.CANCELLED error) {
                    throw error;
                } catch (Error error) {
                    debug ("Larger desktop thumbnail reuse: %s", error.message);
                    // A failed derivative must not prevent decoding the original source.
                }
                yield check_desktop_source (source, source_stamp (source.file, info), stop);
            }
            return null;
        }

        /** Reuses a valid desktop PNG or generates and atomically publishes a fresh one. */
        internal async Bytes get_desktop (ImageSource source, ThumbnailSize size,
                                          Cancellable? cancel) throws Error {
            var directory = desktop_directory (size);
            var stop = cancel ?? new Cancellable ();
            var info = yield desktop_info (source, stop);
            if (!desktop_eligible (source, info)) {
                return yield generate_uncached (source, (int) size, stop);
            }
            var saved = desktop_entry (source, directory);
            var stamp = source_stamp (source.file, info);
            var cached = yield read_desktop (saved, (int) size, source, info, stop);
            if (cached != null) {
                return cached;
            }
            var locks = Path.build_filename (Environment.get_user_cache_dir (),
                "majoris-image", "desktop-thumbnail-locks");
            var private_root = Path.get_dirname (locks);
            if (!prepare_directory (desktop_root ().get_path ()) ||
                !prepare_directory (saved.get_parent ().get_path ()) ||
                !prepare_directory (private_root) || !prepare_directory (locks)) {
                var uncached = yield generate_uncached (source, (int) size, stop);
                yield check_desktop_source (source, stamp, stop);
                return uncached;
            }
            // Separate lock namespace keeps non-PNG files out of standard size directories.
            var stripe = saved.get_basename ().substring (0, 3);
            var lock_path = Path.build_filename (locks, directory + "-" + stripe + ".lock");
            int fd = -1;
            try {
                while ((fd = try_lock (lock_path)) == -2) {
                    stop.set_error_if_cancelled ();
                    var wait = new TimeoutSource (25);
                    wait.set_callback (() => {
                        get_desktop.callback ();
                        return Source.REMOVE;
                    });
                    wait.attach (MainContext.get_thread_default ());
                    yield;
                }
                stop.set_error_if_cancelled ();
                yield check_desktop_source (source, stamp, stop);
                if (fd >= 0) {
                    cached = yield read_desktop (saved, (int) size, source, info, stop);
                    if (cached != null) {
                        return cached;
                    }
                }
                Bytes? reused = null;
                if (fd >= 0) {
                    reused = yield reuse_larger (source, size, info, stop);
                }
                var png = reused ?? (yield generate_uncached (source, (int) size, stop));
                yield check_desktop_source (source, stamp, stop);
                if (fd >= 0) {
                    try {
                        if (reused == null) {
                            var digest = Checksum.compute_for_string (ChecksumType.SHA256, stamp);
                            png = stamp_desktop (png, (int) size, source.file.get_uri (),
                                info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string (),
                                info.get_size ().to_string (), digest);
                        }
                        stop.set_error_if_cancelled ();
                        if (safe_directory (desktop_root ().get_path ()) &&
                            safe_directory (saved.get_parent ().get_path ())) {
                            yield publish (saved.get_path (), png, stop);
                        }
                    } catch (IOError.CANCELLED error) {
                        throw error;
                    } catch (Error error) {
                        debug ("Desktop thumbnail cache write: %s", error.message);
                    }
                }
                yield check_desktop_source (source, stamp, stop);
                return png;
            } finally {
                if (fd >= 0) {
                    release_lock (fd);
                }
            }
        }

        /** Creates a private cache directory or checks the existing directory's ownership. */
        private static bool prepare_directory (string path) {
            return DirUtils.create_with_parents (path, 0700) == 0 && safe_directory (path);
        }

        /** Rejects symlinks, foreign owners and non-private cache directories. */
        [CCode (cname = "image_desktop_cache_directory_safe")]
        private extern static bool safe_directory (string path);

        /** Verifies standard desktop PNG identity against the queried source. */
        [CCode (cname = "image_desktop_thumbnail_matches")]
        private extern static bool matches_desktop (Bytes png, int edge, string uri,
            string mtime, string source_size, string stamp);

        /** Adds standard identity and a stronger source stamp without changing PNG pixels. */
        [CCode (cname = "image_desktop_thumbnail_stamp")]
        private extern static Bytes stamp_desktop (Bytes png, int edge, string uri,
            string mtime, string source_size, string stamp) throws Error;

        /** Retains the donor's actual freshness evidence without promoting weak identity. */
        [CCode (cname = "image_desktop_thumbnail_inherit_identity")]
        private extern static Bytes inherit_desktop_identity (Bytes png, int edge, Bytes donor,
            string uri, string mtime, string source_size, string stamp) throws Error;

        /** Reads a thumbnail only when its cached metadata and PNG bytes are valid. */
        private static async Bytes? read_cached (File saved, int edge, Cancellable stop) throws Error {
            var value = yield read_cache_bytes (saved, stop);
            return value != null && valid_png (value, edge) ? value : null;
        }

        /** Reads a bounded cache entry without following its final component. */
        private static async Bytes? read_cache_bytes (File saved, Cancellable stop) throws Error {
            try {
                return yield WorkerClient.read_output (saved.get_path (), MAX_PNG, stop);
            } catch (IOError.CANCELLED e) {
                throw e;
            } catch (Error e) {
                debug ("Thumbnail cache miss: %s", e.message);
            }
            return null;
        }

        /** Obtains the cache-generation lock without blocking competing producers indefinitely. */
        [CCode (cname = "image_cache_try_lock")]
        private extern static int try_lock (string path);
        /** Releases the thumbnail cache lock owned by this producer. */
        [CCode (cname = "image_cache_unlock")]
        private extern static void release_lock (int fd);
        /** Atomically publishes a completed thumbnail into the shared cache. */
        [CCode (cname = "image_cache_publish_async", finish_name = "image_cache_publish_finish")]
        private extern static async void publish (string path, Bytes png, Cancellable stop) throws Error;

        /** Retrieves source change information for thumbnail cache freshness validation. */
        internal static string source_stamp (File file, FileInfo info) {
            if (info.get_file_type () != FileType.REGULAR ||
                (info.get_etag () == null && !info.has_attribute (FileAttribute.TIME_MODIFIED))) {
                return "";
            }
            return "%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s".printf (
                file.get_uri (), info.get_etag () ?? "",
                    info.get_attribute_string (FileAttribute.ID_FILE) ?? "",
                info.get_size ().to_string (),
                    info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string (),
                info.get_attribute_uint32 (FileAttribute.TIME_MODIFIED_USEC).to_string (),
                info.get_attribute_uint64 (FileAttribute.TIME_CHANGED).to_string (),
                info.get_attribute_uint32 (FileAttribute.TIME_CHANGED_USEC).to_string ());
        }
#if HAVE_GLYCIN
        /** Encodes preview pixels as an sRGB PNG for desktop thumbnail consumers. */
        [CCode (cname = "image_glycin_png")]
        private extern static Bytes encode_srgb_png (Bytes pixels, int width, int height,
                                                      string uri, string mtime, Cancellable stop) throws Error;
#endif

        /** Validates PNG structure before accepting an existing cached thumbnail. */
        [CCode (cname = "image_thumbnail_valid")]
        private extern static bool valid_png (Bytes png, int edge);

        /** Removes stale thumbnail entries according to the cache policy. */
        private static async void evict (File directory) {
            try {
                var entries = new Gee.ArrayList<FileInfo> ();
                var children = yield directory.enumerate_children_async ("standard::name,standard::type,standard::size,id::file,time::modified,time::modified-usec",
                    FileQueryInfoFlags.NOFOLLOW_SYMLINKS, Priority.LOW, null);
                int64 total = 0;
                while (true) {
                    var batch = yield children.next_files_async (128, Priority.LOW, null);
                    if (batch == null) {
                        break;
                    }
                    foreach (var info in batch) {
                        if (info.get_file_type () != FileType.REGULAR) {
                            continue;
                        }
                        if (info.get_name ().length == 76 && info.get_name ().has_suffix (".png.pending")) {
                            int fd = try_lock (Path.build_filename (directory.get_path (),
                                info.get_name ().substring (0, 3) + ".lock"));
                            if (fd >= 0) {
                                try {
                                    yield directory.get_child (info.get_name ()).delete_async (Priority.LOW, null);
                                } catch (Error e) {
                                    debug ("Unpublished thumbnail cleanup: %s", e.message);
                                } finally {
                                    release_lock (fd);
                                }
                            }
                            continue;
                        }
                        if (info.get_name ().length != 68 || !info.get_name ().has_suffix (".png")) {
                            continue;
                        }
                        entries.add (info);
                        total += info.get_size ();
                    }
                }
                yield children.close_async (Priority.LOW, null);
                entries.sort ((a, b) => {
                    uint64 first = a.get_attribute_uint64 (FileAttribute.TIME_MODIFIED);
                    uint64 second = b.get_attribute_uint64 (FileAttribute.TIME_MODIFIED);
                    return first < second ? -1 : first > second ? 1 : 0;
                });
                int64 oldest = new DateTime.now_utc ().to_unix () - 30 * 86400;
                int remaining = entries.size;
                foreach (var info in entries) {
                    if (total <= 256 * 1024 * 1024 && remaining <= 4096 &&
                        (int64) info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED) >= oldest) {
                        break;
                    }
                    int fd = try_lock (Path.build_filename (directory.get_path (),
                        info.get_name ().substring (0, 3) + ".lock"));
                    if (fd < 0) {
                        continue;
                    }
                    try {
                        var entry = directory.get_child (info.get_name ());
                        var current = yield entry.query_info_async ("standard::size,id::file,time::modified,time::modified-usec",
                            FileQueryInfoFlags.NOFOLLOW_SYMLINKS, Priority.LOW, null);
                        if (current.get_attribute_string (FileAttribute.ID_FILE) != info.get_attribute_string (FileAttribute.ID_FILE) ||
                            current.get_attribute_uint64 (FileAttribute.TIME_MODIFIED) != info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED) ||
                            current.get_attribute_uint32 (FileAttribute.TIME_MODIFIED_USEC) != info.get_attribute_uint32 (FileAttribute.TIME_MODIFIED_USEC)) {
                            continue;
                        }
                        yield entry.delete_async (Priority.LOW, null);
                        total -= current.get_size ();
                    } catch (Error e) {
                        debug ("Thumbnail eviction: %s", e.message);
                    } finally {
                        release_lock (fd);
                    }
                    remaining--;
                }
            } catch (Error e) {
                debug ("Thumbnail cache maintenance: %s", e.message);
            }
        }
    }
}
