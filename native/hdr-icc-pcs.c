#include "hdr-icc-pcs.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "hdr-icc-mpe.h"

#define MAX_PROFILE_SIZE (16u * 1024u * 1024u)
#define MAX_SPECTRAL_SAMPLES 128u
#define MAX_SPECTRAL_GRID 17u

/** Holds a checked range in an immutable ICC profile. */
typedef struct {
    const uint8_t *data;
    size_t size;
} Tag;

/** Reads an ICC big-endian integer. */
static uint32_t u32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Reads a network-order unsigned short. */
static unsigned u16(const uint8_t *data)
{
    return ((unsigned)data[0] << 8) | data[1];
}

/** Stores a network-order integer. */
static void put32(uint8_t *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        data[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

/** Reads a binary32 sample. */
static float f32(const uint8_t *data)
{
    uint32_t bits = u32(data);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/** Stores a binary32 sample. */
static void put_float(uint8_t *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    put32(data, bits);
}

/** Reads a signed s15Fixed16 coordinate. */
static double fixed(const uint8_t *data)
{
    uint32_t bits = u32(data);
    return (bits > INT32_MAX ? (double)bits - 4294967296.0 : bits) / 65536.0;
}

/** Looks up a unique tag in a bounded profile directory. */
static Tag find_tag(const uint8_t *data, size_t size, const char *name)
{
    Tag result = {0};
    if (!data || size < 132 || size > MAX_PROFILE_SIZE || u32(data) != size) {
        return result;
    }
    unsigned count = u32(data + 128);
    if (count > 1024 || count > (size - 132) / 12) {
        return result;
    }
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = data + 132 + 12 * i;
        if (memcmp(entry, name, 4)) {
            continue;
        }
        size_t offset = u32(entry + 4), length = u32(entry + 8);
        if (result.data || offset % 4 || offset < 132 + 12 * count ||
            offset > size || length < 8 || length > size - offset) {
            return (Tag){0};
        }
        result = (Tag){data + offset, length};
    }
    return result;
}

/** Detects a nonstandard connection without inferring it from the RGB primaries. */
bool image_hdr_icc_pcs_requires_projection(const uint8_t *profile, size_t size)
{
    return profile && size >= 132 && profile[8] == 5 &&
        (u32(profile + 100) || find_tag(profile, size, "svcn").data ||
         find_tag(profile, size, "c2sp").data || find_tag(profile, size, "s2cp").data);
}

/** Checks an explicit zero-offset, three-channel connection matrix. */
static bool matrix_tag(Tag tag, double matrix[3][3])
{
    if (!tag.data || tag.size != 84 || !image_hdr_icc_mpe_supported(tag.data, tag.size, true) ||
        u32(tag.data + 12) != 1 || u32(tag.data + 16) != 24 ||
        memcmp(tag.data + 24, "matf", 4)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        if (f32(tag.data + 72 + 4 * i) != 0) {
            return false;
        }
        for (unsigned j = 0; j < 3; j++) {
            matrix[i][j] = f32(tag.data + 36 + 4 * (3 * i + j));
        }
    }
    return true;
}

/** Checks the forward and reverse adaptation, including their declared white points. */
static bool connection(const uint8_t *profile, size_t size, double matrix[3][3])
{
    const double d50[] = {.9642, 1, .8249};
    Tag white = find_tag(profile, size, "wtpt");
    Tag forward = find_tag(profile, size, "c2sp"), reverse = find_tag(profile, size, "s2cp");
    double source[3], inverse[3][3];
    if (!white.data || white.size != 20 || memcmp(white.data, "XYZ \0\0\0\0", 8)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        source[i] = fixed(white.data + 8 + 4 * i);
        if (source[i] <= 0 || fabs(source[i] - fixed(profile + 68 + 4 * i)) > .005) {
            return false;
        }
    }
    if (fabs(source[1] - 1) > .005) {
        return false;
    }
    if (!forward.data && !reverse.data) {
        if (!u32(profile + 100)) {
            return false;
        }
        for (unsigned i = 0; i < 3; i++) {
            if (fabs(source[i] - d50[i]) > .005) {
                return false;
            }
            for (unsigned j = 0; j < 3; j++) {
                matrix[i][j] = i == j ? 1 : 0;
            }
        }
        return true;
    }
    if (!matrix_tag(forward, matrix) || !matrix_tag(reverse, inverse)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        double mapped = 0;
        for (unsigned j = 0; j < 3; j++) {
            mapped += matrix[i][j] * source[j];
            double product = 0;
            for (unsigned k = 0; k < 3; k++) {
                product += matrix[i][k] * inverse[k][j];
            }
            if (fabs(product - (i == j ? 1 : 0)) > .005) {
                return false;
            }
        }
        if (fabs(mapped - d50[i]) > .005) {
            return false;
        }
    }
    return true;
}

/** Builds an explicit D50 matrix from same-grid observer and relative spectral white data. */
static bool spectral_weights(const uint8_t *profile, size_t size, unsigned n,
    const double adapt[3][3], double weights[3][MAX_SPECTRAL_SAMPLES])
{
    Tag viewing = find_tag(profile, size, "svcn"), white = find_tag(profile, size, "swpt");
    bool emission = !memcmp(profile + 100, "es", 2);
    if (n < 3 || n > MAX_SPECTRAL_SAMPLES || n != u16(profile + 108) ||
        (!emission && memcmp(profile + 100, "rs", 2) && memcmp(profile + 100, "ts", 2)) ||
        !viewing.data || viewing.size != 60 + 16 * n ||
        memcmp(viewing.data, "svcn\0\0\0\0", 8) ||
        memcmp(viewing.data + 12, profile + 104, 6) || u16(viewing.data + 18) ||
        memcmp(viewing.data + 28 + 12 * n, profile + 104, 6) ||
        u16(viewing.data + 34 + 12 * n) || !white.data || white.size != 8 + 4 * n ||
        memcmp(white.data, "fl32\0\0\0\0", 8)) {
        return false;
    }
    // A custom observer requires an explicit standard-PCS conversion.
    if (u32(viewing.data + 8) != 1 && !find_tag(profile, size, "c2sp").data) {
        return false;
    }
    // Identical positive finite wavelength grid within 360–830 nm.
    unsigned start = u16(profile + 104), end = u16(profile + 106);
    if (start < 0x5da0 || end > 0x627c || start >= end) {
        return false;
    }
    const uint8_t *observer = viewing.data + 20;
    const uint8_t *illuminant = viewing.data + 36 + 12 * n;
    double absolute_white[3] = {0}, source_weights[3][MAX_SPECTRAL_SAMPLES];
    for (unsigned j = 0; j < n; j++) {
        double power = f32(illuminant + 4 * j), relative = f32(white.data + 8 + 4 * j);
        if (!isfinite(power) || power < 0 || power > 1000000 ||
            !isfinite(relative) || relative <= 0 || relative > 1000000) {
            return false;
        }
        for (unsigned c = 0; c < 3; c++) {
            double cmf = f32(observer + 4 * (c * n + j));
            if (!isfinite(cmf) || cmf < 0 || cmf > 128) {
                return false;
            }
            absolute_white[c] += cmf * power;
            // Relative spectral coordinates -> absolute -> normalized XYZ.
            // For emission the absolute white is the illuminant spectrum itself.
            source_weights[c][j] = cmf * power / relative;
        }
    }
    if (absolute_white[1] <= 0) {
        return false;
    }
    for (unsigned c = 0; c < 3; c++) {
        if (fabs(absolute_white[c] / absolute_white[1] - fixed(profile + 68 + 4 * c)) > .005) {
            return false;
        }
        for (unsigned j = 0; j < n; j++) {
            double value = 0;
            for (unsigned k = 0; k < 3; k++) {
                value += adapt[c][k] * source_weights[k][j] / absolute_white[1];
            }
            weights[c][j] = value;
        }
    }
    return true;
}

/** Projects a single three-input spectral matrix or CLUT into ordinary XYZ. */
static uint8_t *spectral_mpe(Tag input, unsigned n,
    const double weights[3][MAX_SPECTRAL_SAMPLES], size_t *length)
{
    if (!input.data || input.size < 36 || memcmp(input.data, "mpet\0\0\0\0", 8) ||
        u16(input.data + 8) != 3 || u16(input.data + 10) != n ||
        u32(input.data + 12) != 1 || u32(input.data + 16) != 24 ||
        u32(input.data + 20) != input.size - 24) {
        return NULL;
    }
    const uint8_t *element = input.data + 24;
    if (u32(element + 4) || u16(element + 8) != 3 || u16(element + 10) != n) {
        return NULL;
    }
    bool matrix = !memcmp(element, "matf", 4);
    size_t points = 1, header = matrix ? 12 : 28;
    if (!matrix) {
        if (input.size < 52 || memcmp(element, "clut", 4)) {
            return NULL;
        }
        for (unsigned c = 0; c < 3; c++) {
            if (element[12 + c] < 2 || element[12 + c] > MAX_SPECTRAL_GRID) {
                return NULL;
            }
            points *= element[12 + c];
        }
        for (unsigned i = 15; i < 28; i++) {
            if (element[i]) {
                return NULL;
            }
        }
    } else {
        points = 4;
    }
    if (input.size != 24 + header + 4 * points * n) {
        return NULL;
    }
    *length = 24 + header + 12 * points;
    uint8_t *result = calloc(1, *length);
    if (!result) {
        return NULL;
    }
    memcpy(result, input.data, 24 + header);
    result[11] = result[35] = 3;
    result[10] = result[34] = 0;
    put32(result + 20, (uint32_t)(*length - 24));
    for (size_t p = 0; p < points; p++) {
        for (unsigned c = 0; c < 3; c++) {
            double value = 0;
            for (unsigned j = 0; j < n; j++) {
                size_t index = matrix && p < 3 ? 3 * j + p : p * n + j;
                double sample = f32(element + header + 4 * index);
                if (!isfinite(sample) || fabs(sample) > 128) {
                    free(result);
                    return NULL;
                }
                value += sample * weights[c][j];
            }
            if (!isfinite(value) || fabs(value) > 128) {
                free(result);
                return NULL;
            }
            size_t index = matrix && p < 3 ? 3 * c + p : 3 * p + c;
            put_float(result + 24 + header + 4 * index, (float)value);
        }
    }
    return result;
}

/** Appends an explicit colorimetric connection matrix to a bounded colorimetric MPE. */
static uint8_t *colorimetric_mpe(Tag input, const double matrix[3][3], size_t *length)
{
    if (!image_hdr_icc_mpe_supported(input.data, input.size, true)) {
        return NULL;
    }
    unsigned count = u32(input.data + 12);
    if (count >= 32) {
        return NULL;
    }
    size_t bytes = 16 + 8 * (count + 1) + 60;
    for (unsigned i = 0; i < count; i++) {
        size_t offset = u32(input.data + 16 + 8 * i);
        size_t len = u32(input.data + 20 + 8 * i);
        const uint8_t *element = input.data + offset;
        if (memcmp(element, "matf", 4) && memcmp(element, "clut", 4) &&
            memcmp(element, "xclt", 4) && memcmp(element, "cvst", 4)) {
            return NULL;
        }
        bytes += (len + 3) & ~(size_t)3;
        if (bytes > MAX_PROFILE_SIZE - 236) {
            return NULL;
        }
    }
    uint8_t *result = calloc(1, bytes);
    if (!result) {
        return NULL;
    }
    memcpy(result, input.data, 12);
    put32(result + 12, count + 1);
    size_t cursor = 16 + 8 * (count + 1);
    for (unsigned i = 0; i < count; i++) {
        size_t offset = u32(input.data + 16 + 8 * i);
        size_t len = u32(input.data + 20 + 8 * i);
        put32(result + 16 + 8 * i, (uint32_t)cursor);
        put32(result + 20 + 8 * i, (uint32_t)len);
        memcpy(result + cursor, input.data + offset, len);
        cursor += (len + 3) & ~(size_t)3;
    }
    put32(result + 16 + 8 * count, (uint32_t)cursor);
    put32(result + 20 + 8 * count, 60);
    memcpy(result + cursor, "matf\0\0\0\0\0\3\0\3", 12);
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned j = 0; j < 3; j++) {
            put_float(result + cursor + 12 + 4 * (3 * c + j), (float)matrix[c][j]);
        }
    }
    *length = bytes;
    return result;
}

