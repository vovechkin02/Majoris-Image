[CCode (gir_namespace = "ImageKitGtk", gir_version = "6.0")]
namespace ImageKit {
    /** Requested policy for HDR or SDR presentation. */
    public enum PresentationPolicy {
        /** Select output presentation from supported compositor capabilities. */
        AUTOMATIC,
        /** Prefer standard-dynamic-range presentation. */
        SDR
    }

    /** Selected presentation mode after output capability inspection. */
    public enum PresentationStatus {
        /** No presentation has been established. */
        NONE,
        /** Samples are presented using an SDR color state. */
        SDR,
        /** HDR samples have been tone mapped for SDR output. */
        SDR_TONE_MAPPED,
        /** End-to-end HDR output has been independently verified (reserved). */
        NATIVE_HDR,
        /** External texture color/output state could not be fully verified. */
        EXTERNAL_UNVERIFIED = 5,
        /** HDR content submitted to GTK for a compositor-preferred HDR encoding; scanout unverified. */
        HDR_SUBMITTED = 6
    }
}
