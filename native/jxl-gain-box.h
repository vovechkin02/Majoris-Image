#ifndef IMAGE_CODEC_JXL_GAIN_BOX_H
#define IMAGE_CODEC_JXL_GAIN_BOX_H

#include <stddef.h>
#include <stdint.h>

/** Locates a unique gain-map box; returns 0 if absent, 1 if present, -1 if invalid.
 * On success, payload points into input or owned (caller frees owned with g_free()).
 */
int image_codec_jxl_gain_box(const uint8_t *data, size_t length,
                            const uint8_t **payload, size_t *payload_size, uint8_t **owned);

#endif
