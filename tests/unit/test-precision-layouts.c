#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>

#include <glib.h>
#include <openjpeg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <tiffio.h>
#include <unistd.h>

#include "jp2-codestream.h"
#include "jp2-precision.h"
#include "tiff-layout.h"

/** Reopens a reversible JPEG 2000 output and checks its exact selected component samples. */
static void verify_jp2(const char *path, unsigned depth, const char *layout, bool raw)
{
    bool gray = !strncmp(layout, "grayscale", 9);
    bool alpha = !strcmp(layout, "rgba") || !strcmp(layout, "grayscale-alpha");
    unsigned channels = (gray ? 1 : 3) + (alpha ? 1 : 0);
    uint16_t samples[3 * 5 * 4];
    for (unsigned index = 0; index < 15; index++) {
        samples[index * 4] = (uint16_t)(index * 4211);
        samples[index * 4 + 1] = gray ? samples[index * 4] : (uint16_t)(index * 1234);
        samples[index * 4 + 2] = gray ? samples[index * 4] : (uint16_t)(65535 - index * 2000);
        samples[index * 4 + 3] = alpha ? (uint16_t)(index * 4331) : 65535;
    }
    assert(image_jp2_write_samples(path, 3, 5, 4, 16, samples, depth, layout, raw));
    assert(image_jp2_sample_depth(path) == depth);
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    opj_codec_t *codec = opj_create_decompress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
    opj_image_t *image = NULL;
    assert(codec && stream && opj_setup_decoder(codec, &parameters));
    assert(opj_read_header(stream, codec, &image) && image->numcomps == channels);
    assert(opj_decode(codec, stream, image) && opj_end_decompress(codec, stream));
    assert(image->x1 == 3 && image->y1 == 5);
    unsigned maximum = (1U << depth) - 1;
    for (unsigned channel = 0; channel < channels; channel++) {
        assert(image->comps[channel].prec == depth && !image->comps[channel].sgnd);
        assert(image->comps[channel].w == 3 && image->comps[channel].h == 5);
        if (!raw) {
            assert(image->comps[channel].alpha == (alpha && channel == channels - 1));
        }
        for (unsigned index = 0; index < 15; index++) {
            unsigned source = alpha && channel == channels - 1 ? 3 : channel;
            unsigned expected = (samples[index * 4 + source] * maximum + 32767U) / 65535U;
            assert(image->comps[channel].data[index] == (int32_t)expected);
        }
    }
    opj_image_destroy(image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    assert(!unlink(path));
    if (gray) {
        samples[1] ^= 1;
        assert(!image_jp2_write_samples(path, 3, 5, 4, 16, samples, depth, layout, raw));
        assert(access(path, F_OK) != 0);
    }
    if (alpha) {
        assert(!image_jp2_write_samples(path, 3, 5, 4, 16, samples, depth, layout, true));
    }
}

/** Tests irreversible high-precision RGB/gray codestreams using the real decoder. */
static void verify_lossy_jp2(const char *path, unsigned depth, bool raw, bool gray)
{
    enum { WIDTH = 64, HEIGHT = 48 };
    uint16_t samples[WIDTH * HEIGHT * 3];
    unsigned channels = gray ? 1 : 3;
    unsigned maximum = (1U << depth) - 1;
    for (unsigned y = 0; y < HEIGHT; y++) {
        for (unsigned x = 0; x < WIDTH; x++) {
            size_t index = (y * WIDTH + x) * 3;
            samples[index] = (uint16_t)(x * 701U + y * 312U);
            samples[index + 1] = gray ? samples[index] : (uint16_t)(x * 221U + y * 823U);
            samples[index + 2] = gray ? samples[index] : (uint16_t)(65535U - samples[index]);
        }
    }
    const char *layout = gray ? "grayscale" : "rgb";
    assert(image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                          depth, layout, raw, false, 90));
    assert(image_jp2_sample_depth(path) == depth);
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    opj_codec_t *codec = opj_create_decompress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
    opj_image_t *image = NULL;
    assert(codec && stream && opj_setup_decoder(codec, &parameters));
    assert(opj_read_header(stream, codec, &image) && image->numcomps == channels);
    opj_codestream_info_v2_t *info = opj_get_cstr_info(codec);
    assert(info && info->m_default_tile_info.tccp_info);
    for (unsigned c = 0; c < channels; c++) {
        // JPEG 2000's 9/7 irreversible transform has qmfbid zero.
        assert(info->m_default_tile_info.tccp_info[c].qmfbid == 0);
    }
    opj_destroy_cstr_info(&info);
    assert(opj_decode(codec, stream, image) && opj_end_decompress(codec, stream));
    assert(image->x1 == WIDTH && image->y1 == HEIGHT);
    double squared_error = 0;
    for (unsigned c = 0; c < channels; c++) {
        assert(image->comps[c].prec == depth && !image->comps[c].sgnd);
        assert(image->comps[c].w == WIDTH && image->comps[c].h == HEIGHT);
        for (unsigned i = 0; i < WIDTH * HEIGHT; i++) {
            unsigned expected = (samples[i * 3 + c] * maximum + 32767U) / 65535U;
            double error = (image->comps[c].data[i] - (double)expected) / maximum;
            squared_error += error * error;
        }
    }
    // This smooth fixture must remain visually accurate at the selected quality.
    assert(squared_error / (WIDTH * HEIGHT * channels) < 0.0001);
    opj_image_destroy(image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    assert(!unlink(path));
    assert(!image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                           depth, "rgba", raw, false, 90));
    assert(!image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                           depth, layout, raw, false, 0));
    assert(!image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                           depth, layout, raw, false, 101));
    assert(access(path, F_OK) != 0);
}

