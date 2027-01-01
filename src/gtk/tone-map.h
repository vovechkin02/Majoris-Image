#ifndef IMAGE_GTK_TONE_MAP_H
#define IMAGE_GTK_TONE_MAP_H

#include <stddef.h>
#include <stdint.h>

/** Optional request cancellation predicate, evaluated between rows. */
typedef int (*ToneMapCancelled)(void *data);

/** Validates linear rows and accumulates the visible peak, initialized to one. */
int image_tone_map_measure(const float *pixels, size_t stride, uint32_t width,
    uint32_t height, double *visible_peak, ToneMapCancelled cancelled, void *data);

/** Maps validated immutable rows with the image-wide peak and mastering hint. */
int image_tone_map_apply(const float *pixels, size_t stride, uint32_t width,
    uint32_t height, double peak, double peak_hint, uint16_t *output,
    ToneMapCancelled cancelled, void *data);

/** Maps linear extended sRGB rows to 16-bit SDR, keeping alpha straight. */
int image_tone_map_sdr(const float *pixels, size_t stride, uint32_t width,
    uint32_t height, double peak_hint, uint16_t *output, ToneMapCancelled cancelled, void *data);

/** Accepts extended-range encodings with positive destination headroom. */
int image_output_has_hdr(int extended_range, int icc_only, uint32_t reference, uint32_t peak);

#endif
