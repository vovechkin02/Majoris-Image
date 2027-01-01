#ifndef IMAGE_WORKER_DECODE_PRIVATE_H
#define IMAGE_WORKER_DECODE_PRIVATE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#define IMAGE_LINKAGE extern "C"
#else
#define IMAGE_LINKAGE
#endif

#define MAX_ENCODED_BYTES (32U * 1024U * 1024U)
#define MAX_PIXELS (16U * 1024U * 1024U)
#define MAX_INPUT_BYTES (64U * 1024U * 1024U)
#define MAX_LARGE_RASTER_PIXELS (32U * 1024U * 1024U)
#define MAX_SDR8_PIXELS (64U * 1024U * 1024U)
#define MAX_RAW_PIXELS (32U * 1024U * 1024U)
#define MAX_DIMENSION 8192U
#define MAX_IMAGES 4096U
#define MAX_AVIF_BATCH_FRAMES 8U
#define MAX_AVIF_BATCH_BYTES (4U * 1024U * 1024U)
#define DEFAULT_IMAGE UINT32_MAX
#define MAX_FRAME_MS 86400000U
#define MAX_ICC_BYTES (4U * 1024U * 1024U)
#define STATUS_UNSUPPORTED 2
#define STATUS_INVALID 3
#define STATUS_LIMIT 4

/** Private wire format identifiers, matching ImageFormat in Vala. */
enum Format {
    /** PNG container. */
    FORMAT_PNG,
    /** JPEG codestream. */
    FORMAT_JPEG,
    /** TIFF container. */
    FORMAT_TIFF,
    /** WebP RIFF container. */
    FORMAT_WEBP,
    /** GIF image stream. */
    FORMAT_GIF,
    /** Windows bitmap. */
    FORMAT_BMP,
    /** Quite OK Image. */
    FORMAT_QOI,
    /** Truevision Targa. */
    FORMAT_TGA,
    /** JPEG with an HDR gain map. */
    FORMAT_ULTRA_HDR,
    /** AV1 Image File Format. */
    FORMAT_AVIF,
    /** High Efficiency Image File Format. */
    FORMAT_HEIF,
    /** JPEG XL codestream or container. */
    FORMAT_JXL,
    /** OpenEXR linear image. */
    FORMAT_EXR,
    /** Radiance RGBE image. */
    FORMAT_RADIANCE,
    /** Portable float map. */
    FORMAT_PFM,
    /** Portable bitmap. */
    FORMAT_PBM,
    /** Portable graymap. */
    FORMAT_PGM,
    /** Portable pixmap. */
    FORMAT_PPM,
    /** Portable arbitrary map. */
    FORMAT_PAM,
    /** ZSoft Paintbrush bitmap. */
    FORMAT_PCX,
    /** X bitmap. */
    FORMAT_XBM,
    /** X pixmap. */
    FORMAT_XPM,
    /** Wireless bitmap. */
    FORMAT_WBMP,
    /** Farbfeld straight RGBA16. */
    FORMAT_FARBFELD,
    /** DirectDraw Surface texture. */
    FORMAT_DDS,
    /** Khronos texture version 1. */
    FORMAT_KTX,
    /** Khronos texture version 2. */
    FORMAT_KTX2,
    /** Adaptive Scalable Texture Compression. */
    FORMAT_ASTC,
    /** Windows icon container. */
    FORMAT_ICO,
    /** Apple icon container. */
    FORMAT_ICNS,
    /** JPEG 2000 container. */
    FORMAT_JP2,
    /** Raw JPEG 2000 codestream. */
    FORMAT_J2K,
    /** Photoshop composite. */
    FORMAT_PSD,
    /** Photoshop large-document composite. */
    FORMAT_PSB,
    /** Scalable Vector Graphics document. */
    FORMAT_SVG,
    /** Gzip-compressed SVG document. */
    FORMAT_SVGZ,
    /** Camera sensor image developed for viewing. */
    FORMAT_RAW
};

