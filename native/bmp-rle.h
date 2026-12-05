#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/** Writes one complete BMP RLE4 or RLE8 scanline, including its end-of-line marker. */
bool image_bmp_rle_write_row(FILE *file, const uint8_t *indices, size_t width, unsigned depth);
