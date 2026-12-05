namespace ImageKit {
    /** Applies decoded pixel transforms and requests native export codecs. */
    public class ImageProcessor : Object {
        /** Maps native codec return statuses to consistent ImageKit errors. */
        public static void check (int result) throws Error {
            if (result != 0) {
                throw new ImageError.EXPORT ("%s", Vips.error_buffer ());
            }
        }

        /**
         * Renders a source or applies an image recipe and returns validated pixels. Errors
         * propagate to the caller.
         */
        public static Vips.Image render (string source, RenderOptions recipe,
            int preview = 0) throws Error {
            recipe.validate ();
            var image = Vips.Image.from_file (source, null);
            if (image == null) {
                throw new ImageError.DECODE ("%s", Vips.error_buffer ());
            }
            ImageNative.annotate_heif (image, source);
            return render_image (image, recipe, preview);
        }

        /**
         * Applies decoded rendering transforms before export or preview. Errors propagate to the
         * caller.
         */
        public static Vips.Image render_image (Vips.Image input, RenderOptions recipe,
            int preview = 0) throws Error {
            Vips.Image image = input;
            recipe.validate ();
            if (recipe.version == 4) {
                // Interpret original code values before interpolation or geometric editing.
                image = ImageNative.to_linear_hlg (image, recipe.hlg_display_peak_nits,
                    recipe.hlg_system_gamma);
            }
            Vips.Image next;
            check (Vips.autorot (image, out next, null));
            image = next;
            int x = int.min (image.width () - 1,
                (int) Math.floor (recipe.crop_x * image.width () + 1e-7));
            int y = int.min (image.height () - 1,
                (int) Math.floor (recipe.crop_y * image.height () + 1e-7));
            int w = int.max (1,
                int.min ((int) Math.floor (recipe.crop_width * image.width () + 1e-7),
                    image.width () - x));
            int h = int.max (1,
                int.min ((int) Math.floor (recipe.crop_height * image.height () + 1e-7),
                    image.height () - y));
            check (Vips.crop (image, out next, x, y, w, h, null));
            image = next;
            if (recipe.turns % 4 != 0) {
                check (Vips.rot (image, out next, ((recipe.turns % 4) + 4) % 4, null));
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
            if (recipe.angle != 0 && recipe.straighten_crop) {
                image = straighten (image, recipe.angle);
            } else {
                if (recipe.angle != 0) {
                    check (Vips.similarity (image, out next, "angle", recipe.angle, null));
                    image = next;
                }
                image = ImageNative.to_linear (image);
            }
            if (preview > 0 && (image.width () > preview || image.height () > preview)) {
                double factor = double.min (
                    (double) preview / image.width (), (double) preview / image.height ());
                var alpha = image.has_alpha ();
                if (alpha) {
                    check (Vips.premultiply (image, out next, "max_alpha", 1.0, null));
                    image = next;
                }
                if (recipe.nearest_neighbor) {
                    check (Vips.resize (image, out next, factor, "kernel", 0, null));
                } else {
                    check (Vips.resize (image, out next, factor, null));
                }
                image = next;
                if (alpha) {
                    check (Vips.unpremultiply (image, out next, "max_alpha", 1.0, null));
                    image = next;
                }
            }
            image = ToneAdjustments.apply (image, recipe);
            image = ColorAdjustments.apply (image, recipe);
            check (Vips.copy (image, out next, "interpretation", 28, null));
            next.set_int ("majoris-image-working-linear", 1);
            return next;
        }

        /** Rotates linear premultiplied samples, trims the safe interior, and restores alpha. */
        private static Vips.Image straighten (Vips.Image input, double angle) throws Error {
            int width, height;
            RenderOptions.straightened_size (input.width (), input.height (), angle,
                out width, out height);
            var image = ImageNative.to_linear (input);
            var alpha = image.has_alpha ();
            Vips.Image next;
            if (alpha) {
                check (Vips.premultiply (image, out next, "max_alpha", 1.0, null));
                image = next;
            }
            check (Vips.similarity (image, out next, "angle", angle, null));
            image = next;
            if (width > image.width () || height > image.height ()) {
                throw new ImageError.INVALID_RECIPE ("Straightening output cannot contain crop");
            }
            check (Vips.crop (image, out next, (image.width () - width) / 2,
                (image.height () - height) / 2, width, height, null));
            image = next;
            if (alpha) {
                check (Vips.unpremultiply (image, out next, "max_alpha", 1.0, null));
                image = next;
            }
            return image;
        }

        /** Prepares image samples for codec-specific output. Errors propagate to the caller. */
        public static void export_image (string source, string target, RenderOptions recipe,
            bool strip = false, int depth = 16) throws Error {
            var options = new ExportOptions ();
            options.format = target.substring (target.last_index_of (".") + 1).down ();
            options.bit_depth = depth;
            options.metadata = strip ? "remove-all" : "preserve";
            ExportEngine.write (render (source, recipe), target, options, false);
        }
    }
}
