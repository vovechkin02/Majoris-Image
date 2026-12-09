#ifndef IMAGE_MATERIAL_TIFF_H
#define IMAGE_MATERIAL_TIFF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Owns one decoded original multi-ink TIFF page and its embedded profile. */
typedef struct {
    uint32_t width;
    uint32_t height;
    unsigned channels;
    unsigned depth;
    unsigned pages;
    unsigned orientation;
    bool alpha;
    uint8_t *pixels;
    size_t bytes;
    uint8_t *profile;
    size_t profile_size;
} ImageMaterialTiff;

/** Reads the original device codes: 1 on success, 0 for ordinary TIFF, -1 on rejection. */
int image_material_tiff_read(const char *path, unsigned page, ImageMaterialTiff *result);

/** Releases all GLib-owned raster and profile bytes. */
void image_material_tiff_clear(ImageMaterialTiff *raster);

#endif
