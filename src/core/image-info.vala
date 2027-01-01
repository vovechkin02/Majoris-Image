[CCode (gir_namespace = "MajorisImage", gir_version = "0.1")]
namespace Majoris {
    // Preserve the nested Vala API and flat GIR namespace; C names use the type alone.
    [CCode (cprefix = "", lower_case_cprefix = "")]
    [GIR (name = "")]
    namespace Image {
        /** Identifies an implemented raster reader family. */
        public enum ImageFormat {
            /** Portable Network Graphics. */
            PNG,
            /** Joint Photographic Experts Group. */
            JPEG,
            /** Tagged Image File Format. */
            TIFF,
            /** WebP raster image. */
            WEBP,
            /** Graphics Interchange Format. */
            GIF,
            /** Bitmap image. */
            BMP,
            /** Quite OK Image. */
            QOI,
            /** Truevision Targa. */
            TGA,
            /** JPEG with an HDR gain map. */
            ULTRA_HDR,
            /** AV1 Image File Format. */
            AVIF,
            /** High Efficiency Image File Format. */
            HEIF,
            /** JPEG XL codestream or container. */
            JXL,
            /** OpenEXR image. */
            EXR,
            /** Radiance RGBE image. */
            RADIANCE,
            /** Portable float map. */
            PFM,
            /** Portable bitmap. */
            PBM,
            /** Portable graymap. */
            PGM,
            /** Portable pixmap. */
            PPM,
            /** Portable arbitrary map. */
            PAM,
            /** ZSoft Paintbrush bitmap. */
            PCX,
            /** X bitmap. */
            XBM,
            /** X pixmap. */
            XPM,
            /** Wireless bitmap. */
            WBMP,
            /** Farbfeld image. */
            FARBFELD,
            /** DirectDraw Surface. */
            DDS,
            /** Khronos texture version 1. */
            KTX,
            /** Khronos texture version 2. */
            KTX2,
            /** Adaptive Scalable Texture Compression. */
            ASTC,
            /** Windows icon container. */
            ICO,
            /** Apple icon container. */
            ICNS,
            /** JPEG 2000 container. */
            JP2,
            /** Raw JPEG 2000 codestream. */
            J2K,
            /** Photoshop stored composite. */
            PSD,
            /** Photoshop large-document composite. */
            PSB,
            /** Scalable Vector Graphics. */
            SVG,
            /** Gzip-compressed Scalable Vector Graphics. */
            SVGZ,
            /** Camera RAW developed for viewing. */
            RAW
        }

        /** Describes the current request and presentation state. */
        public enum LoadState {
            /** No content or active request. */
            EMPTY,
            /** The current image request is in progress. */
            LOADING,
            /** A validated image is available for rendering. */
            READY,
            /** The most recent request failed and no image is displayed. */
            FAILED
        }

        /** Classifies library-specific failures; GIO errors and cancellation retain their domains. */
        public errordomain ImageError {
            /** The content or representation has no qualified reader yet. */
            UNSUPPORTED,
            /** The encoded input or decoded response is invalid. */
            INVALID_DATA,
            /** A documented input or decoded resource limit was exceeded. */
            RESOURCE_LIMIT,
            /** Isolated decoding could not start or the worker failed unexpectedly. */
            DECODER_FAILED,
            /** The request exceeded its wall-clock deadline. */
            TIMED_OUT
        }

        /** Immutable presentation-relevant metadata for the current decoded image. */
        public sealed class ImageInfo : Object {
            /** Content-detected format, not a filename extension. */
            public ImageFormat format { get; private set; }
            /** Decoded horizontal pixel count. */
            public int width { get; private set; }
            /** Decoded vertical pixel count. */
            public int height { get; private set; }
            /** Source sample/index precision; packed BMP colors report at least eight bits. */
            public int bit_depth { get; private set; }
            /** Whether the source contains alpha or a transparency representation. */
            public bool has_alpha { get; private set; }
            /** Whether source metadata or a scene-linear HDR representation identifies HDR. */
            public bool is_hdr { get; private set; }

            /** Number of independently selectable presentations or coalesced animation frames. */
            public int image_count { get; private set; }
            /** Zero-based index of the current presentation in encoded order. */
            public int image_index { get; private set; }
            /** Duration of the current frame in milliseconds; zero for an independent still. */
            public uint frame_duration_ms { get; private set; }
            /** Total animation plays; zero means infinite, one means no repetition. */
            public uint play_count { get; private set; }
            /** Whether the collection has timed image frames rather than independent stills. */
            public bool is_animated {
                get { return image_count > 1 && frame_duration_ms != 0; }
            }

            /** Creates metadata only after validating the isolated response. */
            internal ImageInfo (ImageFormat format, int width, int height, int bit_depth,
                                bool has_alpha, bool is_hdr, int image_count, int image_index,
                                uint frame_duration_ms, uint play_count) {
                this.format = format;
                this.width = width;
                this.height = height;
                this.bit_depth = bit_depth;
                this.has_alpha = has_alpha;
                this.is_hdr = is_hdr;
                this.image_count = image_count;
                this.image_index = image_index;
                this.frame_duration_ms = frame_duration_ms;
                this.play_count = play_count;
            }
        }
    }
}
