#include "tiff-layout.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <glib.h>

#include <tiffio.h>

#define TIFF_LAYOUT_PIXEL_LIMIT (32ULL * 1024 * 1024)
#define TIFF_LAYOUT_FLOAT_PIXEL_LIMIT (16ULL * 1024 * 1024)
#define TIFF_LAYOUT_EDGE_LIMIT 1000000U
#define TIFF_LAYOUT_TILE_EDGE 64U

/** Returns one unsigned sample in its original precision. */
static unsigned get_sample(const void *pixels, size_t index, unsigned depth)
{
    return depth == 8 ? ((const uint8_t *)pixels)[index] : ((const uint16_t *)pixels)[index];
}

/** Checks that grayscale encoding is exact and does not discard nonopaque alpha. */
static bool validate_gray(const void *pixels, size_t count, unsigned bands,
                          unsigned depth, bool alpha)
{
    unsigned maximum = depth == 8 ? 255 : 65535;
    for (size_t index = 0; index < count; index++) {
        size_t offset = index * bands;
        if (depth == 32) {
            const float *samples = pixels;
            if (samples[offset] != samples[offset + 1] ||
                samples[offset] != samples[offset + 2] ||
                (!alpha && bands == 4 && samples[offset + 3] != 1.0f)) {
                return false;
            }
            continue;
        }
        unsigned red = get_sample(pixels, offset, depth);
        if (red != get_sample(pixels, offset + 1, depth) ||
            red != get_sample(pixels, offset + 2, depth) ||
            (!alpha && bands == 4 && get_sample(pixels, offset + 3, depth) != maximum)) {
            return false;
        }
    }
    return true;
}

/** Rejects nonfinite linear samples and invalid straight-alpha values. */
static bool validate_float(const float *pixels, size_t count, unsigned bands)
{
    for (size_t index = 0; index < count; index++) {
        for (unsigned channel = 0; channel < bands; channel++) {
            float sample = pixels[index * bands + channel];
            if (!isfinite(sample) || (channel == 3 && (sample < 0 || sample > 1))) {
                return false;
            }
        }
    }
    return true;
}

/** Writes a bounded TIFF row, selecting a plane or an exact neutral gray tuple. */
static bool write_rows(TIFF *file, const uint8_t *pixels, uint32_t width, uint32_t height,
                       unsigned bands, unsigned bytes, unsigned channels, bool gray,
                       bool planar)
{
    unsigned planes = planar ? channels : 1;
    unsigned row_channels = planar ? 1 : channels;
    uint8_t *row = g_try_malloc((size_t)width * row_channels * bytes);
    if (!row) {
        return false;
    }
    bool valid = true;
    for (unsigned plane = 0; valid && plane < planes; plane++) {
        for (uint32_t y = 0; valid && y < height; y++) {
            for (uint32_t x = 0; x < width; x++) {
                for (unsigned channel = 0; channel < row_channels; channel++) {
                    unsigned source = planar ? plane : gray && channel == 1 ? 3 : channel;
                    uint8_t *target = row + ((size_t)x * row_channels + channel) * bytes;
                    if (source == 3 && bands == 3) {
                        if (bytes == sizeof(float)) {
                            const float opaque = 1.0f;
                            memcpy(target, &opaque, sizeof(opaque));
                        } else {
                            memset(target, 255, bytes);
                        }
                    } else {
                        memcpy(target, pixels + (((size_t)y * width + x) * bands + source) * bytes,
                               bytes);
                    }
                }
            }
            valid = TIFFWriteScanline(file, row, y, (uint16_t)plane) >= 0;
        }
    }
    g_free(row);
    return valid;
}

/** Writes fixed-size, zero-padded tiles without reading past partial edge tiles. */
static bool write_tiles(TIFF *file, const uint8_t *pixels, uint32_t width, uint32_t height,
                        unsigned bands, unsigned bytes)
{
    size_t stride = TIFF_LAYOUT_TILE_EDGE * bands * bytes;
    size_t tile_size = stride * TIFF_LAYOUT_TILE_EDGE;
    uint8_t *tile = g_try_malloc(tile_size);
    if (!tile) {
        return false;
    }
    bool valid = true;
    for (uint32_t y = 0; valid && y < height; y += TIFF_LAYOUT_TILE_EDGE) {
        for (uint32_t x = 0; valid && x < width; x += TIFF_LAYOUT_TILE_EDGE) {
            uint32_t rows = height - y < TIFF_LAYOUT_TILE_EDGE ? height - y : TIFF_LAYOUT_TILE_EDGE;
            uint32_t columns = width - x < TIFF_LAYOUT_TILE_EDGE ? width - x : TIFF_LAYOUT_TILE_EDGE;
            memset(tile, 0, tile_size);
            for (uint32_t row = 0; row < rows; row++) {
                memcpy(tile + row * stride, pixels + (((size_t)y + row) * width + x) * bands * bytes,
                       (size_t)columns * bands * bytes);
            }
            valid = TIFFWriteTile(file, tile, x, y, 0, 0) >= 0;
        }
    }
    g_free(tile);
    return valid;
}