/** Returns the original source sample at the requested depth. */
static unsigned sample_at(const void *pixels, unsigned depth, size_t index)
{
    return depth == 8 ? ((const uint8_t *)pixels)[index] : ((const uint16_t *)pixels)[index];
}

/** Compares TIFF scanline or tile samples, including odd edges and independent planes. */
static void verify_tiff(const char *path, unsigned depth, const char *layout)
{
    enum { WIDTH = 67, HEIGHT = 69 };
    bool gray = !strncmp(layout, "grayscale", 9);
    bool alpha = strcmp(layout, "grayscale") != 0;
    bool planar = !strcmp(layout, "planar");
    bool tiled = !strcmp(layout, "tiled");
    unsigned channels = gray ? (alpha ? 2 : 1) : 4;
    unsigned maximum = (1U << depth) - 1;
    uint16_t wide[WIDTH * HEIGHT * 4];
    uint8_t narrow[WIDTH * HEIGHT * 4];
    for (unsigned index = 0; index < WIDTH * HEIGHT; index++) {
        unsigned base = index * 1237U & maximum;
        wide[4 * index] = (uint16_t)base;
        wide[4 * index + 1] = (uint16_t)(gray ? base : maximum - base);
        wide[4 * index + 2] = (uint16_t)(gray ? base : (base / 2));
        wide[4 * index + 3] = (uint16_t)(alpha ? index * 337U & maximum : maximum);
        for (unsigned channel = 0; channel < 4; channel++) {
            narrow[4 * index + channel] = (uint8_t)wide[4 * index + channel];
        }
    }
    const void *pixels = depth == 8 ? (const void *)narrow : wide;
    assert(image_tiff_write_layout(path, WIDTH, HEIGHT, 4, depth, pixels, layout, NULL, 0));
    TIFF *file = TIFFOpen(path, "r");
    uint16_t bits, samples, photo, arrangement, count = 0, *extra = NULL;
    assert(file && TIFFGetField(file, TIFFTAG_BITSPERSAMPLE, &bits) && bits == depth);
    assert(TIFFGetField(file, TIFFTAG_SAMPLESPERPIXEL, &samples) && samples == channels);
    assert(TIFFGetField(file, TIFFTAG_PHOTOMETRIC, &photo));
    assert(photo == (gray ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB));
    assert(TIFFGetField(file, TIFFTAG_PLANARCONFIG, &arrangement));
    assert(arrangement == (planar ? PLANARCONFIG_SEPARATE : PLANARCONFIG_CONTIG));
    if (alpha) {
        assert(TIFFGetField(file, TIFFTAG_EXTRASAMPLES, &count, &extra));
        assert(count == 1 && extra[0] == EXTRASAMPLE_UNASSALPHA);
    }
    size_t capacity = (size_t)(tiled ? TIFFTileSize(file) : TIFFScanlineSize(file));
    void *buffer = g_try_malloc(capacity);
    assert(buffer);
    if (tiled) {
        assert(TIFFIsTiled(file));
        for (unsigned y = 0; y < HEIGHT; y += 64) {
            for (unsigned x = 0; x < WIDTH; x += 64) {
                assert(TIFFReadTile(file, buffer, x, y, 0, 0) >= 0);
                for (unsigned row = 0; row < 64 && y + row < HEIGHT; row++) {
                    for (unsigned column = 0; column < 64 && x + column < WIDTH; column++) {
                        for (unsigned channel = 0; channel < channels; channel++) {
                            size_t source = ((y + row) * WIDTH + x + column) * 4 + channel;
                            size_t target = (row * 64 + column) * channels + channel;
                            assert(sample_at(buffer, depth, target) == sample_at(pixels, depth, source));
                        }
                    }
                }
            }
        }
    } else {
        assert(!TIFFIsTiled(file));
        for (unsigned plane = 0; plane < (planar ? channels : 1); plane++) {
            for (unsigned y = 0; y < HEIGHT; y++) {
                assert(TIFFReadScanline(file, buffer, y, (uint16_t)plane) >= 0);
                for (unsigned x = 0; x < WIDTH; x++) {
                    unsigned row_channels = planar ? 1 : channels;
                    for (unsigned channel = 0; channel < row_channels; channel++) {
                        unsigned source = planar ? plane : gray && channel == 1 ? 3 : channel;
                        assert(sample_at(buffer, depth, x * row_channels + channel) ==
                            sample_at(pixels, depth, (y * WIDTH + x) * 4 + source));
                    }
                }
            }
        }
    }
    g_free(buffer);
    TIFFClose(file);
    assert(!unlink(path));
    if (gray) {
        wide[1] ^= 1;
        narrow[1] ^= 1;
        assert(!image_tiff_write_layout(path, WIDTH, HEIGHT, 4, depth, pixels, layout, NULL, 0));
        assert(access(path, F_OK) != 0);
    }
}

