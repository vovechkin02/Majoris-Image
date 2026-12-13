#include "binary-fields.h"
#include "gain-map.h"

#include <math.h>
#include <string.h>

#define GAIN_MAP_MAX_LOG2 16.0
#define GAIN_MAP_MAX_GAMMA 16.0
#define GAIN_MAP_MIN_GAMMA (1.0 / GAIN_MAP_MAX_GAMMA)
#define GAIN_MAP_MULTI_CHANNEL 0x80u
#define GAIN_MAP_BASE_SPACE 0x40u
#define GAIN_MAP_COMMON_DENOMINATOR 0x08u

/** Decodes a signed or unsigned rational using an exact-size checked payload. */
static bool read_rational(const uint8_t **cursor, uint32_t common, bool signed_value,
                          double *value)
{
    uint32_t numerator = image_read_be32(*cursor);
    *cursor += 4;
    uint32_t denominator = common;
    if (!common) {
        denominator = image_read_be32(*cursor);
        *cursor += 4;
    }
    if (!denominator) {
        return false;
    }
    double number = numerator;
    if (signed_value && numerator > INT32_MAX) {
        number -= 4294967296.0;
    }
    *value = number / denominator;
    return true;
}

/** Checks finite, bounded channel parameters before any logarithmic reconstruction. */
static bool valid_channel(const ImageGainMapMetadata *metadata, unsigned channel)
{
    return isfinite(metadata->minimum[channel]) && isfinite(metadata->maximum[channel]) &&
        metadata->minimum[channel] >= -GAIN_MAP_MAX_LOG2 &&
        metadata->maximum[channel] <= GAIN_MAP_MAX_LOG2 &&
        metadata->minimum[channel] <= metadata->maximum[channel] &&
        isfinite(metadata->gamma[channel]) && metadata->gamma[channel] >= GAIN_MAP_MIN_GAMMA &&
        metadata->gamma[channel] <= GAIN_MAP_MAX_GAMMA &&
        isfinite(metadata->base_offset[channel]) && fabs(metadata->base_offset[channel]) <= 1 &&
        isfinite(metadata->alternate_offset[channel]) &&
        fabs(metadata->alternate_offset[channel]) <= 1;
}

/** Checks bounded metadata for either direction of rendition conversion. */
static bool valid_metadata(const ImageGainMapMetadata *metadata)
{
    if (!metadata || (metadata->channels != 1 && metadata->channels != 3) ||
        !isfinite(metadata->base_headroom) || !isfinite(metadata->alternate_headroom) ||
        metadata->base_headroom < 0 || metadata->base_headroom > GAIN_MAP_MAX_LOG2 ||
        metadata->alternate_headroom < 0 || metadata->alternate_headroom > GAIN_MAP_MAX_LOG2 ||
        metadata->base_headroom == metadata->alternate_headroom) {
        return false;
    }
    for (unsigned channel = 0; channel < metadata->channels; channel++) {
        if (!valid_channel(metadata, channel)) {
            return false;
        }
    }
    return true;
}

