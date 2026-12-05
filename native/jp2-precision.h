#pragma once
#include <stdbool.h>
#include <stdint.h>

/** Writes bounded, reversible RGB/gray JPEG 2000 samples at the selected precision. */
bool image_jp2_write_samples(const char *path, uint32_t width, uint32_t height,
                             unsigned bands, unsigned input_depth, const void *pixels,
                             unsigned depth, const char *layout, bool raw);

/** Encodes opaque RGB or gray with irreversible quality, or reversible samples. */
bool image_jp2_write_samples_quality(const char *path, uint32_t width, uint32_t height,
                                     unsigned bands, unsigned input_depth, const void *pixels,
                                     unsigned depth, const char *layout, bool raw, bool lossless,
                                     unsigned quality);
