#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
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
    assert(image_codec_gain_map_pack(2, 6, data));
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
    assert(image_codec_gain_map_pack(2, 6, data));
    for (size_t size = 0; size < sizeof(data); size++) {
        assert(!image_codec_gain_map_parse(data, size, &metadata));
    }
    data[4] |= 0x20;
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(image_codec_gain_map_pack(2, 6, data));
    memset(data + 5, 0, 4);
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(image_codec_gain_map_pack(2, 6, data));
    data[0] = 1;
    assert(!image_codec_gain_map_parse(data, sizeof(data), &metadata));
    assert(!image_codec_gain_map_pack(0, 6, data));
    assert(!image_codec_gain_map_pack(2, 17, data));
    assert(!image_codec_gain_map_pack(NAN, 6, data));
}

/** Verifies forward and backward headroom weighting with unequal offsets. */
static void check_bidirectional_gain(void)
{
    uint8_t data[37];
    ImageGainMapMetadata metadata;
    assert(image_codec_gain_map_pack(2, 2, data));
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

/** Independently decodes a 16-bit sRGB or ST 2084 base sample for reference checks. */
static double decode_base_sample(uint16_t sample, bool hdr_base)
{
    double code = sample / 65535.0;
    if (!hdr_base) {
        return code <= .04045 ? code / 12.92 : pow((code + .055) / 1.055, 2.4);
    }
    const double m1 = 2610.0 / 16384;
    const double m2 = 2523.0 / 32;
    const double c1 = 3424.0 / 4096;
    const double c2 = 2413.0 / 128;
    const double c3 = 2392.0 / 128;
    double power = pow(code, 1 / m2);
    return 10000.0 / 203 * pow(fmax(0, power - c1) / (c2 - c3 * power), 1 / m1);
}

/** Tests every authored profile against analytical SDR and HDR targets. */
static void check_authored_profiles(void)
{
    const double samples[][3] = {
        {0, 0, 0}, {.00001, .02, .2}, {.1, .2, .4}, {8, 3, .5}, {10000.0 / 203, 1, 0}
    };
    const unsigned channel_counts[] = {1, 3};
    for (unsigned direction = 0; direction < 2; direction++) {
        bool hdr_base = direction != 0;
        for (unsigned profile = 0; profile < 2; profile++) {
            unsigned channels = channel_counts[profile];
            uint8_t payload[77];
            size_t length = 17 + 20 * channels;
            ImageGainMapMetadata metadata;
            assert(image_codec_gain_map_pack_rendition(6, 6, hdr_base, channels, payload,
                                                       length));
            assert(image_codec_gain_map_parse(payload, length, &metadata));
            assert(metadata.channels == channels && metadata.use_base_color_space);
            assert(metadata.base_headroom == (hdr_base ? 6 : 0));
            assert(metadata.alternate_headroom == (hdr_base ? 0 : 6));
            assert(!image_codec_gain_map_pack_rendition(6, 6, hdr_base, channels, payload,
                                                        length - 1));
            for (size_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index++) {
                const double *rgb = samples[index];
                uint16_t base_codes[3];
                uint16_t gain_codes[3] = {0, 0, 0};
                double peak;
                assert(image_codec_gain_map_author_pixel(rgb, hdr_base, channels, base_codes,
                                                          gain_codes, &peak));
                assert(peak == fmax(rgb[0], fmax(rgb[1], rgb[2])));
                double base[3];
                double gain[3];
                double actual[3];
                for (unsigned channel = 0; channel < 3; channel++) {
                    base[channel] = decode_base_sample(base_codes[channel], hdr_base);
                    gain[channel] = gain_codes[channels == 1 ? 0 : channel] / 65535.0;
                }
                assert(image_codec_gain_map_apply(&metadata, base, gain, 6, actual));
                for (unsigned channel = 0; channel < 3; channel++) {
                    // PQ and sRGB quantization errors grow with absolute sample luminance.
                    assert(fabs(actual[channel] - rgb[channel]) < .006);
                }
                assert(image_codec_gain_map_apply(&metadata, base, gain, 0, actual));
                for (unsigned channel = 0; channel < 3; channel++) {
                    double expected = rgb[channel] / (1 + (channels == 1 ? peak : rgb[channel]));
                    assert(fabs(actual[channel] - expected) < .0002);
                }
            }
        }
    }
    uint8_t legacy[37];
    uint8_t extended[37];
    assert(image_codec_gain_map_pack(3, 6, legacy));
    assert(image_codec_gain_map_pack_rendition(3, 6, false, 1, extended, sizeof(extended)));
    assert(!memcmp(legacy, extended, sizeof(legacy)));
    assert(!image_codec_gain_map_pack_rendition(3, 6, false, 2, extended, sizeof(extended)));
    uint16_t base[3];
    uint16_t gain[3];
    double peak;
    const double invalid[][3] = {{NAN, 1, 2}, {-1, 1, 2}, {50, 1, 2}, {1, INFINITY, 0}};
    for (size_t index = 0; index < sizeof(invalid) / sizeof(invalid[0]); index++) {
        assert(!image_codec_gain_map_author_pixel(invalid[index], true, 3, base, gain, &peak));
    }
    assert(!image_codec_gain_map_author_pixel(samples[0], false, 2, base, gain, &peak));
}

/** Checks HLG-base authoring against an independent BT.2100 inverse transfer. */
static void check_hlg_gain_map_authoring(void)
{
    const double samples[][3] = {
        {0, 0, 0}, {.001, .003, .01}, {.1, .2, .4}, {2, 1.5, .5},
        {1000.0 / 203, 1000.0 / 203, 1000.0 / 203}
    };
    for (unsigned profile = 0; profile < 2; profile++) {
        unsigned channels = profile ? 3 : 1;
        for (size_t index = 0; index < sizeof(samples) / sizeof(samples[0]); index++) {
            uint16_t base_codes[3];
            uint16_t gain_codes[3];
            double peak;
            double expected[3];
            assert(image_codec_gain_map_author_hlg_pixel(samples[index], channels, base_codes,
                                                         gain_codes, &peak));
            assert(image_codec_hdr_convert_primaries(samples[index], 1, 9, expected));
            assert(fabs(peak - fmax(expected[0], fmax(expected[1], expected[2]))) < 1e-8);
            double scene[3];
            for (unsigned channel = 0; channel < 3; channel++) {
                double code = base_codes[channel] / 65535.0;
                scene[channel] = code <= .5 ? code * code / 3 :
                    (exp((code - .55991073) / .17883277) + .28466892) / 12;
            }
            double scale = pow(.2627 * scene[0] + .6780 * scene[1] + .0593 * scene[2], .2) *
                1000 / 203;
            double base[3];
            double gain[3];
            for (unsigned channel = 0; channel < 3; channel++) {
                base[channel] = scene[channel] * scale;
                gain[channel] = gain_codes[channels == 1 ? 0 : channel] / 65535.0;
                assert(fabs(base[channel] - expected[channel]) < .0005);
            }
            uint8_t payload[77];
            size_t length = 17 + 20 * channels;
            ImageGainMapMetadata metadata;
            assert(image_codec_gain_map_pack_rendition(3, 6, true, channels, payload, length));
            assert(image_codec_gain_map_parse(payload, length, &metadata));
            double alternate[3];
            assert(image_codec_gain_map_apply(&metadata, base, gain, 0, alternate));
            for (unsigned channel = 0; channel < 3; channel++) {
                double target = expected[channel] / (1 + (channels == 1 ? peak : expected[channel]));
                assert(fabs(alternate[channel] - target) < .0002);
            }
            assert(image_codec_gain_map_apply(&metadata, base, gain, 3, alternate));
            for (unsigned channel = 0; channel < 3; channel++) {
                assert(alternate[channel] == base[channel]);
            }
        }
    }
    uint16_t base[3] = {17, 18, 19};
    uint16_t gain[3] = {20, 21, 22};
    double peak = 23;
    const double invalid[][3] = {{NAN, 0, 0}, {-1, 0, 0}, {6, 6, 6}, {0, 0, 5}};
    for (size_t index = 0; index < sizeof(invalid) / sizeof(invalid[0]); index++) {
        assert(!image_codec_gain_map_author_hlg_pixel(invalid[index], 3, base, gain, &peak));
        assert(base[0] == 17 && gain[0] == 20 && peak == 23);
    }
    assert(!image_codec_gain_map_author_hlg_pixel(samples[0], 2, base, gain, &peak));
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

/** Verifies independent endpoints, signed gains, black samples and invalid input rejection. */
static void check_independent_pairs(void)
{
    const double sdr[][3] = {{0, .8, .5}, {.9, .1, 0}, {.2, .3, .4}, {0, 0, 0}};
    const double hdr[][3] = {{3, 0, .25}, {.1, 2, 0}, {.7, .02, 1.5}, {0, 0, 0}};
    const int transfers[] = {13, 16, 18};
    for (unsigned mode = 0; mode < 3; mode++) {
        int transfer = transfers[mode];
        uint8_t data[77];
        assert(image_codec_gain_map_pack_pair(2, transfer != 13, data));
        ImageGainMapMetadata metadata;
        assert(image_codec_gain_map_parse(data, sizeof(data), &metadata));
        assert(metadata.channels == 3 && metadata.minimum[0] == -16);
        for (unsigned pixel = 0; pixel < 4; pixel++) {
            uint16_t base[3], gain[3];
            double peak;
            assert(image_codec_gain_map_author_pair(sdr[pixel], hdr[pixel], transfer,
                                                    base, gain, &peak));
            double decoded[3], samples[3], output[3], expected[3];
            for (unsigned channel = 0; channel < 3; channel++) {
                double code = base[channel] / 65535.0;
                samples[channel] = gain[channel] / 65535.0;
                if (transfer == 13) {
                    decoded[channel] = code <= .04045 ? code / 12.92 :
                        pow((code + .055) / 1.055, 2.4);
                } else if (transfer == 16) {
                    decoded[channel] = image_codec_pq_to_linear(code) / 203;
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
            for (unsigned endpoint = 0; endpoint < 2; endpoint++) {
                const double *target = endpoint ? hdr[pixel] : sdr[pixel];
                assert(image_codec_hdr_convert_primaries(target, 1, transfer == 18 ? 9 : 1,
                                                         expected));
                assert(image_codec_gain_map_apply(&metadata, decoded, samples, endpoint * 2,
                                                  output));
                for (unsigned channel = 0; channel < 3; channel++) {
                    assert(fabs(output[channel] - expected[channel]) < .003);
                }
            }
        }
    }
    uint16_t base[3], gain[3];
    double peak;
    const double invalid[] = {NAN, 0, 0};
    const double excessive[] = {1.1, 0, 0};
    assert(!image_codec_gain_map_author_pair(invalid, hdr[0], 13, base, gain, &peak));
    assert(!image_codec_gain_map_author_pair(excessive, hdr[0], 16, base, gain, &peak));
    assert(!image_codec_gain_map_author_pair(sdr[0], hdr[0], 8, base, gain, &peak));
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

/** Runs deterministic standalone HDR reference tests. */
int main(void)
{
    check_hlg();
    check_content_light();
    check_gain_map_math();
    check_gain_map_validation();
    check_bidirectional_gain();
    check_authored_profiles();
    check_hlg_gain_map_authoring();
    check_primary_conversion();
    check_independent_pairs();
    puts("HLG references, gain-map authoring/reconstruction, and malformed metadata: passed");
    return 0;
}
