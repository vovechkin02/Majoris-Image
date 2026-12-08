#ifndef IMAGE_HEIF_SEQUENCE_METADATA_H
#define IMAGE_HEIF_SEQUENCE_METADATA_H

#include "hdr-metadata.h"

/** Installs validated per-sample HDR properties and an optional output NCLX profile. */
bool image_heif_sequence_metadata_write(const char *path, unsigned count,
    const ImageHdrPngMetadata *frames, const uint8_t *nclx);

/** Reads one canonical independently authored visual sample description. */
bool image_heif_sequence_metadata_read(const char *path, unsigned count, unsigned index,
    ImageHdrPngMetadata *metadata);

#endif
