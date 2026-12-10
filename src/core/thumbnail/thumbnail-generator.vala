namespace ImageKit {
    /** Standard desktop thumbnail bounding-box sizes in pixels. */
    public enum ThumbnailSize {
        /** Normal desktop thumbnail. */
        NORMAL = 128,
        /** Large desktop thumbnail. */
        LARGE = 256,
        /** Extra-large desktop thumbnail. */
        EXTRA_LARGE = 512,
        /** Double-extra-large desktop thumbnail. */
        DOUBLE_EXTRA_LARGE = 1024
    }

    /** Generates color-managed SDR PNG thumbnails through the shared image pipeline. */
    public sealed class ThumbnailGenerator : Object {
        /** Retains the shared worker-backed thumbnail implementation. */
        private ThumbnailService service = new ThumbnailService ();

        /** Generates a cached application preview at an arbitrary bounded edge. */
        public async Bytes generate (ImageSource source, int edge,
                                       Cancellable? cancel = null) throws Error {
            return yield service.generate (source, edge, cancel);
        }

        /** Generates a standard-sized thumbnail for the desktop cache owner to publish. */
        public async Bytes generate_desktop (ImageSource source, ThumbnailSize size,
                                               Cancellable? cancel = null) throws Error {
            switch (size) {
                case ThumbnailSize.NORMAL:
                case ThumbnailSize.LARGE:
                case ThumbnailSize.EXTRA_LARGE:
                case ThumbnailSize.DOUBLE_EXTRA_LARGE:
                    return yield generate_uncached (source, (int) size, cancel);
                default:
                    throw new IOError.INVALID_ARGUMENT ("Unknown desktop thumbnail size");
            }
        }

        /** Reuses or publishes a standard desktop thumbnail for an accessible persistent source.
         * Cache failures fall back to uncached generation; source errors and cancellation propagate. */
        public async Bytes get_desktop (ImageSource source, ThumbnailSize size,
                                        Cancellable? cancel = null) throws Error {
            return yield service.get_desktop (source, size, cancel);
        }

        /** Looks up a validated standard desktop thumbnail without generating a new one. */
        public async Bytes? lookup_desktop (ImageSource source, ThumbnailSize size,
                                            Cancellable? cancel = null) throws Error {
            return yield service.lookup_desktop (source, size, cancel);
        }

        /** Generates an uncached PNG for callers that own publication and cache lifetime. */
        public async Bytes generate_uncached (ImageSource source, int edge,
                                                Cancellable? cancel = null) throws Error {
            return yield service.generate_uncached (source, edge, cancel);
        }
    }
}
