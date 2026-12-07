#ifndef IMAGE_CODEC_HDR_METADATA_H
#define IMAGE_CODEC_HDR_METADATA_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/**
 * image_codec_hdr_metadata_pack:
 * @display: none, rec2020, display-p3, or srgb mastering primaries (D65).
 * @minimum: Mastering black luminance in nits.
 * @maximum: Mastering peak luminance in nits.
 * @cll: Maximum content light level in nits, or zero when absent.
 * @fall: Maximum frame-average light level in nits, or zero when absent.
 * @mdcv: Receives the 24-byte PNG mastering-display payload.
 * @clli: Receives the 8-byte PNG content-light payload.
 *
 * Validates and packs static metadata in PNG 3 big-endian units. An absent
 * mastering display or content-light pair produces an all-zero payload.
 * Returns: whether the requested metadata is representable.
 */
bool image_codec_hdr_metadata_pack(const char *display, double minimum, double maximum,
                                    int cll, int fall, uint8_t mdcv[24], uint8_t clli[8]);

/** Validated pre-IDAT color and static HDR chunks, with raw standard payloads. */
typedef struct {
    bool has_cicp;
    bool has_mdcv;
    bool has_clli;
    bool has_srgb;
    bool has_gamma;
    bool has_chromaticities;
    bool has_icc;
    uint8_t srgb[1];
    uint8_t gamma[4];
    uint8_t chromaticities[32];
    uint8_t cicp[4];
    uint8_t mdcv[24];
    uint8_t clli[8];
} ImageHdrPngMetadata;

/**
 * image_codec_hdr_png_metadata:
 * @path: Source PNG file.
 * @metadata: Receives validated chunk payloads and presence flags.
 *
 * Scans a bounded pre-IDAT prefix and validates lengths, uniqueness, and CRCs.
 * Returns: whether the PNG prefix was valid.
 */
bool image_codec_hdr_png_metadata(const char *path, ImageHdrPngMetadata *metadata);

/** Reads a bounded PNG record at the current offset and restores that offset.
 * Recognized chunks cannot read past the supplied record into another frame.
 */
bool image_codec_hdr_png_metadata_record(FILE *file, size_t size,
                                         ImageHdrPngMetadata *metadata);

/** Validates a normalized HDR PNG record against the requested item metadata policy. */
bool image_codec_hdr_match_item_metadata(const ImageHdrPngMetadata *actual,
    const ImageHdrPngMetadata *expected, int transfer, bool retain_mastering);

/** Validates complete RGB mastering chromaticities and luminance. */
bool image_codec_hdr_valid_mastering(const uint8_t data[24]);

/** Validates content-light units and ordering when both values are known. */
bool image_codec_hdr_valid_content_light(const uint8_t data[8]);

/** Copies only a valid source mastering-display chunk into a newly encoded HDR PNG. */
bool image_codec_hdr_copy_mastering(const char *source, const char *target,
                                    const char *temporary);
#endif
