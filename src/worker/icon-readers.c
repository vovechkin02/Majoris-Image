#include "decode-private.h"

#include <stdlib.h>
#include <string.h>

/** Reads an unsigned little-endian icon field. */
static uint32_t
icon_le(const uint8_t *data, unsigned int length)
{
    uint32_t value = 0;
    for (unsigned int i = 0; i < length; i++) {
        value |= (uint32_t)data[i] << (i * 8);
    }
    return value;
}

/** Reads a four-byte big-endian ICNS field. */
static uint32_t
icon_be(const uint8_t *data)
{
    return (uint32_t)data[0] << 24 | (uint32_t)data[1] << 16 |
        (uint32_t)data[2] << 8 | data[3];
}

/** Writes a four-byte little-endian synthetic BMP header field. */
static void
icon_write(uint8_t *data, uint32_t value)
{
    for (unsigned int i = 0; i < 4; i++) {
        data[i] = (uint8_t)(value >> (i * 8));
    }
}

/** Identifies an embedded PNG without selecting a decoder by filename. */
static int
icon_png(const uint8_t *data, size_t size)
{
    return size >= 8 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8);
}

/** Identifies a JP2 container used in modern ICNS resources. */
static int
icon_jp2(const uint8_t *data, size_t size)
{
    return size >= 12 && !memcmp(data, "\0\0\0\x0cjP  \r\n\x87\n", 12);
}

/** Decodes an ICO DIB using the shared BMP reader and its trailing AND transparency mask. */
static int
icon_dib(const uint8_t *data, size_t size, uint32_t width, uint32_t height, Image *image)
{
    if (size < 12) {
        return STATUS_INVALID;
    }
    uint32_t header = icon_le(data, 4);
    if (header != 12 && header != 40 && header != 52 && header != 56 &&
        header != 108 && header != 124) {
        return STATUS_UNSUPPORTED;
    }
    if (header > size) {
        return STATUS_INVALID;
    }
    unsigned int field = header == 12 ? 2 : 4;
    uint32_t dib_width = icon_le(data + 4, field);
    uint32_t dib_height = icon_le(data + 4 + field, field);
    unsigned int bits = icon_le(data + (header == 12 ? 10 : 14), 2);
    uint32_t compression = header == 12 ? 0 : icon_le(data + 16, 4);
    if (dib_width != width || dib_height != height * 2 ||
        icon_le(data + (header == 12 ? 8 : 12), 2) != 1) {
        return STATUS_INVALID;
    }
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        return STATUS_UNSUPPORTED;
    }
    if (compression != 0 && !((compression == 3 || compression == 6) && bits >= 16)) {
        return STATUS_UNSUPPORTED;
    }
    // An embedded DIB with a linked or embedded profile is not safely relocatable.
    if (header >= 108 && icon_le(data + 56, 4) != 0x73524742U &&
        icon_le(data + 56, 4) != 0x57696e20U) {
        return STATUS_UNSUPPORTED;
    }
    size_t offset = header;
    if (header == 40 && (compression == 3 || compression == 6)) {
        offset += compression == 6 ? 16 : 12;
    }
    if (bits <= 8) {
        uint32_t palette = header == 12 ? 0 : icon_le(data + 32, 4);
        if (!palette) {
            palette = 1U << bits;
        }
        if (palette > (1U << bits)) {
            return STATUS_INVALID;
        }
        offset += palette * (header == 12 ? 3 : 4);
    }
    size_t stride = (((size_t)width * bits + 31) / 32) * 4;
    size_t xor_size = stride * height;
    size_t mask_stride = ((width + 31) / 32) * 4;
    size_t mask_size = mask_stride * height;
    if (offset > size || xor_size > size - offset) {
        return STATUS_INVALID;
    }
    size_t end = offset + xor_size;
    int has_mask = size - end == mask_size;
    if (!has_mask && (bits != 32 || size != end)) {
        return STATUS_INVALID;
    }
    uint8_t *bmp = calloc(1, 14 + end);
    if (!bmp) {
        return STATUS_LIMIT;
    }
    memcpy(bmp, "BM", 2);
    icon_write(bmp + 2, (uint32_t)(14 + end));
    icon_write(bmp + 10, (uint32_t)(14 + offset));
    memcpy(bmp + 14, data, end);
    if (header == 12) {
        bmp[20] = (uint8_t)height;
        bmp[21] = (uint8_t)(height >> 8);
    } else {
        icon_write(bmp + 22, height);
        icon_write(bmp + 34, (uint32_t)xor_size);
    }
    int status = decode_bmp(bmp, 14 + end, image);
    free(bmp);
    if (status) {
        return status;
    }
    int byte_alpha = bits == 32 && compression == 0;
    int explicit_alpha = image->alpha;
    if (byte_alpha) {
        for (uint32_t y = 0; y < height; y++) {
            for (uint32_t x = 0; x < width; x++) {
                if (data[offset + (size_t)y * stride + x * 4 + 3]) {
                    explicit_alpha = 1;
                }
            }
        }
    }
    image->alpha = explicit_alpha || has_mask;
    for (uint32_t y = 0; y < height; y++) {
        uint32_t row = height - 1 - y;
        for (uint32_t x = 0; x < width; x++) {
            size_t index = ((size_t)y * width + x) * 4 + 3;
            int masked = has_mask && (data[end + (size_t)row * mask_stride + x / 8] &
                (0x80U >> (x % 8)));
            if (image->storage_depth == 8) {
                if (byte_alpha) {
                    image->pixels[index] = explicit_alpha ?
                        data[offset + (size_t)row * stride + x * 4 + 3] : 255;
                }
                if (masked && !explicit_alpha) {
                    image->pixels[index] = 0;
                }
            } else if (masked && !explicit_alpha) {
                ((uint16_t *)image->pixels)[index] = 0;
            }
        }
    }
    return 0;
}