/** One bounded, top-down straight RGBA image. Integer and floating-point samples are native endian. */
typedef struct Image {
    /** Requested zero-based presentation, or DEFAULT_IMAGE for the container default. */
    uint32_t requested;
    /** Nonzero only for an indexed JPEG XL request on an already validated immutable source. */
    uint32_t validated_jxl_count;
    /** Nonzero only for an indexed GIF request on an already validated immutable source. */
    uint32_t validated_gif_count;
    /** Number of selectable presentations, including animation frames. */
    uint32_t count;
    /** Selected zero-based presentation in encoded order. */
    uint32_t selected;
    /** Frame duration in milliseconds; zero denotes independent still images. */
    uint32_t duration;
    /** Total animation plays, zero for infinite repetition. */
    uint32_t plays;
    /** Display-oriented horizontal pixel count. */
    uint32_t width;
    /** Display-oriented vertical pixel count. */
    uint32_t height;
    /** Encoded transparency flag. */
    uint32_t alpha;
    /** Source sample or index depth; packed colors report at least eight bits. */
    uint32_t depth;
    /** Decoded RGBA channel storage depth, independent of encoded precision. */
    uint32_t storage_depth;
    /** Content-detected reader family. */
    enum Format format;
    /** Owned, straight four-channel pixel buffer. */
    unsigned char *pixels;
    /** Explicit SDR source power transfer, or zero for assumed sRGB. */
    double gamma;
    /** HDR source classification, independent of channel precision. */
    uint32_t hdr;
    /** H.273 RGB primaries; zero means default sRGB. */
    uint32_t primaries;
    /** H.273 transfer function; zero means default sRGB. */
    uint32_t transfer;
    /** Mastering maximum luminance, in units of 0.0001 cd/m² (zero unknown). */
    uint32_t mastering_max;
    /** Mastering minimum luminance in the same units. */
    uint32_t mastering_min;
    /** Maximum content light level in the same units. */
    uint32_t max_cll;
    /** Maximum frame-average light level in the same units. */
    uint32_t max_fall;
    /** JPEG XL intensity target in the same units. */
    uint32_t intensity_target;
    /** Full gain-map headroom in thousandths of a stop (zero unknown). */
    uint32_t gain_headroom;
} Image;

/** Resolves a bounded presentation index and records its collection size. */
IMAGE_LINKAGE int select_image(Image *image, uint32_t count, uint32_t default_index);
/** Decodes an APNG frame composited onto its logical canvas. */
IMAGE_LINKAGE int decode_apng(const uint8_t *data, size_t size, Image *image);
/** Checks the shared geometry and pixel count limits. */
IMAGE_LINKAGE int check_dimensions(uint32_t width, uint32_t height);
/** Checks integer still geometry, with the larger allowance explicitly enabled by the reader. */
IMAGE_LINKAGE int check_raster_dimensions(uint32_t width, uint32_t height, int allow_large);
/** Checks camera sensor and developed geometry against the separate RAW budget. */
IMAGE_LINKAGE int check_raw_dimensions(uint32_t width, uint32_t height);
/** Allocates bounded RGBA storage with separate source and storage precision. */
IMAGE_LINKAGE int allocate_image(Image *image, uint32_t width, uint32_t height,
    uint32_t depth, uint32_t storage_depth, uint32_t alpha);
/** Applies a validated EXIF orientation to the complete pixel tuples. */
IMAGE_LINKAGE int orient_image(Image *image, unsigned int orientation);
/** Interprets the bounded first EXIF IFD. */
IMAGE_LINKAGE unsigned int exif_orientation(const unsigned char *data, size_t size);
/** Converts an IEEE binary16 sample without clipping its exponent or sign. */
IMAGE_LINKAGE float half_to_float(uint16_t value);
/** Selects supported RGB color metadata without dropping a declared transfer. */
IMAGE_LINKAGE int set_color(Image *image, unsigned int primaries, unsigned int transfer);
/** Recognizes reference ICC v2 and equivalent v4 sRGB matrix-shaper encodings without transforming integer samples. */
IMAGE_LINKAGE int icc_is_srgb(const void *data, size_t size);
/** Converts embedded ICC samples to extended linear sRGB or HDR BT.2020. */
IMAGE_LINKAGE int apply_icc(Image *image, const void *data, size_t size, unsigned int channels);
/** Identifies named or custom ICC RGB axes for gain-map reconstruction (zero for custom). */
IMAGE_LINKAGE int icc_gain_primaries(const void *data, size_t size, unsigned int *primaries);
/** Resolves named or embedded RGB encoding for HDR and gain-map decoding. */
IMAGE_LINKAGE int resolve_gain_encoding(const void *icc, size_t size,
    unsigned int *primaries, unsigned int *transfer);
