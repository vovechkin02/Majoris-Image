#include "hdr-icc-matrix.h"

#include <math.h>
#include <string.h>

#define ICC_MAX_BYTES (16u * 1024u * 1024u)
#define ICC_MAX_TAGS 1024u
#define ICC_HEADER_BYTES 128u
#define ICC_TAG_BYTES 12u
#define ICC_FIXED_SCALE 65536.0

/** Reads an unsigned ICC network-order integer. */
static uint32_t read_u32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
        ((uint32_t)bytes[2] << 8) | bytes[3];
}

/** Reads a signed s15Fixed16Number without implementation-defined casts. */
static double read_fixed(const uint8_t *bytes)
{
    uint32_t raw = read_u32(bytes);
    double value = raw;
    if (raw > INT32_MAX) {
        value -= 4294967296.0;
    }
    return value / ICC_FIXED_SCALE;
}

/** Checks a four-byte tag signature for an alternate LUT transform. */
static bool has_lut_signature(const uint8_t *tag)
{
    return !memcmp(tag, "A2B", 3) || !memcmp(tag, "B2A", 3) ||
        !memcmp(tag, "D2B", 3) || !memcmp(tag, "B2D", 3);
}

/** Finds the unique required matrix tags and rejects LUT-based profiles. */
static bool read_colorants(const uint8_t *profile, size_t size, double xyz[3][3],
                           bool *d65)
{
    const char *names[] = {"rXYZ", "gXYZ", "bXYZ"};
    const uint8_t *colorants[3] = {NULL};
    const uint8_t *adaptation = NULL;
    uint32_t count = read_u32(profile + ICC_HEADER_BYTES);
    if (!count || count > ICC_MAX_TAGS || count > (size - 132) / ICC_TAG_BYTES) {
        return false;
    }
    size_t table_end = 132 + (size_t)count * ICC_TAG_BYTES;
    for (uint32_t index = 0; index < count; index++) {
        const uint8_t *tag = profile + 132 + (size_t)index * ICC_TAG_BYTES;
        uint32_t offset = read_u32(tag + 4);
        uint32_t length = read_u32(tag + 8);
        if (offset < table_end || offset > size || length > size - offset ||
            offset % 4 || length < 8 || has_lut_signature(tag)) {
            return false;
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            if (!memcmp(tag, names[channel], 4)) {
                if (colorants[channel] || length != 20 ||
                    memcmp(profile + offset, "XYZ \0\0\0\0", 8)) {
                    return false;
                }
                colorants[channel] = profile + offset + 8;
            }
        }
        if (!memcmp(tag, "chad", 4)) {
            if (adaptation || length != 44 || memcmp(profile + offset, "sf32\0\0\0\0", 8)) {
                return false;
            }
            adaptation = profile + offset + 8;
        }
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        if (!colorants[channel]) {
            return false;
        }
        for (unsigned axis = 0; axis < 3; axis++) {
            xyz[axis][channel] = read_fixed(colorants[channel] + axis * 4);
            if (fabs(xyz[axis][channel]) > 4) {
                return false;
            }
        }
    }
    // ICC PCS is D50. Verify the white sum instead of treating arbitrary
    // malformed colorants as an absolute-light transformation.
    const double d50[] = {.9642, 1, .8249};
    for (unsigned axis = 0; axis < 3; axis++) {
        double white = xyz[axis][0] + xyz[axis][1] + xyz[axis][2];
        if (fabs(white - d50[axis]) > .005) {
            return false;
        }
    }
    *d65 = false;
    if (adaptation) {
        // Bradford D65 to ICC D50, as used in standard RGB matrix profiles.
        const double expected[] = {1.04793, .02295, -.05019, .02963, .99043,
                                   -.01707, -.00924, .01506, .75187};
        *d65 = true;
        for (unsigned index = 0; index < 9; index++) {
            if (fabs(read_fixed(adaptation + index * 4) - expected[index]) > .002) {
                *d65 = false;
            }
        }
    }
    return true;
}

