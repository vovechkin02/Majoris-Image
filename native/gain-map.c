#include "gain-map.h"

#include "hdr-transfer.h"

#include <math.h>
#include <string.h>

#define GAIN_MAP_MAX_LOG2 16.0
#define GAIN_MAP_AUTHOR_STOPS 6.0
#define GAIN_MAP_PAIR_OFFSET (1.0 / 512.0)
#define GAIN_MAP_PAIR_RANGE 16.0
#define GAIN_MAP_WORKING_WHITE_NITS 203.0
#define GAIN_MAP_PQ_PEAK_NITS 10000.0
#define GAIN_MAP_MAX_GAMMA 16.0
#define GAIN_MAP_MIN_GAMMA (1.0 / GAIN_MAP_MAX_GAMMA)
#define GAIN_MAP_DENOMINATOR 65536u
#define GAIN_MAP_MULTI_CHANNEL 0x80u
#define GAIN_MAP_BASE_SPACE 0x40u
#define GAIN_MAP_COMMON_DENOMINATOR 0x08u

/** Reads an unsigned big-endian value from a length-checked field. */
static uint32_t read_u32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Writes a big-endian unsigned integer into a pre-sized output field. */
static void write_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value >> 24);
    data[1] = (uint8_t)(value >> 16);
    data[2] = (uint8_t)(value >> 8);
    data[3] = (uint8_t)value;
}

/** Decodes a signed or unsigned rational using an exact-size checked payload. */
static bool read_rational(const uint8_t **cursor, uint32_t common, bool signed_value,
                          double *value)
{
    uint32_t numerator = read_u32(*cursor);
    *cursor += 4;
    uint32_t denominator = common;
    if (!common) {
        denominator = read_u32(*cursor);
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
        common = read_u32(cursor);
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

/** Writes the standard common-denominator profile used by the gain-map encoder. */
bool image_codec_gain_map_pack(double headroom, double maximum, uint8_t data[37])
{
    return image_codec_gain_map_pack_rendition(headroom, maximum, false, 1, data, 37);
}

/** Serializes one or three gain components with the same positive HDR/SDR ratio. */
bool image_codec_gain_map_pack_rendition(double headroom, double maximum,
                                        bool hdr_base, unsigned channels,
                                        uint8_t *data, size_t length)
{
    if (!data || (channels != 1 && channels != 3) || length != 17 + 20 * channels ||
        !isfinite(headroom) || headroom < 1.0 / GAIN_MAP_DENOMINATOR ||
        headroom > GAIN_MAP_MAX_LOG2 || !isfinite(maximum) ||
        maximum < 1.0 / GAIN_MAP_DENOMINATOR || maximum > GAIN_MAP_MAX_LOG2) {
        return false;
    }
    memset(data, 0, length);
    data[4] = GAIN_MAP_BASE_SPACE | GAIN_MAP_COMMON_DENOMINATOR;
    if (channels == 3) {
        data[4] |= GAIN_MAP_MULTI_CHANNEL;
    }
    write_u32(data + 5, GAIN_MAP_DENOMINATOR);
    write_u32(data + (hdr_base ? 9 : 13),
              (uint32_t)ceil(headroom * GAIN_MAP_DENOMINATOR));
    for (unsigned channel = 0; channel < channels; channel++) {
        uint8_t *parameters = data + 17 + 20 * channel;
        write_u32(parameters + 4, (uint32_t)ceil(maximum * GAIN_MAP_DENOMINATOR));
        write_u32(parameters + 8, GAIN_MAP_DENOMINATOR);
    }
    return true;
}

/** Writes the signed common-denominator metadata for independently supplied renditions. */
bool image_codec_gain_map_pack_pair(double headroom, bool hdr_base, uint8_t data[77])
{
    if (!image_codec_gain_map_pack_rendition(headroom, GAIN_MAP_PAIR_RANGE, hdr_base,
                                             3, data, 77)) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        uint8_t *parameters = data + 17 + 20 * channel;
        write_u32(parameters, (uint32_t)(int32_t)(-GAIN_MAP_PAIR_RANGE * GAIN_MAP_DENOMINATOR));
        write_u32(parameters + 12, (uint32_t)(GAIN_MAP_PAIR_OFFSET * GAIN_MAP_DENOMINATOR));
        write_u32(parameters + 16, (uint32_t)(GAIN_MAP_PAIR_OFFSET * GAIN_MAP_DENOMINATOR));
    }
    return true;
}

/** Quantizes the chosen base rendition and recovers its actual encoded linear samples. */
static bool pair_base_codes(const double values[3], int transfer, uint16_t base[3],
                            double decoded[3])
{
    double codes[3];
    if (transfer == 18 && !image_codec_hdr_hlg_encode_rec2020(values, codes)) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        if (transfer == 13) {
            double value = values[channel];
            codes[channel] = value <= .0031308 ? 12.92 * value :
                1.055 * pow(value, 1 / 2.4) - .055;
        } else if (transfer == 16) {
            codes[channel] = image_codec_hdr_pq_encode(values[channel] *
                                                      GAIN_MAP_WORKING_WHITE_NITS);
        }
        base[channel] = (uint16_t)lround(fmin(1, fmax(0, codes[channel])) * UINT16_MAX);
        double code = base[channel] / (double)UINT16_MAX;
        if (transfer == 13) {
            decoded[channel] = code <= .04045 ? code / 12.92 :
                pow((code + .055) / 1.055, 2.4);
        } else if (transfer == 16) {
            decoded[channel] = image_codec_pq_to_linear(code) / GAIN_MAP_WORKING_WHITE_NITS;
        } else {
            decoded[channel] = image_codec_hlg_to_linear(code);
        }
    }
    if (transfer == 18) {
        double scale = image_codec_hlg_display_scale(decoded, 9);
        for (unsigned channel = 0; channel < 3; channel++) {
            decoded[channel] *= scale;
        }
    }
    return true;
}

