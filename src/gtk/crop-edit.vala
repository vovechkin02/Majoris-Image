[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /** Captures one selected image and its non-destructive crop recipe on the GTK main context. */
    public sealed class CropEdit : Object {
        /** Source frame or page retained independently of subsequent viewer navigation. */
        public ImageDocument document { get; private set; }
        private RenderOptions recipe;

        /** Takes ownership of a private recipe copy without retaining the crop widget. */
        internal CropEdit (ImageDocument document, RenderOptions recipe) {
            this.document = document;
            this.recipe = recipe.copy ();
        }

        /** Renders the exact captured recipe from original source pixels, not screen pixels. */
        public async PixelBuffer render_preview (int edge = 4096, bool tone_map = false,
                                                  Cancellable? cancel = null) throws Error {
            return yield document.render_edit (recipe, edge, tone_map, cancel);
        }

        /** Exports the captured crop from original pixels, inferring fidelity settings when omitted. */
        public async void export_still (File destination, ExportOptions? options = null,
                                        Cancellable? cancel = null) throws Error {
            yield new EncoderRegistry ().encode_document (document, destination, options, recipe, cancel);
        }

        /** Returns an independent mutable recipe; changing it never changes this snapshot. */
        public RenderOptions create_recipe () {
            return recipe.copy ();
        }
    }
}
