#ifndef IMAGE_HDR_ICC_PCS_H
#define IMAGE_HDR_ICC_PCS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Identifies a custom or spectral ICC.2 connection contract. */
bool image_hdr_icc_pcs_requires_projection(const uint8_t *profile, size_t size);

/** Returns a D50 ICC.2 profile with a bounded PCS projection; release with g_free(). */
uint8_t *image_hdr_icc_pcs_project(const uint8_t *profile, size_t size, size_t *result_size);

#endif
