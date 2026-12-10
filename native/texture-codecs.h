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
/** Resolves the payload codec and compressor of an exact supercompressed BC selector. */
bool image_texture_supercompressed_bc(const char *format, char payload[24], bool *zstd);
/** Packs one BC surface into owned bytes; release with g_free(). */
uint8_t *image_texture_pack_bc_layer(uint32_t width, uint32_t height, const uint8_t *rgba,
                                     const char *format, size_t *size);
/** Decodes a supported 2D texture into owned top-down RGBA8; release with g_free(). */
uint8_t *image_texture_read(const char *path, const char *format, uint32_t *width,
                            uint32_t *height);
/** Writes verified BC1/BC2/BC3 block payload bytes after the DDS or KTX header. */
bool image_raster_write_dds_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format);
/** Writes a supported block payload using the matching encoder. */
bool image_texture_write_bc_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format);
/** Writes a single top-down RGBA8 texture using the specified container. */
bool image_texture_write(const char *path, const char *format, uint32_t width,
                         uint32_t height, const uint8_t *pixels);
/** Writes a generated RGBA8 or BC mip chain; data channels use normalized area filtering. */
bool image_texture_generate_mipmaps(const char *path, const char *format, uint32_t width,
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
/** Starts a bounded level of explicit BC blocks, or RGBA8 when format is null. */
bool image_texture_zlib_begin_format(ImageTextureZlibWriter *writer, FILE *file, uint32_t width,
                                     uint32_t height, uint32_t count, const char *format);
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
/** Starts a bounded level of explicit BC blocks, or RGBA8 when format is null. */
bool image_texture_zstd_begin_format(ImageTextureZstdWriter *writer, FILE *file, uint32_t width,
                                     uint32_t height, uint32_t count, const char *format);
/** Streams exactly one complete RGBA8 layer into the active Zstandard frame. */
bool image_texture_zstd_append(ImageTextureZstdWriter *writer, FILE *file,
                               const uint8_t *pixels, size_t size);
/** Releases the compressor and publishes the level index only for a complete frame. */
bool image_texture_zstd_finish(ImageTextureZstdWriter *writer, FILE *file, bool valid);
/** Detects native DX10 DDS layouts and supported single-surface representations. */
bool image_texture_is_dds_array(const char *path);
/** Writes bounded array/face/level geometry, with level-first payload offsets. */
bool image_texture_write_layered_header(FILE *file, const char *format, uint32_t width,
                                        uint32_t height, uint32_t layers, uint32_t faces,
                                        uint32_t levels, long offsets[128]);
/** Writes the exact RGBA8 or BC surface layout, returning level-first payload offsets. */
bool image_texture_write_surface_header(FILE *file, const char *format, uint32_t width,
                                         uint32_t height, uint32_t faces, uint32_t levels,
                                         long offsets[128]);
/** Writes a bounded RGBA8 cubemap or mip chain and returns the page payload offsets. */
bool image_texture_write_layout_header(FILE *file, const char *format, uint32_t width,
                                       uint32_t height, uint32_t count, bool cube,
                                       long offsets[128]);
/** Writes an array header for subsequent top-down RGBA8 layer data. */
bool image_texture_write_array_header(FILE *file, const char *format, uint32_t width,
                                      uint32_t height, uint32_t count);
/** Reads the selected texture layer and reports the count; release samples with g_free(). */
uint8_t *image_texture_read_page(const char *path, const char *format, unsigned page,
                                 uint32_t *width, uint32_t *height, uint32_t *count);
#ifdef __cplusplus
}
#endif
