#undef NDEBUG
#include "hdr-icc-matrix.h"

#include <assert.h>
#include <math.h>
#include <string.h>

#define PROFILE_BYTES 284u
#define COLORANT_OFFSET 180u
#define ADAPTATION_OFFSET 240u

/** Writes an ICC network-order integer. */
static void put_u32(uint8_t *bytes, uint32_t value)
{
    for (unsigned index = 0; index < 4; index++) {
        bytes[index] = (uint8_t)(value >> (24 - index * 8));
    }
}

/** Writes a signed ICC fixed-point number. */
static void put_fixed(uint8_t *bytes, double value)
{
    put_u32(bytes, (uint32_t)(int32_t)lround(value * 65536));
}

/** Builds a minimal D50 colorant table with sRGB or P3 primaries and Bradford adaptation. */
static void make_profile(uint8_t profile[PROFILE_BYTES], bool p3)
{
    const double srgb[3][3] = {{.43607, .22249, .01392},
                               {.38506, .71690, .09706},
                               {.14308, .06061, .71410}};
    const double display_p3[3][3] = {{.5151, .2412, -.00105},
                                     {.29197, .69224, .04188},
                                     {.15713, .06656, .78407}};
    const double adaptation[] = {1.04793, .02295, -.05019, .02963, .99043,
                                 -.01707, -.00924, .01506, .75187};
    const char *names[] = {"rXYZ", "gXYZ", "bXYZ"};
    memset(profile, 0, PROFILE_BYTES);
    put_u32(profile, PROFILE_BYTES);
    memcpy(profile + 16, "RGB XYZ ", 8);
    memcpy(profile + 36, "acsp", 4);
    put_u32(profile + 128, 4);
    for (unsigned channel = 0; channel < 3; channel++) {
        uint8_t *tag = profile + 132 + channel * 12;
        unsigned offset = COLORANT_OFFSET + channel * 20;
        memcpy(tag, names[channel], 4);
        put_u32(tag + 4, offset);
        put_u32(tag + 8, 20);
        memcpy(profile + offset, "XYZ ", 4);
        for (unsigned axis = 0; axis < 3; axis++) {
            put_fixed(profile + offset + 8 + axis * 4,
                      p3 ? display_p3[channel][axis] : srgb[channel][axis]);
        }
    }
    memcpy(profile + 168, "chad", 4);
    put_u32(profile + 172, ADAPTATION_OFFSET);
    put_u32(profile + 176, 44);
    memcpy(profile + ADAPTATION_OFFSET, "sf32", 4);
    for (unsigned index = 0; index < 9; index++) {
        put_fixed(profile + ADAPTATION_OFFSET + 8 + index * 4, adaptation[index]);
    }
}

/** Checks identity, wide-gamut conversion and native HLG luminance weights. */
static void test_colorants(void)
{
    uint8_t profile[PROFILE_BYTES];
    ImageHdrIccMatrix matrix;
    make_profile(profile, false);
    assert(image_codec_hdr_icc_matrix(profile, sizeof profile, 16, &matrix));
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned column = 0; column < 3; column++) {
            assert(fabs(matrix.rgb[row][column] - (row == column ? 1 : 0)) < .001);
        }
    }
    assert(image_codec_hdr_icc_matrix(profile, sizeof profile, 18, &matrix));
    assert(fabs(matrix.luminance[0] - .2126) < .001);
    assert(fabs(matrix.luminance[1] - .7152) < .001);
    assert(fabs(matrix.luminance[2] - .0722) < .001);
    make_profile(profile, true);
    assert(image_codec_hdr_icc_matrix(profile, sizeof profile, 18, &matrix));
    assert(matrix.rgb[0][0] > 1.2 && matrix.rgb[0][1] < -.2);
    assert(fabs(matrix.luminance[0] - .229) < .002);
}

/** Rejects malformed profiles, ambiguous transforms and unverified HLG white points. */
static void test_rejections(void)
{
    uint8_t profile[PROFILE_BYTES];
    ImageHdrIccMatrix matrix;
    make_profile(profile, false);
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile - 1, 16, &matrix));
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile, 13, &matrix));
    put_u32(profile + 172, UINT32_MAX);
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile, 16, &matrix));
    make_profile(profile, false);
    memcpy(profile + 168, "A2B0", 4);
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile, 16, &matrix));
    make_profile(profile, false);
    memcpy(profile + 168, "rXYZ", 4);
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile, 16, &matrix));
    make_profile(profile, false);
    put_u32(profile + 128, 3);
    assert(image_codec_hdr_icc_matrix(profile, sizeof profile, 16, &matrix));
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile, 18, &matrix));
    make_profile(profile, false);
    memset(profile + COLORANT_OFFSET + 8, 0, 12);
    assert(!image_codec_hdr_icc_matrix(profile, sizeof profile, 16, &matrix));
}

/** Verifies custom gamut round trips and rejection of unstable inverses. */
static void test_inverse(void)
{
    uint8_t profile[PROFILE_BYTES];
    ImageHdrIccMatrix matrix;
    double inverse[3][3];
    make_profile(profile, true);
    assert(image_codec_icc_linear_matrix(profile, sizeof profile, false, &matrix));
    assert(image_codec_hdr_invert_matrix(matrix.rgb, inverse));
    const double original[3] = {4.5, .1, 2.3};
    double converted[3];
    assert(image_codec_hdr_apply_matrix(matrix.rgb, original, converted));
    assert(image_codec_hdr_apply_matrix(inverse, converted, converted));
    for (unsigned channel = 0; channel < 3; channel++) {
        assert(fabs(converted[channel] - original[channel]) < 1e-10);
    }
    double singular[3][3] = {{1, 1, 0}, {1, 1, 0}, {0, 0, 1}};
    assert(!image_codec_hdr_invert_matrix(singular, inverse));
    singular[0][0] = NAN;
    assert(!image_codec_hdr_invert_matrix(singular, inverse));
    const double invalid[3] = {INFINITY, 1, 0};
    assert(!image_codec_hdr_apply_matrix(matrix.rgb, invalid, converted));
}

/** Executes the independent ICC colorant regression cases. */
int main(void)
{
    test_colorants();
    test_rejections();
    test_inverse();
    return 0;
}
