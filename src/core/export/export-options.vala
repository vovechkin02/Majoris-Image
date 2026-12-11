namespace ImageKit {
#if PRIVATE_CODEC_TESTS
    /** Private worker wire options populated from typed encoder settings. */
    public class ExportOptions : Object {
#else
    /** Private worker wire options populated from typed encoder settings. */
    internal class ExportOptions : Object {
#endif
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
#if PRIVATE_CODEC_TESTS
        /** Creates compatibility settings with ordinary fidelity-first defaults. */
        public static ExportOptions for_conversion (string format) {
            return EncoderSettings.for_conversion (format).to_legacy ();
        }
#endif

#if PRIVATE_CODEC_TESTS
        /** Infers the encoder from the destination, preserving the existing API contract. */
        public static ExportOptions for_destination (File destination, bool convert_to_sdr = false)
                                                     throws Error {
            return EncoderSettings.for_destination (destination, convert_to_sdr).to_legacy ();
        }
#endif

#if PRIVATE_CODEC_TESTS
        /** Sets an explicit opaque background; invalid components leave this object unchanged. */
        public void set_composite_background (double red, double green, double blue) throws Error {
            var settings = EncoderSettings.from_legacy (this);
            settings.set_composite_background (red, green, blue);
            background_red = settings.background_red;
            background_green = settings.background_green;
            background_blue = settings.background_blue;
            alpha_mode = settings.get_alpha_policy ().token ();
        }
#endif

#if PRIVATE_CODEC_TESTS || (!CORE_WORKER_CLIENT && !WORKER_PROCESS)
        /** Validates a legacy request through the sole typed encoder policy. */
        public void validate () throws Error {
            EncoderSettings.from_legacy (this).validate ();
        }
#endif
    }
}