/** Converts validated PCS colorants to D65 linear working RGB without clipping. */
bool image_codec_icc_linear_matrix(const uint8_t *profile, size_t size, bool require_d65,
                                   ImageHdrIccMatrix *matrix)
{
    if (!profile || !matrix || size < 132 || size > ICC_MAX_BYTES ||
        read_u32(profile) != size || memcmp(profile + 16, "RGB XYZ ", 8) ||
        memcmp(profile + 36, "acsp", 4)) {
        return false;
    }
    double xyz[3][3];
    bool d65;
    if (!read_colorants(profile, size, xyz, &d65) || (require_d65 && !d65)) {
        return false;
    }
    double determinant = xyz[0][0] * (xyz[1][1] * xyz[2][2] - xyz[1][2] * xyz[2][1]) -
        xyz[0][1] * (xyz[1][0] * xyz[2][2] - xyz[1][2] * xyz[2][0]) +
        xyz[0][2] * (xyz[1][0] * xyz[2][1] - xyz[1][1] * xyz[2][0]);
    if (fabs(determinant) < .0001) {
        return false;
    }
    const double adapt[3][3] = {
        {.955512588928, -.023072975173, .063309084713},
        {-.028324759310, 1.009942926401, .021054438751},
        {.012328703175, -.020535307654, 1.330713689918}
    };
    const double working[3][3] = {
        {3.240969941905, -1.537383177570, -.498610760293},
        {-.969243636281, 1.875967501508, .041555057407},
        {.055630079697, -.203976958889, 1.056971514243}
    };
    double native[3][3] = {{0}};
    ImageHdrIccMatrix result = {0};
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) {
            for (unsigned axis = 0; axis < 3; axis++) {
                native[row][column] += adapt[row][axis] * xyz[axis][column];
            }
        }
    }
    double total = native[1][0] + native[1][1] + native[1][2];
    if (total < .995 || total > 1.005) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        result.luminance[channel] = native[1][channel] / total;
        if (require_d65 && (result.luminance[channel] < 0 ||
                              result.luminance[channel] > 1)) {
            return false;
        }
        for (unsigned row = 0; row < 3; row++) {
            for (unsigned axis = 0; axis < 3; axis++) {
                result.rgb[row][channel] += working[row][axis] * native[axis][channel];
            }
            if (fabs(result.rgb[row][channel]) > 8) {
                return false;
            }
        }
    }
    *matrix = result;
    return true;
}

/** Enforces the explicit HDR transfer contract before extracting linear colorants. */
bool image_codec_hdr_icc_matrix(const uint8_t *profile, size_t size, int transfer,
                                ImageHdrIccMatrix *matrix)
{
    return (transfer == 16 || transfer == 18) &&
        image_codec_icc_linear_matrix(profile, size, transfer == 18, matrix);
}

/** Inverts a bounded color matrix using its adjugate and determinant. */
bool image_codec_hdr_invert_matrix(const double matrix[3][3], double inverse[3][3])
{
    if (!matrix || !inverse) {
        return false;
    }
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) {
            if (!isfinite(matrix[row][column]) || fabs(matrix[row][column]) > 8) {
                return false;
            }
        }
    }
    double adjugate[3][3];
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) {
            unsigned first_row = (column + 1) % 3;
            unsigned second_row = (column + 2) % 3;
            unsigned first_column = (row + 1) % 3;
            unsigned second_column = (row + 2) % 3;
            adjugate[row][column] =
                matrix[first_row][first_column] * matrix[second_row][second_column] -
                matrix[first_row][second_column] * matrix[second_row][first_column];
        }
    }
    double determinant = 0;
    for (unsigned column = 0; column < 3; column++) {
        determinant += matrix[0][column] * adjugate[column][0];
    }
    if (!isfinite(determinant) || fabs(determinant) < .0001) {
        return false;
    }
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) {
            adjugate[row][column] /= determinant;
            if (!isfinite(adjugate[row][column]) || fabs(adjugate[row][column]) > 8) {
                return false;
            }
        }
    }
    memcpy(inverse, adjugate, sizeof(adjugate));
    return true;
}

/** Transforms finite linear-light samples without modifying output on failure. */
bool image_codec_hdr_apply_matrix(const double matrix[3][3], const double rgb[3],
                                  double output[3])
{
    if (!matrix || !rgb || !output) {
        return false;
    }
    double result[3] = {0};
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned channel = 0; channel < 3; channel++) {
            result[row] += matrix[row][channel] * rgb[channel];
        }
        if (!isfinite(result[row])) {
            return false;
        }
    }
    memcpy(output, result, sizeof(result));
    return true;
}
