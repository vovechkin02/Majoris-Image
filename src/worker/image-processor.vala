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
            recipe.validate ();
            Vips.Image next;
            check (Vips.autorot (image, out next, null));
            image = next;
            int x, y, w, h;
            resolve_crop (recipe, image.width (), image.height (), out x, out y, out w, out h);
            check (Vips.crop (image, out next, x, y, w, h, null));
            image = next;
            var rotation = recipe.rotation ();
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
                    if (recipe.nearest_neighbor) {
                        check (Vips.resize (image, out next, factor, "vscale", 1.0, "kernel", 0, null));
                        check (Vips.resize (next, out image, 1.0, "vscale", factor, "kernel", 0, null));
                    } else {
                        check (Vips.resize (image, out next, factor, "vscale", 1.0, null));
                        check (Vips.resize (next, out image, 1.0, "vscale", factor, null));
                    }
                } else {
                    if (recipe.nearest_neighbor) {
                        check (Vips.resize (image, out next, factor, "kernel", 0, null));
                    } else {
                        check (Vips.resize (image, out next, factor, null));
                    }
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

        /** Resolves normalized crop coordinates using the original raster's pixel edges. */
        internal static void resolve_crop (RenderOptions recipe, int image_width, int image_height,
            out int x, out int y, out int width, out int height) {
            x = int.min (image_width - 1,
                (int) Math.floor (recipe.crop_x * image_width + 1e-7));
            y = int.min (image_height - 1,
                (int) Math.floor (recipe.crop_y * image_height + 1e-7));
            width = int.max (1, int.min (image_width - x,
                (int) Math.floor (recipe.crop_width * image_width + 1e-7)));
            height = int.max (1, int.min (image_height - y,
                (int) Math.floor (recipe.crop_height * image_height + 1e-7)));
        }

    }
}
