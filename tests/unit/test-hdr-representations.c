#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gain-map.h"
#include "hdr-transfer.h"

/** Exercises explicit HLG display parameters against analytical reference values. */
static void check_hlg(void)
{
    double scene[3] = {.5, .5, .5};
    double scale;
    assert(image_codec_hlg_display_scale_configured(scene, 9, 600, 1.1, &scale));
    assert(fabs(scale - pow(.5, .1) * 600 / 203) < 1e-10);
    assert(image_codec_hlg_display_scale_configured(scene, 1, 1000, 1.2, &scale));
    assert(fabs(scale - image_codec_hlg_display_scale(scene, 1)) < 1e-10);
    double automatic_gamma;
    assert(image_codec_hlg_resolve_gamma(600, 0, &automatic_gamma));
    assert(automatic_gamma > 1 && automatic_gamma < 1.2);
    assert(!image_codec_hlg_resolve_gamma(100, 0, &automatic_gamma));
    assert(image_codec_hlg_display_scale_configured(scene, 9, 600, 0, &scale));
    double automatic_scale = scale;
    assert(image_codec_hlg_display_scale_for_peak(scene, 9, 600, &scale));
    assert(fabs(scale - automatic_scale) < 1e-12);
    double gamma = 1.2 * pow(1.111, log2(.6));
    assert(fabs(scale - pow(.5, gamma - 1) * 600 / 203) < 1e-10);
    assert(image_codec_hlg_display_scale_for_peak(scene, 9, 2000, &scale));
    gamma = 1.2 * 1.111;
    assert(fabs(scale - pow(.5, gamma - 1) * 2000 / 203) < 1e-10);
    assert(!image_codec_hlg_display_scale_for_peak(scene, 9, 100, &scale));
    assert(!image_codec_hlg_display_scale_for_peak(scene, 9, NAN, &scale));
    assert(!image_codec_hlg_display_scale_for_peak(scene, 9, 10001, &scale));
    scene[0] = 1;
    scene[1] = scene[2] = 0;
    assert(image_codec_hlg_display_scale_configured(scene, 12, 2000, 1.4, &scale));
    assert(fabs(scale - pow(.22897456, .4) * 2000 / 203) < 1e-10);
    memset(scene, 0, sizeof(scene));
    assert(image_codec_hlg_display_scale_configured(scene, 9, 600, 1, &scale));
    assert(fabs(scale - 600.0 / 203) < 1e-10);
    assert(!image_codec_hlg_display_scale_configured(scene, 99, 1000, 1.2, &scale));
    assert(!image_codec_hlg_display_scale_configured(scene, 9, 99, 1.2, &scale));
    assert(!image_codec_hlg_display_scale_configured(scene, 9, 10001, 1.2, &scale));
    assert(!image_codec_hlg_display_scale_configured(scene, 9, 600, .9, &scale));
    assert(!image_codec_hlg_display_scale_configured(scene, 9, 600, NAN, &scale));
    scene[1] = NAN;
    assert(!image_codec_hlg_display_scale_configured(scene, 9, 600, 1.2, &scale));
}

/** Compares ISO reconstruction at base, intermediate and alternate headroom. */
static void check_gain_map_math(void)
{
    uint8_t data[37];
    ImageGainMapMetadata metadata;
    const uint8_t fixture[37] = {0, 0, 0, 0, 0x48, 0, 0, 0, 1,
        0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 6,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0};
    memcpy(data, fixture, sizeof(data));
    assert(image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(metadata.channels == 1 && metadata.alternate_headroom == 2);
    const double base[3] = {.1, .2, .4};
    const double gain[3] = {1.0 / 3, 1.0 / 3, 1.0 / 3};
    double output[3];
    for (int headroom = 0; headroom <= 3; headroom++) {
        assert(image_codec_gain_map_apply(&metadata, base, gain, headroom, output));
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(output[channel] - base[channel] * exp2(fmin(headroom, 2))) < 1e-10);
        }
    }
    metadata.gamma[0] = 2;
    const double nonlinear[3] = {.25, .25, .25};
    assert(image_codec_gain_map_apply(&metadata, base, nonlinear, 2, output));
    assert(fabs(output[0] - .8) < 1e-10);
    assert(!image_codec_gain_map_apply(&metadata, base, nonlinear, NAN, output));
    const double invalid[3] = {1.1, .5, .5};
    assert(!image_codec_gain_map_apply(&metadata, base, invalid, 2, output));
}

