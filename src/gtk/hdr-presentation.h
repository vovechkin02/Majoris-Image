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
