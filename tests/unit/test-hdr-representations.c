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

/** Exercises out-of-sRGB working samples and both gain-map reconstruction endpoints. */
static void check_wide_pairs(void)
{
    const double low[] = {.6, .01, .01}, high[] = {2.4, .04, .04};
    for (int primaries = 9; primaries <= 12; primaries += 3) {
        double sdr[3], hdr[3];
        assert(image_codec_hdr_convert_primaries(low, primaries, 1, sdr));
        assert(image_codec_hdr_convert_primaries(high, primaries, 1, hdr));
        assert(sdr[1] < 0 && hdr[1] < 0);
        for (int transfer = 13; transfer <= 18; transfer += transfer == 13 ? 3 : 2) {
            uint16_t base[3], gain[3];
            double peak;
            assert(!image_codec_gain_map_author_pair(sdr, hdr, transfer, base, gain, &peak));
            if (primaries == 12 && transfer == 18) {
                assert(!image_codec_gain_map_author_pair_primaries(sdr, hdr, transfer,
                    primaries, base, gain, &peak));
                continue;
            }
            assert(image_codec_gain_map_author_pair_primaries(sdr, hdr, transfer,
                primaries, base, gain, &peak));
            uint8_t bytes[77];
            ImageGainMapMetadata metadata;
            assert(image_codec_gain_map_pack_pair(2, transfer != 13, bytes));
            assert(image_codec_gain_map_parse(bytes, sizeof(bytes), &metadata));
            double decoded[3], samples[3], result[3];
            for (unsigned c = 0; c < 3; c++) {
                double code = base[c] / 65535.0;
                samples[c] = gain[c] / 65535.0;
                decoded[c] = transfer == 13 ? (code <= .04045 ? code / 12.92 :
                    pow((code + .055) / 1.055, 2.4)) : transfer == 16 ?
                    image_codec_pq_to_linear(code) / 203 : image_codec_hlg_to_linear(code);
            }
            if (transfer == 18) {
                double scale = image_codec_hlg_display_scale(decoded, 9);
                for (unsigned c = 0; c < 3; c++) {
                    decoded[c] *= scale;
                }
            }
            for (unsigned endpoint = 0; endpoint < 2; endpoint++) {
                assert(image_codec_gain_map_apply(&metadata, decoded, samples, endpoint * 2, result));
                const double *expected = endpoint ? high : low;
                for (unsigned c = 0; c < 3; c++) {
                    assert(fabs(result[c] - expected[c]) < .004);
                }
            }
        }
    }
}

/** Checks custom-profile gain ratios against the exact quantized linear base. */
static void check_custom_pair_ratios(void)
{
    const double low[] = {.1, .7, 0}, high[] = {2.2, .08, .5};
    uint16_t gain[3];
    double peak;
    assert(image_codec_gain_map_author_icc_ratios(low, high, gain, &peak));
    assert(peak == high[0]);
    uint8_t bytes[77];
    ImageGainMapMetadata metadata;
    assert(image_codec_gain_map_pack_pair(2, false, bytes));
    assert(image_codec_gain_map_parse(bytes, sizeof(bytes), &metadata));
    double samples[3], result[3];
    for (unsigned c = 0; c < 3; c++) {
        samples[c] = gain[c] / 65535.0;
    }
    assert(image_codec_gain_map_apply(&metadata, low, samples, 2, result));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(result[c] - high[c]) < .002);
    }
    const double invalid[] = {NAN, 0, 0};
    const double excessive[] = {1.01, 0, 0};
    assert(!image_codec_gain_map_author_icc_ratios(invalid, high, gain, &peak));
    assert(!image_codec_gain_map_author_icc_ratios(excessive, high, gain, &peak));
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

