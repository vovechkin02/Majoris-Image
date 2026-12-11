namespace ImageKit {
    /** Public decoder preferences and compatibility wire adapter; use typed tone methods. */
    public sealed class DecodeOptions : Object {
        /** Zero-based page index requested or represented by this image. */
        public int page { get; set; }
        /** Decoder capability flags required for this request. */
        public ImageCapabilities required_capabilities {
            get; set; default = ImageCapabilities.STILL;
        }
        /** Whether region decoding is acceptable when supported by the backend. */
        public bool allow_regions { get; set; default = true; }
        /** Maximum preview edge in pixels passed to the decoder. */
        public int preview_size { get; set; default = 1600; }
        /** Whether embedded RAW previews are preferred before full development. */
        public bool raw_preview_first { get; set; default = true; }
        /** Whether RAW decoding must stop at an embedded preview. */
        public bool raw_preview_only { get; set; }
        /** Quality/pipeline selection for RAW development, as understood by the decoder. */
        public int raw_quality { get; set; default = 1; }
        /** Whether RAW development uses camera-supplied white balance. */
        public bool camera_white_balance { get; set; default = true; }
        /** Compatibility tone token; use set_tone_mapping() for new callers. */
        public string tone_mode { get; set; default = "automatic"; }
        /** Whether decoding should target an SDR presentation. */
        public bool sdr_presentation { get; set; }
        /** Compatibility ICC.2 calculator environment, as hexadecimal signature=decimal pairs. */
        public string icc_environment { get; set; default = ""; }
        /** Compatibility ICC.2 visualization profile for a supported material source, in Base64. */
        public string icc_visualization_profile { get; set; default = ""; }
        /** Requested frame count for sequence decoding; internal worker hint. */
        internal int sequence_frames { get; set; }
        /** Internal hint describing HDR state of the source; -1 means unknown. */
        internal int source_hdr { get; set; default = -1; }

        /** Returns the effective typed tone curve, preserving the decode fallback contract. */
        public ToneMappingMode tone_mapping () {
            return ToneMappingMode.for_decode (tone_mode ?? "");
        }

        /** Sets a known tone curve without requiring a wire-format string. */
        public void set_tone_mapping (ToneMappingMode mode) throws ImageError {
            if (mode != ToneMappingMode.AUTOMATIC && mode != ToneMappingMode.HIGHLIGHTS &&
                mode != ToneMappingMode.BRIGHT) {
                throw new ImageError.UNSUPPORTED ("Invalid tone mapping mode");
            }
            tone_mode = mode.token ();
        }

        /** Returns a separately mutable options snapshot with identical effective values. */
        public DecodeOptions copy () {
            var copy = new DecodeOptions ();
            copy.page = page;
            copy.required_capabilities = required_capabilities;
            copy.preview_size = preview_size;
            copy.allow_regions = allow_regions;
            copy.raw_preview_first = raw_preview_first;
            copy.raw_preview_only = raw_preview_only;
            copy.raw_quality = raw_quality;
            copy.camera_white_balance = camera_white_balance;
            copy.tone_mode = tone_mode;
            copy.icc_environment = icc_environment;
            copy.icc_visualization_profile = icc_visualization_profile;
            copy.sdr_presentation = sdr_presentation;
            copy.source_hdr = source_hdr;
            copy.sequence_frames = sequence_frames;
            return copy;
        }
    }

    /** Private decode snapshot with authoritative typed color interpretation. */
    internal sealed class DecodeSettings : Object {
        /** Selected original page or frame. */
        internal int page;
        /** Required decoder capabilities. */
        internal ImageCapabilities required_capabilities = ImageCapabilities.STILL;
        /** Allow native region decoding. */
        internal bool allow_regions = true;
        /** Requested preview edge. */
        internal int preview_size = 1600;
        /** Prefer embedded RAW previews. */
        internal bool raw_preview_first = true;
        /** Stop at an embedded RAW preview. */
        internal bool raw_preview_only;
        /** Native RAW quality identifier, validated by the worker wire contract. */
        internal int raw_quality = 1;
        /** Use source camera white balance. */
        internal bool camera_white_balance = true;
        /** Effective tone policy; unknown legacy tokens retain automatic behavior. */
        private ToneMappingMode tone_value = ToneMappingMode.AUTOMATIC;
        /** Original token only for an unrecognized compatibility value. */
        private string? unknown_tone;
        /** Map decoded HDR samples to SDR for presentation only. */
        internal bool sdr_presentation;
        /** Structured external ICC calculator environment. */
        internal string icc_environment = "";
        /** Encoded external ICC visualization profile. */
        internal string icc_visualization_profile = "";
        /** Known frame-count hint. */
        internal int sequence_frames;
        /** Source HDR hint; -1 denotes unknown. */
        internal int source_hdr = -1;

        /** Captures the complete legacy request once without retaining a mutable adapter. */
        internal static DecodeSettings from_legacy (DecodeOptions legacy) {
            var settings = new DecodeSettings ();
            settings.page = legacy.page;
            settings.required_capabilities = legacy.required_capabilities;
            settings.allow_regions = legacy.allow_regions;
            settings.preview_size = legacy.preview_size;
            settings.raw_preview_first = legacy.raw_preview_first;
            settings.raw_preview_only = legacy.raw_preview_only;
            settings.raw_quality = legacy.raw_quality;
            settings.camera_white_balance = legacy.camera_white_balance;
            settings.tone_value = ToneMappingMode.from_token (legacy.tone_mode ?? "");
            if (settings.tone_value == ToneMappingMode.INVALID) {
                settings.unknown_tone = legacy.tone_mode;
            }
            settings.sdr_presentation = legacy.sdr_presentation;
            settings.icc_environment = legacy.icc_environment;
            settings.icc_visualization_profile = legacy.icc_visualization_profile;
            settings.sequence_frames = legacy.sequence_frames;
            settings.source_hdr = legacy.source_hdr;
            return settings;
        }

        /** Returns the executable curve without parsing a compatibility token. */
        internal ToneMappingMode tone_mapping () {
            return tone_value == ToneMappingMode.INVALID ? ToneMappingMode.AUTOMATIC : tone_value;
        }

#if !WORKER_PROCESS
        /** Reconstructs the original token for the legacy document property or wire adapter. */
        internal unowned string tone_token () {
            if (tone_value == ToneMappingMode.INVALID) {
                return unknown_tone;
            }
            return tone_value.wire_token ();
        }

        /** Creates an independent compatibility request for a later decode operation. */
        internal DecodeOptions to_legacy () {
            var legacy = new DecodeOptions ();
            legacy.page = page;
            legacy.required_capabilities = required_capabilities;
            legacy.allow_regions = allow_regions;
            legacy.preview_size = preview_size;
            legacy.raw_preview_first = raw_preview_first;
            legacy.raw_preview_only = raw_preview_only;
            legacy.raw_quality = raw_quality;
            legacy.camera_white_balance = camera_white_balance;
            legacy.tone_mode = tone_token ();
            legacy.sdr_presentation = sdr_presentation;
            legacy.icc_environment = icc_environment;
            legacy.icc_visualization_profile = icc_visualization_profile;
            legacy.sequence_frames = sequence_frames;
            legacy.source_hdr = source_hdr;
            return legacy;
        }
#endif
    }
}