/** Verifies float TIFF layouts preserve negative values, highlights and straight alpha. */
static void verify_float_tiff(const char *path, bool tiled, unsigned bands)
{
    enum { WIDTH = 67, HEIGHT = 69 };
    float samples[WIDTH * HEIGHT * 4];
    const char *layout = tiled ? "tiled" : "planar";
    for (unsigned index = 0; index < WIDTH * HEIGHT; index++) {
        samples[bands * index] = (float)(index % 31) / 7 - 0.5f;
        samples[bands * index + 1] = 2.5f;
        samples[bands * index + 2] = -0.125f;
        if (bands == 4) {
            samples[bands * index + 3] = (float)(index % 11) / 10;
        }
    }
    assert(image_tiff_write_layout(path, WIDTH, HEIGHT, bands, 32, samples, layout, NULL, 0));
    TIFF *file = TIFFOpen(path, "r");
    uint16_t sample_format, bits;
    assert(file && TIFFGetField(file, TIFFTAG_SAMPLEFORMAT, &sample_format));
    assert(sample_format == SAMPLEFORMAT_IEEEFP);
    assert(TIFFGetField(file, TIFFTAG_BITSPERSAMPLE, &bits) && bits == 32);
    assert(!!TIFFIsTiled(file) == tiled);
    if (tiled) {
        float tile[64 * 64 * 4];
        for (unsigned y = 0; y < HEIGHT; y += 64) {
            for (unsigned x = 0; x < WIDTH; x += 64) {
                assert(TIFFReadTile(file, tile, x, y, 0, 0) >= 0);
                for (unsigned row = 0; row < 64 && y + row < HEIGHT; row++) {
                    for (unsigned column = 0; column < 64 && x + column < WIDTH; column++) {
                        size_t source = ((y + row) * WIDTH + x + column) * bands;
                        size_t destination = (row * 64 + column) * bands;
                        assert(!memcmp(samples + source, tile + destination,
                            bands * sizeof(float)));
                    }
                }
            }
        }
    } else {
        float row[WIDTH];
        for (unsigned channel = 0; channel < bands; channel++) {
            for (unsigned y = 0; y < HEIGHT; y++) {
                assert(TIFFReadScanline(file, row, y, channel) >= 0);
                for (unsigned x = 0; x < WIDTH; x++) {
                    assert(row[x] == samples[(y * WIDTH + x) * bands + channel]);
                }
            }
        }
    }
    TIFFClose(file);
    assert(!unlink(path));
    samples[0] = NAN;
    assert(!image_tiff_write_layout(path, WIDTH, HEIGHT, bands, 32, samples, layout, NULL, 0));
    samples[0] = 0;
    if (bands == 4) {
        samples[3] = 1.5f;
        assert(!image_tiff_write_layout(path, WIDTH, HEIGHT, bands, 32, samples, layout,
            NULL, 0));
    }
    assert(access(path, F_OK) != 0);
}

