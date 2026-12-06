#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Identifies the explicit floating-point and BPTC sample representations. */
typedef enum {
    IMAGE_TEXTURE_UNRECOGNIZED,
    IMAGE_TEXTURE_RGBA16F,
    IMAGE_TEXTURE_RGBA32F,
    IMAGE_TEXTURE_BC6H_UFLOAT,
    IMAGE_TEXTURE_BC6H_SFLOAT,
    IMAGE_TEXTURE_BC7_SRGB,
    IMAGE_TEXTURE_ASTC_HDR_4X4,
    IMAGE_TEXTURE_ASTC_HDR_5X4,
    IMAGE_TEXTURE_ASTC_HDR_5X5,
    IMAGE_TEXTURE_ASTC_HDR_6X5,
    IMAGE_TEXTURE_ASTC_HDR_6X6,
    IMAGE_TEXTURE_ASTC_HDR_8X5,
    IMAGE_TEXTURE_ASTC_HDR_8X6,
    IMAGE_TEXTURE_ASTC_HDR_8X8,
    IMAGE_TEXTURE_ASTC_HDR_10X5,
    IMAGE_TEXTURE_ASTC_HDR_10X6,
    IMAGE_TEXTURE_ASTC_HDR_10X8,
    IMAGE_TEXTURE_ASTC_HDR_10X10,
    IMAGE_TEXTURE_ASTC_HDR_12X10,
    IMAGE_TEXTURE_ASTC_HDR_12X12,
    IMAGE_TEXTURE_ASTC_SRGB_4X4,
    IMAGE_TEXTURE_ASTC_SRGB_5X4,
    IMAGE_TEXTURE_ASTC_SRGB_5X5,
    IMAGE_TEXTURE_ASTC_SRGB_6X5,
    IMAGE_TEXTURE_ASTC_SRGB_6X6,
    IMAGE_TEXTURE_ASTC_SRGB_8X5,
    IMAGE_TEXTURE_ASTC_SRGB_8X6,
    IMAGE_TEXTURE_ASTC_SRGB_8X8,
    IMAGE_TEXTURE_ASTC_SRGB_10X5,
    IMAGE_TEXTURE_ASTC_SRGB_10X6,
    IMAGE_TEXTURE_ASTC_SRGB_10X8,
    IMAGE_TEXTURE_ASTC_SRGB_10X10,
    IMAGE_TEXTURE_ASTC_SRGB_12X10,
    IMAGE_TEXTURE_ASTC_SRGB_12X12,
    IMAGE_TEXTURE_ASTC_LINEAR_4X4,
    IMAGE_TEXTURE_ASTC_LINEAR_5X4,
    IMAGE_TEXTURE_ASTC_LINEAR_5X5,
    IMAGE_TEXTURE_ASTC_LINEAR_6X5,
    IMAGE_TEXTURE_ASTC_LINEAR_6X6,
    IMAGE_TEXTURE_ASTC_LINEAR_8X5,
    IMAGE_TEXTURE_ASTC_LINEAR_8X6,
    IMAGE_TEXTURE_ASTC_LINEAR_8X8,
    IMAGE_TEXTURE_ASTC_LINEAR_10X5,
    IMAGE_TEXTURE_ASTC_LINEAR_10X6,
    IMAGE_TEXTURE_ASTC_LINEAR_10X8,
    IMAGE_TEXTURE_ASTC_LINEAR_10X10,
    IMAGE_TEXTURE_ASTC_LINEAR_12X10,
    IMAGE_TEXTURE_ASTC_LINEAR_12X12,
    IMAGE_TEXTURE_BC6H_UFLOAT_BALANCED,
    IMAGE_TEXTURE_BC6H_SFLOAT_BALANCED,
    IMAGE_TEXTURE_BC7_BALANCED,
    IMAGE_TEXTURE_BC7_LINEAR,
    IMAGE_TEXTURE_BC7_LINEAR_BALANCED,
} ImageAdvancedTextureFormat;

/** Resolves an explicit public compression/precision selector to its native representation. */
ImageAdvancedTextureFormat image_advanced_texture_selector(const char *family, int depth,
                                                           const char *compression);
/** Checks whether a representation is the normalized SDR BC7 profile. */
bool image_advanced_texture_is_sdr(ImageAdvancedTextureFormat format);
/** Distinguishes transfer-encoded SDR profiles from linear SDR texture storage. */
bool image_advanced_texture_is_linear_sdr(ImageAdvancedTextureFormat format);
/** Decodes ASTC with explicit LDR sRGB (0), LDR linear (1), or HDR (2) interpretation. */
bool image_texture_astc_decode_profile(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const uint8_t *blocks, size_t size, unsigned profile, float *pixels);
/** Encodes ASTC with explicit LDR sRGB, LDR linear, or HDR interpretation. */
bool image_texture_astc_encode_profile(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const float *pixels, uint8_t *blocks, size_t size, unsigned profile);
/** Reports whether a validated raw block stream includes any HDR blocks. */
bool image_texture_astc_has_hdr(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const uint8_t *blocks, size_t size, bool *hdr);
/** Decodes explicit HDR ASTC blocks using float32 straight RGBA transport. */
bool image_texture_astc_hdr_decode(uint32_t width, uint32_t height, unsigned block_x,
                                   unsigned block_y, const uint8_t *blocks, size_t size,
                                   float *pixels);
/** Encodes bounded HDR ASTC RGBA blocks using the required library. */
bool image_texture_astc_hdr_encode(uint32_t width, uint32_t height, unsigned block_x,
                                   unsigned block_y, const float *pixels, uint8_t *blocks,
                                   size_t size);
/** Reads a known advanced texture format identifier without decoding its payload. */
ImageAdvancedTextureFormat image_advanced_texture_format(const char *path, const char *family);
/** Reads one bounded surface in level, layer, face order as straight RGBA float samples. */
float *image_advanced_texture_read(const char *path, const char *family, unsigned page,
                                  uint32_t *width, uint32_t *height, uint32_t *count,
                                  ImageAdvancedTextureFormat *format);
/** Writes one explicitly described 2D surface from normalized straight RGB or RGBA samples. */
bool image_advanced_texture_write(const char *path, const char *family,
                                  ImageAdvancedTextureFormat format, uint32_t width,
                                  uint32_t height, unsigned bands, const float *samples);
/** Writes a still or complete generated mip chain in the selected advanced representation. */
bool image_advanced_texture_write_levels(const char *path, const char *family,
    ImageAdvancedTextureFormat format, uint32_t width, uint32_t height, unsigned bands,
    const float *samples, bool generate);
/** Checks whether the exact advanced texture collection selector is implemented. */
bool image_advanced_collection_available(const char *id);
/** Assembles bounded preencoded advanced surfaces without a second quantization pass. */
bool image_advanced_collection_write(const char *source, const char *target, const char *id,
                                     int depth, int transfer, bool lossless);
/** Encodes one finite binary32 value to binary16, rejecting overflow and nonfinite values. */
bool image_texture_float_to_half(float value, uint16_t *encoded);
/** Expands an IEEE binary16 value to binary32. */
float image_texture_half_to_float(uint16_t value);

#ifdef __cplusplus
}
#endif
