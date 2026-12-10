#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>
#include <tiffio.h>
#include <unistd.h>

#include "sequence-writer.h"
#include "tiff-layout.h"

#define MAX_WIDTH 67U
#define HEIGHT 65U

/** Writes one IAS1 unsigned network-order field. */
static void write_number(FILE *file, uint32_t value)
{
    unsigned char bytes[] = {value >> 24, value >> 16, value >> 8, value};
    assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
}

/** Builds deterministic color and opacity samples for one pixel and representation. */
static void fill_pixel(void *data, unsigned depth, unsigned page, unsigned x, unsigned y,
                       bool gray, bool alpha)
{
    unsigned base = (x * 31 + y * 53 + page * 113) % 251;
    unsigned values[] = {base, gray ? base : 250 - base, gray ? base : base / 2,
                         alpha ? (x + y) % 11 * 25 : 255};
    for (unsigned c = 0; c < 4; c++) {
        if (depth == 8) {
            ((uint8_t *)data)[c] = (uint8_t)values[c];
        } else if (depth == 16) {
            ((uint16_t *)data)[c] = (uint16_t)(values[c] * 257U);
        } else {
            ((float *)data)[c] = c == 3 ? values[c] / 255.0f : values[c] / 50.0f - 0.5f;
        }
    }
}

/** Stages one verified native TIFF file as an exact length-bounded IAS1 record. */
static void stage_page(FILE *staging, const char *path, unsigned page, unsigned depth,
                       const char *layout)
{
    unsigned width = MAX_WIDTH - page;
    bool gray = !strncmp(layout, "grayscale", 9);
    bool alpha = strcmp(layout, "grayscale") != 0;
    size_t bytes = depth / 8;
    uint8_t *pixels = g_try_malloc(width * HEIGHT * 4 * bytes);
    assert(pixels);
    for (unsigned y = 0; y < HEIGHT; y++) {
        for (unsigned x = 0; x < width; x++) {
            fill_pixel(pixels + (y * width + x) * 4 * bytes, depth, page, x, y, gray, alpha);
        }
    }
    // The standalone assembly test checks profile-byte retention; the full native
    // adapter test creates and interprets a real ICC profile through LittleCMS.
    const uint8_t profile_marker[] = {1, 2, 3, 4};
    assert(image_tiff_write_layout(path, width, HEIGHT, 4, depth, pixels, layout,
                                   profile_marker, sizeof(profile_marker)));
    g_free(pixels);
    FILE *input = fopen(path, "rb");
    assert(input && !fseek(input, 0, SEEK_END));
    long length = ftell(input);
    assert(length > 0 && length <= 32 * 1024 * 1024 && !fseek(input, 0, SEEK_SET));
    write_number(staging, 0);
    write_number(staging, (uint32_t)length);
    uint8_t buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0) {
        assert(fwrite(buffer, 1, count, staging) == count);
    }
    assert(!ferror(input) && !fclose(input) && !unlink(path));
}

/** Compares one channel against its source sample without reducing precision. */
static void verify_sample(const uint8_t *actual, unsigned depth, unsigned page, unsigned x,
                          unsigned y, unsigned channel, bool gray, bool alpha)
{
    union {
        uint8_t narrow[4];
        uint16_t wide[4];
        float floating[4];
    } expected;
    fill_pixel(&expected, depth, page, x, y, gray, alpha);
    assert(!memcmp(actual, (uint8_t *)&expected + channel * (depth / 8), depth / 8));
}

