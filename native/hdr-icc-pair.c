#include "hdr-icc-pair.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "gain-map.h"
#include "hdr-transfer.h"

#define CURVE_ENTRIES 65536u
#define MAX_PAIR_PROFILE_BYTES (1024u * 1024u)
#define WORKING_WHITE_NITS 203.0

/** Reads a big-endian ICC scalar. */
static uint32_t read32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
        ((uint32_t)p[2] << 8) | p[3];
}

/** Reads an unsigned big-endian sample. */
static unsigned read16(const uint8_t *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

/** Reads a signed fixed-point ICC parameter. */
static double fixed(const uint8_t *p)
{
    uint32_t value = read32(p);
    return (value > INT32_MAX ? (double)value - 4294967296.0 : value) / 65536.0;
}

/** Validates a standard ICC curve and evaluates its normalized input. */
bool image_icc_curve_value(const uint8_t *curve, size_t size, double x, double *value)
{
    if (!curve || !value || !isfinite(x) || x < 0 || x > 1 || size < 12 ||
        memcmp(curve + 4, "\0\0\0\0", 4)) {
        return false;
    }
    if (!memcmp(curve, "curv", 4)) {
        unsigned count = read32(curve + 8);
        if (count > 65536 || size != 12 + 2u * count) {
            return false;
        }
        if (!count) {
            *value = x;
        } else if (count == 1) {
            double gamma = read16(curve + 12) / 256.0;
            if (gamma < .0625 || gamma > 16) {
                return false;
            }
            *value = pow(x, gamma);
        } else {
            double position = x * (count - 1);
            unsigned low = (unsigned)position;
            unsigned high = low + (low + 1 < count);
            *value = (read16(curve + 12 + 2 * low) * (1 - (position - low)) +
                read16(curve + 12 + 2 * high) * (position - low)) / 65535.0;
        }
    } else if (!memcmp(curve, "para", 4)) {
        unsigned type = read16(curve + 8);
        const unsigned counts[] = {1, 3, 4, 5, 7};
        if (type > 4 || curve[10] || curve[11] || size != 12 + 4 * counts[type]) {
            return false;
        }
        double p[7] = {0};
        for (unsigned i = 0; i < counts[type]; i++) {
            p[i] = fixed(curve + 12 + 4 * i);
            if (fabs(p[i]) > 16) {
                return false;
            }
        }
        if (p[0] < .0625 || p[0] > 16 || (type && p[1] <= 0)) {
            return false;
        }
        if (!type) {
            *value = pow(x, p[0]);
        } else if (type < 3) {
            *value = x >= -p[2] / p[1] ? pow(fmax(0, p[1] * x + p[2]), p[0]) : 0;
            if (type == 2) {
                *value += p[3];
            }
        } else {
            *value = x >= p[4] ? pow(fmax(0, p[1] * x + p[2]), p[0]) : p[3] * x;
            if (type == 4) {
                *value += x >= p[4] ? p[5] : p[6];
            }
        }
    } else {
        return false;
    }
    return isfinite(*value) && *value >= -1e-6 && *value <= 1.00001;
}

/** Checks unique and nonoverlapping ICC records, then resolves the three TRCs and CICP. */
static bool profile_curves(const uint8_t *data, size_t size, int transfer,
    const uint8_t *curves[3], size_t lengths[3])
{
    unsigned count = read32(data + 128);
    const char *names[] = {"rTRC", "gTRC", "bTRC"};
    bool cicp = false;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = data + 132 + 12 * i;
        size_t offset = read32(entry + 4), length = read32(entry + 8);
        if (offset > size || length > size - offset) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            const uint8_t *other = data + 132 + 12 * j;
            size_t start = read32(other + 4), end = start + read32(other + 8);
            if (!memcmp(entry, other, 4) || (offset < end && start < offset + length &&
                (offset != start || offset + length != end))) {
                return false;
            }
        }
        for (unsigned c = 0; c < 3; c++) {
            if (!memcmp(entry, names[c], 4)) {
                curves[c] = data + offset;
                lengths[c] = length;
            }
        }
        if (transfer != 13 && !memcmp(entry, "lumi", 4)) {
            double expected = transfer == 16 ? 10000 : 1000;
            if (length != 20 || memcmp(data + offset, "XYZ \0\0\0\0", 8) ||
                fabs(fixed(data + offset + 12) - expected) > .01) {
                return false;
            }
        }
        if (!memcmp(entry, "cicp", 4)) {
            const uint8_t expected[] = {'c', 'i', 'c', 'p', 0, 0, 0, 0, 2,
                (uint8_t)transfer, 0, 1};
            if (transfer == 13 || length != sizeof(expected) ||
                memcmp(data + offset, expected, sizeof(expected))) {
                return false;
            }
            cicp = true;
        }
    }
    return curves[0] && curves[1] && curves[2] && (transfer == 13 || cicp);
}

