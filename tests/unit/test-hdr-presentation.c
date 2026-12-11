#include "hdr-presentation.h"
#include "hdr-transfer.h"

#include <assert.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/** Compares a neutral pixel with independent reference-transfer values. */
static void neutral_reference(ImagePresentationEncoding encoding, float luminance, double expected)
{
    float input[] = {luminance, luminance, luminance, .375f};
    float output[4];
    assert(image_presentation_convert_rgba(input, output, sizeof input, encoding, NULL, NULL));
    for (unsigned channel = 0; channel < 3; channel++) {
        assert(fabs(output[channel] - expected) < .00005);
    }
    assert(output[3] == input[3]);
}

/** Checks the shared working-space curve without GTK or libvips dependencies. */
static void verify_working_curve(void)
{
    const double placements[] = {1.6, .9, 2.4};
    const double neutral[] = {2, 2, 2};
    const double saturated[] = {3, -.2, .5};
    const double malformed[] = {NAN, 0, 0};
    double output[3];
    for (int mode = 0; mode < 3; mode++) {
        assert(image_codec_tone_placement(mode) == placements[mode]);
        assert(image_codec_tone_map_rgb(neutral, 1, mode, output));
        double expected = 2 * placements[mode] / (1 + 2 * placements[mode]);
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(output[channel] - expected) < 1e-12);
        }
        assert(image_codec_tone_map_rgb(saturated, 1, mode, output));
        double luminance = .2126 * saturated[0] + .7152 * saturated[1] + .0722 * saturated[2];
        expected = luminance * placements[mode] / (1 + luminance * placements[mode]);
        assert(fabs(.2126 * output[0] + .7152 * output[1] + .0722 * output[2] - expected) < 1e-12);
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(output[channel] >= 0 && output[channel] <= 1);
        }
    }
    assert(!image_codec_tone_map_rgb(malformed, 1, 0, output));
    assert(!image_codec_tone_map_rgb(neutral, 99, 0, output));
    assert(!image_codec_tone_map_rgb(neutral, 1, 3, output));
}

/** Checks luminance-only placement before the destination LUT performs color conversion. */
static void verify_unbounded_curve(void)
{
    const double samples[] = {-.2, 2.4, .1};
    const double luminance = .2126 * samples[0] + .7152 * samples[1] + .0722 * samples[2];
    const double bad[] = {NAN, 0, 1};
    double output[3];
    for (int mode = 0; mode < 3; mode++) {
        double placement = image_codec_tone_placement(mode);
        assert(image_codec_tone_map_unbounded_rgb(samples, mode, output));
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(output[channel] - samples[channel] * placement /
                (1 + luminance * placement)) < 1e-12);
        }
        assert(output[0] < 0);
        assert(fabs(.2126 * output[0] + .7152 * output[1] + .0722 * output[2] -
            luminance * placement / (1 + luminance * placement)) < 1e-12);
    }
    assert(!image_codec_tone_map_unbounded_rgb(bad, 0, output));
    assert(!image_codec_tone_map_unbounded_rgb(samples, 3, output));
}

/** Ensures export gamut mapping preserves colors that are outside SDR sRGB. */
static void verify_destination_gamut(void)
{
    const int primaries[] = {9, 12};
    const double green[] = {0, 2, 0};
    for (unsigned index = 0; index < sizeof primaries / sizeof primaries[0]; index++) {
        int gamut = primaries[index];
        double input[3];
        double mapped[3];
        double actual[3];
        double expected[3];
        double srgb[3];
        assert(image_codec_hdr_convert_primaries(green, gamut, 1, input));
        assert(image_codec_tone_map_working_rgb(input, gamut, 0, mapped));
        assert(image_codec_hdr_convert_primaries(mapped, 1, gamut, actual));
        assert(image_codec_tone_map_rgb(green, gamut, 0, expected));
        assert(image_codec_tone_map_working_rgb(input, 1, 0, srgb));
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(actual[channel] - expected[channel]) < 1e-6);
        }
        assert(mapped[0] < -.01 && srgb[0] >= 0);
    }
    double output[3];
    assert(!image_codec_tone_map_working_rgb(green, 99, 0, output));
    assert(!image_codec_tone_map_working_rgb(green, 9, 3, output));
}

