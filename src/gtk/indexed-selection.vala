[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /** Captures distinct frame/page indices in selection order for independent still export. */
    public sealed class IndexedSelection : Object {
        /** Original source retained independently of the viewer's later state. */
        public ImageDocument document { get; private set; }
        /** Number of captured images. */
        public int count {
            get { return indices.length; }
        }
        private int[] indices;

        /** Copies validated indices without sharing mutable selector state. */
        internal IndexedSelection (ImageDocument document, int[] indices) {
            this.document = document;
            this.indices = new int[indices.length];
            for (var index = 0; index < indices.length; index++) {
                this.indices[index] = indices[index];
            }
        }

        /** Returns the original zero-based index at a position in the captured selection. */
        public int get_index (int position) throws Error {
            if (position < 0 || position >= count) {
                throw new IOError.INVALID_ARGUMENT ("Selection position is out of bounds");
            }
            return indices[position];
        }

        /** Exports separate stills in captured order using the existing source and destination checks. */
        public async void export_stills (File[] destinations, ExportOptions options,
            RenderOptions? transform = null, Cancellable? cancel = null) throws Error {
            yield new EncoderRegistry ().encode_indexed_sequence (document, indices,
                destinations, options, transform, cancel);
        }
    }
}
