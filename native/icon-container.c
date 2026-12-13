#include "binary-fields.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "icon-container.h"
#include "icon-jpeg2000.h"
#include "icon-legacy.h"

#define ICON_ENTRY_LIMIT 256
#define ICON_BYTE_LIMIT (64U * 1024 * 1024)
#define ICON_PIXEL_LIMIT (32ULL * 1024 * 1024)

/** Resolves the physical square dimensions of supported modern ICNS element types. */
static unsigned icon_size(const unsigned char *type)
{
    static const struct {
        const char *type;
        unsigned size;
    } entries[] = {
        {"icp4", 16}, {"icp5", 32}, {"icp6", 64}, {"ic07", 128}, {"ic08", 256},
        {"ic09", 512}, {"ic10", 1024}, {"ic11", 32}, {"ic12", 64}, {"ic13", 256},
        {"ic14", 512},
    };
    for (unsigned index = 0; index < sizeof(entries) / sizeof(entries[0]); index++) {
        if (!memcmp(type, entries[index].type, 4)) {
            return entries[index].size;
        }
    }
    return 0;
}

/** Maps a legacy RGB element or its separate 8-bit mask to a supported size. */
static unsigned legacy_size(const unsigned char *type, bool mask)
{
    static const char *const color_types[] = {"is32", "il32", "ih32", "it32"};
    static const char *const mask_types[] = {"s8mk", "l8mk", "h8mk", "t8mk"};
    static const unsigned sizes[] = {16, 32, 48, 128};
    for (unsigned index = 0; index < 4; index++) {
        if (!memcmp(type, mask ? mask_types[index] : color_types[index], 4)) {
            return sizes[index];
        }
    }
    return 0;
}

/** Resolves a classic packed palette icon's geometry and sample depth. */
static unsigned indexed_size(const unsigned char *type, unsigned *height, unsigned *depth)
{
    if (type[0] != 'i' || type[1] != 'c' || (type[3] != '4' && type[3] != '8')) {
        return 0;
    }
    unsigned width;
    switch (type[2]) {
    case 'm':
        width = 16;
        break;
    case 's':
        width = 16;
        break;
    case 'l':
        width = 32;
        break;
    case 'h':
        width = 48;
        break;
    default:
        return 0;
    }
    *height = type[2] == 'm' ? 12 : width;
    *depth = type[3] == '4' ? 4 : 8;
    return width;
}

/** Resolves a legacy one-bit image and mask element. */
static unsigned monochrome_size(const unsigned char *type, bool *has_mask,
                                unsigned *height)
{
    *has_mask = true;
    if (!memcmp(type, "icm#", 4)) {
        *height = 12;
        return 16;
    }
    if (!memcmp(type, "ics#", 4)) {
        *height = 16;
        return 16;
    }
    if (!memcmp(type, "ICN#", 4)) {
        *height = 32;
        return 32;
    }
    if (!memcmp(type, "ich#", 4)) {
        *height = 48;
        return 48;
    }
    if (!memcmp(type, "ICON", 4)) {
        *has_mask = false;
        *height = 32;
        return 32;
    }
    return 0;
}

/** Expands a packed black/white icon and optional one-bit mask to straight RGBA. */
static bool read_monochrome(MagickWand *wand, unsigned width, unsigned height,
                            const unsigned char *data, bool has_mask)
{
    size_t pixels = (size_t)width * height;
    unsigned char rgba[48 * 48 * 4];
    for (size_t index = 0; index < pixels; index++) {
        unsigned bit = 0x80U >> (index % 8);
        unsigned char value = data[index / 8] & bit ? 0 : 255;
        memset(rgba + 4 * index, value, 3);
        rgba[4 * index + 3] = !has_mask || (data[pixels / 8 + index / 8] & bit) ? 255 : 0;
    }
    return MagickConstituteImage(wand, width, height, "RGBA", CharPixel, rgba) != MagickFalse &&
        MagickSetImageColorspace(wand, sRGBColorspace) != MagickFalse &&
        MagickSetImageDepth(wand, 8) != MagickFalse;
}

