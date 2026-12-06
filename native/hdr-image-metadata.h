#ifndef IMAGE_HDR_IMAGE_METADATA_H
#define IMAGE_HDR_IMAGE_METADATA_H

#include <vips/vips.h>
#include "hdr-metadata.h"

/** Attaches validated static metadata to the decoded image, in physical units. */
void image_codec_annotate_static_metadata(VipsImage *image, const ImageHdrPngMetadata *metadata);

/** Attaches independently known content-light values, rejecting invalid ordering. */
void image_codec_annotate_content_light(VipsImage *image, unsigned cll, unsigned fall);

#endif
