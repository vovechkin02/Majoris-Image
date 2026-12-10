namespace ImageKit {
    /** Core-only timing and early-stop rules for native image sequences. */
    internal class DecoderTiming {
        /** Identifies native timing routes whose delay semantics match the container index. */
        internal static string? frame_timing_operation (string label, string mime) {
            if (label == "libheif-sequence") {
                return "frame-timing-heif";
            }
            return (label == "apng-native" && mime == "image/apng") ||
                ((label == "gifload" || label == "nsgifload") && mime == "image/gif") ||
                (label == "jxl-sequence-native" && mime == "image/jxl") ||
                (label == "libavif-sequence" && mime.has_prefix ("image/avif")) ||
                (label == "webpload" && mime == "image/webp") ? "frame-timing" : null;
        }

        /** Identifies decoders that can stop at a selected frame using a verified count. */
        internal static bool uses_known_frame_count (string label) {
            return DecoderRoute.from_label (label) == DecoderRoute.SEQUENCE || label == "jxl-sequence-native";
        }
    }
}
