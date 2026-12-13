#pragma once
#include "raster-variants.h"
/** Verifies the geometry, FourCC and exact single-level BC payload of an encoded DDS. */
bool image_raster_verify_dds(const char *path, uint32_t width, uint32_t height,
                             const char *compression);
/** Encodes explicit four-bit BC2 alpha using a verified BC3 color block. */
bool image_raster_write_dds_bc2(MagickWand *wand, const char *path);
