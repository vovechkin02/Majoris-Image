namespace ImageKit {
    /** Renames one JSON object member without changing its value or wire representation. */
    internal static void rename_json_member (Json.Object object, string from, string to) {
        if (!object.has_member (from)) {
            return;
        }
        object.set_member (to, object.get_member (from).copy ());
        object.remove_member (from);
    }

    /** Versioned non-destructive recipe for image geometry and source interpretation. */
    public class RenderOptions : Object {
        /** Version of this request or edit recipe used for compatibility validation. */
        public int version { get; set; default = 2; }
        /** Number of clockwise quarter turns applied before arbitrary-angle rotation. */
        public int turns { get; set; }
        /** Whether pixel sampling avoids interpolation in rendering or display. */
        public bool nearest_neighbor { get; set; }
        /** Whether the image is mirrored across its horizontal coordinate axis. */
        public bool flip_x { get; set; }
        /** Whether the image is mirrored across its vertical coordinate axis. */
        public bool flip_y { get; set; }
        /** Additional arbitrary rotation angle in degrees; validation limits it to -45..45. */
        public double angle { get; set; }
        /** Trim rotation corners to the original crop ratio; requires recipe version 3. */
        public bool straighten_crop { get; set; }
        /** HLG source reference-display peak in nits; recipe version 4 opts in. */
        public double hlg_display_peak_nits { get; set; default = 1000; }
        /** HLG source system gamma; zero derives gamma from the configured peak. */
        public double hlg_system_gamma { get; set; default = 1.2; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double exposure { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double contrast { get; set; default = 1; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double brightness { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double highlights { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double shadows { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double whites { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double blacks { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double saturation { get; set; default = 1; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double vibrance { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double temperature { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double tint { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double clarity { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double sharpness { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double vignette { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public string filter { get; set; default = "original"; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public double filter_intensity { get; set; default = 1; }
        /** Left edge of the normalized crop rectangle in source-relative coordinates. */
        public double crop_x { get; set; }
        /** Top edge of the normalized crop rectangle in source-relative coordinates. */
        public double crop_y { get; set; }
        /** Crop rectangle width as a fraction of source width; default 1. */
        public double crop_width { get; set; default = 1; }
        /** Crop rectangle height as a fraction of source height; default 1. */
        public double crop_height { get; set; default = 1; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public bool monochrome { get; set; }
        /** Legacy ABI compatibility field; only the neutral default is supported. */
        public bool sharpen { get; set; }
        /**
         * Rejects invalid options, unsupported combinations or out-of-range values. Errors
         * propagate to the caller.
         */
        public void validate () throws Error {
            validate_geometry ();
            if (!has_neutral_adjustments ()) {
                throw new ImageError.UNSUPPORTED (
                    _("Photographic adjustments are outside the image control scope."));
            }
        }

        /** Checks legacy fields without changing their values; non-neutral effects cannot render. */
        private bool has_neutral_adjustments () {
            return exposure == 0 && contrast == 1 && brightness == 0 && highlights == 0 &&
                shadows == 0 && whites == 0 && blacks == 0 && saturation == 1 && vibrance == 0 &&
                temperature == 0 && tint == 0 && clarity == 0 && sharpness == 0 && vignette == 0 &&
                (filter == "original" || filter == null) && filter_intensity == 1 &&
                !monochrome && !sharpen;
        }

        /** Validates recipe geometry, source interpretation and legacy field ranges. */
        private void validate_geometry () throws Error {
            double[] adjustments = { highlights, shadows, whites, blacks, vibrance, temperature,
                tint, clarity, vignette };
            foreach (double value in adjustments) {
                if (!value.is_finite () || value < -1 || value > 1) {
                    throw new ImageError.INVALID_RECIPE (_("Invalid photographic adjustment."));
                }
            }
            if (version < 1 || version > 4 || (straighten_crop && version < 3) ||
                !hlg_display_peak_nits.is_finite () || hlg_display_peak_nits < 100 ||
                hlg_display_peak_nits > 10000 || !hlg_system_gamma.is_finite () ||
                (hlg_system_gamma != 0 && (hlg_system_gamma < 1 || hlg_system_gamma > 2)) ||
                (hlg_system_gamma == 0 && !valid_automatic_hlg_gamma ()) ||
                (version < 4 && (hlg_display_peak_nits != 1000 || hlg_system_gamma != 1.2)) ||
                !saturation.is_finite () || saturation < 0 ||
                saturation > 3 || !sharpness.is_finite () || sharpness < 0 || sharpness > 2 ||
                !filter_intensity.is_finite () || filter_intensity < 0 || filter_intensity > 1) {
                throw new ImageError.INVALID_RECIPE (
                    _("Invalid edit recipe version or adjustment."));
            }
            if (!exposure.is_finite () || !angle.is_finite () || !contrast.is_finite () ||
                !brightness.is_finite () ||
                !crop_x.is_finite () || !crop_y.is_finite () || !crop_width.is_finite () ||
                    !crop_height.is_finite () ||
                crop_x < 0 || crop_y < 0 || crop_width <= 0 || crop_height <= 0 ||
                crop_x + crop_width > 1.000001 || crop_y + crop_height > 1.000001 ||
                exposure < -10 || exposure > 10 || contrast < 0 || contrast > 4 ||
                angle < -45 || angle > 45) {
                throw new ImageError.INVALID_RECIPE ("Invalid edit parameters");
            }
        }
        /**
         * Computes a centered, ratio-preserving inscribed output rectangle for straightening.
         * Dimensions are measured after the initial crop and quarter turns. A two-pixel
         * source-edge inset covers rotation raster rounding and the interpolation footprint.
         * Throws when the requested image is too small for a safe nonempty rectangle.
         */
        public static void straightened_size (int width, int height, double angle,
                                              out int output_width, out int output_height)
                                              throws Error {
            output_width = output_height = 0;
            if (width < 1 || height < 1 || !angle.is_finite () || Math.fabs (angle) > 45) {
                throw new ImageError.INVALID_RECIPE ("Invalid straightening geometry");
            }
            if (angle == 0) {
                output_width = width;
                output_height = height;
                return;
            }
            var radians = Math.fabs (angle) * Math.PI / 180;
            var cosine = Math.cos (radians);
            var sine = Math.sin (radians);
            // Inverse rotation maps all four output corners inside these source edges.
            var scale = double.min ((width - 4.0) / (width * cosine + height * sine),
                (height - 4.0) / (width * sine + height * cosine));
            if (scale <= 0 || width * scale < 1 || height * scale < 1) {
                throw new ImageError.INVALID_RECIPE ("Crop is too small for safe straightening");
            }
            output_width = (int) Math.floor (width * scale);
            output_height = (int) Math.floor (height * scale);
        }

        // The on-disk recipe and the worker request share this field spelling.
        private const string RECIPE_NEAREST = "nearest-neighbour";
        private const string PROPERTY_NEAREST = "nearest-neighbor";

        /** Preserves legacy nearest-neighbor JSON field spelling across serialization. */
        internal static void translate_recipe (Json.Node? recipe, bool writing) {
            if (recipe == null || recipe.get_node_type () != Json.NodeType.OBJECT) {
                return;
            }
            rename_json_member (recipe.get_object (),
                writing ? PROPERTY_NEAREST : RECIPE_NEAREST,
                writing ? RECIPE_NEAREST : PROPERTY_NEAREST);
        }

        /** Validates peak-derived gamma using the same reference formula as the worker. */
        private bool valid_automatic_hlg_gamma () {
            var gamma = 1.2 * Math.pow (1.111, Math.log (hlg_display_peak_nits / 1000) /
                Math.log (2));
            return gamma.is_finite () && gamma >= 1 && gamma <= 2;
        }

        /** Serializes explicitly opted-in HLG settings, including default-valued members. */
        internal void write_hlg_fields (Json.Object fields) {
            if (version == 4) {
                fields.set_double_member ("hlg-display-peak-nits", hlg_display_peak_nits);
                fields.set_double_member ("hlg-system-gamma", hlg_system_gamma);
            }
        }

        /** Rejects omitted or nonnumeric version-four display parameters. */
        internal void validate_hlg_fields (Json.Object fields) throws Error {
            if (version != 4) {
                return;
            }
            foreach (var key in new string[] { "hlg-display-peak-nits", "hlg-system-gamma" }) {
                var value = fields.has_member (key) ? fields.get_member (key) : null;
                if (value == null || (value.get_value_type () != typeof (double) &&
                    value.get_value_type () != typeof (int64))) {
                    throw new ImageError.INVALID_RECIPE ("Missing HLG reference-display parameter");
                }
            }
        }

        /** Encodes the current request, probe or recipe using its versioned JSON schema. */
        public string serialize () {
            var node = Json.gobject_serialize (this);
            write_hlg_fields (node.get_object ());
            translate_recipe (node, true);
            return Json.to_string (node, false);
        }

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
            translate_recipe (node, false);
            var recipe = Json.gobject_deserialize (typeof (RenderOptions), node) as RenderOptions;
            if (recipe == null) {
                throw new ImageError.INVALID_RECIPE ("Invalid edit recipe");
            }
            recipe.validate_hlg_fields (node.get_object ());
            recipe.validate ();
            return recipe;
        }

        /** Returns a separately mutable options snapshot with identical effective values. */
        public RenderOptions copy () {
            var result = new RenderOptions ();
            result.version = version;
            result.turns = turns;
            result.nearest_neighbor = nearest_neighbor;
            result.flip_x = flip_x;
            result.flip_y = flip_y;
            result.angle = copy_double (angle, 0.0);
            result.straighten_crop = straighten_crop;
            result.hlg_display_peak_nits = copy_double (hlg_display_peak_nits, 1000);
            result.hlg_system_gamma = copy_double (hlg_system_gamma, 1.2);
            result.exposure = copy_double (exposure, 0.0);
            result.contrast = copy_double (contrast, 1.0);
            result.brightness = copy_double (brightness, 0.0);
            result.highlights = copy_double (highlights, 0.0);
            result.shadows = copy_double (shadows, 0.0);
            result.whites = copy_double (whites, 0.0);
            result.blacks = copy_double (blacks, 0.0);
            result.saturation = copy_double (saturation, 1.0);
            result.vibrance = copy_double (vibrance, 0.0);
            result.temperature = copy_double (temperature, 0.0);
            result.tint = copy_double (tint, 0.0);
            result.clarity = copy_double (clarity, 0.0);
            result.sharpness = copy_double (sharpness, 0.0);
            result.vignette = copy_double (vignette, 0.0);
            result.filter = filter ?? "original";
            result.filter_intensity = copy_double (filter_intensity, 1.0);
            result.crop_x = copy_double (crop_x, 0.0);
            result.crop_y = copy_double (crop_y, 0.0);
            result.crop_width = copy_double (crop_width, 1.0);
            result.crop_height = copy_double (crop_height, 1.0);
            result.monochrome = monochrome;
            result.sharpen = sharpen;
            // Copying preserves legacy values for inspection; rendering still requires validate().
            try {
                result.validate_geometry ();
            } catch (Error error) {
                assert_not_reached ();
            }
            return result;
        }

#if RENDER_OPTIONS_DEFAULT_CHECK
        /** Tests whether normalized recipe parameters equal the unedited defaults. */
        internal bool is_default () {
            // The comparison runs on a validated copy after crop and sampling are normalized.
            return version == 2 && turns == 0 && !nearest_neighbor && !flip_x && !flip_y &&
                angle == 0 && !straighten_crop && hlg_display_peak_nits == 1000 &&
                hlg_system_gamma == 1.2 && filter == "original" && has_neutral_adjustments () &&
                crop_x == 0 && crop_y == 0 && crop_width == 1 && crop_height == 1;
        }
#endif

        /** Preserves JSON-GLib default-equivalence when copying a float adjustment. */
        private static double copy_double (double value, double default_value) {
            // Match GParamSpecDouble's default comparison used by JSON-GLib.
            // This restores the default for signed zero, tiny differences, and NaN.
            return Math.fabs (value - default_value) > 1e-90 ? value : default_value;
        }
    }
}