/** Writes one explicit layout with lossless Deflate and validates its structural tags. */
bool image_tiff_write_layout(const char *path, uint32_t width, uint32_t height,
                             unsigned bands, unsigned depth, const void *pixels,
                             const char *layout, const void *icc, uint32_t icc_size)
{
    if (!path || !layout || !pixels || !width || !height || width > TIFF_LAYOUT_EDGE_LIMIT ||
        height > TIFF_LAYOUT_EDGE_LIMIT || (uint64_t)width * height > TIFF_LAYOUT_PIXEL_LIMIT ||
        (depth == 32 && (uint64_t)width * height > TIFF_LAYOUT_FLOAT_PIXEL_LIMIT) ||
        (bands != 3 && bands != 4) || (depth != 8 && depth != 16 && depth != 32) ||
        !TIFFIsCODECConfigured(COMPRESSION_ADOBE_DEFLATE) ||
        (icc_size && !icc) || icc_size > 16U * 1024 * 1024) {
        return false;
    }
    bool gray = !strcmp(layout, "grayscale") || !strcmp(layout, "grayscale-alpha");
    bool planar = !strcmp(layout, "planar");
    bool tiled = !strcmp(layout, "tiled");
    bool alpha = gray ? !strcmp(layout, "grayscale-alpha") : bands == 4;
    bool floating = depth == 32;
    if ((!gray && !planar && !tiled) ||
        (gray && !validate_gray(pixels, (size_t)width * height, bands, depth, alpha)) ||
        (floating && !validate_float(pixels, (size_t)width * height, bands))) {
        return false;
    }
    unsigned channels = gray ? (alpha ? 2 : 1) : bands;
    uint16_t extra = EXTRASAMPLE_UNASSALPHA;
    TIFF *file = TIFFOpen(path, "w");
    bool valid = file && TIFFSetField(file, TIFFTAG_IMAGEWIDTH, width) &&
        TIFFSetField(file, TIFFTAG_IMAGELENGTH, height) &&
        TIFFSetField(file, TIFFTAG_SAMPLESPERPIXEL, channels) &&
        TIFFSetField(file, TIFFTAG_BITSPERSAMPLE, depth) &&
        TIFFSetField(file, TIFFTAG_SAMPLEFORMAT, floating ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT) &&
        TIFFSetField(file, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) &&
        TIFFSetField(file, TIFFTAG_PHOTOMETRIC, gray ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB) &&
        TIFFSetField(file, TIFFTAG_PLANARCONFIG, planar ? PLANARCONFIG_SEPARATE : PLANARCONFIG_CONTIG) &&
        TIFFSetField(file, TIFFTAG_COMPRESSION, COMPRESSION_ADOBE_DEFLATE) &&
        (!alpha || TIFFSetField(file, TIFFTAG_EXTRASAMPLES, 1, &extra)) &&
        (!icc_size || TIFFSetField(file, TIFFTAG_ICCPROFILE, icc_size, icc));
    if (valid && tiled) {
        valid = TIFFSetField(file, TIFFTAG_TILEWIDTH, TIFF_LAYOUT_TILE_EDGE) &&
            TIFFSetField(file, TIFFTAG_TILELENGTH, TIFF_LAYOUT_TILE_EDGE) &&
            write_tiles(file, pixels, width, height, bands, depth / 8);
    } else if (valid) {
        valid = TIFFSetField(file, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize(file, 0)) &&
            write_rows(file, pixels, width, height, bands, depth / 8, channels, gray, planar);
    }
    if (valid) {
        valid = TIFFWriteDirectory(file) && TIFFFlush(file);
    }
    if (file) {
        TIFFClose(file);
    }
    if (valid) {
        file = TIFFOpen(path, "r");
        uint16_t actual_depth = 0, actual_channels = 0, actual_planar = 0, actual_photo = 0;
        uint16_t compression = 0, sample_format = 0, extra_count = 0, *actual_extra = NULL;
        uint32_t actual_width = 0, actual_height = 0, actual_icc_size = 0;
        void *actual_icc = NULL;
        valid = file && TIFFGetField(file, TIFFTAG_IMAGEWIDTH, &actual_width) &&
            TIFFGetField(file, TIFFTAG_IMAGELENGTH, &actual_height) &&
            actual_width == width && actual_height == height &&
            TIFFGetField(file, TIFFTAG_BITSPERSAMPLE, &actual_depth) &&
            TIFFGetField(file, TIFFTAG_SAMPLESPERPIXEL, &actual_channels) &&
            TIFFGetField(file, TIFFTAG_PLANARCONFIG, &actual_planar) &&
            TIFFGetField(file, TIFFTAG_PHOTOMETRIC, &actual_photo) &&
            TIFFGetField(file, TIFFTAG_COMPRESSION, &compression) && actual_depth == depth &&
            TIFFGetFieldDefaulted(file, TIFFTAG_SAMPLEFORMAT, &sample_format) &&
            sample_format == (floating ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT) &&
            actual_channels == channels && actual_planar == (planar ? 2 : 1) &&
            actual_photo == (gray ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_RGB) &&
            compression == COMPRESSION_ADOBE_DEFLATE && !!TIFFIsTiled(file) == tiled &&
            (!alpha || (TIFFGetField(file, TIFFTAG_EXTRASAMPLES, &extra_count, &actual_extra) &&
                        extra_count == 1 && actual_extra[0] == EXTRASAMPLE_UNASSALPHA)) &&
            (!icc_size || (TIFFGetField(file, TIFFTAG_ICCPROFILE, &actual_icc_size, &actual_icc) &&
                           actual_icc_size == icc_size && !memcmp(actual_icc, icc, icc_size)));
        if (file) {
            TIFFClose(file);
        }
    }
    if (!valid) {
        remove(path);
    }
    return valid;
}
