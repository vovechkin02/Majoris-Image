[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /** Immutable crop recipe paired with original media pixels, not a presentation texture. */
    public sealed class MediaEdit : Object {
        /** Original in-memory frame, or null for a file-backed frame. */
        public MediaFrame? frame { get; private set; }
        /** Original file-backed snapshot, or null for an in-memory frame. */
        public MediaFrameSource? frame_source { get; private set; }
        /** Whether the original samples are HDR. */
        public bool hdr {
            get { return frame != null ? frame.hdr : frame_source.hdr; }
        }
        /** Original presentation timestamp in microseconds. */
        public int64 timestamp_us {
            get { return frame != null ? frame.timestamp_us : frame_source.timestamp_us; }
        }
        /** Original presentation duration in microseconds. */
        public int64 duration_us {
            get { return frame != null ? frame.duration_us : frame_source.duration_us; }
        }
        private RenderOptions recipe;

        /** Retains exactly one original media transport and copies the recipe. */
        internal MediaEdit (MediaFrame? frame, MediaFrameSource? source, RenderOptions recipe) {
            assert ((frame != null) != (source != null));
            this.frame = frame;
            frame_source = source;
            this.recipe = recipe.copy ();
        }

        /** Returns an independent mutable recipe without changing the captured edit. */
        public RenderOptions create_recipe () {
            return recipe.copy ();
        }

        /** Renders a bounded exact-recipe preview with original timing and HDR by default. */
        public async MediaFrame render_preview (int edge = 4096, bool tone_map = false,
                                                 Cancellable? cancel = null) throws Error {
            if (edge < 1 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid media edit preview edge");
            }
            var decoder = new DecoderRegistry ();
            var memory = frame;
            var storage = frame_source;
            if (memory != null) {
                return yield decoder.render_media_frame (memory, recipe, edge, tone_map, cancel);
            }
            assert (storage != null);
            return yield decoder.render_media_source (storage, recipe, edge, tone_map, cancel);
        }

        /** Exports the captured media crop; omitted options infer a fidelity-first format. */
        public async void export_still (File destination, ExportOptions? options = null,
                                         Cancellable? cancel = null) throws Error {
            var encoder = new EncoderRegistry ();
            var memory = frame;
            var storage = frame_source;
            if (memory != null) {
                yield encoder.encode_media_frame (memory, destination, options, recipe, cancel);
            } else {
                assert (storage != null);
                yield encoder.encode_media_source (storage, destination, options, recipe, cancel);
            }
        }
    }
}