/** Authors signed gain against the actual quantized base in either direction. */
bool image_codec_gain_map_author_quantized_pair(const double sdr[3], const double hdr[3],
    const double decoded[3], bool hdr_base, uint16_t gain[3], double *peak)
{
    if (!sdr || !hdr || !decoded || !gain || !peak) {
        return false;
    }
    uint16_t result[3];
    double maximum = 0;
    double limit = GAIN_MAP_PQ_PEAK_NITS / GAIN_MAP_WORKING_WHITE_NITS;
    for (unsigned c = 0; c < 3; c++) {
        if (!isfinite(sdr[c]) || sdr[c] < 0 || sdr[c] > 1 ||
            !isfinite(hdr[c]) || hdr[c] < 0 || hdr[c] > limit ||
            !isfinite(decoded[c]) || decoded[c] < 0 || decoded[c] > (hdr_base ? limit + .00001 : 1)) {
            return false;
        }
        double numerator = (hdr_base ? decoded[c] : hdr[c]) + GAIN_MAP_PAIR_OFFSET;
        double denominator = (hdr_base ? sdr[c] : decoded[c]) + GAIN_MAP_PAIR_OFFSET;
        double ratio = log2(numerator / denominator);
        if (!isfinite(ratio) || fabs(ratio) > GAIN_MAP_PAIR_RANGE) {
            return false;
        }
        double sample = (ratio + GAIN_MAP_PAIR_RANGE) / (2 * GAIN_MAP_PAIR_RANGE) * UINT16_MAX;
        result[c] = (uint16_t)(hdr_base ? floor(sample) : ceil(sample));
        maximum = fmax(maximum, hdr[c]);
    }
    memcpy(gain, result, sizeof(result));
    *peak = maximum;
    return true;
}

