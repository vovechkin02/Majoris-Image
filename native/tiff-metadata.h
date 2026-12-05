#ifndef IMAGE_TIFF_METADATA_H
#define IMAGE_TIFF_METADATA_H

#include <stdbool.h>
#include <stdint.h>
#include <tiffio.h>

/** Copies bounded descriptive ASCII tags from one TIFF directory, never structural tags. */
bool image_tiff_copy_descriptive(TIFF *source, TIFF *target, bool retain);
/** Verifies exact descriptive fields on two selected TIFF directories. */
bool image_tiff_verify_descriptive(TIFF *source, TIFF *target, bool retain);
/** Transfers only supported page-local descriptive metadata to a private single-page TIFF. */
bool image_tiff_transfer_page_metadata(const char *source, unsigned page, const char *target,
                                       const char *policy);
/** Computes a bounded fingerprint of approved tags and the generated ICC profile. */
bool image_tiff_metadata_crc(TIFF *image, uint32_t *result);
/** Visits one bounded descriptive value with its stable TIFF tag number. */
typedef void (*ImageTiffMetadataVisitor)(uint32_t tag, const char *value, void *context);
/** Visits the selected page's supported descriptive tags without reading raster pixels. */
bool image_tiff_visit_metadata(const char *source, unsigned page,
                                ImageTiffMetadataVisitor visitor, void *context);
#endif
