#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>

#include <glib.h>
#include <openjpeg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hdr-transfer.h"
#include "jp2-precision.h"

/** Writes a bounded integer fixture field in the requested byte order. */
static void put(uint8_t *bytes, uint32_t value, unsigned count, bool big)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[big ? count - 1 - index : index] = (uint8_t)(value >> (8 * index));
    }
}

/** Checks ordinary unsigned JPEG 2000 sample grids and rejects retired authoring layouts. */
static void verify_components(const char *path)
{
    uint16_t samples[5 * 3 * 3];
    for (unsigned index = 0; index < 45; index++) {
        samples[index] = 32768;
    }
    const char *retired[] = {"signed-rgb", "signed-gray", "ycbcr422", "ycbcr420"};
    for (unsigned index = 0; index < G_N_ELEMENTS(retired); index++) {
        assert(!image_jp2_write_samples_quality(path, 5, 3, 3, 16, samples, 12,
            retired[index], false, false, 95));
    }
    const unsigned depths[] = {10, 12, 16};
    for (unsigned index = 0; index < G_N_ELEMENTS(depths); index++) {
        unsigned depth = depths[index];
        assert(image_jp2_write_samples_quality(path, 5, 3, 3, 16, samples, depth,
            "rgb", false, true, 100));
        opj_dparameters_t parameters;
        opj_set_default_decoder_parameters(&parameters);
        opj_codec_t *codec = opj_create_decompress(OPJ_CODEC_JP2);
        opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
        opj_image_t *image = NULL;
        assert(codec && stream && opj_setup_decoder(codec, &parameters));
        assert(opj_read_header(stream, codec, &image) && opj_decode(codec, stream, image));
        assert(opj_end_decompress(codec, stream));
        assert(image->numcomps == 3);
        for (unsigned channel = 0; channel < image->numcomps; channel++) {
            opj_image_comp_t *component = &image->comps[channel];
            assert(component->prec == depth && !component->sgnd);
            assert(component->dx == 1 && component->dy == 1);
            assert(component->w == 5 && component->h == 3);
            assert(component->data[0] == (int32_t)(1U << (depth - 1)));
        }
        opj_image_destroy(image);
        opj_stream_destroy(stream);
        opj_destroy_codec(codec);
    }
}

/** Checks strict recognition of standard gray ICC curve and luminance tag payloads. */
static void verify_gray_profile(void)
{
    const unsigned curve = 168, luminance = curve + 8204, white = luminance + 20;
    const unsigned length = white + 20;
    uint8_t *profile = g_try_malloc0_n(length, 1);
    assert(profile);
    put(profile, length, 4, true);
    memcpy(profile + 12, "mntrGRAYXYZ ", 12);
    memcpy(profile + 36, "acsp", 4);
    put(profile + 128, 3, 4, true);
    memcpy(profile + 132, "kTRC", 4);
    put(profile + 136, curve, 4, true);
    put(profile + 140, 8204, 4, true);
    memcpy(profile + 144, "lumi", 4);
    put(profile + 148, luminance, 4, true);
    put(profile + 152, 20, 4, true);
    memcpy(profile + 156, "wtpt", 4);
    put(profile + 160, white, 4, true);
    put(profile + 164, 20, 4, true);
    memcpy(profile + curve, "curv", 4);
    put(profile + curve + 8, 4096, 4, true);
    memcpy(profile + luminance, "XYZ ", 4);
    memcpy(profile + white, "XYZ ", 4);
    put(profile + white + 8, 63190, 4, true);
    put(profile + white + 12, 65536, 4, true);
    put(profile + white + 16, 54061, 4, true);
    for (int transfer = 16; transfer <= 18; transfer += 2) {
        put(profile + luminance + 12, (transfer == 16 ? 10000U : 1000U) * 65536, 4, true);
        for (unsigned index = 0; index < 4096; index++) {
            put(profile + curve + 12 + 2 * index,
                image_codec_hdr_gray_curve_sample(transfer, index), 2, true);
        }
        assert(image_codec_hdr_gray_profile(profile, length) == transfer);
        profile[curve + 12] ^= 1;
        assert(!image_codec_hdr_gray_profile(profile, length));
        profile[curve + 12] ^= 1;
    }
    g_free(profile);
}

/** Exercises final native sample and HDR profile contracts. */
int main(void)
{
    char target[] = "/tmp/imagekit-final-target-XXXXXX";
    int descriptor = mkstemp(target);
    assert(descriptor >= 0 && !close(descriptor));
    verify_components(target);
    verify_gray_profile();
    unlink(target);
    return 0;
}