/** Validates all curves, including agreement with explicitly signaled HDR transfer. */
bool image_icc_pair_init(ImageIccPairProfile *result, const uint8_t *profile,
    size_t size, int transfer)
{
    if (!result || result->tables || result->context || !profile || size < 132 || size > MAX_PAIR_PROFILE_BYTES ||
        (profile[8] != 2 && profile[8] != 4) || memcmp(profile + 12, "mntr", 4) ||
        (transfer != 13 && transfer != 16 && transfer != 18)) {
        return false;
    }
    ImageIccPairProfile candidate = {0};
    if (!image_codec_icc_linear_matrix(profile, size, transfer == 18, &candidate.matrix) ||
        !image_codec_hdr_invert_matrix(candidate.matrix.rgb, candidate.inverse)) {
        return false;
    }
    const uint8_t *curves[3] = {0};
    size_t lengths[3] = {0};
    if (!profile_curves(profile, size, transfer, curves, lengths)) {
        return false;
    }
    candidate.tables = malloc(3 * CURVE_ENTRIES * sizeof(double));
    if (!candidate.tables) {
        return false;
    }
    candidate.transfer = transfer;
    for (unsigned c = 0; c < 3; c++) {
        double *table = candidate.tables + c * CURVE_ENTRIES;
        for (unsigned i = 0; i < CURVE_ENTRIES; i++) {
            double code = i / (double)UINT16_MAX, value;
            double expected = transfer == 16 ? image_codec_pq_to_linear(code) / 10000 :
                image_codec_hlg_to_linear(code);
            if (!image_icc_curve_value(curves[c], lengths[c], code, &value) ||
                value < -1e-7 || value > 1.000001 || (i && value < table[i - 1] - 1e-10) ||
                (transfer != 13 && fabs(value - expected) > .002)) {
                image_icc_pair_clear(&candidate);
                return false;
            }
            table[i] = fmin(1, fmax(0, value));
        }
        if (table[0] > .0001 || table[UINT16_MAX] < .9999) {
            image_icc_pair_clear(&candidate);
            return false;
        }
    }
    *result = candidate;
    return true;
}

/** Releases the borrowed-profile-independent curve storage. */
void image_icc_pair_clear(ImageIccPairProfile *profile)
{
    if (profile) {
        if (profile->destroy) {
            profile->destroy(profile->context);
        }
        free(profile->tables);
        memset(profile, 0, sizeof(*profile));
    }
}

/** Finds the closest encoded value on a validated monotonic 16-bit curve. */
static uint16_t nearest_code(const double *table, double value)
{
    unsigned low = 0, high = UINT16_MAX;
    while (low < high) {
        unsigned middle = low + (high - low) / 2;
        if (table[middle] < value) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low && fabs(table[low - 1] - value) < fabs(table[low] - value)) {
        low--;
    }
    return (uint16_t)low;
}

/** Uses the same working-luminance OOTF as the custom PNG ICC reader. */
static bool hlg_scale(const ImageIccPairProfile *profile, const double native[3],
    double *scale)
{
    double working[3];
    if (!image_codec_hdr_apply_matrix(profile->matrix.rgb, native, working)) {
        return false;
    }
    *scale = image_codec_hlg_display_scale(working, 1);
    return isfinite(*scale);
}

/** Reconstructs actual encoded base light; CICP takes precedence over HDR fallback TRCs. */
bool image_icc_pair_decode(const ImageIccPairProfile *profile, const uint16_t codes[3],
    double native[3])
{
    if (!profile || (!profile->tables && !profile->decode) || !codes || !native) {
        return false;
    }
    if (profile->decode) {
        double encoded[3];
        for (unsigned c = 0; c < 3; c++) {
            encoded[c] = codes[c] / (double)UINT16_MAX;
        }
        return profile->decode(profile->context, encoded, native);
    }
    for (unsigned c = 0; c < 3; c++) {
        double code = codes[c] / (double)UINT16_MAX;
        native[c] = profile->transfer == 13 ? profile->tables[c * CURVE_ENTRIES + codes[c]] :
            profile->transfer == 16 ? image_codec_pq_to_linear(code) / WORKING_WHITE_NITS :
            image_codec_hlg_to_linear(code);
    }
    if (profile->transfer == 18) {
        double scale;
        if (!hlg_scale(profile, native, &scale)) {
            return false;
        }
        for (unsigned c = 0; c < 3; c++) {
            native[c] *= scale;
        }
    }
    return true;
}

