[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /** Captures an immutable source and consecutive frame/page range for host export. */
    public sealed class SequenceSelection : Object {
        /** Original document retained independently of subsequent viewer navigation. */
        public ImageDocument document { get; private set; }
        /** Zero-based first frame or page. */
        public int first_index { get; private set; }
        /** Number of consecutive images included in the captured range. */
        public int count { get; private set; }
        /** Whether the range belongs to a timed animation. */
        public bool animated {
            get { return document.animated; }
        }

        /** Creates a captured selection after the selector has validated its bounds. */
        internal SequenceSelection (ImageDocument document, int first_index, int count) {
            this.document = document;
            this.first_index = first_index;
            this.count = count;
        }
    }
}
