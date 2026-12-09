namespace ImageKit {
    /** Private range policy; public ABI and wire tokens remain unchanged. */
    internal enum ExportRangeMode {
        /** Unrecognized external token. */
        INVALID,
        /** Existing legacy policy. */
        LEGACY,
        /** Existing preserve policy. */
        PRESERVE,
        /** Existing sdr policy. */
        SDR,
        /** Existing hdr policy. */
        HDR,
        /** Existing fidelity policy. */
        FIDELITY,
        /** Existing fidelity-sdr policy. */
        FIDELITY_SDR;

        /** Maps the existing protocol token to a closed internal choice. */
        internal static ExportRangeMode from_token (string token) {
            switch (token) {
                case "legacy":
                    return LEGACY;
                case "preserve":
                    return PRESERVE;
                case "sdr":
                    return SDR;
                case "hdr":
                    return HDR;
                case "fidelity":
                    return FIDELITY;
                case "fidelity-sdr":
                    return FIDELITY_SDR;
                default:
                    return INVALID;
            }
        }

        /** Produces the stable protocol token for a validated internal choice. */
        internal string token () {
            switch (this) {
                case LEGACY:
                    return "legacy";
                case PRESERVE:
                    return "preserve";
                case SDR:
                    return "sdr";
                case HDR:
                    return "hdr";
                case FIDELITY:
                    return "fidelity";
                case FIDELITY_SDR:
                    return "fidelity-sdr";
                default:
                    return "";
            }
        }
    }

    /** Private alpha policy; public ABI and wire tokens remain unchanged. */
    internal enum ExportAlphaMode {
        /** Unrecognized external token. */
        INVALID,
        /** Existing legacy policy. */
        LEGACY,
        /** Existing automatic policy. */
        AUTOMATIC,
        /** Existing preserve policy. */
        PRESERVE,
        /** Existing composite policy. */
        COMPOSITE,
        /** Existing discard policy. */
        DISCARD;

        /** Maps the existing protocol token to a closed internal choice. */
        internal static ExportAlphaMode from_token (string token) {
            switch (token) {
                case "legacy":
                    return LEGACY;
                case "automatic":
                    return AUTOMATIC;
                case "preserve":
                    return PRESERVE;
                case "composite":
                    return COMPOSITE;
                case "discard":
                    return DISCARD;
                default:
                    return INVALID;
            }
        }

        /** Produces the stable protocol token for a validated internal choice. */
        internal string token () {
            switch (this) {
                case LEGACY:
                    return "legacy";
                case AUTOMATIC:
                    return "automatic";
                case PRESERVE:
                    return "preserve";
                case COMPOSITE:
                    return "composite";
                case DISCARD:
                    return "discard";
                default:
                    return "";
            }
        }
    }

    /** Validated target-format, quality, color and metadata settings for export. */
    public class ExportOptions : Object {
        /** Requested output format identifier or filename extension. */
        public string format { get; set; default = "png"; }
        /** Output encoder quality setting; exact interpretation is codec-specific. */
        public int quality { get; set; default = 90; }
        /** Requested bits per sample; zero selects automatic precision (source-aware for fidelity stills). */
        public int bit_depth { get; set; default = 16; }
        /** Output resizing factor; 1 keeps the source scale. */
        public double scale { get; set; default = 1; }
        /** Requested output width in pixels; zero leaves the width unconstrained. */
        public int width { get; set; }
        /** Requested output height in pixels; zero leaves the height unconstrained. */
        public int height { get; set; }
        /** Output color-profile policy or target profile identifier. */
        public string profile { get; set; default = "source"; }
        /** Metadata retention/removal policy, including bounded compatible descriptive metadata. */
        public string metadata { get; set; default = "preserve"; }
        /** Retain approved page-local TIFF metadata instead of container-wide tags. */
        public bool retain_page_metadata { get; set; }
        /** Retain exact source HDR mastering-display metadata, not stale content-light values. */
        public bool retain_hdr_mastering { get; set; }
        /** Legacy HDR switch, used only when dynamic_range is "legacy". */
        public bool hdr { get; set; }
        /** Output range: legacy, preserve, sdr, hdr, fidelity, or fidelity-sdr. */
        public string dynamic_range { get; set; default = "legacy"; }
        /** HDR representation, including JPEG XL scalar and RGB gain-map profiles. */
        public string hdr_representation { get; set; default = "legacy"; }
        /** Absolute luminance assigned to one working reference-white unit. */
        public double reference_white_nits { get; set; default = WorkingColor.REFERENCE_WHITE_NITS; }
        /** Maximum permitted direct-HDR channel luminance; zero selects the transfer default. */
        public double peak_luminance_nits { get; set; }
        /** Native JPEG XL lower luminance bound, in nits (zero is always valid). */
        public double jxl_min_nits { get; set; }
        /** Native JPEG XL linear tone-mapping threshold, in nits or a relative fraction. */
        public double jxl_linear_below { get; set; }
        /** Interprets the JPEG XL threshold relative to the maximum display intensity. */
        public bool jxl_relative_to_max_display { get; set; }
        /** Direct HDR gamut and highlight policy: reject, clip, or compress. */
        public string hdr_gamut_policy { get; set; default = "reject"; }
        /** Mastering-display primaries preset (D65), or none to omit static metadata. */
        public string mastering_display { get; set; default = "none"; }
        /** Minimum mastering-display luminance in nits. */
        public double mastering_min_nits { get; set; }
        /** Maximum mastering-display luminance in nits. */
        public double mastering_max_nits { get; set; }
        /** Maximum content light in nits; zero omits it, -1 with MaxFALL measures it. */
        public int max_cll_nits { get; set; }
        /** Maximum frame-average light in nits; zero omits it, -1 with MaxCLL measures it. */
        public int max_fall_nits { get; set; }
        /** Transparency policy: legacy, automatic, preserve, composite, or discard. */
        public string alpha_mode { get; set; default = "legacy"; }
        /** Composite background red, encoded sRGB in the inclusive range 0 to 1. */
        public double background_red { get; set; }
        /** Composite background green, encoded sRGB in the inclusive range 0 to 1. */
        public double background_green { get; set; }
        /** Composite background blue, encoded sRGB in the inclusive range 0 to 1. */
        public double background_blue { get; set; }
        /** Requested HDR-to-SDR tone-mapping policy for exported output. */
        public string tone_mode { get; set; default = "automatic"; }
        /** Request lossless output where the selected encoder supports it. */
        public bool lossless { get; set; }
        /** Whether output resizing preserves the source aspect ratio. */
        public bool maintain_aspect { get; set; default = true; }
        /** Output compression setting; supported values depend on the format. */
        public string compression { get; set; default = "deflate"; }
        /** Sequence playback count: -1 inherits the source, 0 repeats indefinitely. */
        public int sequence_loop_count { get; set; default = -1; }
        /** Sequence timing: exact, nearest (target timebase), or constant. */
        public string sequence_timing { get; set; default = "exact"; }
        /** Positive constant frame duration in milliseconds; zero for nonconstant timing. */
        public int sequence_duration_ms { get; set; }
        /**
         * Creates ordinary image-conversion settings without changing the ABI 2 defaults.
         * Preserves source range and continuous alpha, selects source-aware precision, and
         * retains descriptive metadata on compatible paths. Set fidelity-sdr to explicitly
         * permit tone mapping, or composite with a chosen background for opaque formats.
         */
        public static ExportOptions for_conversion (string format) {
            var settings = new ExportOptions ();
            settings.format = format.down ();
            if (settings.format == "apng") {
                settings.format = "png";
            }
            settings.set_range_mode (ExportRangeMode.FIDELITY);
            settings.bit_depth = 0;
            settings.set_alpha_policy (ExportAlphaMode.PRESERVE);
            settings.metadata = "compatible";
            settings.lossless = settings.format in new string[] { "png", "apng", "tiff", "tif",
                "webp", "jxl", "jp2", "j2k", "exr", "pfm" };
            return settings;
        }

        /**
         * Creates fidelity-first settings from the destination basename, without accessing it.
         * A recognized extension is required; aliases are resolved to the canonical encoder.
         * Explicitly select convert_to_sdr to permit HDR tone mapping. Codec availability and
         * source-specific fidelity constraints are still checked by the encoder.
         */
        public static ExportOptions for_destination (File destination, bool convert_to_sdr = false)
                                                     throws Error {
            var target = EncoderFormat.for_destination (destination);
            var settings = for_conversion (target.id);
            if (convert_to_sdr) {
                settings.set_range_mode (ExportRangeMode.FIDELITY_SDR);
            }
            return settings;
        }

        /**
         * Explicitly composites transparency against an encoded-sRGB background.
         * Invalid components leave the request unchanged. The encoder checks whether
         * compositing is supported by the negotiated destination representation.
         */
        public void set_composite_background (double red, double green, double blue) throws Error {
            if (!valid_background (red) || !valid_background (green) || !valid_background (blue)) {
                throw new ImageError.EXPORT (_("Invalid export background color."));
            }
            background_red = red;
            background_green = green;
            background_blue = blue;
            set_alpha_policy (ExportAlphaMode.COMPOSITE);
        }

        /** Interprets the legacy range property at the internal policy boundary. */
        internal ExportRangeMode range_mode () {
            return ExportRangeMode.from_token (dynamic_range);
        }

        /** Updates the legacy property without introducing another serialized field. */
        internal void set_range_mode (ExportRangeMode mode) {
            dynamic_range = mode.token ();
        }

        /** Interprets the legacy alpha property at the internal policy boundary. */
        internal ExportAlphaMode get_alpha_policy () {
            return ExportAlphaMode.from_token (alpha_mode);
        }

        /** Updates alpha policy through the existing wire-compatible property. */
        internal void set_alpha_policy (ExportAlphaMode mode) {
            alpha_mode = mode.token ();
        }

        /** Identifies Core-only policies that must be negotiated before worker serialization. */
        internal bool uses_conversion_policy () {
            return range_mode () == ExportRangeMode.FIDELITY || range_mode () == ExportRangeMode.FIDELITY_SDR;
        }

        /** Copies the current options so an asynchronous export uses one consistent request. */
        internal ExportOptions snapshot () {
            var copy = new ExportOptions ();
            copy.format = format;
            copy.quality = quality;
            copy.bit_depth = bit_depth;
            copy.scale = scale;
            copy.width = width;
            copy.height = height;
            copy.profile = profile;
            copy.metadata = metadata;
            copy.retain_page_metadata = retain_page_metadata;
            copy.retain_hdr_mastering = retain_hdr_mastering;
            copy.hdr = hdr;
            copy.dynamic_range = dynamic_range;
            copy.hdr_representation = hdr_representation;
            copy.reference_white_nits = reference_white_nits;
            copy.peak_luminance_nits = peak_luminance_nits;
            copy.jxl_min_nits = jxl_min_nits;
            copy.jxl_linear_below = jxl_linear_below;
            copy.jxl_relative_to_max_display = jxl_relative_to_max_display;
            copy.hdr_gamut_policy = hdr_gamut_policy;
            copy.mastering_display = mastering_display;
            copy.mastering_min_nits = mastering_min_nits;
            copy.mastering_max_nits = mastering_max_nits;
            copy.max_cll_nits = max_cll_nits;
            copy.max_fall_nits = max_fall_nits;
            copy.alpha_mode = alpha_mode;
            copy.background_red = background_red;
            copy.background_green = background_green;
            copy.background_blue = background_blue;
            copy.tone_mode = tone_mode;
            copy.lossless = lossless;
            copy.maintain_aspect = maintain_aspect;
            copy.compression = compression;
            copy.sequence_loop_count = sequence_loop_count;
            copy.sequence_timing = sequence_timing;
            copy.sequence_duration_ms = sequence_duration_ms;
            return copy;
        }

        /**
         * Rejects invalid options, unsupported combinations or out-of-range values. Errors
         * propagate to the caller.
         */
        public void validate () throws Error {
            if (quality < 1 || quality > 100 || !(bit_depth in new int[] {
                0, 1, 8, 10, 12, 16, 32
            }) || !scale.is_finite () || scale <= 0 || scale > 8 || width < 0 || height < 0) {
                throw new ImageError.EXPORT (_("Invalid export options."));
            }
            if (range_mode () == ExportRangeMode.INVALID ||
                get_alpha_policy () == ExportAlphaMode.INVALID || ToneMappingMode.from_token (tone_mode) == ToneMappingMode.INVALID ||
                !(metadata in new string[] {
                    "preserve", "remove-all", "remove-gps", "remove-identifying", "compatible"
                }) || !valid_background (background_red) ||
                !valid_background (background_green) || !valid_background (background_blue)) {
                throw new ImageError.EXPORT (_("Invalid export policy."));
            }
            if (!(hdr_representation in new string[] { "legacy", "pq", "hlg", "gain-map",
                "gain-map-hdr-base", "gain-map-rgb", "gain-map-hdr-base-rgb",
                "gain-map-hlg-base", "gain-map-hlg-base-rgb", "linear" }) ||
                !reference_white_nits.is_finite () ||
                reference_white_nits < 1 || reference_white_nits > 10000 ||
                !peak_luminance_nits.is_finite () || peak_luminance_nits < 0 ||
                peak_luminance_nits > 10000) {
                throw new ImageError.EXPORT (_("Invalid HDR representation or luminance."));
            }
            if (retain_page_metadata && (metadata == "remove-all" ||
                !(format.down () in new string[] { "tif", "tiff" })) ||
                retain_hdr_mastering && (!(format.down () in new string[] {
                    "png", "heif", "heic", "avif", "tiff", "tif" }) ||
                    mastering_display != "none" || retain_page_metadata)) {
                throw new ImageError.EXPORT ("Incompatible source metadata retention policy");
            }
            if (!jxl_min_nits.is_finite () || jxl_min_nits < 0 || jxl_min_nits > 10000 ||
                !jxl_linear_below.is_finite () || jxl_linear_below < 0 ||
                jxl_linear_below > (jxl_relative_to_max_display ? 1 : 10000)) {
                throw new ImageError.EXPORT ("Invalid JPEG XL tone-mapping metadata");
            }
            // Reject retired authoring before a fidelity plan or worker stages source pixels.
            if (compression == "generate-mipmaps" || compression.has_prefix ("generate-mipmaps-")) {
                throw new ImageError.EXPORT ("Generating texture mipmaps was retired; export an existing image or texture surface instead");
            }
            validate_hdr_metadata ();
            validate_sequence_policy ();
            var capability = EncoderFormat.lookup (format);
            if (uses_conversion_policy ()) {
#if CORE_WORKER_CLIENT
                // Actual source-dependent checks happen in the registry before dispatch.
                if (hdr || get_alpha_policy () == ExportAlphaMode.LEGACY) {
                    throw new ImageError.EXPORT ("Fidelity conversion requires an explicit alpha policy and no legacy HDR switch");
                }
                capability.validate_conversion (this);
#else
                throw new ImageError.EXPORT ("Unresolved Core conversion policy");
#endif
            } else {
                capability.validate (this);
            }
        }

        /** Identifies explicitly requested native JPEG XL tone-mapping metadata. */
        internal bool has_jxl_tone_mapping () {
            return jxl_min_nits != 0 || jxl_linear_below != 0 || jxl_relative_to_max_display;
        }

        /** Identifies static HDR metadata explicitly supplied by the caller. */
        internal bool has_hdr_metadata () {
            return mastering_display != "none" || mastering_min_nits != 0 ||
                mastering_max_nits != 0 || max_cll_nits != 0 || max_fall_nits != 0;
        }

        /** Selects automatic measurement only when both fields request it. */
        internal bool measures_hdr_light () {
            return max_cll_nits == -1 && max_fall_nits == -1;
        }

        /** Validates metadata ranges and the explicit automatic measurement policy. */
        private void validate_hdr_metadata () throws Error {
            if (!(hdr_gamut_policy in new string[] { "reject", "clip", "compress" }) ||
                !(mastering_display in new string[] { "none", "rec2020", "display-p3", "srgb" }) ||
                !mastering_min_nits.is_finite () || !mastering_max_nits.is_finite () ||
                mastering_min_nits < 0 || mastering_max_nits > 10000 ||
                (mastering_display == "none" ? mastering_min_nits != 0 || mastering_max_nits != 0 :
                    mastering_max_nits < 1 || mastering_min_nits >= mastering_max_nits ||
                    (mastering_min_nits > 0 && mastering_min_nits < 0.0001)) ||
                (!measures_hdr_light () && (max_cll_nits < 0 || max_cll_nits > 10000 ||
                    max_fall_nits < 0 || max_fall_nits > max_cll_nits ||
                    ((max_cll_nits == 0) != (max_fall_nits == 0))))) {
                throw new ImageError.EXPORT ("Invalid HDR gamut or static metadata policy");
            }
        }

        /** Marks the new direct HDR modes and policies that require wire version 8. */
        internal bool requires_extended_hdr_protocol () {
            return hdr_gamut_policy != "reject" || has_hdr_metadata () ||
                (hdr_representation == "hlg" && peak_luminance_nits != 0 &&
                    peak_luminance_nits != 1000) ||
                ((hdr_representation == "pq" || hdr_representation == "hlg") &&
                    (format.down () in new string[] { "jxl", "tif", "tiff" }));
        }

        /** Distinguishes explicit sequence-only options from the still-export defaults. */
        internal bool has_sequence_policy () {
            return sequence_loop_count != -1 || sequence_timing != "exact" ||
                sequence_duration_ms != 0;
        }

        /** Rejects incoherent timing and repeat overrides before staging any pixels. */
        internal void validate_sequence_policy () throws Error {
            if (sequence_loop_count < -1 || sequence_loop_count > 65535 ||
                !(sequence_timing in new string[] { "exact", "nearest", "constant" }) ||
                sequence_duration_ms < 0 || sequence_duration_ms > 16777215 ||
                ((sequence_timing == "constant") != (sequence_duration_ms > 0))) {
                throw new ImageError.EXPORT ("Invalid sequence timing or loop policy");
            }
        }

        /** Marks policies that an older worker would silently ignore or misinterpret. */
        internal bool requires_policy_protocol () {
            return range_mode () != ExportRangeMode.LEGACY || get_alpha_policy () != ExportAlphaMode.LEGACY || bit_depth == 0 ||
                profile == "linear-srgb" || profile == "rec2020" || profile == "rec2020-sdr" ||
                metadata == "compatible";
        }

        /** Identifies HLG-base gain maps that require worker protocol 15. */
        internal bool uses_hlg_gain_map_profile () {
            return hdr_representation == "gain-map-hlg-base" ||
                hdr_representation == "gain-map-hlg-base-rgb";
        }

        /** Identifies JPEG XL gain-map profiles that require worker protocol 14 or newer. */
        internal bool uses_extended_gain_map_profile () {
            return hdr_representation in new string[] { "gain-map-hdr-base", "gain-map-rgb",
                "gain-map-hdr-base-rgb" } || uses_hlg_gain_map_profile ();
        }

        /** Requires a worker that understands representation and luminance settings. */
        internal bool requires_hdr_protocol () {
            return requires_extended_hdr_protocol () || hdr_representation != "legacy" ||
                reference_white_nits != WorkingColor.REFERENCE_WHITE_NITS ||
                peak_luminance_nits != 0 || (format == "png" &&
                (range_mode () == ExportRangeMode.PRESERVE || output_hdr (false)));
        }

        /** Resolves the output range against the source without changing the caller's options. */
        internal bool output_hdr (bool source_hdr) {
            return range_mode () == ExportRangeMode.PRESERVE ? source_hdr :
                range_mode () == ExportRangeMode.LEGACY ? hdr : range_mode () == ExportRangeMode.HDR;
        }

        /** Checks one encoded-sRGB component before it reaches the worker. */
        private static bool valid_background (double component) {
            return component.is_finite () && component >= 0 && component <= 1;
        }
    }
}
