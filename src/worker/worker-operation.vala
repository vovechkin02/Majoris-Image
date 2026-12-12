namespace ImageKit {
    /** Private worker operation identities; external version 1 tokens remain unchanged. */
    [CCode (has_type_id = false)]
    internal enum WorkerOperation {
        /** An unrecognized wire token. */
        UNKNOWN,
        /** The codecs worker operation. */
        CODECS,
        /** Probes source color interpretation. */
        COLOR_PROBE,
        /** Captures compatible metadata for a fallback still. */
        CAPTURE_EDITABLE_METADATA,
        /** The decode worker operation. */
        DECODE,
        /** The encoders worker operation. */
        ENCODERS,
        /** The export worker operation. */
        EXPORT,
        /** The export-animation worker operation. */
        EXPORT_ANIMATION,
        /** The export-apng-range worker operation. */
        EXPORT_APNG_RANGE,
        /** The export-buffer worker operation. */
        EXPORT_BUFFER,
        /** Encodes canonical editable pixels with private retained metadata. */
        EXPORT_EDITABLE,
        /** The export-sequence-frame worker operation. */
        EXPORT_SEQUENCE_FRAME,
        /** The export-staged worker operation. */
        EXPORT_STAGED,
        /** The frame-timing worker operation. */
        FRAME_TIMING,
        /** The frame-timing-heif worker operation. */
        FRAME_TIMING_HEIF,
        /** Exact original raster import in bounded canonical strips. */
        IMPORT_RASTER,
        /** The probe worker operation. */
        PROBE,
        /** The render-buffer worker operation. */
        RENDER_BUFFER,
        /** The thumbnail worker operation. */
        THUMBNAIL,
        /** The tile worker operation. */
        TILE;

        /** Maps a versioned operation token to its internal identity. */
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
                case "export-animation":
                    return EXPORT_ANIMATION;
                case "export-apng-range":
                    return EXPORT_APNG_RANGE;
                case "export-buffer":
                    return EXPORT_BUFFER;
                case "export-editable":
                    return EXPORT_EDITABLE;
                case "export-sequence-frame":
                    return EXPORT_SEQUENCE_FRAME;
                case "export-staged":
                    return EXPORT_STAGED;
                case "frame-timing":
                    return FRAME_TIMING;
                case "frame-timing-heif":
                    return FRAME_TIMING_HEIF;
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


#if !WORKER_PROCESS
        /** Identifies source operations that can apply an ICC.2 environment. */
        internal bool supports_icc_source () {
            return this == DECODE || this == TILE || this == IMPORT_RASTER || this == EXPORT ||
                this == EXPORT_SEQUENCE_FRAME || this == PROBE;
        }
#endif

        /** Identifies operations that can produce an independently encoded still. */
        internal bool supports_still_export () {
            return this == EXPORT || this == EXPORT_BUFFER || this == EXPORT_STAGED ||
                this == EXPORT_EDITABLE;
        }

        /** Identifies operations whose errors use the export failure category. */
        internal bool is_export () {
            switch (this) {
                case EXPORT:
                case EXPORT_BUFFER:
                case EXPORT_EDITABLE:
                case EXPORT_ANIMATION:
                case EXPORT_STAGED:
                case EXPORT_SEQUENCE_FRAME:
                case EXPORT_APNG_RANGE:
                    return true;
                default:
                    return false;
            }
        }
    }
}
