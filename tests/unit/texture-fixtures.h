#pragma once
#include "texture-codecs.h"

/** Writes a supported block payload using the matching encoder. */
bool image_texture_write_bc_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format);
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
/** Writes verified BC1/BC2/BC3 block payload bytes after the DDS or KTX header. */
bool image_raster_write_dds_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format);
/** Constructs a legacy BC fixture or delegates ordinary raster writing. */
bool fixture_texture_write(const char *path, const char *format, uint32_t width,
                           uint32_t height, const uint8_t *pixels);
