#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <tiffio.h>

#include "tiff-compression.h"
#include "tiff-metadata.h"

/** Creates and reopens a real RGB TIFF with exact unsigned or floating-point rows. */
static void verify_samples(const char *path, uint16_t method, unsigned depth)
{
    TIFF *file = TIFFOpen(path, "w");
    assert(file);
    assert(TIFFSetField(file, TIFFTAG_IMAGEWIDTH, 7U));
    assert(TIFFSetField(file, TIFFTAG_IMAGELENGTH, 5U));
    assert(TIFFSetField(file, TIFFTAG_BITSPERSAMPLE, depth));
    assert(TIFFSetField(file, TIFFTAG_SAMPLEFORMAT,
        depth == 32 ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT));
    assert(TIFFSetField(file, TIFFTAG_SAMPLESPERPIXEL, 3));
    assert(TIFFSetField(file, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB));
    assert(TIFFSetField(file, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG));
    assert(TIFFSetField(file, TIFFTAG_ROWSPERSTRIP, 2U));
    assert(TIFFSetField(file, TIFFTAG_COMPRESSION, method));
    uint8_t bytes[21];
    uint16_t words[21];
    float floats[21];
    for (unsigned index = 0; index < 21; index++) {
        bytes[index] = (uint8_t)(index * 11);
        words[index] = (uint16_t)(index * 3021);
        floats[index] = (float)index * 0.25f - 0.5f;
    }
    const void *source = depth == 8 ? (void *)bytes :
        depth == 16 ? (void *)words : (void *)floats;
    size_t row_size = 21 * depth / 8;
    for (uint32_t row = 0; row < 5; row++) {
        uint8_t copy[84];
        memcpy(copy, source, row_size);
        assert(TIFFWriteScanline(file, copy, row, 0) == 1);
    }
    assert(TIFFWriteDirectory(file));
    TIFFClose(file);
    file = TIFFOpen(path, "r");
    assert(file);
    uint16_t actual = 0;
    assert(TIFFGetField(file, TIFFTAG_COMPRESSION, &actual) && actual == method);
    for (uint32_t row = 0; row < 5; row++) {
        uint8_t copy[84];
        assert(TIFFReadScanline(file, copy, row, 0) == 1);
        assert(!memcmp(copy, source, row_size));
    }
    TIFFClose(file);
}

/** Writes one small TIFF page with an independent description and optional artist. */
static void write_metadata_page(TIFF *file, const char *description, const char *artist)
{
    uint8_t pixel = 73;
    assert(TIFFSetField(file, TIFFTAG_IMAGEWIDTH, 1U));
    assert(TIFFSetField(file, TIFFTAG_IMAGELENGTH, 1U));
    assert(TIFFSetField(file, TIFFTAG_BITSPERSAMPLE, 8));
    assert(TIFFSetField(file, TIFFTAG_SAMPLESPERPIXEL, 1));
    assert(TIFFSetField(file, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISBLACK));
    assert(TIFFSetField(file, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG));
    assert(TIFFSetField(file, TIFFTAG_ROWSPERSTRIP, 1U));
    assert(TIFFSetField(file, TIFFTAG_IMAGEDESCRIPTION, description));
    if (artist) {
        assert(TIFFSetField(file, TIFFTAG_ARTIST, artist));
    }
    assert(TIFFWriteScanline(file, &pixel, 0, 0) == 1);
    assert(TIFFWriteDirectory(file));
}

/** Verifies bounded selected-page metadata transfer without changing raster samples. */
static void verify_page_metadata(const char *source)
{
    char target[] = "/tmp/imagekit-tiff-metadata-XXXXXX";
    int descriptor = mkstemp(target);
    assert(descriptor >= 0 && !close(descriptor));
    TIFF *file = TIFFOpen(source, "w");
    assert(file);
    write_metadata_page(file, "First page", "First artist");
    write_metadata_page(file, "Second page", NULL);
    TIFFClose(file);
    file = TIFFOpen(target, "w");
    assert(file);
    write_metadata_page(file, "Stale description", "Stale artist");
    TIFFClose(file);
    assert(!image_tiff_transfer_page_metadata(source, 100001, target));
    assert(!image_tiff_transfer_page_metadata(source, 1, source));
    assert(image_tiff_transfer_page_metadata(source, 1, target));
    file = TIFFOpen(target, "r");
    assert(file && TIFFLastDirectory(file));
    char *description = NULL;
    char *artist = NULL;
    uint8_t pixel = 0;
    assert(TIFFGetField(file, TIFFTAG_IMAGEDESCRIPTION, &description));
    assert(!strcmp(description, "Second page"));
    assert(!TIFFGetField(file, TIFFTAG_ARTIST, &artist));
    assert(TIFFReadScanline(file, &pixel, 0, 0) == 1 && pixel == 73);
    TIFFClose(file);
    assert(!unlink(target));
}

/** Verifies compression selection, exact tags, and lossless sample round trips. */
int main(void)
{
    char path[] = "/tmp/imagekit-tiff-compression-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    const char *names[] = {"none", "packbits", "lzw", "deflate", "zstd"};
    const int selectors[] = {0, 3, 5, 6, 7};
    const uint16_t methods[] = {COMPRESSION_NONE, COMPRESSION_PACKBITS, COMPRESSION_LZW,
        COMPRESSION_ADOBE_DEFLATE, COMPRESSION_ZSTD};
    for (unsigned index = 0; index < 5; index++) {
        uint16_t method = image_tiff_compression_from_name(names[index]);
        assert(method == (TIFFIsCODECConfigured(methods[index]) ? methods[index] : 0));
        assert(image_tiff_compression_from_wire(selectors[index]) == method);
        if (!method) {
            continue; // An unavailable native codec must not be advertised.
        }
        for (unsigned depth = 8; depth <= 32; depth *= 2) {
            verify_samples(path, method, depth);
        }
        printf("%s: 8/16/32-bit lossless TIFF round trips passed\n", names[index]);
    }
    assert(!image_tiff_compression_from_name(NULL));
    assert(!image_tiff_compression_from_name("unknown"));
    assert(!image_tiff_compression_from_wire(-1));
    assert(!image_tiff_compression_from_wire(2));
    assert(!image_tiff_compression_from_wire(99));
    verify_page_metadata(path);
    assert(!unlink(path));
    return 0;
}
