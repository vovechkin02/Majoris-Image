#pragma once
#include <stdbool.h>
#include <stdint.h>

/** Writes explicit unsigned SDR or float32 linear RGB/RGBA and neutral-gray TIFF layouts. */
bool image_tiff_write_layout(const char *path, uint32_t width, uint32_t height,
                             unsigned bands, unsigned depth, const void *pixels,
                             const char *layout, const void *icc, uint32_t icc_size);
