namespace ImageKit {
    /** Owns a private extracted media file for the lifetime of the consumer's playback session. */
    public sealed class MediaClip : Object {
        private ImageSource storage;
        /** Private regular file containing only the selected encoded media bytes. */
        public File file { get { return storage.file; } }
        /** Exact byte length of the private encoded media file. */
        public int64 length { get; private set; }

        /** Retains the private file until the last MediaClip reference is released. */
        internal MediaClip (ImageSource storage, int64 length) {
            this.storage = storage;
            this.length = length;
        }
    }
}
