namespace ImageKit {
    /** Compatibility tone curve selection; ordinary conversion uses AUTOMATIC. */
    public enum ToneMappingMode {
        /** Use the standard source-independent SDR luminance placement. */
        AUTOMATIC = 0,
        /** Retain the legacy highlight-oriented placement. */
        HIGHLIGHTS = 1,
        /** Retain the legacy brighter placement. */
        BRIGHT = 2,
        /** Unrecognized legacy wire token; not an executable curve. */
        INVALID = 3;

        /** Parses the existing wire identity without silently accepting invalid exports. */
        public static ToneMappingMode from_token (string token) {
            switch (token) {
                case "automatic":
                    return ToneMappingMode.AUTOMATIC;
                case "highlights":
                    return ToneMappingMode.HIGHLIGHTS;
                case "bright":
                    return ToneMappingMode.BRIGHT;
                default:
                    return ToneMappingMode.INVALID;
            }
        }

        /** Encodes the original tone policy token. */
        public string token () {
            return wire_token ();
        }

        /** Returns the static token without allocating a string for internal adapters. */
        internal unowned string wire_token () {
            switch (this) {
                case AUTOMATIC:
                    return "automatic";
                case HIGHLIGHTS:
                    return "highlights";
                case BRIGHT:
                    return "bright";
                default:
                    return "";
            }
        }

        /** Preserves the historical automatic fallback for unrecognized decode preferences. */
        public static ToneMappingMode for_decode (string token) {
            var mode = from_token (token);
            return mode == ToneMappingMode.INVALID ? ToneMappingMode.AUTOMATIC : mode;
        }
    }
}
