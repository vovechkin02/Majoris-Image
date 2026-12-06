#ifndef IMAGE_CODEC_PNG_GAIN_MAP_H
#define IMAGE_CODEC_PNG_GAIN_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Owns reconstructed straight-alpha linear working samples and rendition facts. */
typedef struct {
    uint32_t width;
    uint32_t height;
    unsigned bands;
    unsigned depth;
    double min_capacity;
    double max_capacity;
    double gamma;
    float *pixels;
} ImagePngGainMap;

/** Reads Android-compatible gmAP/gdAT PNG: zero absent, one decoded, minus one invalid. */
int image_png_gain_map_read(const char *path, ImagePngGainMap *result);

/** Authors an embedded ISO gain-map PNG from linear 203-nit RGB(A). */
bool image_png_gain_map_write(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *pixels, int transfer, unsigned channels);

/** Encodes aligned independent SDR/HDR linear renditions with matching straight alpha. */
bool image_png_gain_map_write_pair(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer);

/** Releases reconstructed samples and resets the result. */
void image_png_gain_map_clear(ImagePngGainMap *result);

#endif
