#ifndef IMAGE_HDR_ICC_MPE_H
#define IMAGE_HDR_ICC_MPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Validates the bounded three-channel colorimetric MPE contract before CMM use. */
bool image_hdr_icc_mpe_supported(const uint8_t *data, size_t size, bool extended);

#endif
