namespace ImageKit {
    /** Applies decoded pixel transforms and requests native export codecs. */
    internal class ImageProcessor : Object {
        /** Maps native codec return statuses to consistent ImageKit errors. */
        public static void check (int result) throws Error {
            if (result != 0) {
                throw new ImageError.EXPORT ("%s", Vips.error_buffer ());
            }
        }

        /**
         * Applies decoded rendering transforms before export or preview. Errors propagate to the
         * caller.
         */
        internal static Vips.Image render_image (Vips.Image input, RenderOptions recipe,
            int preview = 0) throws Error {
            Vips.Image image = input;
            Vips.Image next;
            check (Vips.autorot (image, out next, null));
            image = next;
            var region = recipe.resolve_region (image.width (), image.height ());
            check (Vips.crop (image, out next, region.x, region.y, region.width, region.height, null));
            image = next;
            var rotation = recipe.rotation;
            if (rotation != CropRotation.NONE) {
                check (Vips.rot (image, out next, (int) rotation, null));
                image = next;
            }
            if (recipe.flip_x) {
                check (Vips.flip (image, out next, 0, null));
                image = next;
            }
            if (recipe.flip_y) {
                check (Vips.flip (image, out next, 1, null));
                image = next;
            }
            // Geometric interpolation must operate on linear, straight-alpha samples.
            image = ImageNative.to_linear (image);
            if (preview > 0 && (image.width () > preview || image.height () > preview)) {
                double factor = double.min (
                    (double) preview / image.width (), (double) preview / image.height ());
                var alpha = image.has_alpha ();
                if (alpha) {
                    check (Vips.premultiply (image, out next, "max_alpha", 1.0, null));
                    image = next;
                }
                if (factor < 1.0 / 16 && (int64) image.width () * image.height () > 16777216) {
                    // Narrow the raster before the vertical filter requests a deep source window.
                    check (Vips.resize (image, out next, factor, "vscale", 1.0, null));
                    check (Vips.resize (next, out image, 1.0, "vscale", factor, null));
                } else {
                    check (Vips.resize (image, out next, factor, null));
                    image = next;
                }
                if (alpha) {
                    check (Vips.unpremultiply (image, out next, "max_alpha", 1.0, null));
                    image = next;
                }
            }
            check (Vips.copy (image, out next, "interpretation", 28, null));
            next.set_int ("majoris-image-working-linear", 1);
            return next;
        }
    }
}