/** Selects the largest qualified ICO representation, preferring PNG at equal size. */
int
decode_ico(const uint8_t *data, size_t size, Image *image)
{
    if (size < 6 || icon_le(data, 2) || icon_le(data + 2, 2) != 1) {
        return STATUS_INVALID;
    }
    unsigned int count = icon_le(data + 4, 2);
    if (!count || count > 1024 || size < 6 + count * 16U) {
        return STATUS_INVALID;
    }
    const uint8_t *best = NULL;
    unsigned int best_score = 0, best_index = 0;
    for (unsigned int i = 0; i < count; i++) {
        const uint8_t *entry = data + 6 + i * 16;
        uint32_t length = icon_le(entry + 8, 4), offset = icon_le(entry + 12, 4);
        if (!length || offset < 6 + count * 16U || offset > size || length > size - offset || entry[3]) {
            return STATUS_INVALID;
        }
        unsigned int width = entry[0] ? entry[0] : 256, height = entry[1] ? entry[1] : 256;
        unsigned int score = width * height * 64 + (icon_png(data + offset, length) ? 63 :
            (icon_le(entry + 6, 2) > 32 ? 0 : icon_le(entry + 6, 2)));
        if (score > best_score) {
            best_score = score;
            best_index = i;
        }
    }
    int selection = select_image(image, count, best_index);
    if (selection) {
        return selection;
    }
    best = data + 6 + image->selected * 16;
    uint32_t width = best[0] ? best[0] : 256, height = best[1] ? best[1] : 256;
    uint32_t length = icon_le(best + 8, 4), offset = icon_le(best + 12, 4);
    int status = icon_png(data + offset, length) ? decode_png(data + offset, length, image) :
        icon_dib(data + offset, length, width, height, image);
    if (!status && (image->width != width || image->height != height)) {
        return STATUS_INVALID;
    }
    return status;
}

