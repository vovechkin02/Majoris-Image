#define _POSIX_C_SOURCE 200809L
#include "material-tiff.h"

#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib.h>

#include <tiffio.h>

#include "hdr-icc-device.h"
#include "hdr-icc-multiplex.h"

#define MAX_RASTER_BYTES (128u * 1024u * 1024u)
#define MAX_RASTER_PIXELS (16u * 1024u * 1024u)
#define MAX_PROFILE_BYTES (16u * 1024u * 1024u)
#define MAX_PAGES 1024u

/** Releases a partially or fully constructed original device raster. */
void image_material_tiff_clear(ImageMaterialTiff *raster)
{
    if (raster) {
        g_free(raster->pixels);
        g_free(raster->profile);
        memset(raster, 0, sizeof(*raster));
    }
}

/** Identifies an ICC.2 material profile declaring a standardized multi-ink device. */
static bool declares_multiink(const uint8_t *profile, size_t size)
{
    return profile && size >= 132 && profile[8] == 5 &&
        (!memcmp(profile + 12, "mid ", 4) || !memcmp(profile + 12, "scnr", 4)) &&
        !memcmp(profile + 116, "mc", 2) &&
        (!memcmp(profile + 16, "nc", 2) || !memcmp(profile + 17, "CLR", 3) ||
            !memcmp(profile + 16, "CMY ", 4));
}

/** Accepts only lossless encodings that preserve every device sample. */
static bool lossless_compression(uint16_t compression)
{
    switch (compression) {
    case COMPRESSION_NONE:
    case COMPRESSION_LZW:
    case COMPRESSION_PACKBITS:
    case COMPRESSION_ADOBE_DEFLATE:
    case COMPRESSION_DEFLATE:
    case COMPRESSION_ZSTD:
    case COMPRESSION_LZMA:
        return TIFFIsCODECConfigured(compression) != 0;
    default:
        return false;
    }
}

/** Interleaves one original scanline or tile row without interpreting device channels. */
static void copy_row(uint8_t *target, const uint8_t *source, size_t pixels,
    unsigned bands, unsigned sample_bytes, bool separate, unsigned plane)
{
    size_t pixel_bytes = bands * sample_bytes;
    if (!separate) {
        memcpy(target, source, pixels * pixel_bytes);
        return;
    }
    for (size_t x = 0; x < pixels; x++) {
        memcpy(target + x * pixel_bytes + plane * sample_bytes,
            source + x * sample_bytes, sample_bytes);
    }
}

/** Reads stripped data in codec-friendly sequential row order for each plane. */
static bool read_strips(TIFF *file, ImageMaterialTiff *raster, bool separate)
{
    unsigned bands = raster->channels + raster->alpha;
    unsigned sample_bytes = raster->depth / 8;
    size_t row_bytes = (size_t)raster->width * bands * sample_bytes;
    size_t scanline = separate ? row_bytes / bands : row_bytes;
    if (TIFFScanlineSize64(file) != scanline) {
        return false;
    }
    uint8_t *row = g_try_malloc(scanline);
    if (!row) {
        return false;
    }
    bool valid = true;
    for (unsigned plane = 0; valid && plane < (separate ? bands : 1); plane++) {
        for (uint32_t y = 0; y < raster->height; y++) {
            if (TIFFReadScanline(file, row, y, (uint16_t)plane) != 1) {
                valid = false;
                break;
            }
            copy_row(raster->pixels + (size_t)y * row_bytes, row, raster->width,
                bands, sample_bytes, separate, plane);
        }
    }
    g_free(row);
    return valid;
}

