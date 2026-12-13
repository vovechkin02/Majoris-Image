namespace ImageKit {
    /** Private requested or resolved dynamic range. */
    internal enum ExportRangeMode {
        /** Unrecognized external token. */
        INVALID,
        /** Resolved SDR output. */
        SDR,
        /** Resolved HDR output. */
        HDR,
        /** Core-only automatic conversion request. */
        REQUEST_AUTOMATIC,
        /** Core-only explicit SDR request. */
        REQUEST_SDR,
        /** Core-only explicit ordinary HDR request. */
        REQUEST_HDR;

#if !CORE_WORKER_CLIENT
        /** Maps the existing protocol token to a closed internal choice. */
        internal static ExportRangeMode from_token (string token) {
            switch (token) {
                case "sdr":
                    return SDR;
                case "hdr":
                    return HDR;
                default:
                    return INVALID;
            }
        }
#endif

#if !WORKER_PROCESS
        /** Produces the stable protocol token for a validated internal choice. */
        internal string token () {
            switch (this) {
                case SDR:
                    return "sdr";
                case HDR:
                    return "hdr";
                default:
                    return "";
            }
        }
#endif
    }

    /** Resolved transparency policy. */
    internal enum ExportAlphaMode {
        /** Unrecognized external token. */
        INVALID,
        /** Preserve source transparency. */
        PRESERVE,
        /** Composite against the requested background. */
        COMPOSITE,
        /** Discard source transparency. */
        DISCARD;

#if !CORE_WORKER_CLIENT
        /** Maps the existing protocol token to a closed internal choice. */
        internal static ExportAlphaMode from_token (string token) {
            switch (token) {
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
#endif

#if !WORKER_PROCESS
        /** Produces the stable protocol token for a validated internal choice. */
        internal string token () {
            switch (this) {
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
#endif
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

#if !CORE_WORKER_CLIENT
        /** Parses a validated token at the worker boundary. */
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
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Selects an RGB destination from verified source color details and dynamic range. */
        internal static EncoderColorProfile for_source_details (Json.Object? color, bool hdr) {
            if (color == null) {
                return hdr ? REC2020_SDR : SOURCE;
            }
            var primaries = color.get_string_member_with_default ("primaries", "");
            switch (primaries) {
                case "Rec.2020":
                    return REC2020_SDR;
                case "Display P3":
                    return DISPLAY_P3;
                case "Rec.709 / sRGB":
                    return SRGB;
            }
            var space = color.get_string_member_with_default ("colour-space", "");
            if (space == "Gray") {
                return SRGB;
            }
            if ((space != "" && space != "RGB") ||
                (color.has_member ("rgb-output-profile-supported") &&
                    !color.get_boolean_member ("rgb-output-profile-supported")) ||
                color.get_string_member_with_default ("icc-version", "") == "5" ||
                primaries == "CICP-defined") {
                return PROPHOTO;
            }
            // Never label an SDR rendition with the source HDR transfer profile.
            return hdr ? REC2020_SDR : SOURCE;
        }
#endif

        /** Encodes a validated choice for the worker. */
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

    /** Resolved metadata execution routes for preserve or remove requests. */
    internal enum ExportMetadataMode {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** Transfer verified compatible descriptive metadata. */
        PRESERVE,
        /** Remove optional descriptive metadata. */
        REMOVE_ALL,
        /** Native preservation route for original coefficients or supported raster carriers. */
        NATIVE_PRESERVE;

#if !CORE_WORKER_CLIENT
        /** Parses a validated token at the worker boundary. */
        internal static ExportMetadataMode from_token (string token) {
            switch (token) {
                case "preserve":
                    return PRESERVE;
                case "native-preserve":
                    return NATIVE_PRESERVE;
                case "remove-all":
                    return REMOVE_ALL;
                default:
                    return INVALID;
            }
        }
#endif

#if !WORKER_PROCESS
        /** Encodes a validated choice for the worker. */
        internal string token () {
            switch (this) {
                case PRESERVE:
                    return "preserve";
                case NATIVE_PRESERVE:
                    return "native-preserve";
                case REMOVE_ALL:
                    return "remove-all";
                default:
                    return "";
            }
        }
#endif
    }

    /** Explicit HDR representation for the resolved output. */
    internal enum HdrRepresentation {
        /** Invalid external token; never a valid processing choice. */
        INVALID,
        /** No HDR representation (SDR or an unplanned Core request). */
        NONE,
        /** PQ transfer encoding. */
        PQ,
        /** HLG transfer encoding. */
        HLG,
        /** Gain-map encoding. */
        GAIN_MAP,
        /** Linear HDR encoding. */
        LINEAR;

#if !CORE_WORKER_CLIENT
        /** Parses a validated token at the worker boundary. */
        internal static HdrRepresentation from_token (string token) {
            switch (token) {
                case "none":
                    return NONE;
                case "pq":
                    return PQ;
                case "hlg":
                    return HLG;
                case "gain-map":
                    return GAIN_MAP;
                case "linear":
                    return LINEAR;
                default:
                    return INVALID;
            }
        }
#endif

#if !WORKER_PROCESS
        /** Encodes a validated choice for the worker. */
        internal string token () {
            switch (this) {
                case NONE:
                    return "none";
                case PQ:
                    return "pq";
                case HLG:
                    return "hlg";
                case GAIN_MAP:
                    return "gain-map";
                case LINEAR:
                    return "linear";
                default:
                    return "";
            }
        }
#endif
    }
}
