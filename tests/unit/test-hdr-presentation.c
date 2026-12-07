#include "hdr-presentation.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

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
    desc.maximum = 1000;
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

/** Exercises transfer accuracy, wide-gamut conversion, validation and cancellation. */
int main(void)
{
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
    verify_feedback();
    puts("HDR and wide-gamut presentation references passed.");
    return 0;
}