/** Reads lossless tiles, discarding only the padding outside the declared image. */
static bool read_tiles(TIFF *file, ImageMaterialTiff *raster, bool separate)
{
    uint32_t tile_width = 0, tile_height = 0;
    unsigned bands = raster->channels + raster->alpha;
    unsigned sample_bytes = raster->depth / 8;
    unsigned pixel_bytes = bands * sample_bytes;
    if (!TIFFGetField(file, TIFFTAG_TILEWIDTH, &tile_width) ||
        !TIFFGetField(file, TIFFTAG_TILELENGTH, &tile_height) || !tile_width || !tile_height) {
        return false;
    }
    uint64_t tile_row = (uint64_t)tile_width * (separate ? sample_bytes : pixel_bytes);
    if (tile_row > MAX_RASTER_BYTES || tile_height > MAX_RASTER_BYTES / tile_row ||
        TIFFTileRowSize64(file) != tile_row || TIFFTileSize64(file) != tile_row * tile_height) {
        return false;
    }
    size_t tile_bytes = (size_t)(tile_row * tile_height);
    uint8_t *tile = g_try_malloc(tile_bytes);
    if (!tile) {
        return false;
    }
    bool valid = true;
    for (unsigned plane = 0; valid && plane < (separate ? bands : 1); plane++) {
        for (uint64_t y = 0; valid && y < raster->height; y += tile_height) {
            for (uint64_t x = 0; x < raster->width; x += tile_width) {
                if (TIFFReadTile(file, tile, (uint32_t)x, (uint32_t)y, 0,
                        (uint16_t)plane) != (tmsize_t)tile_bytes) {
                    valid = false;
                    break;
                }
                size_t rows = raster->height - y < tile_height ? raster->height - y : tile_height;
                size_t columns = raster->width - x < tile_width ? raster->width - x : tile_width;
                for (size_t row = 0; row < rows; row++) {
                    size_t offset = ((size_t)(y + row) * raster->width + (size_t)x) * pixel_bytes;
                    copy_row(raster->pixels + offset, tile + row * (size_t)tile_row, columns,
                        bands, sample_bytes, separate, plane);
                }
            }
        }
    }
    g_free(tile);
    return valid;
}

/** Reads an unsigned TIFF integer in the file's declared byte order. */
static uint64_t read_integer(const uint8_t *bytes, unsigned width, bool little)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < width; i++) {
        value = (value << 8) | bytes[little ? width - i - 1 : i];
    }
    return value;
}

/** Reads a fixed field within the open TIFF file, without changing its decoder position. */
static bool read_at(int fd, uint64_t offset, void *buffer, size_t count, uint64_t size)
{
    return offset <= size && count <= size - offset && offset <= INT64_MAX &&
        pread(fd, buffer, count, (off_t)offset) == (ssize_t)count;
}

/** Reads the original scalar SHORT fields before libtiff's synthesized ExtraSamples. */
static bool original_channels(TIFF *file, unsigned *inks, unsigned *bands, bool *alpha)
{
    int fd = TIFFFileno(file);
    struct stat info;
    uint8_t header[16], entry[20];
    if (fd < 0 || fstat(fd, &info) || info.st_size < 16 ||
        !read_at(fd, 0, header, sizeof(header), (uint64_t)info.st_size)) {
        return false;
    }
    bool little = !memcmp(header, "II", 2);
    if (!little && memcmp(header, "MM", 2)) {
        return false;
    }
    bool big = TIFFIsBigTIFF(file) != 0;
    uint64_t size = (uint64_t)info.st_size;
    uint64_t offset = TIFFCurrentDirOffset(file);
    unsigned count_bytes = big ? 8 : 2;
    unsigned entry_bytes = big ? 20 : 12;
    if (!read_at(fd, offset, entry, count_bytes, size)) {
        return false;
    }
    uint64_t count = read_integer(entry, count_bytes, little);
    if (!count || count > 4096 || count * entry_bytes > size - offset - count_bytes) {
        return false;
    }
    bool seen[4] = {false};
    unsigned values[4] = {0};
    const uint16_t tags[] = {TIFFTAG_INKSET, TIFFTAG_NUMBEROFINKS, TIFFTAG_SAMPLESPERPIXEL,
        TIFFTAG_EXTRASAMPLES};
    for (uint64_t i = 0; i < count; i++) {
        if (!read_at(fd, offset + count_bytes + i * entry_bytes, entry, entry_bytes, size)) {
            return false;
        }
        unsigned tag = (unsigned)read_integer(entry, 2, little);
        for (unsigned index = 0; index < 4; index++) {
            if (tag != tags[index]) {
                continue;
            }
            if (seen[index] || read_integer(entry + 2, 2, little) != TIFF_SHORT ||
                read_integer(entry + 4, big ? 8 : 4, little) != 1) {
                return false;
            }
            seen[index] = true;
            values[index] = (unsigned)read_integer(entry + (big ? 12 : 8), 2, little);
        }
    }
    if (!seen[0] || !seen[1] || !seen[2] || values[0] != INKSET_MULTIINK ||
        (seen[3] && values[3] != EXTRASAMPLE_UNASSALPHA) ||
        values[2] != values[1] + seen[3]) {
        return false;
    }
    *inks = values[1];
    *bands = values[2];
    *alpha = seen[3];
    return true;
}

