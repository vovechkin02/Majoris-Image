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

#if !WORKER_PROCESS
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
#endif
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

#if !WORKER_PROCESS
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

#if !WORKER_PROCESS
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
#endif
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

#if !WORKER_PROCESS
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
#endif
    }
}
