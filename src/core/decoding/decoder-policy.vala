namespace ImageKit {
    // Private closed-set routing, shared as source by Core and GTK. Labels remain
    // public diagnostics and protocol identities; unknown custom loaders use workers.
    /** Private routing decision derived from legacy decoder labels. */
    [CCode (has_type_id = false)]
    internal enum DecoderRoute {
        /** Use the native worker's decoding path. */
        WORKER,
        /** Use the Glycin fallback decoder. */
        FALLBACK,
        SEQUENCE;

#if !GTK_DECODER_POLICY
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
#endif

#if !GTK_DECODER_POLICY
        /** Identifies decoders that can stop at a selected frame using a verified count. */
        internal static bool uses_known_frame_count (string label) {
            return from_label (label) == DecoderRoute.SEQUENCE || label == "jxl-sequence-native";
        }
#endif

        /** Maps a serialized decoder label to its private route without changing the label. */
        internal static DecoderRoute from_label (string label) {
            if (label == "Glycin") {
                return FALLBACK;
            }
            if (label == "libheif-sequence") {
                return SEQUENCE;
            }
            return WORKER;
        }
    }
}