/** Loads the selected legacy icon and optional mask after directory validation. */
static bool read_legacy(MagickWand *wand, FILE *file, unsigned width, unsigned height,
                        const unsigned char *data, size_t length, unsigned indexed_depth,
                        uint32_t mask_offset, bool packed_mask)
{
    size_t pixels = (size_t)width * height;
    unsigned char *rgba = g_try_malloc(pixels * 4);
    unsigned char *mask = mask_offset ? g_try_malloc(pixels) : NULL;
    size_t mask_length = packed_mask ? pixels / 8 : pixels;
    bool success = rgba && (!mask_offset || (mask && !fseek(file, mask_offset, SEEK_SET) &&
        fread(mask, 1, mask_length, file) == mask_length));
    if (success && mask && packed_mask) {
        // Expand in reverse order so the packed input is not overwritten prematurely.
        for (size_t index = pixels; index > 0; index--) {
            size_t pixel = index - 1;
            mask[pixel] = mask[pixel / 8] & (0x80U >> (pixel % 8)) ? 255 : 0;
        }
    }
    success = success &&
        (indexed_depth ? image_icon_indexed_decode(data, length, width, height, indexed_depth,
            mask, mask ? pixels : 0, rgba) :
            image_icon_legacy_decode(data, length, width, mask, mask ? pixels : 0, rgba)) &&
        MagickConstituteImage(wand, width, height, "RGBA", CharPixel, rgba) != MagickFalse &&
        MagickSetImageColorspace(wand, sRGBColorspace) != MagickFalse &&
        MagickSetImageDepth(wand, 8) != MagickFalse;
    g_free(mask);
    g_free(rgba);
    return success;
}