/** Verifies a non-CICP luminance basis preserves the curve and bounded chroma. */
static void verify_weighted_curve(void)
{
    const double weights[] = {.297344, .627360, .075296};
    const double input[] = {-.2, 2.4, .1};
    const double neutral[] = {2, 2, 2};
    double output[3];
    for (int mode = 0; mode < 3; mode++) {
        assert(image_codec_tone_map_weighted_rgb(input, weights, mode, output));
        double light = weights[0] * input[0] + weights[1] * input[1] + weights[2] * input[2];
        double scaled = light * image_codec_tone_placement(mode);
        double actual = 0;
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(output[channel] >= 0 && output[channel] <= 1);
            actual += weights[channel] * output[channel];
        }
        assert(fabs(actual - scaled / (1 + scaled)) < 1e-12);
        assert(image_codec_tone_map_weighted_rgb(neutral, weights, mode, output));
        double expected = 2 * image_codec_tone_placement(mode);
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(output[channel] - expected / (1 + expected)) < 1e-12);
        }
    }
    const double invalid[] = {NAN, 0, 1};
    assert(!image_codec_tone_map_weighted_rgb(input, invalid, 0, output));
    assert(!image_codec_tone_map_weighted_rgb(input, weights, 3, output));
}

/** Checks cancellation at the start of conversion. */
static bool canceled(void *data)
{
    return data != NULL;
}

/** Verifies normalized feedback without connecting to a compositor. */
static void verify_feedback(void)
{
    ImageOutputDescription desc = {0};
    desc.parametric = desc.primaries_valid = desc.transfer_supported = true;
    desc.primaries = 9;
    desc.transfer = 16;
    assert(image_presentation_classify(&desc) == 2);
    desc.has_luminance = true;
    desc.reference = 203;
    desc.maximum = 10000;
    assert(image_presentation_classify(&desc) == 2);
    desc.reference = 100;
    assert(image_presentation_classify(&desc) == 0);
    desc.reference = 203;
    desc.maximum = 100;
    assert(image_presentation_classify(&desc) == 0);
    desc.maximum = 1000;
    desc.transfer = 0;
    assert(image_presentation_classify(&desc) == 0);
    desc.transfer = 18;
    assert(image_presentation_classify(&desc) == 4);
    desc.transfer = 8;
    assert(image_presentation_classify(&desc) == 0);
    desc.maximum = 203;
    desc.target_maximum = 1000;
    assert(image_presentation_classify(&desc) == 3);
    desc.target_maximum = 203;
    assert(image_presentation_classify(&desc) == 6);
    desc.primaries = 12;
    assert(image_presentation_classify(&desc) == 5);
    desc.icc = true;
    assert(image_presentation_classify(&desc) == 0);
    desc.icc = false;
    desc.transfer_supported = false;
    assert(image_presentation_classify(&desc) == 0);
    const int32_t p3[] = {680000, 320000, 265000, 690000, 150000, 60000, 312700, 329000};
    const int32_t bt2020[] = {708000, 292000, 170000, 797000, 131000, 46000, 312700, 329000};
    assert(image_hdr_matches_p3(p3) && !image_hdr_matches_bt2020(p3));
    assert(image_hdr_matches_bt2020(bt2020) && !image_hdr_matches_p3(bt2020));
}

