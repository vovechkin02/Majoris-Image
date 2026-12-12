#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>
#include <tiffio.h>

#include "bridge.h"
#include "ktx-basis.h"

/** Checks predictive lossless samples at their selected integer grid and 12-bit DCT precision. */
static void verify_jpeg(const char *path, int depth, gboolean lossless)
{
    enum { WIDTH = 17, HEIGHT = 13, COUNT = WIDTH * HEIGHT * 3 };
    uint16_t wide[COUNT];
    uint8_t narrow[COUNT];
    unsigned maximum = (1U << depth) - 1;
    for (unsigned index = 0; index < COUNT; index++) {
        unsigned sample = (index * 31U) % (maximum + 1);
        wide[index] = (uint16_t)((sample * 65535U + maximum / 2) / maximum);
        narrow[index] = (uint8_t)sample;
    }
    VipsImage *image = vips_image_new_from_memory_copy(depth == 8 ? (void *)narrow : wide,
        COUNT * (depth == 8 ? 1 : 2), WIDTH, HEIGHT, 3,
        depth == 8 ? VIPS_FORMAT_UCHAR : VIPS_FORMAT_USHORT);
    assert(image);
    GError *error = NULL;
    assert(image_codec_jpeg_precision_write(image, path, depth, 95, lossless, &error));
    assert(!error && image_codec_jpeg_extended_depth(path) == (unsigned)depth);
    VipsImage *decoded = image_codec_jpeg_precision_read(path, &error);
    assert(decoded && !error && decoded->Xsize == WIDTH && decoded->Ysize == HEIGHT &&
        decoded->Bands == 3 && decoded->BandFmt == VIPS_FORMAT_USHORT);
    g_autoptr(VipsImage) derived = NULL;
    assert(vips_copy(decoded, &derived, NULL) == 0);
    g_object_unref(decoded);
    size_t length;
    uint16_t *pixels = vips_image_write_to_memory(derived, &length);
    assert(pixels && length == sizeof(wide));
    if (lossless) {
        assert(!memcmp(pixels, wide, sizeof(wide)));
    }
    g_free(pixels);
    g_object_unref(image);
    assert(!unlink(path));
}

/** Verifies native Basis still transcoding, dimensions, and invalid page rejection. */
static void verify_basis(const char *path, const char *selector)
{
    enum { WIDTH = 9, HEIGHT = 7 };
    uint8_t samples[WIDTH * HEIGHT * 4];
    for (unsigned index = 0; index < WIDTH * HEIGHT; index++) {
        samples[index * 4] = 48;
        samples[index * 4 + 1] = 128;
        samples[index * 4 + 2] = 224;
        samples[index * 4 + 3] = 255;
    }
    assert(image_basis_write(path, selector, WIDTH, HEIGHT, samples));
    assert(image_basis_signature(path));
    uint32_t width, height, count;
    uint8_t *decoded = image_basis_read(path, 0, &width, &height, &count);
    assert(decoded && width == WIDTH && height == HEIGHT && count == 1);
    for (unsigned index = 0; index < WIDTH * HEIGHT * 4; index++) {
        assert(abs((int)decoded[index] - samples[index]) <= 32);
    }
    g_free(decoded);
    assert(!image_basis_read(path, 1, &width, &height, &count));
    assert(!unlink(path));
}