/** Checks the ICNS directory and decodes the selected bounded image representation. */
bool image_icon_read(MagickWand *wand, const char *path, int page, size_t *pages)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    unsigned char header[8], png[24];
    bool success = false;
    uint32_t length, offset = 8, selected_offset = 0, selected_length = 0;
    unsigned selected_size = 0, selected_height = 0, selected_depth = 0;
    bool selected_legacy = false, selected_mono = false, selected_mask = false;
    bool selected_jp2 = false;
    uint32_t mask_offsets[129] = {0}, packed_mask_offsets[49] = {0};
    uint32_t mini_mask_offset = 0;
    unsigned entries = 0;
    uint64_t pixels = 0;
    *pages = 0;
    if (page < 0 || fread(header, 1, 8, file) != 8 || memcmp(header, "icns", 4)) {
        goto done;
    }
    length = image_read_be32(header + 4);
    if (length < 8 || length > ICON_BYTE_LIMIT || fseek(file, 0, SEEK_END) ||
        ftell(file) != (long)length) {
        goto done;
    }
    while (offset < length) {
        if (++entries > ICON_ENTRY_LIMIT || length - offset < 8 ||
            fseek(file, offset, SEEK_SET) || fread(header, 1, 8, file) != 8) {
            goto done;
        }
        uint32_t chunk = image_read_be32(header + 4);
        unsigned size = icon_size(header);
        if (chunk < 8 || chunk > length - offset) {
            goto done;
        }
        unsigned legacy = legacy_size(header, false);
        unsigned mask_size = legacy_size(header, true);
        bool has_mask;
        unsigned mono_height = 0, indexed_height = 0, indexed_depth = 0;
        unsigned mono = monochrome_size(header, &has_mask, &mono_height);
        unsigned indexed = indexed_size(header, &indexed_height, &indexed_depth);
        if (mask_size) {
            if (chunk - 8 != mask_size * mask_size || mask_offsets[mask_size]) {
                goto done;
            }
            mask_offsets[mask_size] = offset + 8;
        } else if (mono) {
            if (chunk - 8 != mono * mono_height / 8 * (has_mask ? 2 : 1) ||
                (pixels += (uint64_t)mono * mono_height) > ICON_PIXEL_LIMIT) {
                goto done;
            }
            if (has_mask) {
                uint32_t *mask = mono_height == 12 ? &mini_mask_offset :
                    &packed_mask_offsets[mono];
                if (*mask) {
                    goto done;
                }
                *mask = offset + 8 + mono * mono_height / 8;
            }
            if (*pages == (size_t)page) {
                selected_offset = offset + 8;
                selected_length = chunk - 8;
                selected_size = mono;
                selected_height = mono_height;
                selected_mono = true;
                selected_mask = has_mask;
            }
            (*pages)++;
        } else if (indexed) {
            if (chunk - 8 != indexed * indexed_height * indexed_depth / 8 ||
                (pixels += (uint64_t)indexed * indexed_height) > ICON_PIXEL_LIMIT) {
                goto done;
            }
            if (*pages == (size_t)page) {
                selected_offset = offset + 8;
                selected_length = chunk - 8;
                selected_size = indexed;
                selected_height = indexed_height;
                selected_depth = indexed_depth;
                selected_legacy = true;
            }
            (*pages)++;
        } else if (legacy) {
            // Bound legacy payloads before allocation, including the RLE prefix.
            if (chunk == 8 || chunk - 8 > 4 * legacy * legacy + 4 ||
                (pixels += (uint64_t)legacy * legacy) > ICON_PIXEL_LIMIT) {
                goto done;
            }
            if (*pages == (size_t)page) {
                selected_offset = offset + 8;
                selected_length = chunk - 8;
                selected_size = legacy;
                selected_height = legacy;
                selected_legacy = true;
            }
            (*pages)++;
        } else if (size) {
            // PNG and JPEG 2000 share modern ICNS element identifiers.
            if (chunk >= 32 && fread(png, 1, sizeof(png), file) == sizeof(png)) {
                bool png_entry = !memcmp(png, "\x89PNG\r\n\x1a\n", 8);
                bool jp2_entry = image_icon_jp2_signature(png, sizeof(png));
                if (png_entry && (image_read_be32(png + 8) != 13 || memcmp(png + 12, "IHDR", 4) ||
                    image_read_be32(png + 16) != size || image_read_be32(png + 20) != size)) {
                    goto done;
                }
                if (jp2_entry) {
                    size_t blob_length = chunk - 8;
                    uint8_t *data = g_try_malloc(blob_length);
                    bool valid = data && !fseek(file, offset + 8, SEEK_SET) &&
                        fread(data, 1, blob_length, file) == blob_length &&
                        image_icon_jp2_probe(data, blob_length, size);
                    g_free(data);
                    if (!valid) {
                        goto done;
                    }
                }
                if (png_entry || jp2_entry) {
                    if ((pixels += (uint64_t)size * size) > ICON_PIXEL_LIMIT) {
                        goto done;
                    }
                    if (*pages == (size_t)page) {
                        selected_offset = offset + 8;
                        selected_length = chunk - 8;
                        selected_size = size;
                        selected_jp2 = jp2_entry;
                    }
                    (*pages)++;
                }
            }
        }
        offset += chunk;
    }
    if (!selected_length || fseek(file, selected_offset, SEEK_SET)) {
        goto done;
    }
    unsigned char *blob = g_try_malloc(selected_length);
    if (!blob) {
        goto done;
    }
    if (fread(blob, 1, selected_length, file) != selected_length) {
        g_free(blob);
        goto done;
    }
    if (selected_mono) {
        success = read_monochrome(wand, selected_size, selected_height, blob, selected_mask);
    } else if (selected_legacy) {
        uint32_t mask_offset = selected_height == 12 ? 0 : mask_offsets[selected_size];
        uint32_t binary_offset = selected_height == 12 ? mini_mask_offset :
            selected_size <= 48 ? packed_mask_offsets[selected_size] : 0;
        bool packed_mask = !mask_offset && binary_offset;
        success = read_legacy(wand, file, selected_size, selected_height, blob, selected_length,
                              selected_depth, packed_mask ? binary_offset : mask_offset,
                              packed_mask);
    } else if (selected_jp2) {
        success = image_icon_jp2_decode(wand, blob, selected_length, selected_size);
    } else if (MagickSetFormat(wand, "PNG") != MagickFalse &&
        MagickReadImageBlob(wand, blob, selected_length) != MagickFalse &&
        MagickGetNumberImages(wand) == 1 && MagickGetImageWidth(wand) == selected_size &&
        MagickGetImageHeight(wand) == selected_size) {
        success = true;
    }
    g_free(blob);
