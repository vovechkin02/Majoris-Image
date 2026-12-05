namespace ImageKit {
    /** Immutable file-backed media samples, using the same linear RGBA contract as MediaFrame. */
    public sealed class MediaFrameSource : Object {
        /** Width of the oriented input in pixels. */
        public int width { get; private set; }
        /** Height of the oriented input in pixels. */
        public int height { get; private set; }
        /** Declared source dynamic range. */
        public bool hdr { get; private set; }
        /** Presentation timestamp in microseconds, or -1 when unknown. */
        public int64 timestamp_us { get; private set; }
        /** Presentation duration in microseconds, or -1 when unknown. */
        public int64 duration_us { get; private set; }
        /** Private immutable staging file, retained for the complete processing operation. */
        internal ImageSource source { get; private set; }

        /** Retains a completed private pixel snapshot and its producer-declared geometry. */
        private MediaFrameSource (ImageSource source, int width, int height, bool hdr,
                                  int64 timestamp_us, int64 duration_us) {
            this.source = source;
            this.width = width;
            this.height = height;
            this.hdr = hdr;
            this.timestamp_us = timestamp_us;
            this.duration_us = duration_us;
        }

        /**
         * Stages a finite stream of tightly packed native-endian float32 linear RGBA rows.
         * The producer supplies oriented, straight-alpha sRGB/D65 samples (203 nits per HDR
         * reference-white unit), with no header or padding. Does not close the caller's stream.
         * The private snapshot is limited to 1 GiB including its 12-byte transport header.
         * Sample validity is checked by the isolated worker before rendering or encoding.
         */
        public static async MediaFrameSource from_stream (InputStream rows, int width, int height,
                                                           bool hdr, int64 timestamp_us = -1,
                                                           int64 duration_us = -1,
                                                           Cancellable? cancel = null)
                                                           throws Error {
            if (width < 1 || height < 1 || width > 16384 || height > 16384 ||
                (int64) width * height > 67108863 || timestamp_us < -1 ||
                duration_us < -1 || duration_us == 0) {
                throw new IOError.INVALID_ARGUMENT ("Invalid media frame geometry or timing");
            }
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            FileIOStream storage;
            var source = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-media-XXXXXX", out storage));
            try {
                uint8[] header = { 'M', 'I', 'F', '2', 0, 0, 0, 0, 0, 0, 0, 0 };
                for (var index = 0; index < 4; index++) {
                    header[4 + index] = (uint8) ((uint) width >> (24 - index * 8));
                    header[8 + index] = (uint8) ((uint) height >> (24 - index * 8));
                }
                size_t written;
                if (!(yield storage.output_stream.write_all_async (header, Priority.DEFAULT, stop,
                    out written)) || written != header.length) {
                    throw new IOError.FAILED ("Incomplete media frame header write");
                }
                int64 remaining = (int64) width * height * 16;
                while (remaining > 0) {
                    var chunk = yield rows.read_bytes_async ((size_t) int64.min (remaining,
                        256 * 1024), Priority.DEFAULT, stop);
                    if (chunk.get_size () == 0) {
                        throw new IOError.INVALID_DATA ("Truncated media frame stream");
                    }
                    if (!(yield storage.output_stream.write_all_async (chunk.get_data (),
                        Priority.DEFAULT, stop, out written)) || written != chunk.get_size ()) {
                        throw new IOError.FAILED ("Incomplete media frame row write");
                    }
                    remaining -= (int64) written;
                }
                var trailing = yield rows.read_bytes_async (1, Priority.DEFAULT, stop);
                if (trailing.get_size () != 0) {
                    throw new IOError.INVALID_DATA ("Unexpected trailing media frame samples");
                }
                yield storage.close_async (Priority.DEFAULT, stop);
                stop.set_error_if_cancelled ();
                return new MediaFrameSource (source, width, height, hdr, timestamp_us, duration_us);
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        yield storage.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close media frame storage: %s", error.message);
                    }
                }
            }
        }
    }
}
