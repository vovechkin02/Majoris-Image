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

/** Authors an embedded ISO gain-map PNG from linear 203-nit RGB(A). */
bool image_png_gain_map_write(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *pixels, int transfer, unsigned channels);

/** Encodes aligned independent SDR/HDR linear renditions with matching straight alpha. */
bool image_png_gain_map_write_pair(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer);

/** Encodes independent pairs in explicitly selected D65 RGB primaries. */
bool image_png_gain_map_write_pair_primaries(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer, int primaries);

/** Encodes independent pairs with an explicit custom SDR matrix-shaper ICC profile. */
bool image_png_gain_map_write_pair_icc(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, const uint8_t *profile, size_t profile_size);

/** Writes independent custom ICC renditions with explicit SDR, PQ or HLG base transfer. */
bool image_png_gain_map_write_pair_icc_transfer(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer,
    const uint8_t *profile, size_t profile_size);

/** Releases reconstructed samples and resets the result. */
void image_png_gain_map_clear(ImagePngGainMap *result);

#endif
