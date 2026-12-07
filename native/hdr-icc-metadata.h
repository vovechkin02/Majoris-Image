#ifndef IMAGE_HDR_ICC_METADATA_H
#define IMAGE_HDR_ICC_METADATA_H

#include "hdr-metadata.h"

/** Builds an ICC.1 dictType tag using registered MDCV and CLL entries. */
bool image_hdr_icc_metadata_encode(const uint8_t *mdcv, const uint8_t *clli,
    uint8_t *tag, size_t capacity, size_t *size);

/** Reads registered image HDR metadata from a bounded embedded ICC profile. */
bool image_hdr_icc_metadata_read(const void *profile, size_t size, ImageHdrPngMetadata *metadata);

#endif