/** Rejects truncated, unknown, zero-denominator and ambiguous metadata payloads. */
static void check_gain_map_validation(void)
{
    uint8_t data[37];
    ImageGainMapMetadata metadata;
    const uint8_t fixture[37] = {0, 0, 0, 0, 0x48, 0, 0, 0, 1,
        0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 6,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0};
    memcpy(data, fixture, sizeof(data));
    for (size_t size = 0; size < sizeof(data); size++) {
        assert(!image_codec_gain_map_parse(data, size, &metadata));
    }
    data[4] |= 0x20;
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
    memcpy(data, fixture, sizeof(data));
    memset(data + 5, 0, 4);
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
    memcpy(data, fixture, sizeof(data));
    data[0] = 1;
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
}

/** Verifies forward and backward headroom weighting with unequal offsets. */
static void check_bidirectional_gain(void)
{
    uint8_t data[37];
    ImageGainMapMetadata metadata;
    const uint8_t fixture[37] = {0, 0, 0, 0, 0x48, 0, 0, 0, 1,
        0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 2,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0};
    memcpy(data, fixture, sizeof(data));
    // Swap the exact serialized headroom numerators; the gain remains HDR/SDR.
    memcpy(data + 9, data + 13, 4);
    memset(data + 13, 0, 4);
    assert(image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(metadata.base_headroom == 2 && metadata.alternate_headroom == 0);
    assert(metadata.use_base_color_space);
    const double base[] = {2, 3, 4};
    const double gain[] = {1, 1, 1};
    double output[3];
    for (int headroom = 0; headroom <= 3; headroom++) {
        assert(image_codec_gain_map_apply(&metadata, base, gain, headroom, output));
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(output[channel] - base[channel] * exp2(fmin(headroom, 2) - 2)) < 1e-10);
        }
    }
    metadata.base_offset[0] = .25;
    metadata.alternate_offset[0] = .125;
    assert(image_codec_gain_map_apply(&metadata, base, gain, 0, output));
    assert(fabs(output[0] - ((2.25 / 4) - .125)) < 1e-10);
    assert(image_codec_gain_map_apply(&metadata, base, gain, 2, output));
    assert(output[0] == base[0]);
    assert(image_codec_gain_map_apply(&metadata, base, gain, 1, output));
    assert(fabs(output[0] - ((2.25 / 2) - .125)) < 1e-10);
    // Both rendition headrooms may be nonzero; math uses the declared interval.
    metadata.base_headroom = 1;
    metadata.alternate_headroom = 3;
    metadata.base_offset[0] = metadata.alternate_offset[0] = 0;
    assert(image_codec_gain_map_apply(&metadata, base, gain, 0, output));
    assert(output[0] == base[0]);
    assert(image_codec_gain_map_apply(&metadata, base, gain, 2, output));
    assert(output[0] == 4);
    assert(image_codec_gain_map_apply(&metadata, base, gain, 4, output));
    assert(output[0] == 8);
    metadata.alternate_headroom = metadata.base_headroom;
    assert(!image_codec_gain_map_apply(&metadata, base, gain, 2, output));
    // Alternate math space is recorded, not silently replaced by base RGB.
    data[4] &= (uint8_t)~0x40;
    assert(image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(!metadata.use_base_color_space);
    memcpy(data + 13, data + 9, 4);
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
}

/** Verifies signed RGB gain reconstruction from independently specified ISO metadata. */
static void check_signed_gain(void)
{
    const uint8_t data[77] = {
        0, 0, 0, 0, 0xc8, 0, 1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0,
        255, 254, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 0, 32, 0, 0, 0, 32, 0,
        255, 254, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 0, 32, 0, 0, 0, 32, 0,
        255, 254, 0, 0, 0, 2, 0, 0, 0, 1, 0, 0, 0, 0, 32, 0, 0, 0, 32, 0,
    };
    ImageGainMapMetadata metadata;
    assert(image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(metadata.channels == 3);
    const double base[] = {1.5, 2, 3};
    const double gain[] = {0, .5, 1};
    double high[3], restored[3];
    assert(image_codec_gain_map_apply(&metadata, base, gain, 2, high));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(high[c] - ((base[c] + .125) * exp2(4 * gain[c] - 2) - .125)) < 1e-10);
    }
    metadata.base_headroom = 2;
    metadata.alternate_headroom = 0;
    assert(image_codec_gain_map_apply(&metadata, high, gain, 0, restored));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(restored[c] - base[c]) < 1e-10);
    }
}

