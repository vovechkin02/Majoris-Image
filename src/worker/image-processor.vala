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
            // libvips affine (used by similarity) handles alpha premultiplication itself.
            image = ImageNative.to_linear (image);
            if (recipe.angle != 0) {
                image = rotate_linear (image, recipe);
            }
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

        /** Rotates linear samples once, with optional safe centered trimming. */
        private static Vips.Image rotate_linear (Vips.Image input, RenderOptions recipe)
            throws Error {
            int width = 0, height = 0;
            if (recipe.straighten_crop) {
                RenderOptions.straightened_size (input.width (), input.height (), recipe.angle,
                    out width, out height);
            }
            Vips.Image rotated;
            if (recipe.nearest_neighbor) {
                var interpolator = Vips.Interpolate.from_name ("nearest");
                if (interpolator == null) {
                    throw new ImageError.UNSUPPORTED ("Nearest-neighbor rotation is unavailable");
                }
                check (Vips.similarity (input, out rotated, "angle", recipe.angle,
                    "interpolate", interpolator, null));
            } else {
                check (Vips.similarity (input, out rotated, "angle", recipe.angle, null));
            }
            // Do not premultiply manually: similarity delegates to affine, which already
            // premultiplies and unpremultiplies alpha. Doing it twice darkens mixed edges.
            if (!recipe.straighten_crop) {
                return rotated;
            }
            if (width > rotated.width () || height > rotated.height ()) {
                throw new ImageError.INVALID_RECIPE ("Straightening output cannot contain crop");
            }
            Vips.Image trimmed;
            check (Vips.crop (rotated, out trimmed, (rotated.width () - width) / 2,
                (rotated.height () - height) / 2, width, height, null));
            return trimmed;
        }

        /** Prepares image samples for codec-specific output. Errors propagate to the caller. */
        public static void export_image (string source, string target, RenderOptions recipe,
            bool strip = false, int depth = 16) throws Error {
            var options = new EncoderSettings ();
            options.format = target.substring (target.last_index_of (".") + 1).down ();
            options.bit_depth = depth;
            options.set_metadata_mode (strip ? ExportMetadataMode.REMOVE_ALL : ExportMetadataMode.PRESERVE);
            ExportEngine.write (render (source, recipe), target, options, false);
        }
    }
}