/** Checks synthesized float alpha, strict neutral color and finite HDR samples. */
static void verify_float_gray(const char *path)
{
    float samples[] = {-0.5f, -0.5f, -0.5f, 3.25f, 3.25f, 3.25f};
    assert(image_tiff_write_layout(path, 2, 1, 3, 32, samples, "grayscale-alpha", NULL, 0));
    TIFF *file = TIFFOpen(path, "r");
    float actual[4];
    const float expected[] = {-0.5f, 1.0f, 3.25f, 1.0f};
    assert(file && TIFFReadScanline(file, actual, 0, 0) == 1);
    assert(!memcmp(actual, expected, sizeof(expected)));
    TIFFClose(file);
    assert(!unlink(path));
    samples[1] = 0.5f;
    assert(!image_tiff_write_layout(path, 2, 1, 3, 32, samples, "grayscale", NULL, 0));
    samples[0] = samples[1] = samples[2] = INFINITY;
    assert(!image_tiff_write_layout(path, 2, 1, 3, 32, samples, "grayscale", NULL, 0));
    assert(access(path, F_OK) != 0);
}

/** Runs exact JPEG 2000 and TIFF layout round trips and rejects malformed source choices. */
int main(void)
{
    char path[] = "/tmp/imagekit-precision-layouts-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    const unsigned depths[] = {8, 10, 12, 16};
    for (unsigned index = 0; index < sizeof(depths) / sizeof(depths[0]); index++) {
        verify_jp2(path, depths[index], "rgb", false);
        verify_jp2(path, depths[index], "rgb", true);
        verify_jp2(path, depths[index], "grayscale", false);
        verify_jp2(path, depths[index], "grayscale", true);
        verify_jp2(path, depths[index], "rgba", false);
        verify_jp2(path, depths[index], "grayscale-alpha", false);
        verify_lossy_jp2(path, depths[index], false, false);
        verify_lossy_jp2(path, depths[index], false, true);
        verify_lossy_jp2(path, depths[index], true, false);
        verify_lossy_jp2(path, depths[index], true, true);
    }
    for (unsigned depth = 8; depth <= 16; depth += 8) {
        verify_tiff(path, depth, "grayscale");
        verify_tiff(path, depth, "grayscale-alpha");
        verify_tiff(path, depth, "planar");
        verify_tiff(path, depth, "tiled");
    }
    for (unsigned bands = 3; bands <= 4; bands++) {
        verify_float_tiff(path, false, bands);
        verify_float_tiff(path, true, bands);
    }
    verify_float_gray(path);
    FILE *file = fopen(path, "wb");
    assert(file && fwrite("\xff\x4f\xff\x51", 1, 4, file) == 4 && !fclose(file));
    assert(image_jp2_sample_depth(path) == 0 && !unlink(path));
    return 0;
}
