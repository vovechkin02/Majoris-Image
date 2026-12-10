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

    /** Closed internal profile choices. */
    internal enum EncoderColorProfile {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Existing source policy. */
        SOURCE,
        /** Existing srgb policy. */
        SRGB,
        /** Existing display-p3 policy. */
        DISPLAY_P3,
        /** Existing adobe-rgb policy. */
        ADOBE_RGB,
        /** Existing prophoto policy. */
        PROPHOTO,
        /** Existing rec2020-sdr policy. */
        REC2020_SDR,
        /** Existing rec2020 policy. */
        REC2020,
        /** Existing linear-srgb policy. */
        LINEAR_SRGB;

        /** Parses a legacy token at the compatibility boundary. */
        internal static EncoderColorProfile from_token (string token) {
            switch (token) {
                case "source":
                    return SOURCE;
                case "srgb":
                    return SRGB;
                case "display-p3":
                    return DISPLAY_P3;
                case "adobe-rgb":
                    return ADOBE_RGB;
                case "prophoto":
                    return PROPHOTO;
                case "rec2020-sdr":
                    return REC2020_SDR;
                case "rec2020":
                    return REC2020;
                case "linear-srgb":
                    return LINEAR_SRGB;
                default:
                    return INVALID;
            }
        }

        /** Encodes a validated choice using the original wire token. */
        internal string token () {
            switch (this) {
                case SOURCE:
                    return "source";
                case SRGB:
                    return "srgb";
                case DISPLAY_P3:
                    return "display-p3";
                case ADOBE_RGB:
                    return "adobe-rgb";
                case PROPHOTO:
                    return "prophoto";
                case REC2020_SDR:
                    return "rec2020-sdr";
                case REC2020:
                    return "rec2020";
                case LINEAR_SRGB:
                    return "linear-srgb";
                default:
                    return "";
            }
        }
    }

    /** Closed internal metadata choices. */
    internal enum ExportMetadataMode {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Existing preserve policy. */
        PRESERVE,
        /** Existing remove-all policy. */
        REMOVE_ALL,
        /** Existing remove-gps policy. */
        REMOVE_GPS,
        /** Existing remove-identifying policy. */
        REMOVE_IDENTIFYING,
        /** Existing compatible policy. */
        COMPATIBLE;

        /** Parses a legacy token at the compatibility boundary. */
        internal static ExportMetadataMode from_token (string token) {
            switch (token) {
                case "preserve":
                    return PRESERVE;
                case "remove-all":
                    return REMOVE_ALL;
                case "remove-gps":
                    return REMOVE_GPS;
                case "remove-identifying":
                    return REMOVE_IDENTIFYING;
                case "compatible":
                    return COMPATIBLE;
                default:
                    return INVALID;
            }
        }

        /** Encodes a validated choice using the original wire token. */
        internal string token () {
            switch (this) {
                case PRESERVE:
                    return "preserve";
                case REMOVE_ALL:
                    return "remove-all";
                case REMOVE_GPS:
                    return "remove-gps";
                case REMOVE_IDENTIFYING:
                    return "remove-identifying";
                case COMPATIBLE:
                    return "compatible";
                default:
                    return "";
            }
        }
    }

    /** Closed internal hdr representation choices. */
    internal enum HdrRepresentation {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Existing legacy policy. */
        LEGACY,
        /** Existing pq policy. */
        PQ,
        /** Existing hlg policy. */
        HLG,
        /** Existing gain-map policy. */
        GAIN_MAP,
        /** Existing gain-map-hdr-base policy. */
        GAIN_MAP_HDR_BASE,
        /** Existing gain-map-rgb policy. */
        GAIN_MAP_RGB,
        /** Existing gain-map-hdr-base-rgb policy. */
        GAIN_MAP_HDR_BASE_RGB,
        /** Existing gain-map-hlg-base policy. */
        GAIN_MAP_HLG_BASE,
        /** Existing gain-map-hlg-base-rgb policy. */
        GAIN_MAP_HLG_BASE_RGB,
        /** Existing linear policy. */
        LINEAR;

        /** Parses a legacy token at the compatibility boundary. */
        internal static HdrRepresentation from_token (string token) {
            switch (token) {
                case "legacy":
                    return LEGACY;
                case "pq":
                    return PQ;
                case "hlg":
                    return HLG;
                case "gain-map":
                    return GAIN_MAP;
                case "gain-map-hdr-base":
                    return GAIN_MAP_HDR_BASE;
                case "gain-map-rgb":
                    return GAIN_MAP_RGB;
                case "gain-map-hdr-base-rgb":
                    return GAIN_MAP_HDR_BASE_RGB;
                case "gain-map-hlg-base":
                    return GAIN_MAP_HLG_BASE;
                case "gain-map-hlg-base-rgb":
                    return GAIN_MAP_HLG_BASE_RGB;
                case "linear":
                    return LINEAR;
                default:
                    return INVALID;
            }
        }

        /** Encodes a validated choice using the original wire token. */
        internal string token () {
            switch (this) {
                case LEGACY:
                    return "legacy";
                case PQ:
                    return "pq";
                case HLG:
                    return "hlg";
                case GAIN_MAP:
                    return "gain-map";
                case GAIN_MAP_HDR_BASE:
                    return "gain-map-hdr-base";
                case GAIN_MAP_RGB:
                    return "gain-map-rgb";
                case GAIN_MAP_HDR_BASE_RGB:
                    return "gain-map-hdr-base-rgb";
                case GAIN_MAP_HLG_BASE:
                    return "gain-map-hlg-base";
                case GAIN_MAP_HLG_BASE_RGB:
                    return "gain-map-hlg-base-rgb";
                case LINEAR:
                    return "linear";
                default:
                    return "";
            }
        }
    }

    /** Closed internal hdr gamut policy choices. */
    internal enum HdrGamutMode {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Existing reject policy. */
        REJECT,
        /** Existing clip policy. */
        CLIP,
        /** Existing compress policy. */
        COMPRESS;

        /** Parses a legacy token at the compatibility boundary. */
        internal static HdrGamutMode from_token (string token) {
            switch (token) {
                case "reject":
                    return REJECT;
                case "clip":
                    return CLIP;
                case "compress":
                    return COMPRESS;
                default:
                    return INVALID;
            }
        }

#if !WORKER_PROCESS
        /** Encodes a validated choice using the original wire token. */
        internal string token () {
            switch (this) {
                case REJECT:
                    return "reject";
                case CLIP:
                    return "clip";
                case COMPRESS:
                    return "compress";
                default:
                    return "";
            }
        }
#endif
    }

    /** Closed internal mastering display choices. */
    internal enum MasteringDisplay {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Existing none policy. */
        NONE,
        /** Existing rec2020 policy. */
        REC2020,
        /** Existing display-p3 policy. */
        DISPLAY_P3,
        /** Existing srgb policy. */
        SRGB;

        /** Parses a legacy token at the compatibility boundary. */
        internal static MasteringDisplay from_token (string token) {
            switch (token) {
                case "none":
                    return NONE;
                case "rec2020":
                    return REC2020;
                case "display-p3":
                    return DISPLAY_P3;
                case "srgb":
                    return SRGB;
                default:
                    return INVALID;
            }
        }

        /** Encodes a validated choice using the original wire token. */
        internal string token () {
            switch (this) {
                case NONE:
                    return "none";
                case REC2020:
                    return "rec2020";
                case DISPLAY_P3:
                    return "display-p3";
                case SRGB:
                    return "srgb";
                default:
                    return "";
            }
        }
    }

    /** Closed internal sequence timing choices. */
    internal enum SequenceTiming {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Existing exact policy. */
        EXACT,
        /** Existing nearest policy. */
        NEAREST,
        /** Existing constant policy. */
        CONSTANT;

        /** Parses a legacy token at the compatibility boundary. */
        internal static SequenceTiming from_token (string token) {
            switch (token) {
                case "exact":
                    return EXACT;
                case "nearest":
                    return NEAREST;
                case "constant":
                    return CONSTANT;
                default:
                    return INVALID;
            }
        }

        /** Encodes a validated choice using the original wire token. */
        internal string token () {
            switch (this) {
                case EXACT:
                    return "exact";
                case NEAREST:
                    return "nearest";
                case CONSTANT:
                    return "constant";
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
         * Creates ordinary image-conversion settings without changing the ABI 3 defaults.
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
            settings.set_metadata_mode (ExportMetadataMode.COMPATIBLE);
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

        /** Interprets the compatibility profile property as a closed policy. */
        internal EncoderColorProfile color_profile () {
            return EncoderColorProfile.from_token (profile);
        }

        /** Assigns the typed profile choice through the existing wire property. */
        internal void set_color_profile (EncoderColorProfile mode) {
            profile = mode.token ();
        }

        /** Interprets the compatibility metadata property as a closed policy. */
        internal ExportMetadataMode metadata_mode () {
            return ExportMetadataMode.from_token (metadata);
        }

        /** Assigns the typed metadata choice through the existing wire property. */
        internal void set_metadata_mode (ExportMetadataMode mode) {
            metadata = mode.token ();
        }

        /** Interprets the compatibility hdr_representation property as a closed policy. */
        internal HdrRepresentation representation_mode () {
            return HdrRepresentation.from_token (hdr_representation);
        }

        /** Assigns the typed hdr_representation choice through the existing wire property. */
        internal void set_representation_mode (HdrRepresentation mode) {
            hdr_representation = mode.token ();
        }

        /** Interprets the compatibility hdr_gamut_policy property as a closed policy. */
        internal HdrGamutMode gamut_mode () {
            return HdrGamutMode.from_token (hdr_gamut_policy);
        }

#if !WORKER_PROCESS
        /** Assigns the typed hdr_gamut_policy choice through the existing wire property. */
        internal void set_gamut_mode (HdrGamutMode mode) {
            hdr_gamut_policy = mode.token ();
        }
#endif

        /** Interprets the compatibility mastering_display property as a closed policy. */
        internal MasteringDisplay mastering_mode () {
            return MasteringDisplay.from_token (mastering_display);
        }

        /** Assigns the typed mastering_display choice through the existing wire property. */
        internal void set_mastering_mode (MasteringDisplay mode) {
            mastering_display = mode.token ();
        }

        /** Interprets the compatibility sequence_timing property as a closed policy. */
        internal SequenceTiming timing_mode () {
            return SequenceTiming.from_token (sequence_timing);
        }

        /** Assigns the typed sequence_timing choice through the existing wire property. */
        internal void set_timing_mode (SequenceTiming mode) {
            sequence_timing = mode.token ();
        }

        /** Returns the validated export tone policy without applying decode fallback. */
        internal ToneMappingMode tone_mapping () {
            return ToneMappingMode.from_token (tone_mode);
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
                get_alpha_policy () == ExportAlphaMode.INVALID ||
                tone_mapping () == ToneMappingMode.INVALID ||
                metadata_mode () == ExportMetadataMode.INVALID || !valid_background (background_red) ||
                !valid_background (background_green) || !valid_background (background_blue)) {
                throw new ImageError.EXPORT (_("Invalid export policy."));
            }
            if (representation_mode () == HdrRepresentation.INVALID ||
                !reference_white_nits.is_finite () ||
                reference_white_nits < 1 || reference_white_nits > 10000 ||
                !peak_luminance_nits.is_finite () || peak_luminance_nits < 0 ||
                peak_luminance_nits > 10000) {
                throw new ImageError.EXPORT (_("Invalid HDR representation or luminance."));
            }
            if (retain_page_metadata && (metadata_mode () == ExportMetadataMode.REMOVE_ALL ||
                !(format.down () in new string[] { "tif", "tiff" })) ||
                retain_hdr_mastering && (!(format.down () in new string[] {
                    "png", "heif", "heic", "avif", "tiff", "tif" }) ||
                    mastering_mode () != MasteringDisplay.NONE || retain_page_metadata)) {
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
            return mastering_mode () != MasteringDisplay.NONE || mastering_min_nits != 0 ||
                mastering_max_nits != 0 || max_cll_nits != 0 || max_fall_nits != 0;
        }

        /** Selects automatic measurement only when both fields request it. */
        internal bool measures_hdr_light () {
            return max_cll_nits == -1 && max_fall_nits == -1;
        }

        /** Validates metadata ranges and the explicit automatic measurement policy. */
        private void validate_hdr_metadata () throws Error {
            if (gamut_mode () == HdrGamutMode.INVALID ||
                mastering_mode () == MasteringDisplay.INVALID ||
                !mastering_min_nits.is_finite () || !mastering_max_nits.is_finite () ||
                mastering_min_nits < 0 || mastering_max_nits > 10000 ||
                (mastering_mode () == MasteringDisplay.NONE ? mastering_min_nits != 0 || mastering_max_nits != 0 :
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
            return gamut_mode () != HdrGamutMode.REJECT || has_hdr_metadata () ||
                (representation_mode () == HdrRepresentation.HLG && peak_luminance_nits != 0 &&
                    peak_luminance_nits != 1000) ||
                ((representation_mode () == HdrRepresentation.PQ || representation_mode () == HdrRepresentation.HLG) &&
                    (format.down () in new string[] { "jxl", "tif", "tiff" }));
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Distinguishes explicit sequence-only options from the still-export defaults. */
        internal bool has_sequence_policy () {
            return sequence_loop_count != -1 || timing_mode () != SequenceTiming.EXACT ||
                sequence_duration_ms != 0;
        }
#endif

        /** Rejects incoherent timing and repeat overrides before staging any pixels. */
        internal void validate_sequence_policy () throws Error {
            if (sequence_loop_count < -1 || sequence_loop_count > 65535 ||
                timing_mode () == SequenceTiming.INVALID ||
                sequence_duration_ms < 0 || sequence_duration_ms > 16777215 ||
                ((timing_mode () == SequenceTiming.CONSTANT) != (sequence_duration_ms > 0))) {
                throw new ImageError.EXPORT ("Invalid sequence timing or loop policy");
            }
        }

        /** Marks policies that an older worker would silently ignore or misinterpret. */
        internal bool requires_policy_protocol () {
            return range_mode () != ExportRangeMode.LEGACY || get_alpha_policy () != ExportAlphaMode.LEGACY || bit_depth == 0 ||
                color_profile () == EncoderColorProfile.LINEAR_SRGB ||
                color_profile () == EncoderColorProfile.REC2020 ||
                color_profile () == EncoderColorProfile.REC2020_SDR ||
                metadata_mode () == ExportMetadataMode.COMPATIBLE;
        }

        /** Identifies HLG-base gain maps that require worker protocol 15. */
        internal bool uses_hlg_gain_map_profile () {
            return representation_mode () == HdrRepresentation.GAIN_MAP_HLG_BASE ||
                representation_mode () == HdrRepresentation.GAIN_MAP_HLG_BASE_RGB;
        }

        /** Identifies JPEG XL gain-map profiles that require worker protocol 14 or newer. */
        internal bool uses_extended_gain_map_profile () {
            return representation_mode () in new HdrRepresentation[] {
                    HdrRepresentation.GAIN_MAP_HDR_BASE,
                    HdrRepresentation.GAIN_MAP_RGB,
                    HdrRepresentation.GAIN_MAP_HDR_BASE_RGB
                } || uses_hlg_gain_map_profile ();
        }

        /** Returns the existing worker output suffix, including the Ultra HDR JPEG carrier. */
        internal string output_extension () {
            return format == "uhdr" ? "jpg" : format;
        }

        /** Requires a worker that understands representation and luminance settings. */
        internal bool requires_hdr_protocol () {
            return requires_extended_hdr_protocol () || representation_mode () != HdrRepresentation.LEGACY ||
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
