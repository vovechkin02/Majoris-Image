#ifndef IMAGE_CODEC_HEIF_HDR_METADATA_H
#define IMAGE_CODEC_HEIF_HDR_METADATA_H

#include <stdbool.h>
#include <stdint.h>
#include <libheif/heif.h>

/** Converts PNG RGB mastering data to the HEVC green, blue, red convention. */
bool image_codec_heif_pack_mastering(const uint8_t data[24],
    struct heif_mastering_display_colour_volume *volume);

/** Converts HEVC mastering metadata to the common RGB payload without rounding. */
bool image_codec_heif_unpack_mastering(const struct heif_mastering_display_colour_volume *volume,
    uint8_t data[24]);

/** Returns validated primary-item mastering metadata from a direct HDR still. */
bool image_codec_heif_read_mastering(const char *path, uint8_t data[24]);

/** Resolves an item in primary-first order, matching native collection decoding. */
struct heif_image_handle *image_codec_heif_item_at(struct heif_context *context, int page);

/** Reads exact mastering metadata from one selected direct HDR collection item. */
bool image_codec_heif_read_item_mastering(const char *path, int page, uint8_t data[24]);

/** Sets explicit static metadata on the image before encoding. */
bool image_codec_heif_set_hdr_metadata(struct heif_image *image,
    const uint8_t *mdcv, const uint8_t *clli);

/** Verifies metadata on the actual reopened container, not the encoder input. */
bool image_codec_heif_verify_hdr_metadata(const struct heif_image_handle *handle,
    const uint8_t *mdcv, const uint8_t *clli);
#endif
