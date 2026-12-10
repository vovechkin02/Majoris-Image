namespace ImageKit {
    /** A snapshot of available output color/HDR capabilities. */
    internal enum DisplayCapability {
        UNREALIZED, SDR, VERIFIED_HDR, UNKNOWN, PREFERRED_PQ, PREFERRED_SDR,
        PREFERRED_LINEAR, PREFERRED_HLG, PREFERRED_P3, PREFERRED_BT2020_SDR
    }

    /** Texture encodings shared with the native conversion adapter. */
    internal enum PresentationEncoding {
        WORKING = 0, PQ = 1, LINEAR = 2, HLG = 3, P3 = 4, BT2020_SDR = 5, HLG_SDR = 6,
        P3_TONE_MAPPED = 7, BT2020_TONE_MAPPED = 8, HLG_TONE_MAPPED = 9, SRGB_TONE_MAPPED = 10
    }

    /** One decision for base images, animation frames and tiles. */
    internal struct PresentationDecision {
        /** Reported public presentation state. */
        public PresentationStatus status;
        /** Whether the original HDR samples require tone mapping. */
        public bool tone_map;
        /** Whether the selected texture carries HDR samples. */
        public bool hdr_texture;
        /** Selected texture encoding. */
        public PresentationEncoding encoding;

        /** Determines whether the same prepared texture can be reused. */
        public bool same_pixels (PresentationDecision other) {
            return tone_map == other.tone_map && encoding == other.encoding;
        }

        /** Static diagnostic describing the selected policy. */
        public unowned string diagnostic;
    }

    /** Selects an output color policy without inspecting GTK surfaces. */
    internal class Presentation : Object {
        /** Requests worker tone mapping only when the selected texture conversion does not do it. */
        internal static bool worker_tone_map (bool tone_map, PresentationEncoding encoding) {
            return tone_map && encoding != PresentationEncoding.P3_TONE_MAPPED &&
                encoding != PresentationEncoding.BT2020_TONE_MAPPED &&
                encoding != PresentationEncoding.HLG_TONE_MAPPED;
        }

        /** Selects the requested output color policy subject to detected capability. */
        internal static PresentationDecision choose (PresentationPolicy policy, bool hdr,
            DisplayCapability output) {
            PresentationDecision result = {};
            if (!hdr) {
                result.status = PresentationStatus.SDR;
                result.diagnostic = "SDR source.";
                switch (output) {
                    case DisplayCapability.PREFERRED_P3:
                        result.encoding = PresentationEncoding.P3;
                        result.diagnostic = "SDR source in Display P3; compositor output is unverified.";
                        break;
                    case DisplayCapability.PREFERRED_BT2020_SDR:
                    case DisplayCapability.PREFERRED_PQ:
                    case DisplayCapability.PREFERRED_LINEAR:
                    case DisplayCapability.VERIFIED_HDR:
                        result.encoding = PresentationEncoding.BT2020_SDR;
                        result.diagnostic = "SDR source in linear BT.2020; reference white preserved.";
                        break;
                    case DisplayCapability.PREFERRED_HLG:
                        result.encoding = PresentationEncoding.HLG_SDR;
                        result.diagnostic = "SDR source in reference-white HLG transport; output is unverified.";
                        break;
                    default:
                        break;
                }
            } else if (policy != PresentationPolicy.SDR &&
                       output == DisplayCapability.VERIFIED_HDR) {
                result.status = PresentationStatus.NATIVE_HDR;
                result.hdr_texture = true;
                result.encoding = PresentationEncoding.PQ;
                result.diagnostic = "Native HDR presentation verified.";
            } else if (policy != PresentationPolicy.SDR && (output == DisplayCapability.PREFERRED_PQ ||
                       output == DisplayCapability.PREFERRED_LINEAR || output == DisplayCapability.PREFERRED_HLG)) {
                result.status = PresentationStatus.HDR_SUBMITTED;
                result.hdr_texture = true;
                switch (output) {
                    case DisplayCapability.PREFERRED_LINEAR:
                        result.encoding = PresentationEncoding.LINEAR;
                        result.diagnostic = "Linear Rec.2100 submitted to GTK; physical HDR output is unverified.";
                        break;
                    case DisplayCapability.PREFERRED_HLG:
                        result.encoding = PresentationEncoding.HLG;
                        result.diagnostic = "Rec.2100 HLG submitted to GTK; physical HDR output is unverified.";
                        break;
                    default:
                        result.encoding = PresentationEncoding.PQ;
                        result.diagnostic = "Rec.2100 PQ submitted to GTK; physical HDR output is unverified.";
                        break;
                }
            } else {
                result.tone_map = true;
                result.status = policy == PresentationPolicy.HDR_PREFERRED ?
                    PresentationStatus.HDR_UNAVAILABLE : PresentationStatus.SDR_TONE_MAPPED;
                // Map original HDR pixels directly into the negotiated SDR gamut.
                switch (output) {
                    case DisplayCapability.PREFERRED_P3:
                        result.encoding = PresentationEncoding.P3_TONE_MAPPED;
                        break;
                    case DisplayCapability.PREFERRED_BT2020_SDR:
                    case DisplayCapability.PREFERRED_PQ:
                    case DisplayCapability.PREFERRED_LINEAR:
                    case DisplayCapability.VERIFIED_HDR:
                        result.encoding = PresentationEncoding.BT2020_TONE_MAPPED;
                        break;
                    case DisplayCapability.PREFERRED_HLG:
                        result.encoding = PresentationEncoding.HLG_TONE_MAPPED;
                        break;
                    default:
                        break;
                }
                if (policy == PresentationPolicy.SDR) {
                    result.diagnostic = "SDR policy: color-managed tone mapping.";
                } else if (output == DisplayCapability.UNREALIZED) {
                    result.diagnostic = "No realized output surface. Showing tone-mapped SDR.";
                } else if (output == DisplayCapability.SDR) {
                    result.diagnostic = "SDR renderer. Showing tone-mapped SDR.";
                } else if (output == DisplayCapability.PREFERRED_SDR || output == DisplayCapability.PREFERRED_P3 ||
                           output == DisplayCapability.PREFERRED_BT2020_SDR) {
                    result.diagnostic = "Compositor prefers SDR. Showing tone-mapped SDR.";
                } else {
                    result.diagnostic = "GDK cannot verify HDR output for this surface. Showing tone-mapped SDR.";
                }
            }
            return result;
        }
    }
}