/** Returns the physical resolution of a qualified modern or classic ICNS element. */
static unsigned int
icns_resolution(const uint8_t *type, int *classic)
{
    static const struct {char code[5]; unsigned int size;} modern[] = {
        {"icp4",16}, {"icp5",32}, {"icp6",64}, {"ic07",128}, {"ic08",256},
        {"ic09",512}, {"ic10",1024}, {"ic11",32}, {"ic12",64}, {"ic13",256},
        {"ic14",512}};
    *classic = 0;
    if (!memcmp(type, "ic04", 4)) {
        return 16;
    }
    if (!memcmp(type, "ic05", 4)) {
        return 32;
    }
    for (unsigned int i = 0; i < sizeof modern / sizeof modern[0]; i++) {
        if (!memcmp(type, modern[i].code, 4)) {
            return modern[i].size;
        }
    }
    *classic = 1;
    if (!memcmp(type, "is32", 4)) {
        return 16;
    }
    if (!memcmp(type, "il32", 4)) {
        return 32;
    }
    if (!memcmp(type, "ih32", 4)) {
        return 48;
    }
    if (!memcmp(type, "it32", 4)) {
        return 128;
    }
    return 0;
}

/** Identifies classic indexed resources and the matching one-bit image/mask type. */
static unsigned int
icns_indexed_layout(const uint8_t *type, unsigned int *width, unsigned int *height,
                    const char **mask_type)
{
    static const struct {
        /** Monochrome image and mask resource identifier. */
        char mono[5];
        /** Four-bit indexed resource identifier. */
        char four[5];
        /** Eight-bit indexed resource identifier. */
        char eight[5];
        /** Physical image width. */
        unsigned int width;
        /** Physical image height. */
        unsigned int height;
    } layouts[] = {
        {"icm#", "icm4", "icm8", 16, 12}, {"ics#", "ics4", "ics8", 16, 16},
        {"ICN#", "icl4", "icl8", 32, 32}, {"ich#", "ich4", "ich8", 48, 48}
    };
    for (unsigned int i = 0; i < sizeof layouts / sizeof layouts[0]; i++) {
        unsigned int bits = 0;
        if (!memcmp(type, layouts[i].mono, 4)) {
            bits = 1;
        } else if (!memcmp(type, layouts[i].four, 4)) {
            bits = 4;
        } else if (!memcmp(type, layouts[i].eight, 4)) {
            bits = 8;
        } else if (!memcmp(type, "ICON", 4) && layouts[i].width == 32) {
            bits = 1;
        }
        if (bits) {
            *width = layouts[i].width;
            *height = layouts[i].height;
            *mask_type = layouts[i].mono;
            return bits;
        }
    }
    return 0;
}

/** Resolves the fixed Macintosh indexed color tables without allocating a palette. */
static void
icns_palette(unsigned int bits, unsigned int index, uint8_t *pixel)
{
    // Classic system CLUT: the sixteen-color table and the 215 nonblack cube
    // colors followed by four ten-step ramps and black in the 256-color table.
    static const uint32_t colors[] = {
        0xffffff, 0xfcf305, 0xff6402, 0xdd0806, 0xf20884, 0x4600a5,
        0x0000d4, 0x02abea, 0x1fb714, 0x006411, 0x562c05, 0x90713a,
        0xc0c0c0, 0x808080, 0x404040, 0x000000
    };
    static const uint8_t ramp[] = {238, 221, 187, 170, 136, 119, 85, 68, 34, 17};
    if (bits == 1) {
        pixel[0] = pixel[1] = pixel[2] = index ? 0 : 255;
    } else if (bits == 4) {
        uint32_t rgb = colors[index];
        pixel[0] = (uint8_t)(rgb >> 16);
        pixel[1] = (uint8_t)(rgb >> 8);
        pixel[2] = (uint8_t)rgb;
    } else if (index < 215) {
        pixel[0] = 255 - (index / 36) * 51;
        pixel[1] = 255 - (index / 6 % 6) * 51;
        pixel[2] = 255 - (index % 6) * 51;
    } else {
        pixel[0] = pixel[1] = pixel[2] = 0;
        if (index < 255) {
            unsigned int channel = (index - 215) / 10;
            uint8_t value = ramp[(index - 215) % 10];
            if (channel == 3) {
                pixel[0] = pixel[1] = pixel[2] = value;
            } else {
                pixel[channel] = value;
            }
        }
    }
}

