namespace ImageKit {
    /** Native adapter selected by the verified decoder and MIME identity. */
    internal enum FrameTimingRoute {
        /** No matching container timing adapter. */
        UNSUPPORTED,
        /** Generic container timing adapter. */
        GENERIC,
        /** HEIF sequence timing adapter. */
        HEIF
    }

    /** Core-only timing and early-stop rules for native image sequences. */
    internal class DecoderTiming {
        /** Identifies native timing routes whose delay semantics match the container index. */
        internal static FrameTimingRoute frame_timing_route (string label, string mime) {
            if (label == "libheif-sequence") {
                return FrameTimingRoute.HEIF;
            }
            var generic = (label == "apng-native" && mime == "image/apng") ||
                ((label == "gifload" || label == "nsgifload") && mime == "image/gif") ||
                (label == "jxl-sequence-native" && mime == "image/jxl") ||
                (label == "libavif-sequence" && mime.has_prefix ("image/avif")) ||
                (label == "webpload" && mime == "image/webp");
            return generic ? FrameTimingRoute.GENERIC : FrameTimingRoute.UNSUPPORTED;
        }

        /** Identifies decoders that can stop at a selected frame using a verified count. */
        internal static bool uses_known_frame_count (string label) {
            return DecoderRoute.from_label (label) == DecoderRoute.SEQUENCE || label == "jxl-sequence-native";
        }
    }
}
