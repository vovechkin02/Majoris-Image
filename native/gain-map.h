#ifndef IMAGE_CODEC_GAIN_MAP_H
#define IMAGE_CODEC_GAIN_MAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * ImageGainMapMetadata:
 * @channels: Number of gain-map components (1 or 3).
 * @use_base_color_space: Whether gain is applied in the base RGB color space.
 * @base_headroom: Base rendition headroom in log2 units.
 * @alternate_headroom: Alternate rendition headroom in log2 units.
 * @minimum: Minimum log2 gain per component.
 * @maximum: Maximum log2 gain per component.
 * @gamma: Positive ISO gain-map encoding gamma per component.
 * @base_offset: Linear offset added to the base before applying gain.
 * @alternate_offset: Linear offset subtracted from the alternate.
 *
 * Validated bidirectional ISO 21496-1 metadata. Single-channel
 * parameters are replicated across all three color components.
 */
typedef struct {
    unsigned channels;
    bool use_base_color_space;
    double base_headroom;
    double alternate_headroom;
    double minimum[3];
    double maximum[3];
    double gamma[3];
    double base_offset[3];
    double alternate_offset[3];
} ImageGainMapMetadata;

/**
 * image_codec_gain_map_parse:
 * @data: ISO 21496-1 version-zero metadata payload.
 * @length: Exact payload length in bytes.
 * @metadata: Receives the validated rendition parameters.
 *
 * Accepts independent or shared rational denominators and both math spaces.
 * The codec must resolve the declared math color space before applying gain.
 * Rejects equal headrooms and out-of-budget parameters.
 * Returns: whether the payload is supported and valid.
 */
bool image_codec_gain_map_parse(const uint8_t *data, size_t length,
                                 ImageGainMapMetadata *metadata);

/**
 * image_codec_gain_map_apply:
 * @metadata: Validated gain-map parameters.
 * @base: Three linear-light base samples.
 * @gain: Three normalized gain-map samples, replicated for monochrome maps.
 * @headroom: Requested display headroom in log2 units.
 * @alternate: Receives reconstructed linear-light RGB.
 *
 * Reconstructs the requested rendition with bounded logarithmic weighting.
 * Returns: whether all three reconstructed channels are finite and in budget.
 */
bool image_codec_gain_map_apply(const ImageGainMapMetadata *metadata, const double base[3],
                                 const double gain[3], double headroom, double alternate[3]);

/** Validates a packed decoder raster against probed geometry before allocating or copying. */
bool image_codec_gain_map_rgba_layout(unsigned width, unsigned height, unsigned decoded_width,
    unsigned decoded_height, size_t stride_pixels, size_t sample_bytes, size_t *row_bytes,
    size_t *raster_bytes);

#endif
