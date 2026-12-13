#ifndef IMAGE_CODEC_PNG_GAIN_MAP_H
#define IMAGE_CODEC_PNG_GAIN_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Owns GLib-allocated linear working samples and rendition facts; use the clear function. */
typedef struct {
    uint32_t width;
    uint32_t height;
    unsigned bands;
    unsigned depth;
    double min_capacity;
    double max_capacity;
    double gamma;
    float *pixels;
    uint8_t *base_icc;
    size_t base_icc_size;
    uint8_t *math_icc;
    size_t math_icc_size;
} ImagePngGainMap;

/** Reads Android-compatible gmAP/gdAT PNG: zero absent, one decoded, minus one invalid. */
int image_png_gain_map_read(const char *path, ImagePngGainMap *result);

/** Releases reconstructed samples and resets the result. */
void image_png_gain_map_clear(ImagePngGainMap *result);

#endif
