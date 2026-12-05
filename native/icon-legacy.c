#include <string.h>

#include "icon-legacy.h"

/** Decodes one bounded ICNS RLE color plane without crossing its pixel or input limit. */
static bool decode_plane(const uint8_t *data, size_t length, size_t *offset,
                         size_t pixels, unsigned channel, uint8_t *rgba)
{
    size_t written = 0;
    while (written < pixels) {
        if (*offset >= length) {
            return false;
        }
        unsigned control = data[(*offset)++];
        size_t count = control < 128 ? control + 1 : control - 125;
        if (count > pixels - written) {
            return false;
        }
        if (control < 128) {
            if (count > length - *offset) {
                return false;
            }
            for (size_t index = 0; index < count; index++) {
                rgba[4 * (written + index) + channel] = data[*offset + index];
            }
            *offset += count;
        } else {
            if (*offset >= length) {
                return false;
            }
            uint8_t value = data[(*offset)++];
            for (size_t index = 0; index < count; index++) {
                rgba[4 * (written + index) + channel] = value;
            }
        }
        written += count;
    }
    return true;
}

/** Decodes raw xRGB or three ICNS RLE planes with independently supplied alpha. */
bool image_icon_legacy_decode(const uint8_t *data, size_t length, unsigned size,
                              const uint8_t *mask, size_t mask_length, uint8_t *rgba)
{
    if (!data || !rgba || (size != 16 && size != 32 && size != 48 && size != 128)) {
        return false;
    }
    size_t pixels = (size_t)size * size;
    if ((mask && mask_length != pixels) || (!mask && mask_length)) {
        return false;
    }
    if (length == pixels * 4) {
        for (size_t index = 0; index < pixels; index++) {
            memcpy(rgba + index * 4, data + index * 4 + 1, 3);
        }
    } else {
        size_t offset = 0;
        if (size == 128) {
            if (length < 4 || memcmp(data, "\0\0\0\0", 4)) {
                return false;
            }
            offset = 4;
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            if (!decode_plane(data, length, &offset, pixels, channel, rgba)) {
                return false;
            }
        }
        if (offset != length) {
            return false;
        }
    }
    for (size_t index = 0; index < pixels; index++) {
        rgba[index * 4 + 3] = mask ? mask[index] : 255;
    }
    return true;
}

/** Resolves the fixed Macintosh system palette index to its exact RGB triple. */
static void palette_color(unsigned depth, unsigned index, uint8_t rgb[3])
{
    static const uint8_t classic16[16][3] = {
        {255, 255, 255}, {252, 243, 5}, {255, 100, 2}, {221, 8, 6},
        {242, 8, 132}, {70, 0, 165}, {0, 0, 212}, {2, 171, 234},
        {31, 183, 20}, {0, 100, 17}, {86, 44, 5}, {144, 113, 58},
        {192, 192, 192}, {128, 128, 128}, {64, 64, 64}, {0, 0, 0},
    };
    if (depth == 4) {
        memcpy(rgb, classic16[index], 3);
    } else if (index < 215) {
        // Descending 6x6x6 RGB cube, with black reserved for the final entry.
        rgb[0] = (uint8_t)(255 - 51 * (index / 36));
        rgb[1] = (uint8_t)(255 - 51 * ((index / 6) % 6));
        rgb[2] = (uint8_t)(255 - 51 * (index % 6));
    } else if (index < 255) {
        static const uint8_t ramp[] = {238, 221, 187, 170, 136, 119, 85, 68, 34, 17};
        unsigned group = (index - 215) / 10;
        uint8_t value = ramp[(index - 215) % 10];
        for (unsigned channel = 0; channel < 3; channel++) {
            rgb[channel] = group == 3 || channel == group ? value : 0;
        }
    } else {
        memset(rgb, 0, 3);
    }
}

/** Checks classic indexed icon dimensions, sample precision, and exact payload length. */
static bool valid_indexed(unsigned width, unsigned height, unsigned depth, size_t length)
{
    return ((width == height && (width == 16 || width == 32 || width == 48)) ||
            (width == 16 && height == 12)) && (depth == 4 || depth == 8) &&
        length == (size_t)width * height * depth / 8;
}

/** Expands packed fixed-palette samples, preserving a separately supplied alpha plane. */
bool image_icon_indexed_decode(const uint8_t *data, size_t length, unsigned width,
                               unsigned height, unsigned depth, const uint8_t *mask,
                               size_t mask_length, uint8_t *rgba)
{
    if (!data || !rgba || !valid_indexed(width, height, depth, length)) {
        return false;
    }
    size_t pixels = (size_t)width * height;
    if ((mask && mask_length != pixels) || (!mask && mask_length)) {
        return false;
    }
    for (size_t index = 0; index < pixels; index++) {
        unsigned entry = depth == 8 ? data[index] :
            (data[index / 2] >> (index % 2 ? 0 : 4)) & 15;
        palette_color(depth, entry, rgba + 4 * index);
        rgba[4 * index + 3] = mask ? mask[index] : 255;
    }
    return true;
}

/** Packs only exact fixed-palette RGB colors; the caller separately serializes alpha. */
bool image_icon_indexed_encode(const uint8_t *rgba, unsigned width, unsigned height,
                               unsigned depth, uint8_t *data, size_t length)
{
    if (!rgba || !data || !valid_indexed(width, height, depth, length)) {
        return false;
    }
    memset(data, 0, length);
    for (size_t index = 0; index < (size_t)width * height; index++) {
        unsigned entry = 0;
        unsigned entries = 1U << depth;
        for (; entry < entries; entry++) {
            uint8_t rgb[3];
            palette_color(depth, entry, rgb);
            if (!memcmp(rgb, rgba + index * 4, 3)) {
                break;
            }
        }
        if (entry == entries) {
            return false;
        }
        if (depth == 8) {
            data[index] = (uint8_t)entry;
        } else {
            data[index / 2] |= (uint8_t)(entry << (index % 2 ? 0 : 4));
        }
    }
    return true;
}