/** Checks independent opaque Ultra HDR inputs without invoking the external codec. */
static void check_ultra_pair_samples(void)
{
    const float low[] = {0, .25f, 1, 1};
    float high[] = {4, .125f, 2, 1};
    uint8_t base[4];
    float hdr[4];
    assert(image_codec_gain_map_ultra_samples(low, high, base, hdr));
    assert(base[0] == 0 && base[1] == 137 && base[2] == 255 && base[3] == 255);
    for (unsigned c = 0; c < 4; c++) {
        assert(hdr[c] == high[c]);
    }
    high[3] = .5f;
    assert(!image_codec_gain_map_ultra_samples(low, high, base, hdr));
    high[3] = 1;
    high[0] = NAN;
    assert(!image_codec_gain_map_ultra_samples(low, high, base, hdr));
    high[0] = 50;
    assert(!image_codec_gain_map_ultra_samples(low, high, base, hdr));
    high[0] = -1;
    assert(!image_codec_gain_map_ultra_samples(low, high, base, hdr));
    const double native_low[] = {.08, .75, .16};
    const double native_high[] = {.16, 1.5, .32};
    for (int primaries = 9; primaries <= 12; primaries += 3) {
        double working_low[3], working_high[3];
        assert(image_codec_hdr_convert_primaries(native_low, primaries, 1, working_low));
        assert(image_codec_hdr_convert_primaries(native_high, primaries, 1, working_high));
        assert(working_low[0] < 0);
        float wide_low[] = {working_low[0], working_low[1], working_low[2], 1};
        float wide_high[] = {working_high[0], working_high[1], working_high[2], 1};
        assert(!image_codec_gain_map_ultra_samples(wide_low, wide_high, base, hdr));
        assert(image_codec_gain_map_ultra_samples_primaries(wide_low, wide_high,
            primaries, base, hdr));
        for (unsigned c = 0; c < 3; c++) {
            double expected = 1.055 * pow(native_low[c], 1 / 2.4) - .055;
            assert(abs((int)base[c] - (int)lround(expected * 255)) <= 1);
            assert(fabs(hdr[c] - native_high[c]) < 1e-6);
        }
        assert(base[3] == 255 && hdr[3] == 1);
        assert(!image_codec_gain_map_ultra_samples_primaries(wide_low, wide_high, 2, base, hdr));
        wide_low[3] = .5f;
        assert(!image_codec_gain_map_ultra_samples_primaries(wide_low, wide_high,
            primaries, base, hdr));
    }
}

/** Checks native JPEG XL metadata ranges and analytical reference-display luminance. */
static void check_jxl_tone(void)
{
    assert(image_codec_jxl_tone_valid(10000, .01, 203, false));
    assert(image_codec_jxl_tone_valid(1000, 0, .5, true));
    assert(!image_codec_jxl_tone_valid(1000, 0, 1001, false));
    assert(!image_codec_jxl_tone_valid(1000, 1001, 0, false));
    assert(!image_codec_jxl_tone_valid(1000, 0, 1.01, true));
    assert(!image_codec_jxl_tone_valid(1000, NAN, 0, false));
    assert(!image_codec_jxl_tone_valid(INFINITY, 0, 0, false));
    assert(image_codec_jxl_tone_matches(203, 203));
    assert(image_codec_jxl_tone_matches(.25, .25));
    assert(!image_codec_jxl_tone_matches(0, .000001));
    assert(!image_codec_jxl_tone_matches(203, 200));
    assert(!image_codec_jxl_tone_matches(.25, NAN));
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
    check_jxl_tone();
    check_gain_map_layout();
    check_content_light();
    check_ultra_pair_samples();
    check_gain_map_math();
    check_gain_map_validation();
    check_bidirectional_gain();
    check_authored_profiles();
    check_hlg_gain_map_authoring();
    check_primary_conversion();
    check_independent_pairs();
    check_wide_pairs();
    check_custom_pair_ratios();
    puts("HLG references, gain-map authoring/reconstruction, and malformed metadata: passed");
    return 0;
}
