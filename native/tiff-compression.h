#pragma once
#include <stdint.h>

/** Maps an explicit TIFF compression token to a configured libtiff codec, or zero. */
uint16_t image_tiff_compression_from_name(const char *name);
/** Maps the direct HDR worker's compression selector to a configured codec, or zero. */
uint16_t image_tiff_compression_from_wire(int selector);
