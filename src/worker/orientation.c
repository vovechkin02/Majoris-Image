#include "decode-private.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/** Swaps two complete RGBA tuples without interpreting or rounding their samples. */
static void
swap_pixel(unsigned char *first, unsigned char *second, size_t tuple)
{
    unsigned char temporary[4 * sizeof(uint32_t)];
    memcpy(temporary, first, tuple);
    memcpy(first, second, tuple);
    memcpy(second, temporary, tuple);
}

/** Applies the eight standard EXIF/TIFF orientations to complete pixel tuples. */
int
orient_image(Image *image, unsigned int orientation)
{
    if (orientation < 1 || orientation > 8) {
        return STATUS_INVALID;
    }
    if (orientation == 1) {
        return 0;
    }
    uint32_t width = image->width;
    uint32_t height = image->height;
    // Readers have already bounded the geometry and allocated straight RGBA storage.
    // The tuple guard also bounds the fixed-size swap buffer.
    if (!image->pixels || !width || !height ||
        (image->storage_depth != 8 && image->storage_depth != 16 &&
         image->storage_depth != 32)) {
        return STATUS_INVALID;
    }
    size_t tuple = image->storage_depth / 8 * 4;
    size_t stride = (size_t)width * tuple;
    if (orientation == 2) {
        for (uint32_t y = 0; y < height; y++) {
            unsigned char *row = image->pixels + (size_t)y * stride;
            for (uint32_t x = 0; x < width / 2; x++) {
                swap_pixel(row + (size_t)x * tuple,
                    row + (size_t)(width - 1 - x) * tuple, tuple);
            }
        }
        return 0;
    }
    if (orientation == 3) {
        size_t count = (size_t)width * height;
        for (size_t index = 0; index < count / 2; index++) {
            swap_pixel(image->pixels + index * tuple,
                image->pixels + (count - 1 - index) * tuple, tuple);
        }
        return 0;
    }
    if (orientation == 4) {
        for (uint32_t y = 0; y < height / 2; y++) {
            unsigned char *top = image->pixels + (size_t)y * stride;
            unsigned char *bottom = image->pixels + (size_t)(height - 1 - y) * stride;
            for (uint32_t x = 0; x < width; x++) {
                swap_pixel(top + (size_t)x * tuple, bottom + (size_t)x * tuple, tuple);
            }
        }
        return 0;
    }
    // Transposition and quarter turns retain the existing out-of-place mapping.
    uint32_t new_width = height;
    uint32_t new_height = width;
    unsigned char *pixels = malloc((size_t)width * height * tuple);
    if (pixels == NULL) {
        return STATUS_LIMIT;
    }
    // Bound the strided writes to a small region of the destination.
    // Each tuple goes directly into its final position.
    const uint32_t tile_side = 32;
    int row_step = orientation >= 7 ? -1 : 1;
    for (uint32_t top = 0; top < height; top += tile_side) {
        uint32_t bottom = height - top < tile_side ? height : top + tile_side;
        for (uint32_t left = 0; left < width; left += tile_side) {
            uint32_t right = width - left < tile_side ? width : left + tile_side;
            uint32_t first_row = row_step < 0 ? width - 1 - left : left;
            for (uint32_t y = top; y < bottom; y++) {
                uint32_t column = orientation == 6 || orientation == 7 ? height - 1 - y : y;
                uint32_t row = first_row;
                for (uint32_t x = left; x < right; x++, row += row_step) {
                    memcpy(pixels + ((size_t)row * new_width + column) * tuple,
                           image->pixels + ((size_t)y * width + x) * tuple, tuple);
                }
            }
        }
    }
    free(image->pixels);
    image->pixels = pixels;
    image->width = new_width;
    image->height = new_height;
    return 0;
}
