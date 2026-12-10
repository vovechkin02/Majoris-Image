#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <png.h>

#include "png-gain-map.h"
#include "gain-map.h"
#include "hdr-transfer.h"
#include "hdr-icc-matrix.h"

/** Generates an independent 8-bit PNG map carrier using the documented chunk layout. */
static void write_fixture(const char *path, bool invalid)
{
    char *map = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&map, &length);
    assert(stream);
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png_create_info_struct(png);
    assert(png && info && !setjmp(png_jmpbuf(png)));
    png_init_io(png, stream);
    png_set_IHDR(png, info, 1, 1, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    png_write_info(png, info);
    // Independent ISO version-zero, shared denominator metadata; RGB pixels
    // share parameter values but their gain samples are not necessarily equal.
    const uint8_t metadata[37] = {0, 0, 0, 0, 0x48, 0, 0, 0, 1,
        0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 2,
        0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0};
    png_write_chunk(png, (const png_byte *)"gmAP", metadata, sizeof(metadata));
    uint8_t gain[] = {0, 128, 255};
    png_write_row(png, gain);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    assert(!fclose(stream));

    FILE *file = fopen(path, "wb");
    assert(file);
    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    info = png_create_info_struct(png);
    assert(png && info && !setjmp(png_jmpbuf(png)));
    png_init_io(png, file);
    png_set_IHDR(png, info, 2, 1, 8, PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    png_set_sRGB(png, info, PNG_sRGB_INTENT_RELATIVE);
    png_write_info(png, info);
    uint8_t version[4] = {0, 0, 0, invalid ? 1 : 0};
    png_write_chunk(png, (const png_byte *)"gmAP", version, sizeof(version));
    png_write_chunk(png, (const png_byte *)"gdAT", (const png_byte *)map, length);
    uint8_t base[] = {128, 128, 128, 64, 128, 128, 128, 255};
    png_write_row(png, base);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    assert(!fclose(file));
    free(map); /* POSIX open_memstream buffer. */
}

/** Checks an independently generated custom RGB profile and its authored HDR endpoint. */
static void check_custom_profile(const char *path, const char *profile_path, int transfer)
{
    FILE *file = fopen(profile_path, "rb");
    assert(file);
    uint8_t bytes[65536];
    size_t size = fread(bytes, 1, sizeof(bytes), file);
    assert(size > 132 && size < sizeof(bytes) && !ferror(file) && !fclose(file));
    ImageHdrIccMatrix matrix;
    assert(image_codec_icc_linear_matrix(bytes, size, false, &matrix));
    const double low[] = {.65, .03, .02}, high[] = {2.6, .12, .08};
    double work_low[3], work_high[3];
    assert(image_codec_hdr_apply_matrix(matrix.rgb, low, work_low));
    assert(image_codec_hdr_apply_matrix(matrix.rgb, high, work_high));
    float sdr[4], hdr[4];
    for (unsigned c = 0; c < 3; c++) {
        sdr[c] = (float)work_low[c];
        hdr[c] = (float)work_high[c];
    }
    sdr[3] = hdr[3] = .5f;
    assert(image_png_gain_map_write_pair_icc_transfer(path, 1, 1, 4, sdr, hdr, transfer, bytes, size));
    ImagePngGainMap result = {0};
    assert(image_png_gain_map_read(path, &result) == 1);
    assert(result.width == 1 && result.height == 1 && result.bands == 4);
    assert(result.base_icc_size == size && result.base_icc &&
        !memcmp(result.base_icc, bytes, size));
    for (unsigned c = 0; c < 4; c++) {
        assert(fabs(result.pixels[c] - hdr[c]) < .01);
    }
    image_png_gain_map_clear(&result);
    assert(!image_png_gain_map_write_pair_icc_transfer(path, 1, 1, 4, hdr, sdr, transfer, bytes, size));
    assert(!image_png_gain_map_write_pair_icc_transfer(path, 1, 1, 4, sdr, hdr, transfer, bytes, size - 1));
}

/** Checks all base transfers and scalar/RGB maps, plus a distinct external-style fixture. */
int main(int argc, char **argv)
{
    assert(argc == 4);
    char path[] = "/tmp/image-png-gain-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    check_custom_profile(path, argv[1], 13);
    check_custom_profile(path, argv[2], 16);
    check_custom_profile(path, argv[3], 18);
    const float original[] = {0.5f, 1.25f, 2.0f, .5f, 0.125f, .25f, .5f, 1};
    const int transfers[] = {13, 16, 18};
    ImagePngGainMap result = {0};
    for (unsigned mode = 0; mode < 3; mode++) {
        for (unsigned channels = 1; channels <= 3; channels += 2) {
            assert(image_png_gain_map_write(path, 2, 1, 4, original, transfers[mode], channels));
            assert(image_png_gain_map_read(path, &result) == 1);
            assert(result.width == 2 && result.height == 1 && result.bands == 4 && result.depth == 16);
            for (unsigned i = 0; i < 8; i++) {
                assert(fabs(result.pixels[i] - original[i]) < .002);
            }
            image_png_gain_map_clear(&result);
        }
    }
    const float low[] = {.1f, .4f, .9f, .5f, 0, .7f, .4f, 1};
    const float high[] = {1.5f, .2f, .5f, .5f, 2, .1f, 0, 1};
    for (unsigned mode = 0; mode < 3; mode++) {
        assert(image_png_gain_map_write_pair(path, 2, 1, 4, low, high, transfers[mode]));
        assert(image_png_gain_map_read(path, &result) == 1);
        for (unsigned i = 0; i < 8; i++) {
            assert(fabs(result.pixels[i] - high[i]) < .01);
        }
        image_png_gain_map_clear(&result);
    }
    const double wide_low[] = {.6, .01, .01}, wide_high[] = {2.4, .04, .04};
    for (int primaries = 9; primaries <= 12; primaries += 3) {
        double working_low[3], working_high[3];
        assert(image_codec_hdr_convert_primaries(wide_low, primaries, 1, working_low));
        assert(image_codec_hdr_convert_primaries(wide_high, primaries, 1, working_high));
        float wide_sdr[4], wide_hdr[4];
        for (unsigned c = 0; c < 3; c++) {
            wide_sdr[c] = (float)working_low[c];
            wide_hdr[c] = (float)working_high[c];
        }
        wide_sdr[3] = wide_hdr[3] = .5f;
        for (unsigned mode = 0; mode < (primaries == 9 ? 3u : 2u); mode++) {
            assert(image_png_gain_map_write_pair_primaries(path, 1, 1, 4,
                wide_sdr, wide_hdr, transfers[mode], primaries));
            assert(image_png_gain_map_read(path, &result) == 1);
            for (unsigned c = 0; c < 4; c++) {
                assert(fabs(result.pixels[c] - wide_hdr[c]) < .01);
            }
            image_png_gain_map_clear(&result);
        }
    }
    assert(!image_png_gain_map_write_pair(path, 2, 1, 4, high, low, 13));
    float mismatched[] = {1, 1, 1, 0};
    assert(!image_png_gain_map_write_pair(path, 1, 1, 4, low, mismatched, 13));
    write_fixture(path, false);
    assert(image_png_gain_map_read(path, &result) == 1);
    double linear = pow((128 / 255.0 + .055) / 1.055, 2.4);
    for (unsigned i = 0; i < 2; i++) {
        assert(fabs(result.pixels[4 * i] - linear) < 1e-5);
        assert(fabs(result.pixels[4 * i + 1] - linear * exp2(2 * 128 / 255.0)) < 1e-5);
        assert(fabs(result.pixels[4 * i + 2] - 4 * linear) < 1e-5);
    }
    assert(fabs(result.pixels[3] - 64 / 255.0) < 1e-6);
    image_png_gain_map_clear(&result);
    write_fixture(path, true);
    assert(image_png_gain_map_read(path, &result) == -1 && !result.pixels);
    write_fixture(path, false);
    FILE *file = fopen(path, "r+b");
    assert(file && !fseek(file, 0, SEEK_END));
    long size = ftell(file);
    assert(size > 12 && !fclose(file));
    assert(!truncate(path, size - 1));
    assert(image_png_gain_map_read(path, &result) == -1 && !result.pixels);
    float invalid[] = {NAN, 0, 1, 1};
    assert(!image_png_gain_map_write(path, 1, 1, 4, invalid, 13, 1));
    assert(!unlink(path));
    return 0;
}