/** Inverts custom colorants, encodes the base and computes signed endpoint ratios. */
bool image_icc_pair_author(const ImageIccPairProfile *profile, const double sdr[3],
    const double hdr[3], uint16_t codes[3], uint16_t gain[3], double *peak)
{
    double low[3], high[3], decoded[3];
    if (!profile || (!profile->tables && !profile->encode) || !sdr || !hdr || !codes || !gain || !peak ||
        !image_codec_hdr_apply_matrix(profile->inverse, sdr, low) ||
        !image_codec_hdr_apply_matrix(profile->inverse, hdr, high)) {
        return false;
    }
    double limit = (profile->transfer == 18 ? 1000 : 10000) / WORKING_WHITE_NITS;
    for (unsigned c = 0; c < 3; c++) {
        if (low[c] < -1e-6 || low[c] > 1.000001 || high[c] < -1e-6 || high[c] > limit + 1e-6) {
            return false;
        }
        low[c] = fmin(1, fmax(0, low[c]));
        high[c] = fmin(limit, fmax(0, high[c]));
    }
    if (profile->encode) {
        const double *target = profile->transfer == 13 ? low : high;
        double encoded[3];
        if (!profile->encode(profile->context, target, encoded)) {
            return false;
        }
        for (unsigned c = 0; c < 3; c++) {
            if (!isfinite(encoded[c]) || encoded[c] < 0 || encoded[c] > 1) {
                return false;
            }
            codes[c] = (uint16_t)lround(encoded[c] * UINT16_MAX);
        }
        if (!image_icc_pair_decode(profile, codes, decoded)) {
            return false;
        }
        // A reverse LUT may clip or map out-of-gamut samples. Do not publish a
        // different base rendition merely because the CMM returned finite codes.
        double base_limit = profile->transfer == 13 ? 1 : limit;
        for (unsigned c = 0; c < 3; c++) {
            // Include two 16-bit XYZ PCS code steps for the classic LUT's
            // PCS quantization, scaled to the declared reference light.
            double scale = profile->transfer == 13 ? 1 : limit;
            double tolerance = fmax(.0002 + .001 * fmax(1, target[c]),
                2 * scale / 32768);
            if (!isfinite(decoded[c]) || fabs(decoded[c] - target[c]) > tolerance ||
                decoded[c] < -.0001 || decoded[c] > base_limit + .0001) {
                return false;
            }
            decoded[c] = fmax(0, fmin(base_limit, decoded[c]));
        }
        return image_codec_gain_map_author_quantized_pair(low, high, decoded,
            profile->transfer != 13, gain, peak);
    }
    double factor = 0;
    if (profile->transfer == 18) {
        double working[3];
        if (!image_codec_hdr_apply_matrix(profile->matrix.rgb, high, working)) {
            return false;
        }
        double y = (.2126 * working[0] + .7152 * working[1] + .0722 * working[2]) / limit;
        if (!isfinite(y) || y < 0) {
            return false;
        }
        factor = y > 0 ? pow(y, 1 / 1.2 - 1) / limit : 0;
    }
    for (unsigned c = 0; c < 3; c++) {
        if (profile->transfer == 13) {
            codes[c] = nearest_code(profile->tables + c * CURVE_ENTRIES, low[c]);
        } else if (profile->transfer == 16) {
            codes[c] = (uint16_t)lround(image_codec_hdr_pq_encode(high[c] *
                WORKING_WHITE_NITS) * UINT16_MAX);
        } else {
            double scene = high[c] * factor;
            if (!isfinite(scene) || scene > 1.000001) {
                return false;
            }
            scene = fmin(1, scene);
            double code = scene <= 1.0 / 12 ? sqrt(3 * scene) :
                .17883277 * log(12 * scene - .28466892) + .55991073;
            codes[c] = (uint16_t)lround(fmin(1, fmax(0, code)) * UINT16_MAX);
        }
    }
    return image_icc_pair_decode(profile, codes, decoded) &&
        image_codec_gain_map_author_quantized_pair(low, high, decoded,
            profile->transfer != 13, gain, peak);
}
