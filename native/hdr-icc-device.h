#ifndef IMAGE_HDR_ICC_DEVICE_H
#define IMAGE_HDR_ICC_DEVICE_H

#include <stdbool.h>
#include <stdint.h>

// Match the existing material-channel budget; do not broaden the CMM work limits.
#define IMAGE_HDR_MAX_DEVICE_CHANNELS 32u

/** Identifies RGB by signature, not by its channel count. */
bool image_hdr_icc_device_is_rgb(const uint8_t *signature);

/** Recognizes bounded standardized multi-ink signatures, including ICC.2 extended nc. */
unsigned image_hdr_icc_multiink_channels(const uint8_t *signature);

/** Returns the exact original device width supported by the material pipeline. */
unsigned image_hdr_icc_device_channels(const uint8_t *signature);

#endif
