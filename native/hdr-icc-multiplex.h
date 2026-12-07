#ifndef IMAGE_HDR_ICC_MULTIPLEX_H
#define IMAGE_HDR_ICC_MULTIPLEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Checks whether an ICC.2 profile declares an RGB multiplex identification space. */
bool image_hdr_icc_multiplex_source(const void *data, size_t size);

/** Returns the declared transport width of a supported material source, or zero. */
unsigned image_hdr_icc_material_channels(const void *data, size_t size);

/** Builds a private device-to-PCS profile by linking identification and visualization profiles. */
uint8_t *image_hdr_icc_multiplex_compose(const void *source, size_t source_size,
    const void *visualization, size_t visualization_size, size_t *result_size);

/** Installs a bounded immutable visualization profile for the isolated request. */
bool image_hdr_icc_multiplex_configure(const uint8_t *profile, size_t size);

/** Links a source against the visualization profile explicitly supplied to this request. */
uint8_t *image_hdr_icc_multiplex_resolve(const void *source, size_t size, size_t *result_size);

#endif