/** Validates each published page's layout, profile, alpha and every decoded sample. */
static void verify_page(TIFF *file, unsigned page, unsigned depth, const char *layout)
{
    bool gray = !strncmp(layout, "grayscale", 9);
    bool alpha = strcmp(layout, "grayscale") != 0;
    bool tiled = !strcmp(layout, "tiled");
    bool planar = !strcmp(layout, "planar");
    unsigned channels = gray ? (alpha ? 2 : 1) : 4;
    unsigned bytes = depth / 8;
    uint32_t width = 0, height = 0, profile_size = 0;
    uint16_t bits = 0, samples = 0, format = 0, number = 0, total = 0, method = 0;
    uint16_t arrangement = 0, photo = 0, extra_count = 0, *extra = NULL;
    void *profile = NULL;
    assert(TIFFGetField(file, TIFFTAG_IMAGEWIDTH, &width) && width == MAX_WIDTH - page);
    assert(TIFFGetField(file, TIFFTAG_IMAGELENGTH, &height) && height == HEIGHT);
    assert(TIFFGetField(file, TIFFTAG_PAGENUMBER, &number, &total) && number == page && total == 2);
    assert(TIFFGetField(file, TIFFTAG_BITSPERSAMPLE, &bits) && bits == depth);
    assert(TIFFGetField(file, TIFFTAG_SAMPLESPERPIXEL, &samples) && samples == channels);
    assert(TIFFGetField(file, TIFFTAG_SAMPLEFORMAT, &format));
    assert(format == (depth == 32 ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT));
    assert(TIFFGetField(file, TIFFTAG_COMPRESSION, &method) && method == COMPRESSION_ADOBE_DEFLATE);
    assert(TIFFGetField(file, TIFFTAG_PLANARCONFIG, &arrangement));
    assert(arrangement == (planar ? PLANARCONFIG_SEPARATE : PLANARCONFIG_CONTIG));
    assert(TIFFGetField(file, TIFFTAG_PHOTOMETRIC, &photo));
    assert(photo == (gray ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB));
    assert(!!TIFFIsTiled(file) == tiled);
    assert(TIFFGetField(file, TIFFTAG_ICCPROFILE, &profile_size, &profile));
    assert(profile_size == 4 && !memcmp(profile, "\1\2\3\4", 4));
    if (alpha) {
        assert(TIFFGetField(file, TIFFTAG_EXTRASAMPLES, &extra_count, &extra));
        assert(extra_count == 1 && extra[0] == EXTRASAMPLE_UNASSALPHA);
    }
    uint8_t *buffer = g_try_malloc(tiled ? (size_t)TIFFTileSize(file) : (size_t)TIFFScanlineSize(file));
    assert(buffer);
    if (tiled) {
        for (unsigned y = 0; y < height; y += 64) {
            for (unsigned x = 0; x < width; x += 64) {
                assert(TIFFReadTile(file, buffer, x, y, 0, 0) >= 0);
                for (unsigned row = 0; row < 64 && y + row < height; row++) {
                    for (unsigned col = 0; col < 64 && x + col < width; col++) {
                        for (unsigned c = 0; c < channels; c++) {
                            verify_sample(buffer + ((row * 64 + col) * channels + c) * bytes,
                                depth, page, x + col, y + row, c, gray, alpha);
                        }
                    }
                }
            }
        }
    } else {
        unsigned row_channels = planar ? 1 : channels;
        for (unsigned plane = 0; plane < (planar ? channels : 1); plane++) {
            for (unsigned y = 0; y < height; y++) {
                assert(TIFFReadScanline(file, buffer, y, (uint16_t)plane) == 1);
                for (unsigned x = 0; x < width; x++) {
                    for (unsigned c = 0; c < row_channels; c++) {
                        unsigned channel = planar ? plane : gray && c == 1 ? 3 : c;
                        verify_sample(buffer + (x * row_channels + c) * bytes,
                            depth, page, x, y, channel, gray, alpha);
                    }
                }
            }
        }
    }
    g_free(buffer);
}

/** Exercises the production sequence assembler with two distinct native TIFF pages. */
static void verify_collection(const char *source, const char *page_path, const char *target,
                              unsigned depth, const char *layout)
{
    FILE *staging = fopen(source, "wb");
    assert(staging);
    assert(fwrite("IAS1", 1, 4, staging) == 4);
    write_number(staging, 2);
    write_number(staging, 0);
    stage_page(staging, page_path, 0, depth, layout);
    stage_page(staging, page_path, 1, depth, layout);
    assert(!fclose(staging));
    assert(image_sequence_write(source, target, "tiff", depth, 13, 90, true, layout));
    TIFF *file = TIFFOpen(target, "r");
    assert(file);
    verify_page(file, 0, depth, layout);
    assert(TIFFReadDirectory(file));
    verify_page(file, 1, depth, layout);
    assert(!TIFFReadDirectory(file));
    TIFFClose(file);
    assert(!unlink(target));
    assert(!image_sequence_write(source, target, "tiff", depth, 13, 90, true,
                                  !strcmp(layout, "planar") ? "tiled" : "planar"));
    assert(access(target, F_OK) != 0);
    assert(!image_sequence_write(source, target, "tiff", depth, 16, 90, true, layout));
    assert(access(target, F_OK) != 0);
    assert(!image_sequence_write_metadata(source, target, "tiff", depth, 13, 90, true,
                                           layout, true));
    assert(access(target, F_OK) != 0);
    assert(!unlink(source));
}

/** Runs the explicit layout collection profiles at all supported sample depths. */
int main(void)
{
    char directory[] = "/tmp/imagekit-layout-collection-XXXXXX";
    assert(mkdtemp(directory));
    char source[128], page[128], target[128];
    assert(snprintf(source, sizeof(source), "%s/input", directory) > 0);
    assert(snprintf(page, sizeof(page), "%s/page.tiff", directory) > 0);
    assert(snprintf(target, sizeof(target), "%s/output.tiff", directory) > 0);
    const char *layouts[] = {"grayscale", "grayscale-alpha", "planar", "tiled"};
    for (unsigned depth = 8; depth <= 32; depth *= 2) {
        for (unsigned index = 0; index < 4; index++) {
            verify_collection(source, page, target, depth, layouts[index]);
        }
    }
    assert(!rmdir(directory));
    puts("12 explicit TIFF collection profiles passed");
    return 0;
}