/** Constructs a private standard-PCS profile; never rewrites the source ICC bytes. */
uint8_t *image_hdr_icc_pcs_project(const uint8_t *profile, size_t size, size_t *result_size)
{
    if (!result_size || !image_hdr_icc_pcs_requires_projection(profile, size) ||
        memcmp(profile + 12, "mntrRGB XYZ ", 12) || memcmp(profile + 36, "acsp", 4)) {
        return NULL;
    }
    const uint8_t zeros[18] = {0};
    if (memcmp(profile + 110, zeros, sizeof(zeros))) {
        return NULL;
    }
    Tag cicp = find_tag(profile, size, "cicp"), lumi = find_tag(profile, size, "lumi");
    double adapt[3][3];
    if (!cicp.data || cicp.size != 12 || !lumi.data || lumi.size != 20 ||
        !connection(profile, size, adapt)) {
        return NULL;
    }
    size_t length = 0;
    uint8_t *mpe;
    Tag input = find_tag(profile, size, "D2B1");
    if (u32(profile + 100)) {
        unsigned n = u16(profile + 102);
        double weights[3][MAX_SPECTRAL_SAMPLES];
        if (!spectral_weights(profile, size, n, adapt, weights)) {
            return NULL;
        }
        mpe = spectral_mpe(input, n, weights, &length);
    } else {
        Tag colorimetric = find_tag(profile, size, "A2B1");
        if (colorimetric.data) {
            input = colorimetric;
        }
        mpe = colorimetric_mpe(input, adapt, &length);
    }
    if (!mpe || length > MAX_PROFILE_SIZE - 236 ||
        !image_hdr_icc_mpe_supported(mpe, length, true)) {
        free(mpe);
        return NULL;
    }
    *result_size = 236 + length;
    uint8_t *result = calloc(1, *result_size);
    if (!result) {
        free(mpe);
        return NULL;
    }
    memcpy(result, profile, 128);
    put32(result, (uint32_t)*result_size);
    memset(result + 84, 0, 44);
    put32(result + 68, 0xf6d6);
    put32(result + 72, 0x10000);
    put32(result + 76, 0xd32d);
    put32(result + 128, 4);
    const char *names[] = {"cicp", "wtpt", "lumi", "D2B1"};
    const unsigned offsets[] = {180, 192, 212, 236};
    const size_t lengths[] = {12, 20, 20, length};
    for (unsigned i = 0; i < 4; i++) {
        uint8_t *entry = result + 132 + 12 * i;
        memcpy(entry, names[i], 4);
        put32(entry + 4, offsets[i]);
        put32(entry + 8, (uint32_t)lengths[i]);
    }
    memcpy(result + 180, cicp.data, 12);
    memcpy(result + 192, "XYZ ", 4);
    memcpy(result + 200, result + 68, 12);
    memcpy(result + 212, lumi.data, 20);
    memcpy(result + 236, mpe, length);
    free(mpe);
    return result;
}
