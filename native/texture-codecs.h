#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif
/** Decodes a single supported 2D texture into owned, top-down RGBA8 samples. */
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
/** Detects the supported DX10 sRGB DDS array profile. */
bool image_texture_is_dds_array(const char *path);
/** Writes an array header for subsequent top-down RGBA8 layer data. */
bool image_texture_write_array_header(FILE *file, const char *format, uint32_t width,
                                      uint32_t height, uint32_t count);
/** Reads the selected texture layer and reports the layer count. */
uint8_t *image_texture_read_page(const char *path, const char *format, unsigned page,
                                 uint32_t *width, uint32_t *height, uint32_t *count);
#ifdef __cplusplus
}
#endif