/** Converts base samples to floating-point linear RGB in the declared gain application axes. */
IMAGE_LINKAGE int prepare_gain_linear(Image *base, unsigned int primaries, unsigned int transfer,
    const void *icc, size_t icc_size, unsigned int application, const void *application_icc, size_t application_size);
/** Converts reconstructed samples to extended linear BT.2020. */
IMAGE_LINKAGE int finish_gain_linear(Image *image, unsigned int application, const void *icc, size_t size);
/** Converts calibrated chromaticities and a power transfer to extended linear sRGB. */
IMAGE_LINKAGE int apply_chromaticities(Image *image, const double xy[8], double gamma);
/** Converts calibrated RGB with per-channel power curves or bounded TIFF transfer tables. */
IMAGE_LINKAGE int apply_calibrated_rgb(Image *image, const double xy[8], const double gamma[3],
    const uint16_t *const tables[3], unsigned int entries);
/** Decodes a portable float map. */
IMAGE_LINKAGE int decode_pfm(const unsigned char *data, size_t size, Image *image);
/** Decodes a Radiance RGBE image. */
IMAGE_LINKAGE int decode_radiance(const unsigned char *data, size_t size, Image *image);
/** Decodes one static AVIF image. */
IMAGE_LINKAGE int decode_avif(const unsigned char *data, size_t size, Image *image);
/** Decodes a bounded adjacent SDR8 AVIF window using one codec instance. */
IMAGE_LINKAGE int decode_avif_batch(const unsigned char *data, size_t size,
    Image *images, uint32_t frames);
/** Reads the documented legacy Apple gain-map headroom from HEIF Exif. */
IMAGE_LINKAGE int apple_gain_headroom(const unsigned char *data, size_t size, double *headroom);
/** Reconstructs a legacy Apple gain map from a bounded monochrome plane. */
IMAGE_LINKAGE int apply_apple_gain(Image *image, const uint8_t *map, size_t stride,
    uint32_t width, uint32_t height, double stops);
/** Borrowed opaque libheif image handle used only by private codec integration. */
struct heif_image_handle;
/** Decodes the qualified legacy Apple auxiliary gain-map representation. */
IMAGE_LINKAGE int decode_apple_gain(const struct heif_image_handle *base,
    const struct heif_image_handle *gain, Image *image);
/** Resolves a tone-map item's alternate RGB axes from its associated color property. */
IMAGE_LINKAGE int heif_gain_color(const uint8_t *data, size_t size, uint32_t item,
    unsigned int *primaries, const uint8_t **icc, size_t *icc_size);