/** Checks target-gamut mapping against independently known primary and neutral values. */
static void verify_tone_mapping(void)
{
    // Linear sRGB coordinates of a 2-unit Display P3 red. Its original negative
    // sRGB channels must not be compressed until after conversion to P3.
    const float p3_red[] = {2.44988f, -.084114f, -.039276f, .375f};
    const float bt2020_red[] = {3.320982f, -.249100f, -.036302f, .625f};
    float output[4];
    assert(image_presentation_convert_rgba(p3_red, output, sizeof p3_red,
        IMAGE_PRESENTATION_P3_TONE_MAPPED, NULL, NULL));
    assert(fabs(output[0] - 1) < .0001);
    // A bounded primary above the shoulder is compressed around mapped luminance.
    double mapped = 1.6 * (2 * .22897456) / (1 + 1.6 * (2 * .22897456));
    assert(fabs(.22897456 * output[0] + .69173852 * output[1] + .07928691 * output[2]
        - mapped) < .0001);
    assert(fabs(output[1] - output[2]) < .0001 && output[3] == p3_red[3]);
    assert(image_presentation_convert_rgba(bt2020_red, output, sizeof bt2020_red,
        IMAGE_PRESENTATION_BT2020_TONE_MAPPED, NULL, NULL));
    mapped = 1.6 * (2 * .26270021) / (1 + 1.6 * (2 * .26270021));
    assert(fabs(output[0] - 1) < .0001);
    assert(fabs(.26270021 * output[0] + .67799807 * output[1] + .05930172 * output[2]
        - mapped) < .0001);
    assert(fabs(output[1] - output[2]) < .0001 && output[3] == bt2020_red[3]);

    // Compare all three exposure placements, with no additional HDR-to-SDR pass.
    const float neutral[] = {2, 2, 2, .5f};
    const double placements[] = {1.6, .9, 2.4};
    for (int tone = IMAGE_TONE_AUTOMATIC; tone <= IMAGE_TONE_BRIGHT; tone++) {
        double expected = 2 * placements[tone] / (1 + 2 * placements[tone]);
        assert(image_presentation_convert_with_tone(neutral, output, sizeof neutral,
            IMAGE_PRESENTATION_P3_TONE_MAPPED, tone, NULL, NULL));
        for (unsigned channel = 0; channel < 3; channel++) {
            assert(fabs(output[channel] - expected) < .00005);
        }
        assert(output[3] == neutral[3]);
    }
    // HLG SDR transport is tone mapped once, then encoded with the HLG OOTF.
    assert(image_presentation_convert_rgba(neutral, output, sizeof neutral,
        IMAGE_PRESENTATION_HLG_TONE_MAPPED, NULL, NULL));
    double scene = image_codec_hlg_to_linear(output[0]);
    assert(fabs(pow(scene, 1.2) * 1000 / 203 - 3.2 / 4.2) < .00005);
    assert(output[3] == neutral[3]);
    assert(!image_presentation_convert_with_tone(neutral, output, sizeof neutral,
        IMAGE_PRESENTATION_P3_TONE_MAPPED, 100, NULL, NULL));
    // Canvas working-space fallback must use the same curve, not merely relabel HDR.
    const float extended[] = {3, -.2f, .5f, .375f};
    const double rgb[] = {extended[0], extended[1], extended[2]};
    double reference[3];
    assert(image_codec_tone_map_rgb(rgb, 1, IMAGE_TONE_AUTOMATIC, reference));
    assert(image_presentation_convert_rgba(extended, output, sizeof extended,
        IMAGE_PRESENTATION_SRGB_TONE_MAPPED, NULL, NULL));
    for (unsigned channel = 0; channel < 3; channel++) {
        assert(fabs(output[channel] - reference[channel]) < .000001);
    }
    assert(output[3] == extended[3]);
    assert(!image_presentation_convert_rgba(extended, output, sizeof extended,
        IMAGE_PRESENTATION_SRGB_TONE_MAPPED, canceled, output));
    assert(!image_presentation_convert_rgba(neutral, output, sizeof neutral,
        IMAGE_PRESENTATION_P3_TONE_MAPPED, canceled, output));
}

/** Evaluates the original scalar compression independently of the optimized branches. */
static void scalar_reference(const float pixel[4], int primaries, bool tone_map,
    ImagePresentationTone tone, double ceiling, float output[4])
{
    const double rgb[] = {pixel[0], pixel[1], pixel[2]};
    double values[3];
    assert(image_codec_hdr_convert_primaries(rgb, 1, primaries, values));
    double neutral = primaries == 12 ?
        .22897456 * values[0] + .69173852 * values[1] + .07928691 * values[2] :
        .26270021 * values[0] + .67799807 * values[1] + .05930172 * values[2];
    neutral = fmax(0, neutral);
    if (tone_map) {
        double placement = tone == IMAGE_TONE_HIGHLIGHTS ? .9 : tone == IMAGE_TONE_BRIGHT ? 2.4 : 1.6;
        double ratio = placement / (1 + placement * neutral);
        double mapped = neutral * ratio;
        double chroma[3];
        double scale = 1;
        for (unsigned channel = 0; channel < 3; channel++) {
            chroma[channel] = values[channel] * ratio - mapped;
            if (chroma[channel] > 0) {
                scale = fmin(scale, (1 - mapped) / chroma[channel]);
            } else if (chroma[channel] < 0) {
                scale = fmin(scale, -mapped / chroma[channel]);
            }
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            output[channel] = (float)fmin(1, fmax(0, mapped + scale * chroma[channel]));
        }
    } else {
        double minimum = fmin(values[0], fmin(values[1], values[2]));
        if (minimum < 0) {
            double saturation = neutral > 0 ? neutral / (neutral - minimum) : 0;
            for (unsigned channel = 0; channel < 3; channel++) {
                values[channel] = neutral + saturation * (values[channel] - neutral);
            }
        }
        double maximum = fmax(values[0], fmax(values[1], values[2]));
        double scale = maximum > ceiling ? ceiling / maximum : 1;
        for (unsigned channel = 0; channel < 3; channel++) {
            output[channel] = (float)fmin(ceiling, fmax(0, values[channel] * scale));
        }
    }
    output[3] = pixel[3];
}

