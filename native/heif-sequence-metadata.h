#ifndef IMAGE_HEIF_SEQUENCE_METADATA_H
#define IMAGE_HEIF_SEQUENCE_METADATA_H

#include "hdr-metadata.h"

/** Installs validated per-sample HDR properties in a privately generated HEIF sequence. */
bool image_heif_sequence_metadata_write(const char *path, unsigned count,
    const ImageHdrPngMetadata *frames);

#endif
