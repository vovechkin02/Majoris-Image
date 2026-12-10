#ifndef IMAGE_HDR_ICC_MPE_H
#define IMAGE_HDR_ICC_MPE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Validates RGB-to-XYZ MPEs with bounded intermediate ICC.2 channel geometry. */
bool image_hdr_icc_mpe_supported(const uint8_t *data, size_t size, bool extended);

/** Validates an extended ICC.2 device-to-XYZ MPE for an explicit input width. */
bool image_hdr_icc_mpe_supported_device(const uint8_t *data, size_t size, unsigned inputs);

/** Returns a validated device MPE with environment operations bound; release with g_free(). */
uint8_t *image_hdr_icc_mpe_bind_device(const uint8_t *data, size_t size, unsigned inputs,
    size_t *length);

/** Installs the one-request calculator environment; hexadecimal signatures and decimal values. */
bool image_hdr_icc_environment_configure(const char *specification);

/** Returns a validated MPE with explicit environment constants; release with g_free(). */
uint8_t *image_hdr_icc_mpe_bind_environment(const uint8_t *data, size_t size, size_t *length);

#endif