/** Finds a unique, correctly sized companion resource in an already validated container. */
static int
icns_mask(const uint8_t *data, size_t size, const char *type, size_t length,
          const uint8_t **mask)
{
    *mask = NULL;
    for (size_t offset = 8; offset < size; offset += icon_be(data + offset + 4)) {
        if (!memcmp(data + offset, type, 4)) {
            if (*mask || icon_be(data + offset + 4) != 8 + length) {
                return STATUS_INVALID;
            }
            *mask = data + offset + 8;
        }
    }
    return 0;
}

/** Expands an indexed ICNS resource with its optional separate monochrome mask. */
static int
icns_indexed(const uint8_t *element, size_t length, unsigned int width,
             unsigned int height, unsigned int bits, const uint8_t *mask, Image *image)
{
    size_t count = (size_t)width * height;
    size_t plane = count / 8;
    int combined = bits == 1 && memcmp(element, "ICON", 4);
    if (length != count * bits / 8 + (combined ? plane : 0)) {
        return STATUS_INVALID;
    }
    const uint8_t *pixels = element + 8;
    if (combined) {
        mask = pixels + plane;
    }
    int status = allocate_image(image, width, height, bits == 1 ? 1 : 8, 8, mask != NULL);
    if (status) {
        return status;
    }
    for (size_t i = 0; i < count; i++) {
        unsigned int shift = 8 - bits - (i * bits % 8);
        unsigned int index = (pixels[i * bits / 8] >> shift) & ((1U << bits) - 1);
        uint8_t *pixel = image->pixels + i * 4;
        icns_palette(bits, index, pixel);
        pixel[3] = !mask || (mask[i / 8] & (0x80U >> (i % 8))) ? 255 : 0;
    }
    return 0;
}

/** Expands ICNS per-channel runs into complete RGBA pixels. */
static int
icns_planes(const uint8_t *data, size_t size, Image *image, int argb)
{
    size_t count = (size_t)image->width * image->height;
    size_t offset = 0;
    unsigned int channels = argb ? 4 : 3;
    for (unsigned int c = 0; c < channels; c++) {
        unsigned int channel = argb ? (c + 3) % 4 : c;
        size_t position = 0;
        while (position < count) {
            if (offset >= size) {
                return STATUS_INVALID;
            }
            uint8_t control = data[offset++];
            size_t run = control >= 128 ? control - 125 : control + 1;
            size_t source = control >= 128 ? 1 : run;
            if (run > count - position || source > size - offset) {
                return STATUS_INVALID;
            }
            for (size_t i = 0; i < run; i++) {
                image->pixels[position++ * 4 + channel] = data[offset + (source == 1 ? 0 : i)];
            }
            offset += source;
        }
    }
    return offset == size ? 0 : STATUS_INVALID;
}

/** Decodes classic ICNS RGB planes, with a separate optional eight-bit mask. */
static int
icns_classic(const uint8_t *data, size_t size, unsigned int width, const uint8_t *mask,
             Image *image)
{
    size_t count = (size_t)width * width;
    int status = allocate_image(image, width, width, 8, 8, mask != NULL);
    if (status) {
        return status;
    }
    if (width == 128) {
        if (size < 4 || icon_be(data)) {
            return STATUS_INVALID;
        }
        data += 4;
        size -= 4;
    }
    if (size == count * 3) {
        for (size_t i = 0; i < count; i++) {
            memcpy(image->pixels + i * 4, data + i * 3, 3);
        }
    } else if (size == count * 4) {
        // Older uncompressed resources store a reserved byte before each RGB tuple.
        for (size_t i = 0; i < count; i++) {
            memcpy(image->pixels + i * 4, data + i * 4 + 1, 3);
        }
    } else {
        status = icns_planes(data, size, image, 0);
        if (status) {
            return status;
        }
    }
    for (size_t i = 0; i < count; i++) {
        image->pixels[i * 4 + 3] = mask ? mask[i] : 255;
    }
    return 0;
}

/** Decodes the modern tagged ARGB representation using the same bounded run reader. */
static int
icns_argb(const uint8_t *data, size_t size, unsigned int width, Image *image)
{
    if (size < 4 || memcmp(data, "ARGB", 4)) {
        return STATUS_INVALID;
    }
    int status = allocate_image(image, width, width, 8, 8, 1);
    return status ? status : icns_planes(data + 4, size - 4, image, 1);
}

