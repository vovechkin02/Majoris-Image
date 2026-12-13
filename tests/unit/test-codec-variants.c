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
#include <ktx.h>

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
    ktxTextureCreateInfo info = {0};
    info.vkFormat = 43;
    info.baseWidth = WIDTH;
    info.baseHeight = HEIGHT;
    info.baseDepth = info.numLayers = info.numFaces = info.numLevels = 1;
    info.numDimensions = 2;
    ktxTexture2 *texture = NULL;
    assert(ktxTexture2_Create(&info, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &texture) == KTX_SUCCESS);
    assert(ktxTexture_SetImageFromMemory(ktxTexture(texture), 0, 0, 0, samples, sizeof(samples)) == KTX_SUCCESS);
    ktxBasisParams params = {0};
    params.structSize = sizeof(params);
    params.uastc = strstr(selector, "uastc") != NULL;
    params.threadCount = 1;
    params.compressionLevel = KTX_ETC1S_DEFAULT_COMPRESSION_LEVEL;
    params.qualityLevel = 128;
    params.uastcFlags = KTX_PACK_UASTC_LEVEL_DEFAULT;
    assert(ktxTexture2_CompressBasisEx(texture, &params) == KTX_SUCCESS);
    if (strstr(selector, "zstd")) {
        assert(ktxTexture2_DeflateZstd(texture, 3) == KTX_SUCCESS);
    }
    assert(ktxTexture_WriteToNamedFile(ktxTexture(texture), path) == KTX_SUCCESS);
    ktxTexture_Destroy(ktxTexture(texture));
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

/** Writes and reopens ordinary EXR scanline compression methods. */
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
    GError *error = NULL;
    assert(image_codec_exr_encode_layout(source, path, 32, layout, &error));
    assert(!error);
    VipsImage *decoded = image_codec_exr_image(path, 0, &error);
    assert(decoded && !error && decoded->Xsize == WIDTH && decoded->Ysize == HEIGHT);
    g_object_unref(decoded);
    g_object_unref(source);
    assert(!unlink(path));
}

/** Checks ordinary PQ/HLG TIFF strips and rejects retired layout selectors. */
static void verify_hdr_tiff(const char *path, int transfer)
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
        transfer == 18 ? 1000 : 10000, 90, 0, TRUE, "reject", FALSE, &error));
    assert(!error);
    TIFF *file = TIFFOpen(path, "r");
    uint16_t planar = 0, bits = 0;
    assert(file && TIFFGetField(file, TIFFTAG_PLANARCONFIG, &planar) &&
        TIFFGetField(file, TIFFTAG_BITSPERSAMPLE, &bits) && bits == 16);
    assert(planar == PLANARCONFIG_CONTIG && !TIFFIsTiled(file));
    TIFFClose(file);
    assert(!unlink(path));
    for (int selector = 8; selector <= 9; selector++) {
        assert(!image_codec_direct_hdr_write_policy(image, path, "tiff", 16, transfer, 203,
            transfer == 18 ? 1000 : 10000, 90, selector, TRUE, "reject", FALSE, &error));
        assert(error);
        g_clear_error(&error);
        // Invalid selectors are rejected before the destination is opened.
        assert(access(path, F_OK) != 0);
    }
    g_object_unref(image);
}

/** Reads an independent grayscale PFM and checks ordinary RGB conversion. */
static void verify_pfm(const char *path)
{
    FILE *file = fopen(path, "wb");
    const char header[] = "Pf\n2 2\n-1.0\n";
    const float samples[] = {3, 4, 1, 2};
    assert(file && fwrite(header, 1, sizeof(header) - 1, file) == sizeof(header) - 1);
    for (unsigned index = 0; index < G_N_ELEMENTS(samples); index++) {
        uint32_t bits;
        memcpy(&bits, &samples[index], sizeof(bits));
        bits = GUINT32_TO_LE(bits);
        assert(fwrite(&bits, sizeof(bits), 1, file) == 1);
    }
    assert(!fclose(file));
    g_autoptr(VipsImage) source = NULL;
    GError *error = NULL;
    assert(!vips_ppmload(path, &source, NULL) && source);
    g_autoptr(VipsImage) rgb = image_codec_floatmap_normalize(source, &error);
    assert(rgb && !error && rgb->Xsize == 2 && rgb->Ysize == 2 && rgb->Bands == 3);
    // Materialize the independent input before removing it.
    g_autoptr(VipsImage) raster = vips_image_copy_memory(rgb);
    assert(raster && !unlink(path));
    g_autofree double *top = NULL;
    int count = 0;
    assert(!vips_getpoint(raster, &top, &count, 0, 0, NULL));
    assert(count == 3 && top[0] == 1 && top[1] == 1 && top[2] == 1);
    g_autofree char *output_path = g_strconcat(path, ".pfm", NULL);
    assert(!image_codec_portable_available("pfm-gray"));
    assert(image_codec_portable_write(raster, output_path, "pfm", &error) && !error);
    g_autoptr(VipsImage) result = NULL;
    assert(!vips_ppmload(output_path, &result, NULL));
    assert(result && result->Xsize == 2 && result->Ysize == 2 && result->Bands == 3);
    for (int y = 0; y < 2; y++) {
        for (int x = 0; x < 2; x++) {
            double *pixel = NULL;
            int count = 0;
            // Check the raw bottom-up storage against the independent input.
            assert(!vips_getpoint(result, &pixel, &count, x, 1 - y, NULL));
            assert(count == 3);
            for (int channel = 0; channel < count; channel++) {
                assert(pixel[channel] == 1 + y * 2 + x);
            }
            g_free(pixel);
        }
    }
    assert(!unlink(output_path));
}

/** Exercises ordinary encoder settings and existing compressed-source decoding. */
int main(int argc, char **argv)
{
    (void)argc;
    assert(!VIPS_INIT(argv[0]));
    char path[] = "/tmp/imagekit-codec-variants-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    verify_jpeg(path, 8, TRUE);
    verify_jpeg(path, 12, TRUE);
    verify_jpeg(path, 16, TRUE);
    verify_jpeg(path, 12, FALSE);
    verify_basis(path, "ktx2-basis-etc1s");
    verify_basis(path, "ktx2-basis-uastc");
    verify_basis(path, "ktx2-basis-uastc-zstd");
    verify_exr(path, "scanline-none");
    verify_exr(path, "scanline-zip");
    verify_exr(path, "scanline-rle");
    verify_exr(path, "scanline-piz");
    verify_pfm(path);
    for (int transfer = 16; transfer <= 18; transfer += 2) {
        verify_hdr_tiff(path, transfer);
    }
    vips_shutdown();
    return 0;
}