/** Checks all supported D65 primary pairs, neutral preservation and no clipping. */
static void check_primary_conversion(void)
{
    const int primaries[] = {1, 9, 12};
    const double source[] = {.2, .4, 2};
    const double white[] = {1, 1, 1};
    double output[3], roundtrip[3];
    for (unsigned first = 0; first < 3; first++) {
        for (unsigned second = 0; second < 3; second++) {
            assert(image_codec_hdr_convert_primaries(source, primaries[first],
                                                     primaries[second], output));
            assert(image_codec_hdr_convert_primaries(output, primaries[second],
                                                     primaries[first], roundtrip));
            for (unsigned channel = 0; channel < 3; channel++) {
                assert(fabs(roundtrip[channel] - source[channel]) < 1e-6);
            }
            assert(image_codec_hdr_convert_primaries(white, primaries[first],
                                                     primaries[second], output));
            for (unsigned channel = 0; channel < 3; channel++) {
                assert(fabs(output[channel] - 1) < 1e-6);
            }
        }
    }
    const double red[] = {1, 0, 0};
    assert(image_codec_hdr_convert_primaries(red, 9, 1, output));
    assert(fabs(output[0] - 1.660491) < 1e-6 && output[1] < 0 && output[2] < 0);
    assert(!image_codec_hdr_convert_primaries(red, 2, 1, output));
    const double invalid[] = {NAN, 0, 0};
    assert(!image_codec_hdr_convert_primaries(invalid, 1, 9, output));
}

/** Checks measured PQ/HLG content light, alpha-independent stored RGB and invalid input. */
static void check_content_light(void)
{
    for (int transfer = 16; transfer <= 18; transfer += 2) {
        ImageHdrLightMeasurement measurement = {0};
        double black[3] = {0, 0, 0};
        double white[3] = {1, 1, 1};
        assert(image_hdr_light_add(&measurement, black, transfer));
        assert(image_hdr_light_add(&measurement, white, transfer));
        int cll, fall;
        assert(image_hdr_light_finish(&measurement, &cll, &fall));
        assert(cll == (transfer == 16 ? 10000 : 1000));
        assert(fall == cll / 2);
        white[1] = NAN;
        assert(!image_hdr_light_add(&measurement, white, transfer));
        assert(measurement.pixels == 2);
    }
    const uint8_t rgba[] = {0, 0, 0, 0, 0, 0, 255, 255,
        0x80, 0x00, 0x80, 0x00, 0x80, 0x00, 0, 0};
    for (int depth = 10; depth <= 16; depth += depth == 12 ? 4 : 2) {
        for (int transfer = 16; transfer <= 18; transfer += 2) {
            int cll, fall;
            unsigned maximum = (1u << depth) - 1;
            double code = ((32768u * (uint64_t)maximum + 32767) / 65535) / (double)maximum;
            double peak = transfer == 16 ? image_codec_pq_to_linear(code) :
                1000 * pow(image_codec_hlg_to_linear(code), 1.2);
            assert(image_hdr_light_measure_rgba16(rgba, 2, depth, transfer, &cll, &fall));
            assert(cll == (int)ceil(peak) && fall == (int)ceil(peak / 2));
            assert(image_hdr_light_measure_rgba16(rgba, 1, depth, transfer, &cll, &fall));
            assert(!cll && !fall);
        }
    }
    // Independent neutral-source reference levels, matching the two TIFF pages.
    const unsigned neutral[] = {64, 192};
    const int expected_light[] = {11, 108};
    for (unsigned i = 0; i < 2; i++) {
        double encoded = neutral[i] / 255.0;
        float linear = (float)pow((encoded + .055) / 1.055, 2.4);
        const float rgb[] = {linear, linear, linear};
        double codes[3];
        assert(image_codec_hdr_codes(rgb, 16, 203, 10000, codes));
        uint8_t pixel[8] = {0, 0, 0, 0, 0, 0, 255, 255};
        for (unsigned c = 0; c < 3; c++) {
            unsigned value = (unsigned)llround(codes[c] * 65535);
            pixel[2 * c] = value >> 8;
            pixel[2 * c + 1] = value;
        }
        int cll, fall;
        assert(image_hdr_light_measure_rgba16(pixel, 1, 10, 16, &cll, &fall));
        assert(cll == expected_light[i] && fall == expected_light[i]);
    }
    int invalid_cll, invalid_fall;
    assert(!image_hdr_light_measure_rgba16(rgba, 0, 10, 16, &invalid_cll, &invalid_fall));
    assert(!image_hdr_light_measure_rgba16(rgba, 2, 8, 16, &invalid_cll, &invalid_fall));
    ImageHdrLightMeasurement black_only = {0};
    const double black[3] = {0, 0, 0};
    int cll, fall;
    assert(!image_hdr_light_finish(&black_only, &cll, &fall));
    assert(image_hdr_light_add(&black_only, black, 16));
    assert(image_hdr_light_finish(&black_only, &cll, &fall) && !cll && !fall);
}

