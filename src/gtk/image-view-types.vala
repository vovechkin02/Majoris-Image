[CCode (gir_namespace = "ImageKitGtk", gir_version = "6.0")]
namespace ImageKit {
    /** Lifecycle states exposed by the GTK image widget. */
    public enum ViewState {
        /** No document is currently displayed. */
        EMPTY,
        /** A source open request is in progress. */
        LOADING,
        /** The current image is ready for normal interaction. */
        READY,
        /** The source or requested format is not supported. */
        UNSUPPORTED,
        /** The necessary decoder is unavailable. */
        DECODER_UNAVAILABLE,
        /** The source or its decoder response is invalid. */
        CORRUPT,
        /** The requested load was canceled. */
        CANCELED,
        /** An image loading or presentation operation failed. */
        ERROR
    }

    /** Policy for fitting an image within an available view rectangle. */
    public enum FitMode {
        /** Fit the entire image inside the available viewport. */
        CONTAIN,
        /** Use the image actual-size scale. */
        ACTUAL,
        /** Preserve the caller-selected zoom multiplier. */
        CUSTOM
    }
}