/** Writes and reopens exact neutral EXR tiles, including partial edge tiles and source windows. */
static void verify_exr(const char *path, const char *layout)
{
    enum { WIDTH = 67, HEIGHT = 65 };
    float pixels[WIDTH * HEIGHT * 4];
    for (unsigned index = 0; index < WIDTH * HEIGHT; index++) {
        pixels[index * 4] = pixels[index * 4 + 1] = pixels[index * 4 + 2] = 2.0f;
        pixels[index * 4 + 3] = 1.0f;
    }
    VipsImage *source = vips_image_new_from_memory_copy(pixels, sizeof(pixels), WIDTH, HEIGHT,
        4, VIPS_FORMAT_FLOAT);
    assert(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_string(source, "exr-display-window", "-2, -3 — 64, 61");
    vips_image_set_string(source, "exr-data-window", "0, 0 — 63, 60");
    GError *error = NULL;
    assert(image_codec_exr_encode_layout(source, path, 32, layout, &error));
    assert(!error);
    VipsImage *decoded = image_codec_exr_image(path, 0, &error);
    assert(decoded && !error && decoded->Xsize == WIDTH && decoded->Ysize == HEIGHT);
    g_object_unref(decoded);
    g_object_unref(source);
    assert(!unlink(path));
}

/** Checks direct PQ/HLG TIFF layouts against the independent TIFF directory reader. */
static void verify_hdr_tiff(const char *path, int transfer, int selector)
{
    float pixels[9 * 7 * 4];
    for (unsigned index = 0; index < 63; index++) {
        pixels[index * 4] = pixels[index * 4 + 1] = pixels[index * 4 + 2] = 1;
        pixels[index * 4 + 3] = 0.5f;
    }
    VipsImage *image = vips_image_new_from_memory_copy(pixels, sizeof(pixels), 9, 7,
        4, VIPS_FORMAT_FLOAT);
    assert(image);
    image->Type = VIPS_INTERPRETATION_scRGB;
    GError *error = NULL;
    assert(image_codec_direct_hdr_write_policy(image, path, "tiff", 16, transfer, 203,
        transfer == 18 ? 1000 : 10000, 90, selector, TRUE, "reject", "none", 0, 0, 0, 0, &error));
    assert(!error);
    TIFF *file = TIFFOpen(path, "r");
    uint16_t planar = 0, bits = 0;
    assert(file && TIFFGetField(file, TIFFTAG_PLANARCONFIG, &planar) &&
        TIFFGetField(file, TIFFTAG_BITSPERSAMPLE, &bits) && bits == 16);
    assert(planar == (selector == 8 ? PLANARCONFIG_SEPARATE : PLANARCONFIG_CONTIG));
    assert(!!TIFFIsTiled(file) == (selector == 9));
    TIFFClose(file);
    g_object_unref(image);
    assert(!unlink(path));
}

/** Verifies grayscale PFM byte order, row order and neutral sample preservation. */
static void verify_pfm(const char *path)
{
    const float pixels[] = {1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 4};
    VipsImage *image = vips_image_new_from_memory_copy(pixels, sizeof(pixels), 2, 2,
        3, VIPS_FORMAT_FLOAT);
    assert(image);
    GError *error = NULL;
    assert(image_codec_portable_write(image, path, "pfm-gray", &error) && !error);
    FILE *file = fopen(path, "rb");
    char header[32];
    assert(file && fgets(header, sizeof(header), file) && !strcmp(header, "Pf\n"));
    assert(fgets(header, sizeof(header), file) && !strcmp(header, "2 2\n"));
    assert(fgets(header, sizeof(header), file) && !strcmp(header, "-1.0\n"));
    uint32_t data[4];
    assert(fread(data, sizeof(*data), 4, file) == 4 && fgetc(file) == EOF && !fclose(file));
    const float expected[] = {3, 4, 1, 2};
    for (unsigned index = 0; index < 4; index++) {
        uint32_t bits = GUINT32_FROM_LE(data[index]);
        float sample;
        memcpy(&sample, &bits, sizeof(sample));
        assert(sample == expected[index]);
    }
    g_object_unref(image);
    assert(!unlink(path));
}

/** Exercises the required specialist library APIs through the production adapters. */
int main(int argc, char **argv)
{
    (void)argc;
    assert(!VIPS_INIT(argv[0]));
    char path[] = "/tmp/imagekit-specialist-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    verify_jpeg(path, 8, TRUE);
    verify_jpeg(path, 12, TRUE);
    verify_jpeg(path, 16, TRUE);
    verify_jpeg(path, 12, FALSE);
    verify_basis(path, "ktx2-basis-etc1s");
    verify_basis(path, "ktx2-basis-uastc");
    verify_basis(path, "ktx2-basis-uastc-zstd");
    verify_exr(path, "tiled");
    verify_exr(path, "grayscale");
    verify_exr(path, "tiled-grayscale-alpha");
    verify_exr(path, "tiled-source-window");
    verify_pfm(path);
    for (int transfer = 16; transfer <= 18; transfer += 2) {
        verify_hdr_tiff(path, transfer, 8);
        verify_hdr_tiff(path, transfer, 9);
    }
    vips_shutdown();
    return 0;
}