/** Preserves forward custom-profile ratio authoring for existing callers. */
bool image_codec_gain_map_author_icc_ratios(const double decoded[3], const double hdr[3],
    uint16_t gain[3], double *peak)
{
    return image_codec_gain_map_author_quantized_pair(decoded, hdr, decoded, false, gain, peak);
}

/** Authors signed ratios against the quantized base rather than the unencoded input. */
bool image_codec_gain_map_author_pair_primaries(const double sdr[3], const double hdr[3],
    int transfer, int primaries, uint16_t base[3], uint16_t gain[3], double *peak)
{
    if (!sdr || !hdr || !base || !gain || !peak ||
        (transfer != 13 && transfer != 16 && transfer != 18) ||
        (transfer == 18 && primaries != 9)) {
        return false;
    }
    double low[3], high[3];
    if (!image_codec_hdr_convert_primaries(sdr, 1, primaries, low) ||
        !image_codec_hdr_convert_primaries(hdr, 1, primaries, high)) {
        return false;
    }
    double limit = GAIN_MAP_PQ_PEAK_NITS / GAIN_MAP_WORKING_WHITE_NITS;
    for (unsigned channel = 0; channel < 3; channel++) {
        if (low[channel] < -0.000001 || low[channel] > 1.000001 ||
            high[channel] < -0.000001 || high[channel] > limit + .000001) {
            return false;
        }
        low[channel] = fmin(1, fmax(0, low[channel]));
        high[channel] = fmin(limit, fmax(0, high[channel]));
    }
    uint16_t base_result[3], gain_result[3];
    double decoded[3];
    if (!pair_base_codes(transfer == 13 ? low : high, transfer, base_result, decoded)) {
        return false;
    }
    if (!image_codec_gain_map_author_quantized_pair(low, high, decoded, transfer != 13,
            gain_result, peak)) {
        return false;
    }
    memcpy(base, base_result, sizeof(base_result));
    memcpy(gain, gain_result, sizeof(gain_result));
    return true;
}

/** Preserves the original BT.709 input range and automatic base-primary selection. */
bool image_codec_gain_map_author_pair(const double sdr[3], const double hdr[3], int transfer,
                                     uint16_t base[3], uint16_t gain[3], double *peak)
{
    if (!sdr || !hdr) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        if (!isfinite(sdr[channel]) || sdr[channel] < 0 || sdr[channel] > 1 ||
            !isfinite(hdr[channel]) || hdr[channel] < 0 ||
            hdr[channel] > GAIN_MAP_PQ_PEAK_NITS / GAIN_MAP_WORKING_WHITE_NITS) {
            return false;
        }
    }
    return image_codec_gain_map_author_pair_primaries(sdr, hdr, transfer,
        transfer == 18 ? 9 : 1, base, gain, peak);
}

/** Prepares bounded sRGB or PQ samples and scalar or per-channel logarithmic ratios. */
bool image_codec_gain_map_author_pixel(const double rgb[3], bool hdr_base,
                                       unsigned channels, uint16_t base[3],
                                       uint16_t *gain, double *peak)
{
    if (!rgb || !base || !gain || !peak || (channels != 1 && channels != 3)) {
        return false;
    }
    double maximum = 0;
    for (unsigned channel = 0; channel < 3; channel++) {
        if (!isfinite(rgb[channel]) || rgb[channel] < 0 ||
            rgb[channel] > GAIN_MAP_PQ_PEAK_NITS / GAIN_MAP_WORKING_WHITE_NITS) {
            return false;
        }
        maximum = fmax(maximum, rgb[channel]);
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        double boost = 1 + (channels == 1 ? maximum : rgb[channel]);
        double code;
        if (hdr_base) {
            code = image_codec_hdr_pq_encode(rgb[channel] * GAIN_MAP_WORKING_WHITE_NITS);
        } else {
            double value = rgb[channel] / boost;
            code = value <= .0031308 ? 12.92 * value :
                1.055 * pow(value, 1 / 2.4) - .055;
        }
        base[channel] = (uint16_t)lround(fmin(1, fmax(0, code)) * UINT16_MAX);
        if (channels == 3 || channel == 0) {
            gain[channel] = (uint16_t)lround(log2(boost) / GAIN_MAP_AUTHOR_STOPS * UINT16_MAX);
        }
    }
    *peak = maximum;
    return true;
}