done:
    fclose(file);
    return success;
}

/** Writes a 48-pixel legacy xRGB icon and its separate 8-bit transparency mask. */
static bool write_legacy_48(MagickWand *wand, const char *path)
{
    enum { ICON_SIZE = 48, PIXELS = ICON_SIZE * ICON_SIZE };
    unsigned char rgba[PIXELS * 4], rgb[PIXELS * 4], mask[PIXELS];
    if (MagickExportImagePixels(wand, 0, 0, ICON_SIZE, ICON_SIZE, "RGBA", CharPixel,
                                rgba) == MagickFalse) {
        return false;
    }
    for (size_t index = 0; index < PIXELS; index++) {
        rgb[4 * index] = 0;
        memcpy(rgb + 4 * index + 1, rgba + 4 * index, 3);
        mask[index] = rgba[4 * index + 3];
    }
    unsigned char header[16] = {'i', 'c', 'n', 's'};
    unsigned char mask_header[8] = {'h', '8', 'm', 'k'};
    image_write_be32(header + 4, sizeof(header) + sizeof(rgb) + sizeof(mask_header) + sizeof(mask));
    memcpy(header + 8, "ih32", 4);
    image_write_be32(header + 12, sizeof(rgb) + 8);
    image_write_be32(mask_header + 4, sizeof(mask_header) + sizeof(mask));
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool success = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
        fwrite(rgb, 1, sizeof(rgb), file) == sizeof(rgb) &&
        fwrite(mask_header, 1, sizeof(mask_header), file) == sizeof(mask_header) &&
        fwrite(mask, 1, sizeof(mask), file) == sizeof(mask);
    if (fclose(file)) {
        success = false;
    }
    if (!success) {
        remove(path);
    }
    return success;
}

/** Maps the standard square sizes to their default modern ICNS element identifiers. */
static const char *modern_type(size_t width)
{
    switch (width) {
        case 16: return "icp4";
        case 32: return "icp5";
        case 64: return "icp6";
        case 128: return "ic07";
        case 256: return "ic08";
        case 512: return "ic09";
        case 1024: return "ic10";
        default: return NULL;
    }
}

/** Writes one bounded modern element with an exact enclosing directory length. */
static bool write_modern_icon(const char *path, const char *type, const uint8_t *blob, size_t size)
{
    if (!blob || size < 24 || size > ICON_BYTE_LIMIT - 16) {
        return false;
    }
    unsigned char header[16] = {'i', 'c', 'n', 's'};
    image_write_be32(header + 4, (uint32_t)size + 16);
    memcpy(header + 8, type, 4);
    image_write_be32(header + 12, (uint32_t)size + 8);
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool success = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
        fwrite(blob, 1, size, file) == size;
    if (fclose(file)) {
        success = false;
    }
    if (!success) {
        remove(path);
    }
    return success;
}

/** Encodes a single standard-size icon as a length-delimited PNG element. */
bool image_icon_write(MagickWand *wand, const char *path)
{
    size_t width = MagickGetImageWidth(wand);
    if (width != MagickGetImageHeight(wand)) {
        return false;
    }
    if (width == 48) {
        return write_legacy_48(wand, path);
    }
    const char *type = modern_type(width);
    if (!type || MagickSetImageFormat(wand, "PNG32") == MagickFalse) {
        return false;
    }
    size_t size = 0;
    unsigned char *blob = MagickGetImageBlob(wand, &size);
    bool success = write_modern_icon(path, type, blob, size);
    if (blob) {
        MagickRelinquishMemory(blob);
    }
    return success;
}
