#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>

#include <glib.h>
#include <openjpeg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "collection-writer.h"
#include "hdr-transfer.h"
#include "jp2-precision.h"
#include "portable-samples.h"

/** Writes a bounded integer fixture field in the requested byte order. */
static void put(uint8_t *bytes, uint32_t value, unsigned count, bool big)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[big ? count - 1 - index : index] = (uint8_t)(value >> (8 * index));
    }
}

/** Checks JPEG 2000 component signs, geometry and precision with OpenJPEG itself. */
static void verify_components(const char *path)
{
    uint16_t samples[5 * 3 * 3];
    for (unsigned index = 0; index < 45; index++) {
        samples[index] = 32768;
    }
    const char *layouts[] = {"signed-rgb", "signed-gray", "ycbcr422", "ycbcr420"};
    for (unsigned index = 0; index < 4; index++) {
        bool signed_samples = index < 2;
        assert(image_jp2_write_samples_quality(path, 5, 3, 3, 16, samples, 12,
            layouts[index], false, signed_samples, 95));
        opj_dparameters_t parameters;
        opj_set_default_decoder_parameters(&parameters);
        opj_codec_t *codec = opj_create_decompress(OPJ_CODEC_JP2);
        opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
        opj_image_t *image = NULL;
        assert(codec && stream && opj_setup_decoder(codec, &parameters));
        assert(opj_read_header(stream, codec, &image) && opj_decode(codec, stream, image));
        assert(opj_end_decompress(codec, stream));
        assert(image->numcomps == (index == 1 ? 1U : 3U));
        for (unsigned channel = 0; channel < image->numcomps; channel++) {
            opj_image_comp_t *component = &image->comps[channel];
            unsigned dx = index >= 2 && channel ? 2 : 1;
            unsigned dy = index == 3 && channel ? 2 : 1;
            assert(component->prec == 12 && component->sgnd == signed_samples);
            assert(component->dx == dx && component->dy == dy);
            assert(component->w == (5 + dx - 1) / dx && component->h == (3 + dy - 1) / dy);
            if (signed_samples) {
                assert(component->data[0] == 0);
            }
        }
        if (!signed_samples) {
            assert(image->color_space == OPJ_CLRSPC_SYCC);
            assert(!image_jp2_write_samples_quality(path, 5, 3, 3, 16, samples, 12,
                layouts[index], true, false, 95));
        }
        opj_image_destroy(image);
        opj_stream_destroy(stream);
        opj_destroy_codec(codec);
    }
}

/** Checks explicit portable sample grids, tuple headers and off-grid rejection. */
static void verify_portable(const char *path)
{
    const uint16_t pixels[] = {0, 0, 0, 65535, 65535, 65535, 65535, 0};
    assert(image_portable_write_samples(path, "pam", "blackandwhite-alpha", 2, 1,
        4, 16, pixels, true));
    FILE *file = fopen(path, "rb");
    char header[128];
    assert(file);
    size_t length = fread(header, 1, sizeof(header) - 1, file);
    header[length] = 0;
    assert(strstr(header, "TUPLTYPE BLACKANDWHITE_ALPHA\nENDHDR\n"));
    assert(length >= 4 && !memcmp(header + length - 4, "\0\1\1\0", 4));
    fclose(file);
    const uint16_t rgb[] = {0, 0, 0, 65535, 65535, 65535};
    const char *grids[] = {"maxval-1", "maxval-31", "maxval-100", "maxval-1023",
        "maxval-4095", "maxval-65535"};
    for (unsigned index = 0; index < 6; index++) {
        assert(image_portable_write_samples(path, "pgm", grids[index], 2, 1,
            3, 16, rgb, true));
    }
    const uint16_t off_grid[] = {1, 1, 1};
    assert(!image_portable_write_samples(path, "pgm", "maxval-31", 1, 1, 3, 16,
        off_grid, true));
    assert(!image_portable_write_samples(path, "ppm", "maxval-65536", 1, 1, 3, 16,
        off_grid, false));
}

/** Creates a canonical one-entry DIB icon for collection-directory verification. */
static void stage_ico(FILE *file, unsigned edge, unsigned depth)
{
    unsigned colors = depth == 32 ? 0 : 1U << depth;
    unsigned length = 62 + colors * 4 + (((edge * depth + 31) / 32 +
        (edge + 31) / 32) * 4) * edge;
    uint8_t *icon = g_try_malloc0_n(length, 1);
    assert(icon);
    icon[2] = 1;
    icon[4] = 1;
    icon[6] = icon[7] = (uint8_t)edge;
    icon[8] = (uint8_t)colors;
    icon[10] = 1;
    icon[12] = (uint8_t)depth;
    put(icon + 14, length - 22, 4, false);
    icon[18] = 22;
    icon[22] = 40;
    put(icon + 26, edge, 4, false);
    put(icon + 30, edge * 2, 4, false);
    icon[34] = 1;
    icon[36] = (uint8_t)depth;
    uint8_t record[8] = {0};
    put(record + 4, length, 4, true);
    assert(fwrite(record, 1, 8, file) == 8 && fwrite(icon, 1, length, file) == length);
    g_free(icon);
}

/** Verifies combined ICO entries and rejects duplicate dimensions. */
static void verify_icons(const char *source, const char *target)
{
    const unsigned depths[] = {1, 4, 8, 32};
    const char *formats[] = {"ico-indexed1", "ico-indexed4", "ico-indexed8", "ico-dib"};
    for (unsigned index = 0; index < 4; index++) {
        for (unsigned duplicate = 0; duplicate <= 1; duplicate++) {
            FILE *file = fopen(source, "wb");
            const uint8_t header[12] = {'I','A','S','1',0,0,0,2,0,0,0,0};
            assert(file && fwrite(header, 1, 12, file) == 12);
            stage_ico(file, 16, depths[index]);
            stage_ico(file, duplicate ? 16 : 32, depths[index]);
            assert(!fclose(file));
            CollectionInput input;
            assert(image_collection_open(&input, source));
            assert(image_icon_collection_write(&input, target, formats[index]) == !duplicate);
            image_collection_close(&input);
            if (!duplicate) {
                file = fopen(target, "rb");
                uint8_t directory[38];
                assert(file && fread(directory, 1, sizeof(directory), file) == sizeof(directory));
                assert(directory[4] == 2 && directory[6] == 16 && directory[22] == 32);
                fclose(file);
            } else {
                assert(access(target, F_OK) != 0);
            }
        }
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

/** Exercises final native sample, icon and HDR profile contracts. */
int main(void)
{
    char source[] = "/tmp/imagekit-final-source-XXXXXX";
    char target[] = "/tmp/imagekit-final-target-XXXXXX";
    int descriptor = mkstemp(source);
    assert(descriptor >= 0 && !close(descriptor));
    descriptor = mkstemp(target);
    assert(descriptor >= 0 && !close(descriptor));
    verify_components(target);
    verify_portable(target);
    verify_icons(source, target);
    verify_gray_profile();
    unlink(source);
    unlink(target);
    return 0;
}
