namespace ImageKit {
    /** Layout of the media companion, without a claim about playable video tracks. */
    public enum MotionPhotoLayout {
        /** JPEG with a Google XMP media directory or legacy MicroVideo offset. */
        GOOGLE_XMP = 1,
        /** JPEG or BMFF still with an indexed Samsung SEF MotionPhoto_Data entry. */
        SAMSUNG_SEF = 2,
        /** HEIF or AVIF image with a terminal mpvd box. */
        ISO_BMFF = 3,
        /** Explicitly associated still and companion video, such as an Apple Live Photo. */
        PAIRED = 4,
    }

    /**
     * Immutable source relationship for a still image and an encoded motion companion.
     * Discovery checks container framing only; the media library must validate actual tracks,
     * duration, pairing metadata and playability. A plain still returns no descriptor.
     */
    public sealed class MotionPhoto : Object {
        private const int64 MAX_MEDIA_BYTES = 1073741824;
        private const int CHUNK_BYTES = 256 * 1024;
        /** Original encoded photograph, including any still-image gain map. */
        public ImageSource primary_source { get; private set; }
        /** Location of the embedded or paired encoded media bytes. */
        public File video_file { get; private set; }
        /** Byte offset in video_file; zero for a separate companion. */
        public int64 video_offset { get; private set; }
        /** Exact encoded companion length in bytes, never the entire containing photograph. */
        public int64 video_length { get; private set; }
        /** Declared still-frame presentation time in microseconds, or -1 when unknown. */
        public int64 timestamp_us { get; private set; }
        /** Recognized container relationship. */
        public MotionPhotoLayout layout {
            get;
            private set;
            default = MotionPhotoLayout.GOOGLE_XMP;
        }
        /** Caller-verified pairing identifier, empty for an embedded companion. */
        public string pair_identifier { get; private set; }

        private ImageSource companion;
        private string primary_identity;
        private string video_identity;

        /** Retains immutable range facts and source stamps for subsequent extraction. */
        private MotionPhoto (ImageSource primary, ImageSource companion,
                             string primary_identity, string video_identity,
                             int64 offset, int64 length, int64 timestamp_us,
                             MotionPhotoLayout layout, string identifier = "") {
            primary_source = primary;
            this.companion = companion;
            this.primary_identity = primary_identity;
            this.video_identity = video_identity;
            video_file = companion.file;
            video_offset = offset;
            video_length = length;
            this.timestamp_us = timestamp_us;
            this.layout = layout;
            pair_identifier = identifier;
        }

        /** Discovers an embedded motion companion in the sandbox, or returns null for no layout. */
        public static async MotionPhoto? discover (ImageSource primary,
                                                  Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var identity = yield require_identity (primary, stop);
            var facts = yield inspect (primary.file, "motion-probe", stop);
            yield verify_identity (primary, identity, stop);
            var kind = read_integer (facts, "layout");
            if (kind == 0) {
                return null;
            }
            var offset = read_integer (facts, "offset");
            var length = read_integer (facts, "length");
            var timestamp = read_integer (facts, "timestamp-us");
            if (kind < 1 || kind > 3 || offset <= 0 || length <= 0 ||
                length > MAX_MEDIA_BYTES || offset > 2 * MAX_MEDIA_BYTES || timestamp < -1) {
                throw new ImageError.INVALID_RESPONSE ("Invalid motion-photo range response");
            }
            var info = yield primary.file.query_info_async (FileAttribute.STANDARD_SIZE, 0,
                Priority.DEFAULT, stop);
            if (offset + length > info.get_size ()) {
                throw new ImageError.INVALID_RESPONSE ("Motion-photo range exceeds source size");
            }
            yield verify_identity (primary, identity, stop);
            return new MotionPhoto (primary, primary, identity, identity, offset, length,
                timestamp, (MotionPhotoLayout) kind);
        }

