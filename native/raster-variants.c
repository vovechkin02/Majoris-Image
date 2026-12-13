#include "binary-fields.h"
#include <stdio.h>
#include <string.h>

#include <glib.h>

#include "bmp-rle.h"
#include "raster-variants.h"
#include "texture-codecs.h"

/** Applies Photoshop's white matte to merged color while preserving the alpha channel. */
static bool matte_composite(MagickWand *wand)
{
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    if (!width || width > SIZE_MAX / (4 * sizeof(uint16_t)) || !height) {
        return false;
    }
    uint16_t *row = g_try_malloc(width * 4 * sizeof(uint16_t));
    if (!row) {
        return false;
    }
    bool valid = true;
    for (size_t y = 0; valid && y < height; y++) {
        valid = MagickExportImagePixels(wand, 0, (ssize_t)y, width, 1, "RGBA",
                                        ShortPixel, row) != MagickFalse;
        if (!valid) {
            break;
        }
        for (size_t index = 0; index < width; index++) {
            uint32_t alpha = row[4 * index + 3];
            for (unsigned channel = 0; channel < 3; channel++) {
                uint32_t value = row[4 * index + channel];
                row[4 * index + channel] = (uint16_t)((value * alpha +
                    UINT16_MAX * (UINT16_MAX - alpha) + UINT16_MAX / 2) / UINT16_MAX);
            }
        }
        valid = MagickImportImagePixels(wand, 0, (ssize_t)y, width, 1, "RGBA",
                                        ShortPixel, row) != MagickFalse;
    }
    g_free(row);
    return valid;
}

/** Sets the merged RGB/alpha contract without retaining original editable layers. */
bool image_raster_configure_adobe(MagickWand *wand, bool alpha, bool zip)
{
    ImageType content_type = alpha ? MagickIdentifyImageType(wand) : UndefinedType;
    bool grayscale = content_type == BilevelType || content_type == GrayscaleType ||
        content_type == GrayscaleAlphaType;
    if (MagickSetImageType(wand, alpha ? TrueColorAlphaType : TrueColorType) == MagickFalse ||
        MagickSetOption(wand, "psd:write-layers", alpha || zip ? "true" : "false") == MagickFalse) {
        return false;
    }
    if (!alpha && !zip) {
        return true;
    }
    // The Magick reader needs a layer to reopen a ZIP-compressed composite.
    // Preserve straight samples in one generated layer. The PSD coder removes
    // the merged white matte only in RGB mode; grayscale composites stay straight.
    MagickWand *layer = CloneMagickWand(wand);
    if (!layer) {
        return false;
    }
    bool success = (!alpha || grayscale || matte_composite(wand)) &&
        MagickAddImage(wand, layer) != MagickFalse &&
        MagickSetIteratorIndex(wand, 0) != MagickFalse;
    DestroyMagickWand(layer);
    return success;
}

/** Configures the requested DDS mode rather than allowing the coder to select a default. */
bool image_raster_configure_dds(MagickWand *wand, const char *compression)
{
    return MagickSetOption(wand, "dds:compression", compression) != MagickFalse &&
        MagickSetOption(wand, "dds:mipmaps", "0") != MagickFalse;
}

