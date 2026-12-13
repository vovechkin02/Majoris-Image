#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <zlib.h>
#include <zstd.h>

#ifdef __cplusplus
extern "C" {
#endif
/** Removes the outer KTX2 compressor suffix from a bounded exact selector. */
unsigned image_texture_split_supercompression(const char *selector, char base[64]);
/** Inflates one exact level boundary; release the selected surface with g_free(). */
uint8_t *image_texture_read_compressed_surface(FILE *file, unsigned scheme, size_t encoded,
    size_t stored, unsigned surfaces, unsigned page);
/** Applies a lossless outer stream independently to every canonical KTX2 level. */
bool image_texture_supercompress_file(const char *path, unsigned scheme);
/** Decodes a supported 2D texture into owned top-down RGBA8; release with g_free(). */
uint8_t *image_texture_read(const char *path, const char *format, uint32_t *width,
                            uint32_t *height);
/** Writes a single top-down RGBA8 texture using the specified container. */
bool image_texture_write(const char *path, const char *format, uint32_t width,
                         uint32_t height, const uint8_t *pixels);
/** Decodes an LDR ASTC surface using its validated block dimensions. */
bool image_texture_astc_decode(uint32_t width, uint32_t height, unsigned block_x,
                               unsigned block_y, const uint8_t *blocks, size_t size,
                               uint8_t *pixels);
/** Encodes an LDR ASTC surface using a 4 by 4 block footprint. */
bool image_texture_astc_encode(uint32_t width, uint32_t height, const uint8_t *pixels,
                               uint8_t *blocks, size_t size);
/** Holds one streaming KTX2 zlib level; the caller owns the output file. */
typedef struct {
    z_stream stream;
    size_t layer_size;
    uint32_t count, written;
    bool active;
} ImageTextureZlibWriter;

/** Starts a bounded compressed level for one or more equal-size RGBA8 layers. */
bool image_texture_zlib_begin(ImageTextureZlibWriter *writer, FILE *file, uint32_t width,
                              uint32_t height, uint32_t count);
/** Writes exactly one RGBA8 layer to the active compressed level. */
bool image_texture_zlib_append(ImageTextureZlibWriter *writer, FILE *file,
                               const uint8_t *pixels, size_t size);
/** Finalizes a complete level, updates its header, and releases compression resources. */
bool image_texture_zlib_finish(ImageTextureZlibWriter *writer, FILE *file, bool valid);
/** Owns one bounded Zstandard compressor; the caller owns the output file. */
typedef struct {
    ZSTD_CCtx *context;
    size_t layer_size;
    uint32_t count;
    uint32_t written;
    size_t encoded_size;
} ImageTextureZstdWriter;

/** Starts a checksummed KTX2 Zstandard level with a declared decoded size. */
bool image_texture_zstd_begin(ImageTextureZstdWriter *writer, FILE *file, uint32_t width,
                              uint32_t height, uint32_t count);
/** Streams exactly one complete RGBA8 layer into the active Zstandard frame. */
bool image_texture_zstd_append(ImageTextureZstdWriter *writer, FILE *file,
                               const uint8_t *pixels, size_t size);
/** Releases the compressor and publishes the level index only for a complete frame. */
bool image_texture_zstd_finish(ImageTextureZstdWriter *writer, FILE *file, bool valid);
/** Detects native DX10 DDS layouts and supported single-surface representations. */
bool image_texture_is_dds_array(const char *path);
/** Reads the selected texture layer and reports the count; release samples with g_free(). */
uint8_t *image_texture_read_page(const char *path, const char *format, unsigned page,
                                 uint32_t *width, uint32_t *height, uint32_t *count);
#ifdef __cplusplus
}
#endif