        /**
         * Associates an explicit companion after the application/media subsystem verifies the
         * still and video identifiers. Matching filenames are not sufficient. For Apple Live
         * Photos, pair_live_photo verifies the still-side identifier independently.
         */
        public static async MotionPhoto pair (ImageSource primary, File video,
                                              string primary_identifier, string video_identifier,
                                              int64 timestamp_us = -1,
                                              Cancellable? cancel = null) throws Error {
            if (primary_identifier == "" || primary_identifier.length > 512 ||
                !primary_identifier.validate () || primary_identifier != video_identifier ||
                timestamp_us < -1 || primary.file.equal (video)) {
                throw new IOError.INVALID_ARGUMENT ("A verified matching companion is required");
            }
            var stop = cancel ?? new Cancellable ();
            var companion = new ImageSource (video);
            var still_identity = yield require_identity (primary, stop);
            var motion_identity = yield require_identity (companion, stop);
            var probe = yield new DecoderRegistry ().inspect (primary, stop);
            if (probe.animated || probe.timed_sequence || probe.pages != 1 ||
                !(probe.mime in new string[] { "image/jpeg", "image/heic", "image/heif",
                    "image/avif" })) {
                throw new ImageError.UNSUPPORTED ("A paired motion photo requires a still image");
            }
            var facts = yield inspect (video, "motion-companion", stop);
            var length = read_integer (facts, "length");
            var video_info = yield video.query_info_async (FileAttribute.STANDARD_SIZE, 0,
                Priority.DEFAULT, stop);
            if (length <= 0 || length > MAX_MEDIA_BYTES || length != video_info.get_size ()) {
                throw new ImageError.INVALID_RESPONSE ("Invalid companion size");
            }
            yield verify_identity (primary, still_identity, stop);
            yield verify_identity (companion, motion_identity, stop);
            return new MotionPhoto (primary, companion, still_identity, motion_identity,
                0, length, timestamp_us, MotionPhotoLayout.PAIRED, primary_identifier);
        }

        /** Reads the Apple ContentIdentifier from the original still, or null when absent. */
        public static async string? read_still_identifier (ImageSource primary,
                                                            Cancellable? cancel = null)
                                                            throws Error {
            var stop = cancel ?? new Cancellable ();
            var identity = yield require_identity (primary, stop);
            var facts = yield inspect (primary.file, "motion-identifier", stop);
            var field = facts.get_member ("identifier");
            if (field == null || field.get_value_type () != typeof (string)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid still identifier response");
            }
            var identifier = field.get_string ();
            if (identifier == null || identifier.length > 512 || !identifier.validate ()) {
                throw new ImageError.INVALID_RESPONSE ("Invalid still pairing identifier");
            }
            yield verify_identity (primary, identity, stop);
            return identifier == "" ? null : identifier;
        }

        /**
         * Pairs an Apple still with the video identifier independently verified by Media.
         * The caller must obtain that identifier from the same companion file bytes.
         */
        public static async MotionPhoto pair_live_photo (ImageSource primary, File video,
                                                           string video_identifier,
                                                           int64 timestamp_us = -1,
                                                           Cancellable? cancel = null)
                                                           throws Error {
            var stop = cancel ?? new Cancellable ();
            var identity = yield require_identity (primary, stop);
            var companion_source = new ImageSource (video);
            var companion_identity = yield require_identity (companion_source, stop);
            var identifier = yield read_still_identifier (primary, stop);
            if (identifier == null || identifier != video_identifier) {
                throw new IOError.INVALID_ARGUMENT ("Live Photo content identifiers do not match");
            }
            var photo = yield pair (primary, video, identifier, video_identifier,
                timestamp_us, stop);
            yield verify_identity (primary, identity, stop);
            yield verify_identity (companion_source, companion_identity, stop);
            return photo;
        }

        /** Verifies both original source identities before using the captured relationship. */
        public async void verify_sources (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            yield verify_identity (primary_source, primary_identity, stop);
            if (companion != primary_source) {
                yield verify_identity (companion, video_identity, stop);
            }
        }

