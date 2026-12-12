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

/** Returns the legacy FourCC for one supported BC format. */
static const char *dds_fourcc(const char *compression)
{
    if (!strcmp(compression, "dxt1")) {
        return "DXT1";
    }
    if (!strcmp(compression, "dxt3")) {
        return "DXT3";
    }
    if (!strcmp(compression, "dxt5")) {
        return "DXT5";
    }
    return NULL;
}

/** Validates the exact legacy header and the single-level block payload size. */
static bool verify_dds(const uint8_t *header, size_t length, uint32_t width, uint32_t height,
                       const char *compression)
{
    const char *fourcc = dds_fourcc(compression);
    if (!fourcc || length < 128 || !width || !height ||
        (uint64_t)width * height > 32ULL * 1024 * 1024) {
        return false;
    }
    uint64_t payload = ((uint64_t)width + 3) / 4 * (((uint64_t)height + 3) / 4) *
        (!strcmp(compression, "dxt1") ? 8 : 16);
    return length == 128 + payload && !memcmp(header, "DDS ", 4) &&
        image_read_le32(header + 4) == 124 && image_read_le32(header + 12) == height &&
        image_read_le32(header + 16) == width && image_read_le32(header + 28) <= 1 &&
        image_read_le32(header + 76) == 32 && (image_read_le32(header + 80) & 4) &&
        !memcmp(header + 84, fourcc, 4) && !image_read_le32(header + 112);
}

/** Verifies compressed output before it can be published by the host. */
bool image_raster_verify_dds(const char *path, uint32_t width, uint32_t height,
                             const char *compression)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    uint8_t header[128];
    bool valid = fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !fseek(file, 0, SEEK_END);
    long length = valid ? ftell(file) : -1;
    fclose(file);
    return length >= 128 && verify_dds(header, (size_t)length, width, height, compression);
}

/** Substitutes exact four-bit explicit alpha while retaining compatible BC3 color blocks. */
static bool convert_bc2_alpha(MagickWand *wand, uint8_t *blob, size_t width, size_t height)
{
    uint8_t *rows = g_try_malloc(width * 4);
    if (!rows) {
        return false;
    }
    bool valid = true;
    size_t blocks_wide = (width + 3) / 4;
    for (size_t y = 0; valid && y < height; y += 4) {
        size_t row_count = height - y < 4 ? height - y : 4;
        valid = MagickExportImagePixels(wand, 0, (ssize_t)y, width, row_count,
                                        "A", CharPixel, rows) != MagickFalse;
        for (size_t block = 0; valid && block < blocks_wide; block++) {
            uint8_t *alpha = blob + 128 + ((y / 4) * blocks_wide + block) * 16;
            memset(alpha, 0, 8);
            for (size_t row = 0; row < 4; row++) {
                size_t source_row = row < row_count ? row : row_count - 1;
                for (size_t column = 0; column < 4; column++) {
                    size_t x = block * 4 + column;
                    size_t source_x = x < width ? x : width - 1;
                    unsigned value = (rows[source_row * width + source_x] * 15U + 127) / 255;
                    size_t sample = row * 4 + column;
                    alpha[sample / 2] |= (uint8_t)(value << (4 * (sample % 2)));
                }
            }
        }
    }
    g_free(rows);
    if (valid) {
        memcpy(blob + 84, "DXT3", 4);
    }
    return valid;
}

/** Encodes one bounded legacy DDS blob, owned by Magick's allocation API. */
static uint8_t *encode_dds_blob(MagickWand *wand, const char *compression, size_t *length)
{
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    *length = 0;
    if (!width || !height || width > UINT32_MAX || height > UINT32_MAX ||
        (uint64_t)width * height > 32ULL * 1024 * 1024 || !dds_fourcc(compression)) {
        return NULL;
    }
    bool bc2 = !strcmp(compression, "dxt3");
    const char *backend = bc2 ? "dxt5" : compression;
    bool valid = MagickSetImageFormat(wand, "DDS") != MagickFalse &&
        image_raster_configure_dds(wand, backend);
    if (valid && strcmp(compression, "dxt1")) {
        valid = MagickSetImageAlphaChannel(wand, ActivateAlphaChannel) != MagickFalse;
    }
    uint8_t *blob = valid ? MagickGetImageBlob(wand, length) : NULL;
    valid = blob && verify_dds(blob, *length, (uint32_t)width, (uint32_t)height, backend);
    if (valid && bc2) {
        // ImageMagick can select DXT5 when asked for DXT3. Their four-color
        // blocks are identical; generate BC2's explicit alpha ourselves.
        valid = convert_bc2_alpha(wand, blob, width, height);
    }
    if (!valid || !verify_dds(blob, *length, (uint32_t)width, (uint32_t)height, compression)) {
        if (blob) {
            MagickRelinquishMemory(blob);
        }
        *length = 0;
        return NULL;
    }
    return blob;
}

