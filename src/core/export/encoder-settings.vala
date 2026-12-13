namespace ImageKit {
    /** Private typed processing settings with explicit worker field serialization. */
    internal sealed class EncoderSettings : Object {
        /** Selected encoder descriptor; null represents an invalid format identifier. */
        private EncoderFormat? selected_format;
        /** Original alias or rejected token, only when it differs from the canonical identity. */
        private string? format_alias;

        /** Native codec token, including recognized format aliases. */
        internal string format {
            owned get {
                return format_alias ?? (selected_format != null ? selected_format.id : "png");
            }
            set {
                try {
                    var resolved = EncoderFormat.lookup (value);
                    selected_format = resolved;
                    format_alias = value == resolved.id ? null : value;
                } catch (Error error) {
                    selected_format = null;
                    format_alias = value;
                }
            }
        }

        /** Returns the selected encoder, rejecting an invalid format identifier. */
        internal EncoderFormat descriptor () throws Error {
            if (selected_format == null) {
                if (format_alias != null) {
                    throw new ImageError.EXPORT (_("Invalid export options."));
                }
                selected_format = EncoderFormat.lookup_format (ImageFormat.PNG);
            }
            var resolved = selected_format;
            assert (resolved != null);
            return resolved;
        }

#if CORE_WORKER_CLIENT
        /** Selects an already resolved typed encoder, with its canonical identifier. */
        internal void select_format (EncoderFormat descriptor) {
            selected_format = descriptor;
            format_alias = null;
        }
#endif
        /** Output encoder quality setting; exact interpretation is codec-specific. */
        internal int quality = 90;
        /** Requested bits per sample; zero selects automatic precision (source-aware for fidelity stills). */
        internal int bit_depth = 16;
        /** Authoritative profile choice. */
        private EncoderColorProfile profile_value = EncoderColorProfile.SOURCE;
        /** Authoritative metadata choice. */
        private ExportMetadataMode metadata_value = ExportMetadataMode.NATIVE_PRESERVE;
        /** Retain approved page-local TIFF metadata instead of container-wide tags. */
        internal bool retain_page_metadata;
        /** Retain exact source HDR mastering-display metadata, not stale content-light values. */
        internal bool retain_hdr_mastering;
        /** Whether the resolved output uses HDR samples. */
        internal bool hdr { get { return dynamic_range_value == ExportRangeMode.HDR; } }
        /** Authoritative dynamic range choice. */
        private ExportRangeMode dynamic_range_value = ExportRangeMode.SDR;
        /** Authoritative HDR representation choice. */
        private HdrRepresentation hdr_representation_value = HdrRepresentation.NONE;
        /** Recalculate content-light measurements from the final encoded samples. */
        internal bool measure_hdr_light;
        /** Authoritative alpha mode choice. */
        private ExportAlphaMode alpha_mode_value = ExportAlphaMode.PRESERVE;
        /** Composite background red, encoded sRGB in the inclusive range 0 to 1. */
        internal double background_red;
        /** Composite background green, encoded sRGB in the inclusive range 0 to 1. */
        internal double background_green;
        /** Composite background blue, encoded sRGB in the inclusive range 0 to 1. */
        internal double background_blue;
        /** Request lossless output where the selected encoder supports it. */
        internal bool lossless;
        /** Output compression setting; supported values depend on the format. */
        internal string compression = "deflate";

#if CORE_WORKER_CLIENT
        /** Creates an ordinary conversion directly from a resolved typed format. */
        internal static EncoderSettings for_format (EncoderFormat format) {
            var settings = new EncoderSettings ();
            settings.select_format (format);
            settings.apply_conversion_defaults ();
            return settings;
        }
#endif

#if CORE_WORKER_CLIENT
        /** Applies ordinary fidelity defaults without a protocol-token round trip. */
        private void apply_conversion_defaults () {
            set_range_mode (ExportRangeMode.REQUEST_AUTOMATIC);
            bit_depth = 0;
            set_alpha_policy (ExportAlphaMode.PRESERVE);
            set_metadata_mode (ExportMetadataMode.PRESERVE);
            // Default to lossless output where the ordinary encoder supports it.
            lossless = format in new string[] { "png", "apng", "tiff", "tif",
                "webp", "jxl", "jp2", "j2k", "exr", "pfm" };
        }
#endif

#if CORE_WORKER_CLIENT
        /**
         * Explicitly composites transparency against an encoded-sRGB background.
         * Invalid components leave the request unchanged. The encoder checks whether
         * compositing is supported by the negotiated destination representation.
         */
        internal void set_composite_background (double red, double green, double blue) throws Error {
            if (!valid_background (red) || !valid_background (green) || !valid_background (blue)) {
                throw new ImageError.EXPORT (_("Invalid export background color."));
            }
            background_red = red;
            background_green = green;
            background_blue = blue;
            set_alpha_policy (ExportAlphaMode.COMPOSITE);
        }
#endif

        /** Returns the typed profile choice. */
        internal EncoderColorProfile color_profile () {
            return profile_value;
        }

        /** Assigns the typed profile choice. */
        internal void set_color_profile (EncoderColorProfile mode) {
            profile_value = mode;
        }

        /** Returns the typed metadata choice. */
        internal ExportMetadataMode metadata_mode () {
            return metadata_value;
        }

        /** Assigns the typed metadata choice. */
        internal void set_metadata_mode (ExportMetadataMode mode) {
            metadata_value = mode;
        }

        /** Returns the typed hdr_representation choice. */
        internal HdrRepresentation representation_mode () {
            return hdr_representation_value;
        }

        /** Assigns the typed hdr_representation choice. */
        internal void set_representation_mode (HdrRepresentation mode) {
            hdr_representation_value = mode;
        }

        /** Returns the typed range choice. */
        internal ExportRangeMode range_mode () {
            return dynamic_range_value;
        }

        /** Updates the typed range choice. */
        internal void set_range_mode (ExportRangeMode mode) {
            dynamic_range_value = mode;
        }

        /** Returns the typed alpha choice. */
        internal ExportAlphaMode get_alpha_policy () {
            return alpha_mode_value;
        }

#if !WORKER_PROCESS
        /** Updates the typed alpha choice. */
        internal void set_alpha_policy (ExportAlphaMode mode) {
            alpha_mode_value = mode;
        }
#endif

        /** Identifies Core-only policies that must be negotiated before worker serialization. */
        internal bool uses_conversion_policy () {
            return range_mode () in new ExportRangeMode[] { ExportRangeMode.REQUEST_AUTOMATIC,
                ExportRangeMode.REQUEST_SDR, ExportRangeMode.REQUEST_HDR };
        }

#if !WORKER_PROCESS
        /** Serializes typed settings directly into the worker export object. */
        internal Json.Object serialize_fields () {
            var fields = new Json.Object ();
            fields.set_string_member ("format", format);
            fields.set_int_member ("quality", quality);
            fields.set_int_member ("bit-depth", bit_depth);
            fields.set_string_member ("profile", profile_value.token ());
            fields.set_string_member ("metadata", metadata_value.token ());
            fields.set_boolean_member ("retain-page-metadata", retain_page_metadata);
            fields.set_boolean_member ("retain-hdr-mastering", retain_hdr_mastering);
            fields.set_string_member ("dynamic-range", dynamic_range_value.token ());
            fields.set_string_member ("hdr-representation", hdr_representation_value.token ());
            fields.set_boolean_member ("measure-hdr-light", measure_hdr_light);

            fields.set_string_member ("alpha-mode", alpha_mode_value.token ());
            fields.set_double_member ("background-red", background_red);
            fields.set_double_member ("background-green", background_green);
            fields.set_double_member ("background-blue", background_blue);
            fields.set_boolean_member ("lossless", lossless);
            fields.set_string_member ("compression", compression);
            return fields;
        }
#endif

#if !CORE_WORKER_CLIENT
        /** Decodes the worker export object without constructing a compatibility GObject. */
        internal static EncoderSettings deserialize_fields (Json.Object fields) throws Error {
            foreach (var key in new string[] { "sequence-loop-count", "sequence-timing",
                "sequence-duration-ms", "jxl-min-nits", "jxl-linear-below",
                "jxl-relative-to-max-display", "reference-white-nits", "peak-luminance-nits",
                "hdr-gamut-policy", "scale", "width", "height", "maintain-aspect",
                "mastering-display", "mastering-min-nits", "mastering-max-nits",
                "max-cll-nits", "max-fall-nits", "hdr" }) {
                if (fields.has_member (key)) {
                    throw new ImageError.DECODE ("Specialist authoring and export resizing were retired");
                }
            }
            var result = new EncoderSettings ();
            result.format = read_string (fields, "format");
            result.quality = read_integer (fields, "quality");
            result.bit_depth = read_integer (fields, "bit-depth");
            result.profile_value = EncoderColorProfile.from_token (read_string (fields, "profile"));
            result.metadata_value = ExportMetadataMode.from_token (read_string (fields, "metadata"));
            result.retain_page_metadata = read_boolean (fields, "retain-page-metadata");
            result.retain_hdr_mastering = read_boolean (fields, "retain-hdr-mastering");
            result.dynamic_range_value = ExportRangeMode.from_token (read_string (fields, "dynamic-range"));
            result.hdr_representation_value = HdrRepresentation.from_token (read_string (fields, "hdr-representation"));
            result.measure_hdr_light = read_boolean (fields, "measure-hdr-light");

            result.alpha_mode_value = ExportAlphaMode.from_token (read_string (fields, "alpha-mode"));
            result.background_red = read_number (fields, "background-red");
            result.background_green = read_number (fields, "background-green");
            result.background_blue = read_number (fields, "background-blue");
            result.lossless = read_boolean (fields, "lossless");
            result.compression = read_string (fields, "compression");
            if (result.range_mode () == ExportRangeMode.INVALID ||
                result.get_alpha_policy () == ExportAlphaMode.INVALID ||
                result.metadata_mode () == ExportMetadataMode.INVALID ||
                result.color_profile () == EncoderColorProfile.INVALID ||
                result.representation_mode () == HdrRepresentation.INVALID ||
                (result.hdr && result.representation_mode () == HdrRepresentation.NONE) ||
                (!result.hdr && result.representation_mode () != HdrRepresentation.NONE)) {
                throw new ImageError.DECODE ("Invalid or unresolved encoder policy");
            }
            return result;
        }

        /** Reads a required scalar, rejecting null and structured values. */
        private static unowned Json.Node read_scalar (Json.Object fields, string key) throws Error {
            unowned Json.Node? node = fields.has_member (key) ? fields.get_member (key) : null;
            if (node == null || node.get_node_type () != Json.NodeType.VALUE) {
                throw new ImageError.DECODE ("Invalid encoder request field: " + key);
            }
            return node;
        }

        /** Reads a string without coercing other JSON types. */
        private static string read_string (Json.Object fields, string key) throws Error {
            var node = read_scalar (fields, key);
            if (node.get_value_type () != typeof (string)) {
                throw new ImageError.DECODE ("Invalid encoder request string: " + key);
            }
            return node.get_string ();
        }

        /** Reads a bounded integer without truncation. */
        private static int read_integer (Json.Object fields, string key) throws Error {
            var node = read_scalar (fields, key);
            if (node.get_value_type () != typeof (int64) ||
                node.get_int () < int.MIN || node.get_int () > int.MAX) {
                throw new ImageError.DECODE ("Invalid encoder request integer: " + key);
            }
            return (int) node.get_int ();
        }

        /** Reads a finite JSON number, including integral spellings. */
        private static double read_number (Json.Object fields, string key) throws Error {
            var node = read_scalar (fields, key);
            if (node.get_value_type () != typeof (double) && node.get_value_type () != typeof (int64)) {
                throw new ImageError.DECODE ("Invalid encoder request number: " + key);
            }
            var value = node.get_value_type () == typeof (int64) ? (double) node.get_int () : node.get_double ();
            if (!value.is_finite ()) {
                throw new ImageError.DECODE ("Non-finite encoder request number: " + key);
            }
            return value;
        }

        /** Reads a boolean without coercing numbers or strings. */
        private static bool read_boolean (Json.Object fields, string key) throws Error {
            var node = read_scalar (fields, key);
            if (node.get_value_type () != typeof (bool)) {
                throw new ImageError.DECODE ("Invalid encoder request boolean: " + key);
            }
            return node.get_boolean ();
        }
#endif

        /** Copies the current options so an asynchronous export uses one consistent request. */
        internal EncoderSettings snapshot () {
            var copy = new EncoderSettings ();
            copy.selected_format = selected_format;
            copy.format_alias = format_alias;
            copy.quality = quality;
            copy.bit_depth = bit_depth;
            copy.profile_value = profile_value;
            copy.metadata_value = metadata_value;
            copy.retain_page_metadata = retain_page_metadata;
            copy.retain_hdr_mastering = retain_hdr_mastering;
            copy.dynamic_range_value = dynamic_range_value;
            copy.hdr_representation_value = hdr_representation_value;
            copy.measure_hdr_light = measure_hdr_light;

            copy.alpha_mode_value = alpha_mode_value;
            copy.background_red = background_red;
            copy.background_green = background_green;
            copy.background_blue = background_blue;
            copy.lossless = lossless;
            copy.compression = compression;
            return copy;
        }

        /**
         * Rejects invalid options, unsupported combinations or out-of-range values. Errors
         * propagate to the caller.
         */
        internal void validate () throws Error {
            if (quality < 1 || quality > 100 || !(bit_depth in new int[] {
                0, 1, 8, 10, 12, 16, 32
            })) {
                throw new ImageError.EXPORT (_("Invalid export options."));
            }
            if (range_mode () == ExportRangeMode.INVALID ||
                get_alpha_policy () == ExportAlphaMode.INVALID ||
                metadata_mode () == ExportMetadataMode.INVALID || !valid_background (background_red) ||
                !valid_background (background_green) || !valid_background (background_blue)) {
                throw new ImageError.EXPORT (_("Invalid export policy."));
            }
            if (representation_mode () == HdrRepresentation.INVALID) {
                throw new ImageError.EXPORT (_("Invalid HDR representation."));
            }
            if (retain_page_metadata && (metadata_mode () == ExportMetadataMode.REMOVE_ALL ||
                !(format.down () in new string[] { "tif", "tiff" })) ||
                retain_hdr_mastering && (!(format.down () in new string[] {
                    "png", "heif", "heic", "avif", "tiff", "tif" }) ||
                    retain_page_metadata)) {
                throw new ImageError.EXPORT ("Incompatible source metadata retention policy");
            }
            // Reject retired authoring before a fidelity plan or worker stages source pixels.
            if (compression == "generate-mipmaps" || compression.has_prefix ("generate-mipmaps-")) {
                throw new ImageError.EXPORT ("Generating texture mipmaps was retired; export an existing image or texture surface instead");
            }
            var capability = descriptor ();
            if (uses_conversion_policy ()) {
#if CORE_WORKER_CLIENT
                // Actual source-dependent checks happen in the registry before dispatch.
                capability.validate_conversion (this);
#else
                throw new ImageError.EXPORT ("Unresolved Core conversion policy");
#endif
            } else {
                capability.validate (this);
            }
        }

        /** Resolves the bounded PNG Deflate token; invalid tokens return minus one. */
        internal int png_compression_level () {
            if (compression == "none") {
                return 0;
            }
            if (compression == "deflate") {
                return 6;
            }
            for (var level = 1; level <= 9; level++) {
                if (compression == "deflate-%d".printf (level)) {
                    return level;
                }
            }
            return -1;
        }

        /** Identifies direct HDR modes requiring extended metadata handling. */
        internal bool requires_extended_hdr_protocol () {
            return measure_hdr_light ||
                ((representation_mode () == HdrRepresentation.PQ || representation_mode () == HdrRepresentation.HLG) &&
                    (format.down () in new string[] { "jxl", "tif", "tiff" }));
        }

        /** Returns the existing worker output suffix, including the Ultra HDR JPEG carrier. */
        internal string output_extension () {
            return format == "uhdr" ? "jpg" : format;
        }

        /** Identifies the resolved HDR output range. */
        internal bool output_hdr () {
            return range_mode () == ExportRangeMode.HDR;
        }

        /** Checks one encoded-sRGB component before it reaches the worker. */
        private static bool valid_background (double component) {
            return component.is_finite () && component >= 0 && component <= 1;
        }
    }
}
