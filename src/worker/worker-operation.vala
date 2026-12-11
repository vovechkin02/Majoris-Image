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
        /** The export-jxl-pair worker operation. */
        EXPORT_JXL_PAIR,
        /** The export-media-frame worker operation. */
        EXPORT_MEDIA_FRAME,
        /** The export-media-source worker operation. */
        EXPORT_MEDIA_SOURCE,
        /** The export-png-pair worker operation. */
        EXPORT_PNG_PAIR,
        /** The export-sequence-frame worker operation. */
        EXPORT_SEQUENCE_FRAME,
        /** The export-staged worker operation. */
        EXPORT_STAGED,
        /** The export-ultra-pair worker operation. */
        EXPORT_ULTRA_PAIR,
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
        /** The render-media-frame worker operation. */
        RENDER_MEDIA_FRAME,
        /** The render-media-source worker operation. */
        RENDER_MEDIA_SOURCE,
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
                case "export-jxl-pair":
                    return EXPORT_JXL_PAIR;
                case "export-media-frame":
                    return EXPORT_MEDIA_FRAME;
                case "export-media-source":
                    return EXPORT_MEDIA_SOURCE;
                case "export-png-pair":
                    return EXPORT_PNG_PAIR;
                case "export-sequence-frame":
                    return EXPORT_SEQUENCE_FRAME;
                case "export-staged":
                    return EXPORT_STAGED;
                case "export-ultra-pair":
                    return EXPORT_ULTRA_PAIR;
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
                case "render-media-frame":
                    return RENDER_MEDIA_FRAME;
                case "render-media-source":
                    return RENDER_MEDIA_SOURCE;
                case "thumbnail":
                    return THUMBNAIL;
                case "tile":
                    return TILE;
                default:
                    return UNKNOWN;
            }
        }

        /** Rejects retired independent HDR rendition authoring operations. */
        internal bool is_retired_pair () {
            return this == EXPORT_JXL_PAIR || this == EXPORT_PNG_PAIR || this == EXPORT_ULTRA_PAIR;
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
                this == EXPORT_MEDIA_FRAME || this == EXPORT_MEDIA_SOURCE || this == EXPORT_EDITABLE;
        }

        /** Identifies exports supporting the existing JPEG XL tone metadata contract. */
        internal bool supports_jxl_tone () {
            return supports_still_export () || this == EXPORT_ANIMATION;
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
                case EXPORT_MEDIA_FRAME:
                case EXPORT_MEDIA_SOURCE:
                case EXPORT_APNG_RANGE:
                case EXPORT_JXL_PAIR:
                case EXPORT_PNG_PAIR:
                case EXPORT_ULTRA_PAIR:
                    return true;
                default:
                    return false;
            }
        }
    }
}
