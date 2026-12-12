namespace ImageKit {
    /** Clockwise quarter-turn applied after selecting original-image pixels. */
    public enum CropRotation {
        /** Keep the EXIF-oriented source axes. */
        NONE = 0,
        /** Rotate clockwise by 90 degrees. */
        CLOCKWISE_90 = 1,
        /** Rotate clockwise by 180 degrees. */
        CLOCKWISE_180 = 2,
        /** Rotate clockwise by 270 degrees. */
        CLOCKWISE_270 = 3
    }

#if !RENDER_OPTIONS_BENCHMARK
    /** Renames one JSON object member without changing its value or wire representation. */
    internal static void rename_json_member (Json.Object object, string from, string to) {
        if (!object.has_member (from)) {
            return;
        }
        object.set_member (to, object.get_member (from).copy ());
        object.remove_member (from);
    }
#endif

#if PRIVATE_CODEC_TESTS
    /** Private orthogonal source geometry transported to the decoder. */
    public class RenderOptions : Object {
#else
    /** Private orthogonal source geometry transported to the decoder. */
    internal class RenderOptions : Object {
#endif
        /** Version of the private geometry schema. */
        public int version { get; set; default = 2; }
        /** Number of clockwise quarter turns. */
        public int turns { get; set; }
        /** Whether pixel sampling avoids interpolation in rendering or display. */
        public bool nearest_neighbor { get; set; }
        /** Whether the image is mirrored across its horizontal coordinate axis. */
        public bool flip_x { get; set; }
        /** Whether the image is mirrored across its vertical coordinate axis. */
        public bool flip_y { get; set; }
        /** Left edge of the normalized crop rectangle in source-relative coordinates. */
        public double crop_x { get; set; }
        /** Top edge of the normalized crop rectangle in source-relative coordinates. */
        public double crop_y { get; set; }
        /** Crop rectangle width as a fraction of source width; default 1. */
        public double crop_width { get; set; default = 1; }
        /** Crop rectangle height as a fraction of source height; default 1. */
        public double crop_height { get; set; default = 1; }
#if !RENDER_OPTIONS_BENCHMARK
        /**
         * Rejects invalid options, unsupported combinations or out-of-range values. Errors
         * propagate to the caller.
         */
        public void validate () throws Error {
            validate_geometry ();
        }
#endif

#if WORKER_PROCESS || CORE_WORKER_CLIENT || HAVE_GLYCIN || RENDER_OPTIONS_TEST
        /** Normalizes legacy signed turn counts to the existing typed orthogonal rotation. */
        internal CropRotation rotation () {
            return (CropRotation) (((turns % 4) + 4) % 4);
        }
#endif

        /** Validates recipe geometry and source interpretation. */
        private void validate_geometry () throws Error {
            if (version < 1 || version > 2 || !crop_x.is_finite () || !crop_y.is_finite () || !crop_width.is_finite () ||
                    !crop_height.is_finite () ||
                crop_x < 0 || crop_y < 0 || crop_width <= 0 || crop_height <= 0 ||
                crop_x + crop_width > 1.000001 || crop_y + crop_height > 1.000001) {
                throw new ImageError.INVALID_RECIPE ("Invalid edit parameters");
            }
        }
        // The on-disk recipe and the worker request share this field spelling.
        private const string RECIPE_NEAREST = "nearest-neighbour";
        private const string PROPERTY_NEAREST = "nearest-neighbor";

#if !RENDER_OPTIONS_BENCHMARK
        /** Preserves legacy nearest-neighbor JSON field spelling across serialization. */
        internal static void translate_recipe (Json.Node? recipe, bool writing) {
            if (recipe == null || recipe.get_node_type () != Json.NodeType.OBJECT) {
                return;
            }
            rename_json_member (recipe.get_object (),
                writing ? PROPERTY_NEAREST : RECIPE_NEAREST,
                writing ? RECIPE_NEAREST : PROPERTY_NEAREST);
        }
#endif

#if (!CORE_WORKER_CLIENT && !RENDER_OPTIONS_BENCHMARK) || PRIVATE_CODEC_TESTS
        /** Accepts neutral legacy fields only; creative effects cannot enter the image pipeline. */
        internal static void reject_retired_adjustments (Json.Node? node) throws Error {
            if (node == null || node.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RECIPE ("Invalid image geometry");
            }
            var fields = node.get_object ();
            foreach (var retired in new string[] { "angle", "straighten-crop",
                "hlg-display-peak-nits", "hlg-system-gamma" }) {
                if (fields.has_member (retired)) {
                    throw new ImageError.UNSUPPORTED ("Specialist geometry and HLG adjustments were retired");
                }
            }
            foreach (var name in new string[] { "exposure", "contrast", "brightness", "highlights",
                "shadows", "whites", "blacks", "saturation", "vibrance", "temperature", "tint",
                "clarity", "sharpness", "vignette", "filter-intensity" }) {
                if (!fields.has_member (name)) {
                    continue;
                }
                var value = fields.get_member (name);
                var neutral = name == "contrast" || name == "saturation" ||
                    name == "filter-intensity" ? 1.0 : 0.0;
                if (value.get_node_type () != Json.NodeType.VALUE ||
                    (value.get_value_type () != typeof (double) &&
                    value.get_value_type () != typeof (int64)) || value.get_double () != neutral) {
                    throw new ImageError.UNSUPPORTED ("Photographic adjustments are outside the image control scope");
                }
                fields.remove_member (name);
            }
            foreach (var name in new string[] { "monochrome", "sharpen" }) {
                if (!fields.has_member (name)) {
                    continue;
                }
                var value = fields.get_member (name);
                if (value.get_node_type () != Json.NodeType.VALUE ||
                    value.get_value_type () != typeof (bool) || value.get_boolean ()) {
                    throw new ImageError.UNSUPPORTED ("Photographic adjustments are outside the image control scope");
                }
                fields.remove_member (name);
            }
            if (fields.has_member ("filter")) {
                var value = fields.get_member ("filter");
                if (value.get_node_type () != Json.NodeType.NULL && (value.get_node_type () != Json.NodeType.VALUE ||
                    value.get_value_type () != typeof (string) || value.get_string () != "original")) {
                    throw new ImageError.UNSUPPORTED ("Photographic filters are outside the image control scope");
                }
                fields.remove_member ("filter");
            }
        }
#endif

#if PRIVATE_CODEC_TESTS || RENDER_OPTIONS_TEST
        /** Encodes the current request, probe or recipe using its versioned JSON schema. */
        public string serialize () {
            var node = Json.gobject_serialize (this);
            translate_recipe (node, true);
            return Json.to_string (node, false);
        }
#endif

#if PRIVATE_CODEC_TESTS || RENDER_OPTIONS_TEST
        /**
         * Parses and validates a versioned JSON representation, rejecting malformed fields.
         * Errors propagate to the caller.
         */
        public static RenderOptions deserialize (string data) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (data);
            var node = parser.get_root ();
            // Keep JSON-GLib's original error for an invalid root.
            if (node == null || node.get_node_type () != Json.NodeType.OBJECT) {
                return (RenderOptions) Json.gobject_from_data (typeof (RenderOptions), data);
            }
            reject_retired_adjustments (node);
            translate_recipe (node, false);
            var recipe = Json.gobject_deserialize (typeof (RenderOptions), node) as RenderOptions;
            if (recipe == null) {
                throw new ImageError.INVALID_RECIPE ("Invalid edit recipe");
            }
            recipe.validate ();
            return recipe;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS || RENDER_OPTIONS_TEST || RENDER_OPTIONS_BENCHMARK
        /** Returns a separately mutable options snapshot with identical effective values. */
        public RenderOptions copy () {
            var result = new RenderOptions ();
            result.version = version;
            result.turns = turns;
            result.nearest_neighbor = nearest_neighbor;
            result.flip_x = flip_x;
            result.flip_y = flip_y;
            result.crop_x = copy_double (crop_x, 0.0);
            result.crop_y = copy_double (crop_y, 0.0);
            result.crop_width = copy_double (crop_width, 1.0);
            result.crop_height = copy_double (crop_height, 1.0);
            // Keep validated geometry and source interpretation independent of the caller.
            try {
                result.validate_geometry ();
            } catch (Error error) {
                assert_not_reached ();
            }
            return result;
        }
#endif

#if !CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Tests whether normalized recipe parameters equal the unedited defaults. */
        internal bool is_default () {
            // The comparison runs on a validated copy after crop and sampling are normalized.
            return version == 2 && turns == 0 && !nearest_neighbor && !flip_x && !flip_y &&
                crop_x == 0 && crop_y == 0 && crop_width == 1 && crop_height == 1;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS || RENDER_OPTIONS_TEST || RENDER_OPTIONS_BENCHMARK
        /** Preserves JSON-GLib default-equivalence when copying a float adjustment. */
        private static double copy_double (double value, double default_value) {
            // Match GParamSpecDouble's default comparison used by JSON-GLib.
            // This restores the default for signed zero, tiny differences, and NaN.
            return Math.fabs (value - default_value) > 1e-90 ? value : default_value;
        }
#endif
    }
}