/** Selects the largest qualified ICNS image, preferring higher color depth at equal size. */
int
decode_icns(const uint8_t *data, size_t size, Image *image)
{
    if (size < 8 || icon_be(data + 4) != size) {
        return STATUS_INVALID;
    }
    const uint8_t *best = NULL;
    unsigned int width = 0, height = 0, best_rank = 0, best_bits = 0;
    uint32_t count = 0, best_index = 0;
    const char *best_mask_type = NULL;
    int best_classic = 0;
    size_t offset = 8;
    while (offset < size) {
        if (size - offset < 8) {
            return STATUS_INVALID;
        }
        const uint8_t *element = data + offset;
        uint32_t length = icon_be(element + 4);
        if (length < 8 || length > size - offset) {
            return STATUS_INVALID;
        }
        int classic;
        unsigned int w = icns_resolution(element, &classic), h = w;
        const char *mask_type = NULL;
        unsigned int bits = icns_indexed_layout(element, &w, &h, &mask_type);
        unsigned int rank = bits;
        if (!bits && w && (classic || icon_png(element + 8, length - 8) ||
            icon_jp2(element + 8, length - 8) || (length >= 12 &&
            (!memcmp(element, "ic04", 4) || !memcmp(element, "ic05", 4)) &&
            !memcmp(element + 8, "ARGB", 4)))) {
            rank = classic ? 24 : 32;
        }
        if (rank && ((image->requested == DEFAULT_IMAGE && (w * h > width * height ||
            (w * h == width * height && rank > best_rank))) || image->requested == count)) {
            best = element;
            best_index = count;
            width = w;
            height = h;
            best_rank = rank;
            best_bits = bits;
            best_classic = classic;
            best_mask_type = mask_type;
        }
        if (rank && ++count > MAX_IMAGES) {
            return STATUS_LIMIT;
        }
        offset += length;
    }
    int status = select_image(image, count, best_index);
    if (!best || status) {
        return count ? STATUS_INVALID : STATUS_UNSUPPORTED;
    }
    size_t length = icon_be(best + 4) - 8;
    if (best_bits) {
        const uint8_t *mask = NULL;
        if (best_bits != 1 || !memcmp(best, "ICON", 4)) {
            size_t plane = (size_t)width * height / 8;
            status = icns_mask(data, size, best_mask_type, plane * 2, &mask);
            if (status) {
                return status;
            }
            if (mask) {
                mask += plane;
            }
        }
        status = icns_indexed(best, length, width, height, best_bits, mask, image);
    } else if (!best_classic) {
        if (icon_png(best + 8, length)) {
            status = decode_png(best + 8, length, image);
        } else if (icon_jp2(best + 8, length)) {
            status = decode_icon_jp2(best + 8, length, image);
        } else {
            status = icns_argb(best + 8, length, width, image);
        }
    } else {
        const char *type = width == 16 ? "s8mk" : width == 32 ? "l8mk" :
            width == 48 ? "h8mk" : "t8mk";
        const uint8_t *mask = NULL;
        status = icns_mask(data, size, type, (size_t)width * height, &mask);
        if (status) {
            return status;
        }
        status = icns_classic(best + 8, length, width, mask, image);
        // Classic RGB may also be accompanied by the older one-bit mask.
        if (!status && !mask && width < 128) {
            const char *mono = width == 16 ? "ics#" : width == 32 ? "ICN#" : "ich#";
            size_t plane = (size_t)width * height / 8;
            status = icns_mask(data, size, mono, plane * 2, &mask);
            if (!status && mask) {
                image->alpha = 1;
                for (size_t i = 0; i < (size_t)width * height; i++) {
                    image->pixels[i * 4 + 3] =
                        mask[plane + i / 8] & (0x80U >> (i % 8)) ? 255 : 0;
                }
            }
        }
    }
    if (!status && (image->width != width || image->height != height)) {
        return STATUS_INVALID;
    }
    return status;
}
