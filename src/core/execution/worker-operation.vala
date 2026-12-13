namespace ImageKit {
    /** Private worker operation identities shared by Core and the worker. */
    [CCode (has_type_id = false)]
    internal enum WorkerOperation {
        /** An unrecognized wire token. */
        UNKNOWN,
        /** Installed decoder facts. */
        CODECS,
        /** Source color interpretation. */
        COLOR_PROBE,
        /** Bounded metadata snapshot for editable pixels. */
        CAPTURE_EDITABLE_METADATA,
        /** Decoded image and preview. */
        DECODE,
        /** Installed encoder facts. */
        ENCODERS,
        /** Still or complete-document conversion. */
        EXPORT,
        /** Container-only frame timing. */
        FRAME_TIMING,
        /** Exact original raster import. */
        IMPORT_RASTER,
        /** Source image information. */
        PROBE,
        /** Presentation of transported pixels. */
        RENDER_BUFFER,
        /** Thumbnail generation. */
        THUMBNAIL,
        /** Source region rendering. */
        TILE;

#if WORKER_PROCESS || WORKER_OPERATION_TEST
        /** Maps a current operation token to its internal identity. */
        internal static WorkerOperation parse (string token) {
            switch (token) {
                case "codecs":
                    return CODECS;
                case "colour-probe":
                    return COLOR_PROBE;
                case "capture-editable-metadata":
                    return CAPTURE_EDITABLE_METADATA;
                case "decode":
                    return DECODE;
                case "encoders":
                    return ENCODERS;
                case "export":
                    return EXPORT;
                case "frame-timing":
                    return FRAME_TIMING;
                case "import-raster":
                    return IMPORT_RASTER;
                case "probe":
                    return PROBE;
                case "render-buffer":
                    return RENDER_BUFFER;
                case "thumbnail":
                    return THUMBNAIL;
                case "tile":
                    return TILE;
                default:
                    return UNKNOWN;
            }
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_OPERATION_TEST
        /** Encodes a typed operation for the private process command line. */
        internal string token () {
            switch (this) {
                case CODECS:
                    return "codecs";
                case COLOR_PROBE:
                    return "colour-probe";
                case CAPTURE_EDITABLE_METADATA:
                    return "capture-editable-metadata";
                case DECODE:
                    return "decode";
                case ENCODERS:
                    return "encoders";
                case EXPORT:
                    return "export";
                case FRAME_TIMING:
                    return "frame-timing";
                case IMPORT_RASTER:
                    return "import-raster";
                case PROBE:
                    return "probe";
                case RENDER_BUFFER:
                    return "render-buffer";
                case THUMBNAIL:
                    return "thumbnail";
                case TILE:
                    return "tile";
                default:
                    return "";
            }
        }
#endif

        /** Identifies operations whose errors use the export failure category. */
        internal bool is_export () {
            return this == EXPORT;
        }
    }
}
