namespace ImageKit {
    /** Private typed processing settings; independent of the compatibility GObject and wire schema. */
    internal sealed class EncoderSettings : Object {
        /** Selected encoder descriptor; null represents an invalid legacy identifier. */
        private EncoderFormat? selected_format;
        /** Original alias or rejected token, only when it differs from the canonical identity. */
        private string? format_alias;

        /** Compatibility spelling for native codec tokens and legacy alias handling. */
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

        /** Returns the selected encoder, rejecting an invalid legacy identifier. */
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
        /** Output resizing factor; 1 keeps the source scale. */
        internal double scale = 1;
        /** Requested output width in pixels; zero leaves the width unconstrained. */
        internal int width;
        /** Requested output height in pixels; zero leaves the height unconstrained. */
        internal int height;
        /** Authoritative profile choice. */
        private EncoderColorProfile profile_value = EncoderColorProfile.SOURCE;
        /** Authoritative metadata choice. */
        private ExportMetadataMode metadata_value = ExportMetadataMode.PRESERVE;
        /** Retain approved page-local TIFF metadata instead of container-wide tags. */
        internal bool retain_page_metadata;
        /** Retain exact source HDR mastering-display metadata, not stale content-light values. */
        internal bool retain_hdr_mastering;
        /** Legacy HDR switch, used only when dynamic_range is "legacy". */
        internal bool hdr;
        /** Authoritative dynamic range choice. */
        private ExportRangeMode dynamic_range_value = ExportRangeMode.LEGACY;
        /** Authoritative hdr representation choice. */
        private HdrRepresentation hdr_representation_value = HdrRepresentation.LEGACY;
        /** Absolute luminance assigned to one working reference-white unit. */
        internal double reference_white_nits = WorkingColor.REFERENCE_WHITE_NITS;
        /** Maximum permitted direct-HDR channel luminance; zero selects the transfer default. */
        internal double peak_luminance_nits;
        /** Native JPEG XL lower luminance bound, in nits (zero is always valid). */
        internal double jxl_min_nits;
        /** Native JPEG XL linear tone-mapping threshold, in nits or a relative fraction. */
        internal double jxl_linear_below;
        /** Interprets the JPEG XL threshold relative to the maximum display intensity. */
        internal bool jxl_relative_to_max_display;
        /** Authoritative hdr gamut policy choice. */
        private HdrGamutMode hdr_gamut_policy_value = HdrGamutMode.REJECT;
        /** Authoritative mastering display choice. */
        private MasteringDisplay mastering_display_value = MasteringDisplay.NONE;
        /** Minimum mastering-display luminance in nits. */
        internal double mastering_min_nits;
        /** Maximum mastering-display luminance in nits. */
        internal double mastering_max_nits;
        /** Maximum content light in nits; zero omits it, -1 with MaxFALL measures it. */
        internal int max_cll_nits;
        /** Maximum frame-average light in nits; zero omits it, -1 with MaxCLL measures it. */
        internal int max_fall_nits;
        /** Authoritative alpha mode choice. */
        private ExportAlphaMode alpha_mode_value = ExportAlphaMode.LEGACY;
        /** Composite background red, encoded sRGB in the inclusive range 0 to 1. */
        internal double background_red;
        /** Composite background green, encoded sRGB in the inclusive range 0 to 1. */
        internal double background_green;
        /** Composite background blue, encoded sRGB in the inclusive range 0 to 1. */
        internal double background_blue;
        /** Authoritative tone mode choice. */
        private ToneMappingMode tone_mode_value = ToneMappingMode.AUTOMATIC;
        /** Request lossless output where the selected encoder supports it. */
        internal bool lossless;
        /** Whether output resizing preserves the source aspect ratio. */
        internal bool maintain_aspect = true;
        /** Output compression setting; supported values depend on the format. */
        internal string compression = "deflate";
        /** Sequence playback count: -1 inherits the source, 0 repeats indefinitely. */
        internal int sequence_loop_count = -1;
        /** Authoritative sequence timing choice. */
        private SequenceTiming sequence_timing_value = SequenceTiming.EXACT;
        /** Positive constant frame duration in milliseconds; zero for nonconstant timing. */
        internal int sequence_duration_ms;
#if PRIVATE_CODEC_TESTS
        /**
         * Creates ordinary image-conversion settings without changing the ABI 4 defaults.
         * Preserves source range and continuous alpha, selects source-aware precision, and
         * retains descriptive metadata on compatible paths. Set fidelity-sdr to explicitly
         * permit tone mapping, or composite with a chosen background for opaque formats.
         */
        internal static EncoderSettings for_conversion (string format) {
            var settings = new EncoderSettings ();
            settings.format = format.down ();
            if (settings.format == "apng") {
                settings.format = "png";
            }
            settings.apply_conversion_defaults ();
            return settings;
        }
#endif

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
            set_range_mode (ExportRangeMode.FIDELITY);
            bit_depth = 0;
            set_alpha_policy (ExportAlphaMode.PRESERVE);
            set_metadata_mode (ExportMetadataMode.COMPATIBLE);
            // Preserve legacy factory behavior for aliases as well as canonical identities.
            lossless = format in new string[] { "png", "apng", "tiff", "tif",
                "webp", "jxl", "jp2", "j2k", "exr", "pfm" };
        }
#endif

#if CORE_WORKER_CLIENT
        /**
         * Creates fidelity-first settings from the destination basename, without accessing it.
         * A recognized extension is required; aliases are resolved to the canonical encoder.
         * Explicitly select convert_to_sdr to permit HDR tone mapping. Codec availability and
         * source-specific fidelity constraints are still checked by the encoder.
         */
        internal static EncoderSettings for_destination (File destination, bool convert_to_sdr = false)
                                                     throws Error {
            var target = EncoderFormat.for_destination (destination);
            var settings = for_format (target);
            if (convert_to_sdr) {
                settings.set_range_mode (ExportRangeMode.FIDELITY_SDR);
            }
            return settings;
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

        /** Returns the typed hdr_gamut_policy choice. */
        internal HdrGamutMode gamut_mode () {
            return hdr_gamut_policy_value;
        }

#if !WORKER_PROCESS
        /** Assigns the typed hdr_gamut_policy choice. */
        internal void set_gamut_mode (HdrGamutMode mode) {
            hdr_gamut_policy_value = mode;
        }
#endif

        /** Returns the typed mastering_display choice. */
        internal MasteringDisplay mastering_mode () {
            return mastering_display_value;
        }

        /** Assigns the typed mastering_display choice. */
        internal void set_mastering_mode (MasteringDisplay mode) {
            mastering_display_value = mode;
        }

        /** Returns the typed sequence_timing choice. */
        internal SequenceTiming timing_mode () {
            return sequence_timing_value;
        }

        /** Assigns the typed sequence_timing choice. */
        internal void set_timing_mode (SequenceTiming mode) {
            sequence_timing_value = mode;
        }

#if !CORE_WORKER_CLIENT && !WORKER_PROCESS
        /** Sets the validated tone policy directly. */
        internal void set_tone_mapping (ToneMappingMode mode) {
            tone_mode_value = mode;
        }
#endif

        /** Returns the validated export tone policy without applying decode fallback. */
        internal ToneMappingMode tone_mapping () {
            return tone_mode_value;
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

        /** Updates the typed alpha choice. */
        internal void set_alpha_policy (ExportAlphaMode mode) {
            alpha_mode_value = mode;
        }

        /** Identifies Core-only policies that must be negotiated before worker serialization. */
        internal bool uses_conversion_policy () {
            return range_mode () == ExportRangeMode.FIDELITY || range_mode () == ExportRangeMode.FIDELITY_SDR;
        }

        /** Parses compatibility options once into a private independent processing request. */
        internal static EncoderSettings from_legacy (ExportOptions legacy) {
            var result = new EncoderSettings ();
            result.format = legacy.format ?? "";
            result.quality = legacy.quality;
            result.bit_depth = legacy.bit_depth;
            result.scale = legacy.scale;
            result.width = legacy.width;
            result.height = legacy.height;
            result.profile_value = EncoderColorProfile.from_token (legacy.profile ?? "");
            result.metadata_value = ExportMetadataMode.from_token (legacy.metadata ?? "");
            result.retain_page_metadata = legacy.retain_page_metadata;
            result.retain_hdr_mastering = legacy.retain_hdr_mastering;
            result.hdr = legacy.hdr;
            result.dynamic_range_value = ExportRangeMode.from_token (legacy.dynamic_range ?? "");
            result.hdr_representation_value = HdrRepresentation.from_token (legacy.hdr_representation ?? "");
            result.reference_white_nits = legacy.reference_white_nits;
            result.peak_luminance_nits = legacy.peak_luminance_nits;
            result.jxl_min_nits = legacy.jxl_min_nits;
            result.jxl_linear_below = legacy.jxl_linear_below;
            result.jxl_relative_to_max_display = legacy.jxl_relative_to_max_display;
            result.hdr_gamut_policy_value = HdrGamutMode.from_token (legacy.hdr_gamut_policy ?? "");
            result.mastering_display_value = MasteringDisplay.from_token (legacy.mastering_display ?? "");
            result.mastering_min_nits = legacy.mastering_min_nits;
            result.mastering_max_nits = legacy.mastering_max_nits;
            result.max_cll_nits = legacy.max_cll_nits;
            result.max_fall_nits = legacy.max_fall_nits;
            result.alpha_mode_value = ExportAlphaMode.from_token (legacy.alpha_mode ?? "");
            result.background_red = legacy.background_red;
            result.background_green = legacy.background_green;
            result.background_blue = legacy.background_blue;
            result.tone_mode_value = ToneMappingMode.from_token (legacy.tone_mode ?? "");
            result.lossless = legacy.lossless;
            result.maintain_aspect = legacy.maintain_aspect;
            result.compression = legacy.compression ?? "";
            result.sequence_loop_count = legacy.sequence_loop_count;
            result.sequence_timing_value = SequenceTiming.from_token (legacy.sequence_timing ?? "");
            result.sequence_duration_ms = legacy.sequence_duration_ms;
            return result;
        }

#if !WORKER_PROCESS
        /** Serializes the typed request through the established ABI 4 / worker DTO. */
        internal ExportOptions to_legacy () {
            var result = new ExportOptions ();
            result.format = format;
            result.quality = quality;
            result.bit_depth = bit_depth;
            result.scale = scale;
            result.width = width;
            result.height = height;
            result.profile = profile_value.token ();
            result.metadata = metadata_value.token ();
            result.retain_page_metadata = retain_page_metadata;
            result.retain_hdr_mastering = retain_hdr_mastering;
            result.hdr = hdr;
            result.dynamic_range = dynamic_range_value.token ();
            result.hdr_representation = hdr_representation_value.token ();
            result.reference_white_nits = reference_white_nits;
            result.peak_luminance_nits = peak_luminance_nits;
            result.jxl_min_nits = jxl_min_nits;
            result.jxl_linear_below = jxl_linear_below;
            result.jxl_relative_to_max_display = jxl_relative_to_max_display;
            result.hdr_gamut_policy = hdr_gamut_policy_value.token ();
            result.mastering_display = mastering_display_value.token ();
            result.mastering_min_nits = mastering_min_nits;
            result.mastering_max_nits = mastering_max_nits;
            result.max_cll_nits = max_cll_nits;
            result.max_fall_nits = max_fall_nits;
            result.alpha_mode = alpha_mode_value.token ();
            result.background_red = background_red;
            result.background_green = background_green;
            result.background_blue = background_blue;
            result.tone_mode = tone_mode_value.token ();
            result.lossless = lossless;
            result.maintain_aspect = maintain_aspect;
            result.compression = compression;
            result.sequence_loop_count = sequence_loop_count;
            result.sequence_timing = sequence_timing_value.token ();
            result.sequence_duration_ms = sequence_duration_ms;
            return result;
        }
#endif

        /** Copies the current options so an asynchronous export uses one consistent request. */
        internal EncoderSettings snapshot () {
            var copy = new EncoderSettings ();
            copy.selected_format = selected_format;
            copy.format_alias = format_alias;
            copy.quality = quality;
            copy.bit_depth = bit_depth;
            copy.scale = scale;
            copy.width = width;
            copy.height = height;
            copy.profile_value = profile_value;
            copy.metadata_value = metadata_value;
            copy.retain_page_metadata = retain_page_metadata;
            copy.retain_hdr_mastering = retain_hdr_mastering;
            copy.hdr = hdr;
            copy.dynamic_range_value = dynamic_range_value;
            copy.hdr_representation_value = hdr_representation_value;
            copy.reference_white_nits = reference_white_nits;
            copy.peak_luminance_nits = peak_luminance_nits;
            copy.jxl_min_nits = jxl_min_nits;
            copy.jxl_linear_below = jxl_linear_below;
            copy.jxl_relative_to_max_display = jxl_relative_to_max_display;
            copy.hdr_gamut_policy_value = hdr_gamut_policy_value;
            copy.mastering_display_value = mastering_display_value;
            copy.mastering_min_nits = mastering_min_nits;
            copy.mastering_max_nits = mastering_max_nits;
            copy.max_cll_nits = max_cll_nits;
            copy.max_fall_nits = max_fall_nits;
            copy.alpha_mode_value = alpha_mode_value;
            copy.background_red = background_red;
            copy.background_green = background_green;
            copy.background_blue = background_blue;
            copy.tone_mode_value = tone_mode_value;
            copy.lossless = lossless;
            copy.maintain_aspect = maintain_aspect;
            copy.compression = compression;
            copy.sequence_loop_count = sequence_loop_count;
            copy.sequence_timing_value = sequence_timing_value;
            copy.sequence_duration_ms = sequence_duration_ms;
            return copy;
        }

        /**
         * Rejects invalid options, unsupported combinations or out-of-range values. Errors
         * propagate to the caller.
         */
        internal void validate () throws Error {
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
            var capability = descriptor ();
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
            switch (representation_mode ()) {
                case HdrRepresentation.GAIN_MAP_HDR_BASE:
                case HdrRepresentation.GAIN_MAP_RGB:
                case HdrRepresentation.GAIN_MAP_HDR_BASE_RGB:
                case HdrRepresentation.GAIN_MAP_HLG_BASE:
                case HdrRepresentation.GAIN_MAP_HLG_BASE_RGB:
                    return true;
                default:
                    return false;
            }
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
