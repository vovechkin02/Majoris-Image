namespace ImageKit {
    /** Generates color-managed SDR PNG thumbnails through the shared image pipeline. */
    public sealed class ThumbnailGenerator : Object {
        private const int MAX_PNG = 8 * 1024 * 1024;
        private WorkerClient worker = new WorkerClient ();

        /** Generates a proportional PNG preview for a caller-owned destination. */
        public async Bytes generate (ImageSource source, int edge,
                                     Cancellable? cancel = null) throws Error {
            if (edge < 1 || edge > 1024) {
                throw new IOError.INVALID_ARGUMENT ("Thumbnail edge must be between 1 and 1024");
            }
            var stop = cancel ?? new Cancellable ();
            var info = yield source.query_regular_info (ImageSource.STAMP_ATTRIBUTES, stop);
            var identity = source.identity (info);
            Bytes? png = null;
            try {
                var output = yield worker.run (source.file, WorkerOperation.THUMBNAIL, null, stop, edge);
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
                var options = new DecodeOptions ();
                options.preview_size = edge;
                var fallback = yield GlycinFallback.open (source, options, stop, error);
                var mtime = info.has_attribute (FileAttribute.TIME_MODIFIED) ?
                    info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED).to_string () : "";
                png = encode_srgb_png (fallback.preview.bytes, fallback.preview.width,
                    fallback.preview.height, source.file.get_uri (), mtime, stop);
#else
                throw error;
#endif
            }
            if (png == null || !valid_png (png, edge)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid PNG thumbnail");
            }
            if (identity != "" && identity != (yield source.stamp (stop))) {
                throw new ImageError.SOURCE_CHANGED ("Image changed during thumbnail generation");
            }
            stop.set_error_if_cancelled ();
            return png;
        }

#if HAVE_GLYCIN
        /** Encodes a bounded fallback SDR preview as a desktop-compatible PNG. */
        [CCode (cname = "image_glycin_png")]
        private extern static Bytes encode_srgb_png (Bytes pixels, int width, int height,
                                                     string uri, string mtime, Cancellable stop) throws Error;
#endif

        /** Validates PNG dimensions and raster data before returning worker output. */
        [CCode (cname = "image_thumbnail_valid")]
        private extern static bool valid_png (Bytes png, int edge);
    }
}