/** Parses bounded ISO metadata without allocating or accepting ambiguous trailing fields. */
bool image_codec_gain_map_parse(const uint8_t *data, size_t length,
                                 ImageGainMapMetadata *metadata)
{
    if (!data || !metadata || length < 5 || data[0] || data[1] || data[2] || data[3]) {
        return false;
    }
    unsigned flags = data[4];
    unsigned allowed = GAIN_MAP_MULTI_CHANNEL | GAIN_MAP_BASE_SPACE | GAIN_MAP_COMMON_DENOMINATOR;
    if (flags & ~allowed) {
        return false;
    }
    ImageGainMapMetadata parsed = {0};
    parsed.channels = flags & GAIN_MAP_MULTI_CHANNEL ? 3 : 1;
    parsed.use_base_color_space = (flags & GAIN_MAP_BASE_SPACE) != 0;
    bool shared = (flags & GAIN_MAP_COMMON_DENOMINATOR) != 0;
    size_t rational_count = 2 + 5 * parsed.channels;
    if (length != 5 + (shared ? 4 + 4 * rational_count : 8 * rational_count)) {
        return false;
    }
    const uint8_t *cursor = data + 5;
    uint32_t common = 0;
    if (shared) {
        common = image_read_be32(cursor);
        cursor += 4;
        if (!common) {
            return false;
        }
    }
    if (!read_rational(&cursor, common, false, &parsed.base_headroom) ||
        !read_rational(&cursor, common, false, &parsed.alternate_headroom)) {
        return false;
    }
    for (unsigned channel = 0; channel < parsed.channels; channel++) {
        if (!read_rational(&cursor, common, true, &parsed.minimum[channel]) ||
            !read_rational(&cursor, common, true, &parsed.maximum[channel]) ||
            !read_rational(&cursor, common, false, &parsed.gamma[channel]) ||
            !read_rational(&cursor, common, true, &parsed.base_offset[channel]) ||
            !read_rational(&cursor, common, true, &parsed.alternate_offset[channel])) {
            return false;
        }
    }
    if (!valid_metadata(&parsed)) {
        return false;
    }
    for (unsigned channel = parsed.channels; channel < 3; channel++) {
        parsed.minimum[channel] = parsed.minimum[0];
        parsed.maximum[channel] = parsed.maximum[0];
        parsed.gamma[channel] = parsed.gamma[0];
        parsed.base_offset[channel] = parsed.base_offset[0];
        parsed.alternate_offset[channel] = parsed.alternate_offset[0];
    }
    *metadata = parsed;
    return true;
}

/** Applies the ISO log-gain interpolation at the requested display headroom. */
bool image_codec_gain_map_apply(const ImageGainMapMetadata *metadata, const double base[3],
                                 const double gain[3], double headroom, double alternate[3])
{
    if (!valid_metadata(metadata) || !base || !gain || !alternate || !isfinite(headroom) ||
        headroom < 0) {
        return false;
    }
    double difference = metadata->alternate_headroom - metadata->base_headroom;
    double fraction = fmin(1, fmax(0, (headroom - metadata->base_headroom) / difference));
    double weight = difference < 0 ? -fraction : fraction;
    double result[3];
    for (unsigned channel = 0; channel < 3; channel++) {
        unsigned parameter = metadata->channels == 1 ? 0 : channel;
        if (!isfinite(base[channel]) || base[channel] < 0 || base[channel] > 65536 ||
            !isfinite(gain[parameter]) || gain[parameter] < 0 || gain[parameter] > 1) {
            return false;
        }
        // Gamma is the encoding exponent; invert it to recover log gain.
        double log_gain = metadata->minimum[parameter] +
            (metadata->maximum[parameter] - metadata->minimum[parameter]) *
            pow(gain[parameter], 1 / metadata->gamma[parameter]);
        double value = weight == 0 ? base[channel] :
            (base[channel] + metadata->base_offset[parameter]) *
            exp2(log_gain * weight) - metadata->alternate_offset[parameter];
        if (!isfinite(value) || value < -0.00001 || value > 65536) {
            return false;
        }
        result[channel] = fmax(0, value);
    }
    memcpy(alternate, result, sizeof(result));
    return true;
}

/** Checks packed RGBA dimensions, stride and both input and output byte extents. */
bool image_codec_gain_map_rgba_layout(unsigned width, unsigned height, unsigned decoded_width,
    unsigned decoded_height, size_t stride_pixels, size_t sample_bytes, size_t *row_bytes,
    size_t *raster_bytes)
{
    const size_t max_pixels = 67108864u;
    if (!row_bytes || !raster_bytes || !width || !height || width != decoded_width ||
        height != decoded_height || (uint64_t)width * height > max_pixels ||
        stride_pixels < width || stride_pixels > max_pixels ||
        (sample_bytes != 1 && sample_bytes != 2) ||
        stride_pixels > SIZE_MAX / (4 * sample_bytes)) {
        return false;
    }
    size_t row = stride_pixels * 4 * sample_bytes;
    size_t packed = (size_t)width * 4 * sample_bytes;
    if (height - 1 > (SIZE_MAX - packed) / row ||
        (uint64_t)(height - 1) * stride_pixels + width > max_pixels ||
        (uint64_t)width * height > SIZE_MAX / (sample_bytes == 2 ? 16 : 4)) {
        return false;
    }
    *row_bytes = row;
    *raster_bytes = (size_t)width * height * (sample_bytes == 2 ? 16 : 4);
    return true;
}
