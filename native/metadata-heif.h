#ifndef IMAGE_METADATA_HEIF_H
#define IMAGE_METADATA_HEIF_H

#include <libheif/heif.h>
#include "metadata-carrier.h"

/** Attaches newly serialized metadata to an encoded image before container publication. */
bool image_metadata_heif_add(struct heif_context *context,
    const struct heif_image_handle *handle, const ImageMetadataPayload *payload);
/** Reads bounded EXIF and XMP from one selected encoded image item. */
bool image_metadata_heif_read(const struct heif_image_handle *handle,
    ImageMetadataPayload *payload);
/** Verifies the attached EXIF TIFF bytes and XMP packet on the reopened primary image. */
bool image_metadata_heif_verify(const struct heif_image_handle *handle,
    const ImageMetadataPayload *payload);
#endif