/** Writes a little-endian field into a DIB or icon directory. */
static void write_le(unsigned char *bytes, uint32_t value, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

/** Encodes opaque RGB as a Windows 16-bit BI_BITFIELDS bitmap. */
static bool write_bmp_rgb16(MagickWand *wand, const char *path, bool rgb565)
{
    size_t width = MagickGetImageWidth(wand), height = MagickGetImageHeight(wand);
    if (!width || !height || width > 1000000 || height > 1000000 ||
        (uint64_t)width * height > 32ULL * 1024 * 1024) {
        return false;
    }
    size_t stride = (width * 2 + 3) & ~(size_t)3;
    uint32_t length = (uint32_t)(stride * height);
    unsigned char header[66] = {'B', 'M'};
    write_le(header + 2, length + sizeof(header), 4);
    write_le(header + 10, sizeof(header), 4);
    write_le(header + 14, 40, 4);
    write_le(header + 18, (uint32_t)width, 4);
    write_le(header + 22, (uint32_t)height, 4);
    write_le(header + 26, 1, 2);
    write_le(header + 28, 16, 2);
    write_le(header + 30, 3, 4); // BI_BITFIELDS
    write_le(header + 34, length, 4);
    write_le(header + 54, rgb565 ? 0xf800 : 0x7c00, 4);
    write_le(header + 58, rgb565 ? 0x07e0 : 0x03e0, 4);
    write_le(header + 62, 0x001f, 4);
    unsigned char *rgba = g_try_malloc(width * 4);
    unsigned char *row = g_try_malloc0_n(stride, 1);
    FILE *file = rgba && row ? fopen(path, "wb") : NULL;
    bool success = file && fwrite(header, 1, sizeof(header), file) == sizeof(header);
    for (size_t y = height; success && y > 0; y--) {
        success = MagickExportImagePixels(wand, 0, (ssize_t)(y - 1), width, 1,
            "RGBA", CharPixel, rgba) != MagickFalse;
        for (size_t x = 0; success && x < width; x++) {
            const unsigned char *pixel = rgba + 4 * x;
            if (pixel[3] != 255) {
                success = false;
                break;
            }
            uint32_t red = (pixel[0] * 31U + 127) / 255;
            uint32_t green = (pixel[1] * (rgb565 ? 63U : 31U) + 127) / 255;
            uint32_t blue = (pixel[2] * 31U + 127) / 255;
            write_le(row + x * 2, red << (rgb565 ? 11 : 10) | green << 5 | blue, 2);
        }
        success = success && fwrite(row, 1, stride, file) == stride;
    }
    g_free(rgba);
    g_free(row);
    if (file) {
        if (fclose(file)) {
            success = false;
        }
        if (!success) {
            remove(path);
        }
    }
    return success;
}

/** Writes opaque RGB565 bitfields using the established quantization policy. */
bool image_raster_write_bmp_rgb565(MagickWand *wand, const char *path)
{
    return write_bmp_rgb16(wand, path, true);
}

/** Writes opaque RGB555 bitfields without silently dropping transparency. */
bool image_raster_write_bmp_rgb555(MagickWand *wand, const char *path)
{
    return write_bmp_rgb16(wand, path, false);
}

/** Writes a top-down BMP V4 bitmap with explicit straight-alpha BGRA masks. */
bool image_raster_write_bmp_bgra(MagickWand *wand, const char *path)
{
    size_t width = MagickGetImageWidth(wand), height = MagickGetImageHeight(wand);
    if (!width || !height || width > 1000000 || height > 1000000 ||
        (uint64_t)width * height > 32ULL * 1024 * 1024) {
        return false;
    }
    uint32_t stride = (uint32_t)width * 4, length = stride * (uint32_t)height;
    uint8_t header[122] = {'B', 'M'};
    write_le(header + 2, length + sizeof(header), 4);
    write_le(header + 10, sizeof(header), 4);
    write_le(header + 14, 108, 4); // BITMAPV4HEADER
    write_le(header + 18, (uint32_t)width, 4);
    write_le(header + 22, 0U - (uint32_t)height, 4);
    write_le(header + 26, 1, 2);
    write_le(header + 28, 32, 2);
    write_le(header + 30, 3, 4); // BI_BITFIELDS
    write_le(header + 34, length, 4);
    write_le(header + 54, 0x00ff0000, 4);
    write_le(header + 58, 0x0000ff00, 4);
    write_le(header + 62, 0x000000ff, 4);
    write_le(header + 66, 0xff000000, 4);
    write_le(header + 70, 0x73524742, 4); // LCS_sRGB
    uint8_t *row = g_try_malloc(stride);
    FILE *file = row ? fopen(path, "wb") : NULL;
    bool success = file && fwrite(header, 1, sizeof(header), file) == sizeof(header);
    for (size_t y = 0; success && y < height; y++) {
        success = MagickExportImagePixels(wand, 0, (ssize_t)y, width, 1,
            "BGRA", CharPixel, row) != MagickFalse &&
            fwrite(row, 1, stride, file) == stride;
    }
    g_free(row);
    if (file) {
        if (fclose(file)) {
            success = false;
        }
        if (!success) {
            remove(path);
        }
    }
    return success;
}

/** Writes exact grayscale PAM samples with optional straight alpha at 8 or 16 bits. */
bool image_raster_write_pam_gray(MagickWand *wand, const char *path, unsigned depth,
                                 bool alpha)
{
    size_t width = MagickGetImageWidth(wand), height = MagickGetImageHeight(wand);
    if (!width || !height || width > 1000000 || height > 1000000 ||
        (uint64_t)width * height > 32ULL * 1024 * 1024 || (depth != 8 && depth != 16)) {
        return false;
    }
    unsigned channels = alpha ? 2 : 1, maximum = depth == 16 ? 65535 : 255;
    uint16_t *rgba = g_try_malloc(width * 4 * sizeof(*rgba));
    uint8_t *row = g_try_malloc(width * channels * (depth / 8));
    FILE *file = rgba && row ? fopen(path, "wb") : NULL;
    bool success = file && fprintf(file, "P7\nWIDTH %zu\nHEIGHT %zu\nDEPTH %u\n"
        "MAXVAL %u\nTUPLTYPE %s\nENDHDR\n", width, height, channels, maximum,
        alpha ? "GRAYSCALE_ALPHA" : "GRAYSCALE") > 0;
    for (size_t y = 0; success && y < height; y++) {
        success = MagickExportImagePixels(wand, 0, (ssize_t)y, width, 1,
            "RGBA", ShortPixel, rgba) != MagickFalse;
        size_t position = 0;
        for (size_t x = 0; success && x < width; x++) {
            const uint16_t *pixel = rgba + 4 * x;
            if (pixel[0] != pixel[1] || pixel[1] != pixel[2] ||
                (!alpha && pixel[3] != 65535)) {
                success = false;
                break;
            }
            for (unsigned channel = 0; channel < channels; channel++) {
                uint16_t value = pixel[channel ? 3 : 0];
                if (depth == 16) {
                    row[position++] = (uint8_t)(value >> 8);
                    row[position++] = (uint8_t)value;
                } else {
                    row[position++] = (uint8_t)((value + 128U) / 257U);
                }
            }
        }
        success = success && fwrite(row, 1, position, file) == position;
    }
    g_free(rgba);
    g_free(row);
    if (file) {
        if (fclose(file)) {
            success = false;
        }
        if (!success) {
            remove(path);
        }
    }
    return success;
}

/** Stores a bounded exact RGB palette and its open-addressed lookup table. */
typedef struct {
    uint32_t colors[256];
    uint16_t slots[512];
    unsigned count;
    unsigned limit;
} IndexedPalette;

/** Finds a palette entry, adding it only during the validation pass. */
static int palette_index(IndexedPalette *palette, const uint8_t *pixel, bool insert)
{
    // A transparent legacy icon pixel must have zero XOR color as well as a
    // set AND-mask bit, otherwise old mask-based compositors invert the backdrop.
    uint32_t color = pixel[3] ?
        (uint32_t)pixel[0] << 16 | (uint32_t)pixel[1] << 8 | pixel[2] : 0;
    unsigned slot = (color * UINT32_C(2654435761) >> 23) & 511U;
    while (palette->slots[slot]) {
        unsigned index = palette->slots[slot] - 1;
        if (palette->colors[index] == color) {
            return (int)index;
        }
        slot = (slot + 1) & 511U;
    }
    if (!insert || palette->count == palette->limit) {
        return -1;
    }
    unsigned index = palette->count++;
    palette->colors[index] = color;
    palette->slots[slot] = (uint16_t)(index + 1);
    return (int)index;
}

/** Writes a lossless indexed BMP with an exact palette and opaque alpha. */
static bool write_indexed(MagickWand *wand, const char *path, unsigned depth, bool rle)
{
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    if ((depth != 1 && depth != 4 && depth != 8) || (rle && depth == 1) ||
        !width || !height ||
        width > 1000000 || height > 1000000 ||
        (uint64_t)width * height > 32ULL * 1024 * 1024) {
        return false;
    }
    IndexedPalette palette = {.limit = 1U << depth};
    size_t stride = ((width * depth + 31) / 32) * 4;
    uint8_t *samples = g_try_malloc(width * 4);
    uint8_t *row = g_try_malloc0_n(rle ? width : stride, 1);
    bool valid = samples && row;
    for (size_t y = 0; valid && y < height; y++) {
        valid = MagickExportImagePixels(wand, 0, (ssize_t)y, width, 1,
                                        "RGBA", CharPixel, samples) != MagickFalse;
        for (size_t x = 0; valid && x < width; x++) {
            const uint8_t *pixel = samples + x * 4;
            valid = pixel[3] == 255 &&
                palette_index(&palette, pixel, true) >= 0;
        }
    }
    // Validate all samples before opening the destination. A full palette keeps
    // the file layout unambiguous for older bitmap and icon readers.
    FILE *file = valid ? fopen(path, "wb") : NULL;
    valid = file != NULL;
    if (valid) {
        uint8_t header[40] = {0};
        uint8_t prefix[14] = {0};
        uint32_t bitmap_size = (uint32_t)(stride * height);
        uint32_t palette_size = palette.limit * 4;
        uint32_t payload = 40 + palette_size + bitmap_size;
        prefix[0] = 'B';
        prefix[1] = 'M';
        write_le(prefix + 2, payload + 14, 4);
        write_le(prefix + 10, 14 + 40 + palette_size, 4);
        write_le(header, sizeof(header), 4);
        write_le(header + 4, (uint32_t)width, 4);
        write_le(header + 8, (uint32_t)height, 4);
        write_le(header + 12, 1, 2);
        write_le(header + 14, depth, 2);
        write_le(header + 16, rle ? (depth == 4 ? 2 : 1) : 0, 4);
        write_le(header + 20, rle ? 0 : bitmap_size, 4);
        write_le(header + 32, palette.limit, 4);
        size_t prefix_size = sizeof(prefix);
        valid = fwrite(prefix, 1, prefix_size, file) == prefix_size &&
            fwrite(header, 1, sizeof(header), file) == sizeof(header);
        for (unsigned index = 0; valid && index < palette.limit; index++) {
            uint8_t entry[4] = {0};
            write_le(entry, palette.colors[index], 3);
            valid = fwrite(entry, 1, sizeof(entry), file) == sizeof(entry);
        }
    }
    for (size_t y = height; valid && y > 0; y--) {
        memset(row, 0, rle ? width : stride);
        valid = MagickExportImagePixels(wand, 0, (ssize_t)(y - 1), width, 1,
                                        "RGBA", CharPixel, samples) != MagickFalse;
        for (size_t x = 0; valid && x < width; x++) {
            int index = palette_index(&palette, samples + x * 4, false);
            if (index < 0) {
                valid = false;
                break;
            }
            if (rle) {
                row[x] = (uint8_t)index;
            } else {
                size_t bit = x * depth;
                row[bit / 8] |= (uint8_t)((unsigned)index << (8 - depth - bit % 8));
            }
        }
        valid = valid && (rle ? image_bmp_rle_write_row(file, row, width, depth) :
            fwrite(row, 1, stride, file) == stride);
    }
    if (rle && valid) {
        valid = fputc(0, file) != EOF && fputc(1, file) != EOF;
        long end = valid ? ftell(file) : -1;
        uint32_t data_offset = 54 + palette.limit * 4;
        uint8_t field[4];
        valid = end >= (long)data_offset && (uint64_t)end <= UINT32_MAX;
        if (valid) {
            write_le(field, (uint32_t)end, 4);
            valid = !fseek(file, 2, SEEK_SET) && fwrite(field, 1, 4, file) == 4;
        }
        if (valid) {
            write_le(field, (uint32_t)end - data_offset, 4);
            valid = !fseek(file, 34, SEEK_SET) && fwrite(field, 1, 4, file) == 4;
        }
    }
    g_free(samples);
    g_free(row);
    if (file) {
        if (fclose(file)) {
            valid = false;
        }
        if (!valid) {
            remove(path);
        }
    }
    return valid;
}

/** Writes exact palette samples using the conventional uncompressed bitmap layout. */
bool image_raster_write_indexed(MagickWand *wand, const char *path, unsigned depth)
{
    return write_indexed(wand, path, depth, false);
}

/** Writes an opaque exact-palette BMP with lossless RLE4 or RLE8 compression. */
bool image_raster_write_bmp_rle(MagickWand *wand, const char *path, unsigned depth)
{
    return write_indexed(wand, path, depth, true);
}