/** Decodes PBM, PGM, PPM or PAM by its magic. */
IMAGE_LINKAGE int decode_pnm(const uint8_t *data, size_t size, Image *image);
/** Decodes PCX indexed and planar scanlines. */
IMAGE_LINKAGE int decode_pcx(const uint8_t *data, size_t size, Image *image);
/** Decodes X10/X11 bitmap arrays. */
IMAGE_LINKAGE int decode_xbm(const uint8_t *data, size_t size, Image *image);
/** Decodes XPM indexed visual data. */
IMAGE_LINKAGE int decode_xpm(const uint8_t *data, size_t size, Image *image);
/** Detects a complete type-zero WBMP raster. */
IMAGE_LINKAGE int is_wbmp(const uint8_t *data, size_t size);
/** Decodes type-zero WBMP. */
IMAGE_LINKAGE int decode_wbmp(const uint8_t *data, size_t size, Image *image);
/** Decodes Farbfeld RGBA16. */
IMAGE_LINKAGE int decode_farbfeld(const uint8_t *data, size_t size, Image *image);
/** Detects XBM/XPM text signatures, or returns minus one. */
IMAGE_LINKAGE int legacy_text_format(const uint8_t *data, size_t size);
/** Decodes one static HEIF image. */
IMAGE_LINKAGE int decode_heif(const unsigned char *data, size_t size, Image *image);
/** Decodes one static JPEG XL image. */
IMAGE_LINKAGE int decode_jxl(const unsigned char *data, size_t size, Image *image);
/** Decodes an ordinary single-part OpenEXR image. */
IMAGE_LINKAGE int decode_exr(const unsigned char *data, size_t size, Image *image);
/** Detects an Ultra HDR gain-map JPEG using the codec library. */
IMAGE_LINKAGE int is_ultra_hdr(const unsigned char *data, size_t size);
/** Reconstructs a gain-map JPEG to unclipped linear RGB. */
IMAGE_LINKAGE int decode_ultra_hdr(const unsigned char *data, size_t size, Image *image);
/** Identifies an AVIF-compatible ISO BMFF image brand. */
IMAGE_LINKAGE int is_avif(const unsigned char *data, size_t size);
/** Identifies a HEIF-compatible ISO BMFF image brand. */
IMAGE_LINKAGE int is_heif(const unsigned char *data, size_t size);
/** Decodes a PNG payload, including icon-contained representations. */
IMAGE_LINKAGE int decode_png(const uint8_t *data, size_t size, Image *image);
/** Decodes a BMP payload, including validated icon DIB adaptations. */
IMAGE_LINKAGE int decode_bmp(const uint8_t *data, size_t size, Image *image);
/** Decodes the default DDS surface. */
IMAGE_LINKAGE int decode_dds(const uint8_t *data, size_t size, Image *image);
/** Decodes the default KTX1 surface. */
IMAGE_LINKAGE int decode_ktx(const uint8_t *data, size_t size, Image *image);
/** Decodes the default KTX2 surface. */
IMAGE_LINKAGE int decode_ktx2(const uint8_t *data, size_t size, Image *image);
/** Decodes a raw ASTC surface. */
IMAGE_LINKAGE int decode_astc(const uint8_t *data, size_t size, Image *image);
/** Decodes the default ICO representation. */
IMAGE_LINKAGE int decode_ico(const uint8_t *data, size_t size, Image *image);
/** Decodes the default ICNS representation. */
IMAGE_LINKAGE int decode_icns(const uint8_t *data, size_t size, Image *image);
/** Adapts complex BC blocks to the common pixel contract. */
IMAGE_LINKAGE int decode_extended_bc(const uint8_t *data, uint32_t width, uint32_t height,
    uint32_t format, Image *image);
/** Decodes ETC2 and EAC surfaces through the bounded upstream CPU block decoder. */
IMAGE_LINKAGE int decode_etc_surface(const uint8_t *data, uint32_t width, uint32_t height,
    uint32_t format, Image *image);
/** Inferred ASTC profiles distinguish raw sRGB from linear KTX1 storage. */
typedef enum AstcInference {
    /** Infer HDR, using linear LDR when no HDR block occurs. */
    ASTC_PROFILE_INFER_LINEAR = -2,
    /** Infer HDR, using sRGB LDR when no HDR block occurs. */
    ASTC_PROFILE_INFER_SRGB = -1
} AstcInference;
/** Adapts ASTC blocks with a specified profile or raw-block profile inference. */
IMAGE_LINKAGE int decode_astc_surface(const uint8_t *data, size_t size, uint32_t width,
    uint32_t height, unsigned int block_x, unsigned int block_y, int profile, Image *image);
/** Adapts qualified KTX2 Basis transcoding to the common pixel contract. */
IMAGE_LINKAGE int decode_basis_ktx2(const uint8_t *data, size_t size, uint32_t level,
    uint32_t slice, Image *image);
/** Decodes a bounded grayscale/RGB JP2 representation embedded in ICNS. */
IMAGE_LINKAGE int decode_icon_jp2(const uint8_t *data, size_t size, Image *image);
/** Decodes standalone JP2/J2K or a bounded embedded icon. */
IMAGE_LINKAGE int decode_jp2(const uint8_t *data, size_t size, Image *image, int codestream, int icon);
/** Decodes only a stored Photoshop composite. */
IMAGE_LINKAGE int decode_psd(const uint8_t *data, size_t size, Image *image);
/** Renders SVG/SVGZ at intrinsic viewport and optional bounded sampling resolution. */
IMAGE_LINKAGE int decode_svg(const uint8_t *data, size_t size, Image *image, int compressed,
                            uint32_t render_width, uint32_t render_height);
/** Identifies and develops a bounded camera sensor image via LibRaw. */
IMAGE_LINKAGE int decode_raw(const uint8_t *data, size_t size, Image *image);
#endif
