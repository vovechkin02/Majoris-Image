#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Callback that reports whether a bounded conversion has been canceled. */
typedef bool (*ImageHdrCanceled)(void *data);

/**
 * image_hdr_convert_rgba:
 * @input: Packed native-endian float32 linear sRGB, straight alpha.
 * @output: Equally sized storage for Rec.2100 PQ float32 straight alpha.
 * @size: Exact byte count of both buffers.
 * @canceled: Optional cancellation callback.
 * @data: Context for the cancellation callback.
 *
 * Converts reference-white units (203 nits) to absolute PQ codes. Values
 * outside the Rec.2020 gamut or PQ range are compressed consistently with
 * the still encoder. Alpha is not transfer encoded.
 * Returns: true on complete conversion; false on invalid input or cancellation.
 */
bool image_hdr_convert_rgba(const void *input, void *output, size_t size,
                            ImageHdrCanceled canceled, void *data);

/**
 * image_hdr_matches_bt2020:
 * @coordinates: RGB primary and D65 white-point xy coordinates, scaled by one million.
 *
 * Recognizes the BT.2020 encoding primaries within 0.0001 xy rounding tolerance.
 * Returns: true for matching coordinates, false otherwise.
 */
bool image_hdr_matches_bt2020(const int32_t coordinates[8]);

/** Internal texture encoding identifiers shared by the native and Vala adapters. */
typedef enum {
    IMAGE_PRESENTATION_WORKING = 0,
    IMAGE_PRESENTATION_PQ = 1,
    IMAGE_PRESENTATION_LINEAR = 2,
    IMAGE_PRESENTATION_HLG = 3,
    IMAGE_PRESENTATION_P3 = 4,
    IMAGE_PRESENTATION_BT2020_SDR = 5,
    IMAGE_PRESENTATION_HLG_SDR = 6,
    IMAGE_PRESENTATION_P3_TONE_MAPPED = 7,
    IMAGE_PRESENTATION_BT2020_TONE_MAPPED = 8,
    IMAGE_PRESENTATION_HLG_TONE_MAPPED = 9,
    IMAGE_PRESENTATION_SRGB_TONE_MAPPED = 10
} ImagePresentationEncoding;

/** Converts bounded packed working pixels into the requested texture encoding. */
bool image_presentation_convert_rgba(const void *input, void *output, size_t size,
    ImagePresentationEncoding encoding, ImageHdrCanceled canceled, void *data);

/** Tone-mapping modes matching the worker's documented luminance curve. */
typedef enum {
    IMAGE_TONE_AUTOMATIC = 0,
    IMAGE_TONE_HIGHLIGHTS = 1,
    IMAGE_TONE_BRIGHT = 2
} ImagePresentationTone;

/** Converts original HDR samples using the selected luminance placement for SDR targets. */
bool image_presentation_convert_with_tone(const void *input, void *output, size_t size,
    ImagePresentationEncoding encoding, ImagePresentationTone tone,
    ImageHdrCanceled canceled, void *data);

/** Recognizes D65 Display P3 encoding chromaticities. */
bool image_hdr_matches_p3(const int32_t coordinates[8]);

/** Classifies a complete normalized preferred description; values are not measured output. */
typedef struct {
    bool parametric;
    bool icc;
    bool primaries_valid;
    int primaries;
    int transfer;
    bool transfer_supported;
    bool has_luminance;
    uint32_t minimum_1e4;
    uint32_t maximum;
    uint32_t reference;
    uint32_t target_maximum;
} ImageOutputDescription;

/** Returns unknown (0), SDR (1), PQ (2), linear HDR (3), HLG (4), P3 (5), or BT.2020 SDR (6). */
int image_presentation_classify(const ImageOutputDescription *description);