/** Checks analytical reference-display luminance. */
static void check_reference_luminance(void)
{
    double codes[] = {1, 1, 1};
    assert(fabs(image_codec_hdr_code_luminance(codes, 16) - 10000) < 1e-6);
    assert(fabs(image_codec_hdr_code_luminance(codes, 18) - 1000) < .001);
    codes[0] = codes[1] = codes[2] = .5;
    assert(fabs(image_codec_hdr_code_luminance(codes, 18) -
        1000 * pow(1.0 / 12, 1.2)) < 1e-6);
    codes[0] = 1;
    codes[1] = codes[2] = 0;
    assert(fabs(image_codec_hdr_code_luminance(codes, 16) - 2627) < 1e-6);
    codes[0] = NAN;
    assert(isnan(image_codec_hdr_code_luminance(codes, 16)));
}

/** Checks pre-copy decoder layout bounds, including wrong geometry and malicious strides. */
static void check_gain_map_layout(void)
{
    size_t row = 0, bytes = 0;
    assert(image_codec_gain_map_rgba_layout(64, 32, 64, 32, 80, 1, &row, &bytes));
    assert(row == 320 && bytes == 64 * 32 * 4);
    assert(image_codec_gain_map_rgba_layout(64, 32, 64, 32, 80, 2, &row, &bytes));
    assert(row == 640 && bytes == 64 * 32 * 16);
    assert(!image_codec_gain_map_rgba_layout(64, 32, 32, 64, 80, 2, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(64, 32, 64, 32, 63, 1, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(64, 32, 64, 32, SIZE_MAX, 2, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(64, 32, 64, 32, 67108864, 2, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(8193, 8192, 8193, 8192, 8193, 2, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(64, 32, 64, 32, 64, 4, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(0, 32, 0, 32, 64, 1, &row, &bytes));
    assert(!image_codec_gain_map_rgba_layout(64, 32, 64, 32, 64, 1, NULL, &bytes));
}

/** Checks SDR code values against independent transfer reference equations. */
static void check_sdr_transfer(void)
{
    assert(fabs(image_codec_sdr_transfer_decode(.5, 13) - .21404114048223255) < 1e-12);
    assert(fabs(image_codec_sdr_transfer_decode(.5, 8) - .5) < 1e-12);
    for (int transfer = 1; transfer <= 15; transfer++) {
        if (transfer != 1 && transfer != 6 && transfer != 14 && transfer != 15) {
            continue;
        }
        double alpha = transfer == 15 ? 1.0993 : 1.099;
        assert(fabs(image_codec_sdr_transfer_decode(.04, transfer) - .04 / 4.5) < 1e-12);
        assert(fabs(image_codec_sdr_transfer_decode(.5, transfer) -
            pow((.5 + alpha - 1) / alpha, 1 / .45)) < 1e-12);
        assert(fabs(image_codec_sdr_transfer_decode(1, transfer) - 1) < 1e-12);
    }
    assert(isnan(image_codec_sdr_transfer_decode(.5, 2)));
    assert(isnan(image_codec_sdr_transfer_decode(.5, 16)));
}

/** Runs deterministic standalone HDR reference tests. */
int main(void)
{
    check_sdr_transfer();
    check_hlg();
    check_reference_luminance();
    check_gain_map_layout();
    check_content_light();
    check_gain_map_math();
    check_gain_map_validation();
    check_bidirectional_gain();
    check_signed_gain();
    check_primary_conversion();
    puts("HLG references, gain-map reconstruction, and malformed metadata: passed");
    return 0;
}
