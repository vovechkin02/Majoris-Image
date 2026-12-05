#include "farbfeld.h"

#include <string.h>

#define MAX_EDGE 1000000u

/** Reads an unsigned big-endian geometry field. */
static uint32_t read_be32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
}

/** Writes an unsigned big-endian geometry field. */
static void put_be32(uint8_t *data, uint32_t value)
{
    for (unsigned index = 0; index < 4; index++) {
        data[index] = (uint8_t)(value >> (24 - 8 * index));
    }
}

/** Checks dimensions before any raster mapping or row allocation. */
static bool valid_geometry(uint32_t width, uint32_t height, uint64_t limit)
{
    return width && height && width <= MAX_EDGE && height <= MAX_EDGE &&
           (uint64_t)width * height <= limit;
}

/** Validates exact framing without decoding or copying the mapped pixels. */
bool image_farbfeld_geometry(const uint8_t *header, uint64_t length,
                             uint32_t *width, uint32_t *height)
{
    if (!header || length < 16 || memcmp(header, "farbfeld", 8)) {
        return false;
    }
    uint32_t columns = read_be32(header + 8), rows = read_be32(header + 12);
    if (!valid_geometry(columns, rows, IMAGE_FARBFELD_INPUT_PIXELS) ||
        length != 16 + (uint64_t)columns * rows * 8) {
        return false;
    }
    *width = columns;
    *height = rows;
    return true;
}

/** Writes the bounded Farbfeld output dimensions in network order. */
bool image_farbfeld_header(uint8_t header[16], uint32_t width, uint32_t height)
{
    if (!valid_geometry(width, height, IMAGE_FARBFELD_OUTPUT_PIXELS)) {
        return false;
    }
    memcpy(header, "farbfeld", 8);
    put_be32(header + 8, width);
    put_be32(header + 12, height);
    return true;
}

/** Packs the supplied row exactly, supplying opaque alpha for RGB input. */
void image_farbfeld_pack_row(const uint16_t *samples, uint8_t *row, size_t width,
                             unsigned bands)
{
    for (size_t x = 0; x < width; x++) {
        for (unsigned channel = 0; channel < 4; channel++) {
            uint16_t value = channel < bands ? samples[x * bands + channel] : UINT16_MAX;
            *row++ = (uint8_t)(value >> 8);
            *row++ = (uint8_t)value;
        }
    }
}
