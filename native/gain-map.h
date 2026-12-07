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
 * image_codec_gain_map_pack:
 * @headroom: Alternate rendition headroom in log2 units.
 * @maximum: Maximum encoded log2 gain.
 * @data: Receives the 37-byte common-denominator, single-component payload.
 *
 * Serializes the bounded forward profile with zero offsets and unit gamma.
 * Returns: whether serialization succeeded.
 */
bool image_codec_gain_map_pack(double headroom, double maximum, uint8_t data[37]);

/** Serializes a fixed scalar or RGB profile in either rendition direction.
 * The exact buffer length is 37 bytes for one channel or 77 bytes for three.
 */
bool image_codec_gain_map_pack_rendition(double headroom, double maximum,
                                        bool hdr_base, unsigned channels,
                                        uint8_t *data, size_t length);

/** Serializes a three-component, signed-gain pair with equal positive offsets. */
bool image_codec_gain_map_pack_pair(double headroom, bool hdr_base, uint8_t data[77]);

/** Authors independent SDR/HDR linear BT.709 samples in the selected base transfer.
 * Transfer is CICP 13, 16 or 18. Both inputs are in 203-nit white units.
 * SDR is bounded to [0,1], HDR to the selected transfer's representable range.
 * The map stores three signed logarithmic ratios; peak is in the math space.
 */
bool image_codec_gain_map_author_pair(const double sdr[3], const double hdr[3], int transfer,
                                     uint16_t base[3], uint16_t gain[3], double *peak);

/** Authors independent working-light renditions in explicit D65 RGB primaries. */
bool image_codec_gain_map_author_pair_primaries(const double sdr[3], const double hdr[3],
    int transfer, int primaries, uint16_t base[3], uint16_t gain[3], double *peak);

/** Authors signed gain using exact quantized base samples in either direction. */
bool image_codec_gain_map_author_quantized_pair(const double sdr[3], const double hdr[3],
    const double decoded[3], bool hdr_base, uint16_t gain[3], double *peak);

/** Authors forward gain ratios against exact quantized custom-profile base light. */
bool image_codec_gain_map_author_icc_ratios(const double decoded[3], const double hdr[3],
    uint16_t gain[3], double *peak);

/** Quantizes an opaque independent SDR/HDR pair for the libuhdr raw-input contract. */
bool image_codec_gain_map_ultra_samples_primaries(const float sdr[4], const float hdr[4],
    int primaries, uint8_t base[4], float linear_hdr[4]);

/** Prepares the original sRGB opaque pair without changing its numerical contract. */
bool image_codec_gain_map_ultra_samples(const float sdr[4], const float hdr[4],
    uint8_t base[4], float linear_hdr[4]);

/** Prepares normalized base codes and logarithmic gain for a nonnegative RGB pixel.
 * HDR bases use PQ in BT.709; SDR bases use the existing sRGB shoulder.
 * One gain channel preserves hue; three apply an independent channel shoulder.
 * The gain array must contain the requested number of channels (one or three).
 * Peak is returned in 203-nit reference-white units. Gain covers six stops.
 */
bool image_codec_gain_map_author_pixel(const double rgb[3], bool hdr_base,
                                       unsigned channels, uint16_t base[3],
                                       uint16_t *gain, double *peak);

/**
 * Converts working RGB to a Rec.2020 HLG base and a backward gain map.
 * The reference display is 1000 nits with system gamma 1.2. Out-of-gamut
 * or unrepresentable samples fail; peak is measured in working-white units.
 */
bool image_codec_gain_map_author_hlg_pixel(const double rgb[3], unsigned channels,
                                           uint16_t base[3], uint16_t *gain, double *peak);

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
