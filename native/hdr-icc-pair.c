#include "hdr-icc-pair.h"

#include <math.h>
#include <string.h>

#include <glib.h>

#include "binary-fields.h"
#include "gain-map.h"
#include "hdr-transfer.h"

#define CURVE_ENTRIES 65536u
#define MAX_PAIR_PROFILE_BYTES (1024u * 1024u)

/** Reads a signed fixed-point ICC parameter. */
static double fixed(const uint8_t *p)
{
    uint32_t value = image_read_be32(p);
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
        unsigned count = image_read_be32(curve + 8);
        if (count > 65536 || size != 12 + 2u * count) {
            return false;
        }
        if (!count) {
            *value = x;
        } else if (count == 1) {
            double gamma = image_read_be16(curve + 12) / 256.0;
            if (gamma < .0625 || gamma > 16) {
                return false;
            }
            *value = pow(x, gamma);
        } else {
            double position = x * (count - 1);
            unsigned low = (unsigned)position;
            unsigned high = low + (low + 1 < count);
            *value = (image_read_be16(curve + 12 + 2 * low) * (1 - (position - low)) +
                image_read_be16(curve + 12 + 2 * high) * (position - low)) / 65535.0;
        }
    } else if (!memcmp(curve, "para", 4)) {
        unsigned type = image_read_be16(curve + 8);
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
    unsigned count = image_read_be32(data + 128);
    const char *names[] = {"rTRC", "gTRC", "bTRC"};
    bool cicp = false;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = data + 132 + 12 * i;
        size_t offset = image_read_be32(entry + 4), length = image_read_be32(entry + 8);
        if (offset > size || length > size - offset) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            const uint8_t *other = data + 132 + 12 * j;
            size_t start = image_read_be32(other + 4), end = start + image_read_be32(other + 8);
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
    candidate.tables = g_try_malloc_n(3 * CURVE_ENTRIES, sizeof(double));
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

/** Releases the GLib-owned, borrowed-profile-independent curve storage. */
void image_icc_pair_clear(ImageIccPairProfile *profile)
{
    if (profile) {
        if (profile->destroy) {
            profile->destroy(profile->context);
        }
        g_free(profile->tables);
        memset(profile, 0, sizeof(*profile));
    }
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
            profile->transfer == 16 ? image_codec_pq_to_linear(code) / IMAGE_WORKING_WHITE_NITS :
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