/** Produces Rec.2020 HLG base codes and backward gain in linear Rec.2020. */
bool image_codec_gain_map_author_hlg_pixel(const double rgb[3], unsigned channels,
                                           uint16_t base[3], uint16_t *gain, double *peak)
{
    const double tolerance = 0.000001;
    double values[3];
    if (!rgb || !base || !gain || !peak || (channels != 1 && channels != 3) ||
        !image_codec_hdr_convert_primaries(rgb, 1, 9, values)) {
        return false;
    }
    double maximum = 0;
    for (unsigned channel = 0; channel < 3; channel++) {
        if (values[channel] < -tolerance) {
            return false;
        }
        values[channel] = fmax(0, values[channel]);
        maximum = fmax(maximum, values[channel]);
    }
    double codes[3];
    if (!image_codec_hdr_hlg_encode_rec2020(values, codes)) {
        return false;
    }
    uint16_t base_result[3];
    uint16_t gain_result[3];
    for (unsigned channel = 0; channel < 3; channel++) {
        base_result[channel] = (uint16_t)lround(codes[channel] * UINT16_MAX);
        if (channels == 3 || channel == 0) {
            double boost = 1 + (channels == 1 ? maximum : values[channel]);
            gain_result[channel] = (uint16_t)lround(log2(boost) / GAIN_MAP_AUTHOR_STOPS *
                                                   UINT16_MAX);
        }
    }
    memcpy(base, base_result, sizeof(base_result));
    memcpy(gain, gain_result, channels * sizeof(uint16_t));
    *peak = maximum;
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

/** Converts a pair to full-range sRGB8 and BT.709 linear HDR without tone mapping. */
bool image_codec_gain_map_ultra_samples_primaries(const float sdr[4], const float hdr[4],
    int primaries, uint8_t base[4], float linear_hdr[4])
{
    if (!sdr || !hdr || !base || !linear_hdr || sdr[3] != 1 || hdr[3] != 1 ||
        (primaries != 1 && primaries != 9 && primaries != 12)) {
        return false;
    }
    const double low_working[] = {sdr[0], sdr[1], sdr[2]};
    const double high_working[] = {hdr[0], hdr[1], hdr[2]};
    double low[3], high[3];
    if (!image_codec_hdr_convert_primaries(low_working, 1, primaries, low) ||
        !image_codec_hdr_convert_primaries(high_working, 1, primaries, high)) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        double epsilon = primaries == 1 ? 0 : 1e-6;
        if (low[channel] < -epsilon || low[channel] > 1 + epsilon ||
            high[channel] < -epsilon || high[channel] > 10000.0 / 203 + epsilon) {
            return false;
        }
        double value = fmax(0, fmin(1, low[channel]));
        double code = value <= .0031308 ? 12.92 * value : 1.055 * pow(value, 1 / 2.4) - .055;
        base[channel] = (uint8_t)lround(code * 255);
        linear_hdr[channel] = (float)fmax(0, fmin(10000.0 / 203, high[channel]));
    }
    base[3] = 255;
    linear_hdr[3] = 1;
    return true;
}

/** Preserves the original sRGB opaque rendition-pair preparation contract. */
bool image_codec_gain_map_ultra_samples(const float sdr[4], const float hdr[4],
    uint8_t base[4], float linear_hdr[4])
{
    return image_codec_gain_map_ultra_samples_primaries(sdr, hdr, 1, base, linear_hdr);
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