/** Writes a single BC2 still with validated four-bit alpha and exact block framing. */
bool image_raster_write_dds_bc2(MagickWand *wand, const char *path)
{
    size_t length;
    uint8_t *blob = encode_dds_blob(wand, "dxt3", &length);
    if (!blob) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    bool valid = file && fwrite(blob, 1, length, file) == length;
    if (file && fclose(file)) {
        valid = false;
    }
    MagickRelinquishMemory(blob);
    if (!valid) {
        remove(path);
    }
    return valid;
}

/** Streams validated BC payload bytes into an existing DDS or KTX level. */
bool image_raster_write_dds_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format)
{
    const char *compression = (!strcmp(format, "dds-bc1") || !strcmp(format, "ktx-bc1") ||
        !strcmp(format, "ktx2-bc1")) ?
        "dxt1" : (!strcmp(format, "dds-bc2") || !strcmp(format, "ktx-bc2") ||
        !strcmp(format, "ktx2-bc2")) ? "dxt3" :
        (!strcmp(format, "dds-bc3") || !strcmp(format, "ktx-bc3") ||
        !strcmp(format, "ktx2-bc3")) ? "dxt5" : NULL;
    if (!file || !rgba || !compression || !width || !height ||
        (uint64_t)width * height > 32ULL * 1024 * 1024 || !IsMagickWandInstantiated()) {
        return false;
    }
    bool opaque = !strcmp(compression, "dxt1");
    if (opaque) {
        for (size_t index = 0; index < (size_t)width * height; index++) {
            if (rgba[4 * index + 3] != 255) {
                return false;
            }
        }
    }
    MagickWand *wand = NewMagickWand();
    bool valid = wand && MagickConstituteImage(wand, width, height, "RGBA", CharPixel, rgba) &&
        MagickSetImageColorspace(wand, sRGBColorspace) && MagickSetImageDepth(wand, 8);
    if (valid && opaque) {
        valid = MagickSetImageType(wand, TrueColorType) != MagickFalse;
    }
    size_t length = 0;
    uint8_t *blob = valid ? encode_dds_blob(wand, compression, &length) : NULL;
    valid = blob && fwrite(blob + 128, 1, length - 128, file) == length - 128;
    if (blob) {
        MagickRelinquishMemory(blob);
    }
    if (wand) {
        DestroyMagickWand(wand);
    }
    return valid;
}

/** Writes a little-endian field into a DIB or icon directory. */
static void write_le(unsigned char *bytes, uint32_t value, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[index] = (unsigned char)(value >> (8 * index));
    }
}