/** Validates the TIFF photometric, channel, alpha, and resource contracts. */
static bool read_layout(TIFF *file, ImageMaterialTiff *raster, bool *separate)
{
    uint16_t inks = 0, inkset = 0, photometric = 0, bands = 0, depth = 0;
    uint16_t sample_format = 0, planar = 0, compression = 0, orientation = 0;
    unsigned original_inks, original_bands;
    bool alpha;
    if (!original_channels(file, &original_inks, &original_bands, &alpha) ||
        !TIFFGetField(file, TIFFTAG_IMAGEWIDTH, &raster->width) ||
        !TIFFGetField(file, TIFFTAG_IMAGELENGTH, &raster->height) ||
        !TIFFGetField(file, TIFFTAG_PHOTOMETRIC, &photometric) ||
        !TIFFGetField(file, TIFFTAG_INKSET, &inkset) ||
        !TIFFGetField(file, TIFFTAG_NUMBEROFINKS, &inks) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_SAMPLESPERPIXEL, &bands) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_BITSPERSAMPLE, &depth) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_SAMPLEFORMAT, &sample_format) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_PLANARCONFIG, &planar) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_COMPRESSION, &compression) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_ORIENTATION, &orientation) ||
        photometric != PHOTOMETRIC_SEPARATED || inkset != INKSET_MULTIINK ||
        inks != original_inks || bands != original_bands || inks != raster->channels ||
        (depth != 8 && depth != 16) || sample_format != SAMPLEFORMAT_UINT ||
        (planar != PLANARCONFIG_CONTIG && planar != PLANARCONFIG_SEPARATE) ||
        orientation < ORIENTATION_TOPLEFT || orientation > ORIENTATION_LEFTBOT ||
        !lossless_compression(compression) || !raster->width || !raster->height ||
        raster->width > 1000000 || raster->height > 1000000 ||
        (uint64_t)raster->width * raster->height > MAX_RASTER_PIXELS) {
        return false;
    }
    uint64_t bytes = (uint64_t)raster->width * raster->height * bands * (depth / 8);
    if (bytes > MAX_RASTER_BYTES) {
        return false;
    }
    raster->bytes = (size_t)bytes;
    raster->alpha = alpha;
    raster->depth = depth;
    raster->orientation = orientation;
    *separate = planar == PLANARCONFIG_SEPARATE;
    return true;
}

/** Counts the bounded main IFD chain without following thumbnails or SubIFDs. */
static bool count_pages(TIFF *file, unsigned selected, unsigned *pages)
{
    if (!TIFFSetDirectory(file, 0)) {
        return false;
    }
    unsigned count = 1;
    while (!TIFFLastDirectory(file)) {
        if (count >= MAX_PAGES || !TIFFReadDirectory(file)) {
            return false;
        }
        count++;
    }
    if (!TIFFSetDirectory(file, selected)) {
        return false;
    }
    *pages = count;
    return true;
}

/** Reads one explicitly profiled multi-ink page; ordinary TIFFs stay on the existing loader. */
int image_material_tiff_read(const char *path, unsigned page, ImageMaterialTiff *result)
{
    if (!path || !result) {
        return -1;
    }
    memset(result, 0, sizeof(*result));
    TIFFOpenOptions *options = TIFFOpenOptionsAlloc();
    if (!options) {
        return -1;
    }
    TIFFOpenOptionsSetMaxSingleMemAlloc(options, MAX_RASTER_BYTES);
    TIFF *file = TIFFOpenExt(path, "r", options);
    TIFFOpenOptionsFree(options);
    if (!file) {
        return -1;
    }
    int status = -1;
    uint32_t profile_size = 0;
    uint8_t *profile = NULL;
    if (!TIFFSetDirectory(file, page)) {
        goto done;
    }
    if (!TIFFGetField(file, TIFFTAG_ICCPROFILE, &profile_size, &profile) ||
        !declares_multiink(profile, profile_size)) {
        status = 0;
        goto done;
    }
    result->channels = image_hdr_icc_material_channels(profile, profile_size);
    if (!result->channels || profile_size > MAX_PROFILE_BYTES || page >= MAX_PAGES) {
        goto done;
    }
    bool separate = false;
    if (!read_layout(file, result, &separate)) {
        goto done;
    }
    // The directory-owned ICC pointer becomes invalid when counting pages.
    result->profile = g_try_malloc(profile_size);
    if (!result->profile) {
        goto done;
    }
    memcpy(result->profile, profile, profile_size);
    result->profile_size = profile_size;
    if (!count_pages(file, page, &result->pages)) {
        goto done;
    }
    result->pixels = g_try_malloc(result->bytes);
    if (!result->pixels) {
        goto done;
    }
    if (TIFFIsTiled(file) ? read_tiles(file, result, separate) : read_strips(file, result, separate)) {
        status = 1;
    }
done:
    TIFFClose(file);
    if (status != 1) {
        image_material_tiff_clear(result);
    }
    return status;
}