/** Confirms exact float output on bounded, clipped, extreme and signed-zero samples. */
static void verify_optimized_compression(void)
{
    const float samples[][4] = {
        {.1f, .3f, .7f, .375f}, {0, 0, 0, 0}, {-0.f, -0.f, -0.f, -0.f},
        {1, 1, 1, 1}, {1.22494f, -.042057f, -.019638f, .5f},
        {-.5f, 2, 8, .25f}, {-4, -2, -1, 1},
        {FLT_MAX, FLT_MAX, FLT_MAX, .75f}, {FLT_MAX, -FLT_MAX, FLT_MIN, 1},
        {FLT_MIN, 0, FLT_MIN, .125f}
    };
    const ImagePresentationEncoding encodings[] = {
        IMAGE_PRESENTATION_LINEAR, IMAGE_PRESENTATION_P3, IMAGE_PRESENTATION_BT2020_SDR,
        IMAGE_PRESENTATION_P3_TONE_MAPPED, IMAGE_PRESENTATION_BT2020_TONE_MAPPED
    };
    for (unsigned i = 0; i < sizeof encodings / sizeof encodings[0]; i++) {
        ImagePresentationEncoding encoding = encodings[i];
        int primaries = encoding == IMAGE_PRESENTATION_P3 ||
            encoding == IMAGE_PRESENTATION_P3_TONE_MAPPED ? 12 : 9;
        double ceiling = encoding == IMAGE_PRESENTATION_LINEAR ? 10000.0 / 203 : 1;
        bool tone_map = encoding >= IMAGE_PRESENTATION_P3_TONE_MAPPED;
        for (int tone = IMAGE_TONE_AUTOMATIC; tone <= IMAGE_TONE_BRIGHT; tone++) {
            float actual[sizeof samples / sizeof(float)];
            memcpy(actual, samples, sizeof samples);
            assert(image_presentation_convert_with_tone(actual, actual, sizeof actual,
                encoding, tone, NULL, NULL));
            for (unsigned pixel = 0; pixel < sizeof samples / sizeof samples[0]; pixel++) {
                float expected[4];
                scalar_reference(samples[pixel], primaries, tone_map, tone, ceiling, expected);
                assert(memcmp(expected, actual + pixel * 4, sizeof expected) == 0);
            }
        }
    }
}

/** Exercises transfer accuracy, wide-gamut conversion, validation and cancellation. */
int main(void)
{
    verify_working_curve();
    verify_unbounded_curve();
    verify_destination_gamut();
    verify_weighted_curve();
    neutral_reference(IMAGE_PRESENTATION_SRGB_TONE_MAPPED, 2, 3.2 / 4.2);
    neutral_reference(IMAGE_PRESENTATION_PQ, 1, .580689);
    neutral_reference(IMAGE_PRESENTATION_PQ, 1000.f / 203, .751827);
    neutral_reference(IMAGE_PRESENTATION_LINEAR, 1, 1);
    neutral_reference(IMAGE_PRESENTATION_LINEAR, 1000.f / 203, 1000. / 203);
    neutral_reference(IMAGE_PRESENTATION_HLG, 1, .749877);
    neutral_reference(IMAGE_PRESENTATION_HLG, 1000.f / 203, 1);
    neutral_reference(IMAGE_PRESENTATION_HLG_SDR, 2, .749877);
    neutral_reference(IMAGE_PRESENTATION_BT2020_SDR, 2, 1);
    const float red[] = {1.22494f, -.042057f, -.019638f, .5f};
    float output[4];
    assert(image_presentation_convert_rgba(red, output, sizeof red, IMAGE_PRESENTATION_P3, NULL, NULL));
    assert(fabs(output[0] - 1) < .0001 && fabs(output[1]) < .0001 && fabs(output[2]) < .0001);
    assert(output[3] == .5f);
    assert(!image_presentation_convert_rgba(red, output, 3, IMAGE_PRESENTATION_P3, NULL, NULL));
    assert(!image_presentation_convert_rgba(red, output, sizeof red, IMAGE_PRESENTATION_P3, canceled, output));
    const float invalid[] = {NAN, 0, 0, 1};
    assert(!image_presentation_convert_rgba(invalid, output, sizeof invalid, IMAGE_PRESENTATION_LINEAR, NULL, NULL));
    const float alpha[] = {0, 0, 0, 2};
    assert(!image_presentation_convert_rgba(alpha, output, sizeof alpha, IMAGE_PRESENTATION_PQ, NULL, NULL));
    verify_tone_mapping();
    verify_optimized_compression();
    verify_feedback();
    puts("HDR and wide-gamut presentation references passed.");
    return 0;
}