/** Writes a 32-bit bottom-up DIB icon with an aligned one-bit AND mask. */
bool image_raster_write_ico_dib(MagickWand *wand, const char *path)
{
    size_t width = MagickGetImageWidth(wand), height = MagickGetImageHeight(wand);
    if (!width || !height || width > 256 || height > 256) {
        return false;
    }
    size_t mask_stride = ((width + 31) / 32) * 4;
    uint32_t payload = (uint32_t)(40 + (width * 4 + mask_stride) * height);
    unsigned char header[62] = {0}, row[256 * 4], mask[32];
    header[2] = 1;
    header[4] = 1;
    header[6] = (unsigned char)width;
    header[7] = (unsigned char)height;
    write_le(header + 10, 1, 2);
    write_le(header + 12, 32, 2);
    write_le(header + 14, payload, 4);
    write_le(header + 18, 22, 4);
    write_le(header + 22, 40, 4);
    write_le(header + 26, (uint32_t)width, 4);
    write_le(header + 30, (uint32_t)(height * 2), 4);
    write_le(header + 34, 1, 2);
    write_le(header + 36, 32, 2);
    write_le(header + 42, payload - 40, 4);
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool success = fwrite(header, 1, sizeof(header), file) == sizeof(header);
    for (size_t y = height; success && y > 0; y--) {
        success = MagickExportImagePixels(wand, 0, (ssize_t)(y - 1), width, 1,
            "BGRA", CharPixel, row) != MagickFalse &&
            fwrite(row, 4, width, file) == width;
    }
    for (size_t y = height; success && y > 0; y--) {
        memset(mask, 0, sizeof(mask));
        success = MagickExportImagePixels(wand, 0, (ssize_t)(y - 1), width, 1,
            "BGRA", CharPixel, row) != MagickFalse;
        for (size_t x = 0; success && x < width; x++) {
            if (!row[4 * x + 3]) {
                mask[x / 8] |= (unsigned char)(0x80U >> (x % 8));
            }
        }
        success = success && fwrite(mask, 1, mask_stride, file) == mask_stride;
    }
    if (fclose(file)) {
        success = false;
    }
    if (!success) {
        remove(path);
    }
    return success;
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

/** Writes a lossless indexed BMP or DIB icon with an exact palette and binary icon alpha. */
static bool write_indexed(MagickWand *wand, const char *path, unsigned depth, bool icon,
                          bool rle)
{
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    if ((depth != 1 && depth != 4 && depth != 8) || (rle && (icon || depth == 1)) ||
        !width || !height ||
        width > 1000000 || height > 1000000 || (icon && (width > 256 || height > 256)) ||
        (uint64_t)width * height > 32ULL * 1024 * 1024) {
        return false;
    }
    IndexedPalette palette = {.limit = 1U << depth};
    size_t stride = ((width * depth + 31) / 32) * 4;
    size_t mask_stride = ((width + 31) / 32) * 4;
    uint8_t *samples = g_try_malloc(width * 4);
    uint8_t *row = g_try_malloc0_n(rle ? width : stride, 1);
    uint8_t *mask = icon ? g_try_malloc0_n(mask_stride, 1) : NULL;
    bool valid = samples && row && (!icon || mask);
    for (size_t y = 0; valid && y < height; y++) {
        valid = MagickExportImagePixels(wand, 0, (ssize_t)y, width, 1,
                                        "RGBA", CharPixel, samples) != MagickFalse;
        for (size_t x = 0; valid && x < width; x++) {
            const uint8_t *pixel = samples + x * 4;
            valid = (pixel[3] == 255 || (icon && pixel[3] == 0)) &&
                palette_index(&palette, pixel, true) >= 0;
        }
    }
    // Validate all samples before opening the destination. A full palette keeps
    // the file layout unambiguous for older bitmap and icon readers.
    FILE *file = valid ? fopen(path, "wb") : NULL;
    valid = file != NULL;
    if (valid) {
        uint8_t header[40] = {0};
        uint8_t prefix[22] = {0};
        uint32_t bitmap_size = (uint32_t)(stride * height);
        uint32_t palette_size = palette.limit * 4;
        uint32_t payload = 40 + palette_size + bitmap_size +
            (icon ? (uint32_t)(mask_stride * height) : 0);
        if (icon) {
            prefix[2] = 1;
            prefix[4] = 1;
            prefix[6] = (uint8_t)width;
            prefix[7] = (uint8_t)height;
            prefix[8] = (uint8_t)palette.limit;
            write_le(prefix + 10, 1, 2);
            write_le(prefix + 12, depth, 2);
            write_le(prefix + 14, payload, 4);
            write_le(prefix + 18, sizeof(prefix), 4);
        } else {
            prefix[0] = 'B';
            prefix[1] = 'M';
            write_le(prefix + 2, payload + 14, 4);
            write_le(prefix + 10, 14 + 40 + palette_size, 4);
        }
        write_le(header, sizeof(header), 4);
        write_le(header + 4, (uint32_t)width, 4);
        write_le(header + 8, (uint32_t)(height * (icon ? 2 : 1)), 4);
        write_le(header + 12, 1, 2);
        write_le(header + 14, depth, 2);
        write_le(header + 16, rle ? (depth == 4 ? 2 : 1) : 0, 4);
        write_le(header + 20, rle ? 0 : bitmap_size, 4);
        write_le(header + 32, palette.limit, 4);
        size_t prefix_size = icon ? sizeof(prefix) : 14;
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
    for (size_t y = height; icon && valid && y > 0; y--) {
        memset(mask, 0, mask_stride);
        valid = MagickExportImagePixels(wand, 0, (ssize_t)(y - 1), width, 1,
                                        "RGBA", CharPixel, samples) != MagickFalse;
        for (size_t x = 0; valid && x < width; x++) {
            if (!samples[x * 4 + 3]) {
                mask[x / 8] |= (uint8_t)(0x80U >> (x % 8));
            }
        }
        valid = valid && fwrite(mask, 1, mask_stride, file) == mask_stride;
    }
    g_free(samples);
    g_free(row);
    g_free(mask);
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
bool image_raster_write_indexed(MagickWand *wand, const char *path, unsigned depth, bool icon)
{
    return write_indexed(wand, path, depth, icon, false);
}

/** Writes an opaque exact-palette BMP with lossless RLE4 or RLE8 compression. */
bool image_raster_write_bmp_rle(MagickWand *wand, const char *path, unsigned depth)
{
    return write_indexed(wand, path, depth, false, true);
}