        /**
         * Copies exactly the video range to a private file for media playback. The application
         * must retain the returned MediaClip until media closes the file. Cancellation or source
         * replacement discards partial output. No video or audio samples are decoded.
         */
        public async MediaClip stage_video (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            yield verify_sources (stop);
            var input = yield video_file.read_async (Priority.DEFAULT, stop);
            try {
                var seekable = input as Seekable;
                if (seekable != null && seekable.can_seek ()) {
                    if (!seekable.seek (video_offset, SeekType.SET, stop)) {
                        throw new IOError.FAILED ("Cannot seek to the motion companion");
                    }
                } else {
                    // Remote streams may not seek; skip in bounded chunks without buffering.
                    int64 remaining = video_offset;
                    while (remaining > 0) {
                        var bytes = yield input.read_bytes_async (
                            (size_t) int64.min (remaining, CHUNK_BYTES), Priority.DEFAULT, stop);
                        if (bytes.get_size () == 0) {
                            throw new ImageError.CORRUPT ("Truncated motion-photo prefix");
                        }
                        remaining -= (int64) bytes.get_size ();
                    }
                }
                FileIOStream storage;
                var temporary = ImageSource.own_temporary (File.new_tmp (
                    "majoris-image-motion-XXXXXX", out storage));
                try {
                    int64 remaining = video_length;
                    while (remaining > 0) {
                        var bytes = yield input.read_bytes_async (
                            (size_t) int64.min (remaining, CHUNK_BYTES), Priority.DEFAULT, stop);
                        if (bytes.get_size () == 0) {
                            throw new ImageError.CORRUPT ("Truncated motion companion");
                        }
                        size_t written;
                        yield storage.output_stream.write_all_async (bytes.get_data (),
                            Priority.DEFAULT, stop, out written);
                        if (written != bytes.get_size ()) {
                            throw new IOError.FAILED ("Incomplete motion companion write");
                        }
                        remaining -= (int64) written;
                    }
                    yield storage.close_async (Priority.DEFAULT, stop);
                    yield verify_sources (stop);
                    // Revalidate the private bytes that the media subsystem will actually use.
                    var facts = yield inspect (temporary.file, "motion-companion", stop);
                    if (read_integer (facts, "length") != video_length) {
                        throw new ImageError.INVALID_RESPONSE ("Staged companion size changed");
                    }
                    yield verify_sources (stop);
                    stop.set_error_if_cancelled ();
                    return new MediaClip (temporary, video_length);
                } finally {
                    if (!storage.is_closed ()) {
                        try {
                            yield storage.close_async (Priority.DEFAULT, null);
                        } catch (Error error) {
                            debug ("Cannot close motion companion storage: %s", error.message);
                        }
                    }
                }
            } finally {
                try {
                    yield input.close_async (Priority.DEFAULT, null);
                } catch (Error error) {
                    debug ("Cannot close motion-photo input: %s", error.message);
                }
            }
        }

        /** Queries a bounded response from the isolated container inspector. */
        private static async Json.Object inspect (File file, string operation, Cancellable stop)
                                                 throws Error {
            var output = yield new WorkerClient ().run (file, operation, null, stop);
            try {
                var parser = new Json.Parser ();
                parser.load_from_data (yield WorkerClient.read_text (output, stop));
                var root = parser.get_root ();
                if (root == null || root.get_node_type () != Json.NodeType.OBJECT ||
                    read_integer (root.get_object (), "version") != 1) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid motion-photo response");
                }
                return root.get_object ();
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Requires the stable integer type rather than coercing arbitrary worker JSON. */
        private static int64 read_integer (Json.Object facts, string name) throws Error {
            if (!facts.has_member (name)) {
                throw new ImageError.INVALID_RESPONSE ("Incomplete motion-photo response");
            }
            var field = facts.get_member (name);
            if (field == null || field.get_value_type () != typeof (int64)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid motion-photo response field");
            }
            return field.get_int ();
        }

        /** Rejects sources whose provider cannot establish a stable identity stamp. */
        private static async string require_identity (ImageSource source, Cancellable stop)
                                                     throws Error {
            var identity = yield source.stamp (stop);
            if (identity == "") {
                throw new ImageError.UNSUPPORTED ("Motion-photo source identity is unavailable");
            }
            return identity;
        }

        /** Checks that a retained descriptor still refers to the originally inspected bytes. */
        private static async void verify_identity (ImageSource source, string identity,
                                                  Cancellable stop) throws Error {
            stop.set_error_if_cancelled ();
            try {
                if (identity != (yield source.stamp (stop))) {
                    throw new ImageError.SOURCE_CHANGED ("Motion-photo source changed");
                }
            } catch (IOError.NOT_FOUND error) {
                throw new ImageError.SOURCE_CHANGED ("Motion-photo source disappeared");
            }
            stop.set_error_if_cancelled ();
        }
    }
}
