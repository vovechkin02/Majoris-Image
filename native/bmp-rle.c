#include "bmp-rle.h"

/** Finds a run representable by a BMP encoded-mode packet. */
static size_t run_length(const uint8_t *indices, size_t remaining, unsigned depth)
{
    size_t count = 1;
    size_t limit = remaining < 255 ? remaining : 255;
    while (count < limit) {
        size_t reference = depth == 4 ? count % 2 : 0;
        if (indices[count] != indices[reference]) {
            break;
        }
        count++;
    }
    return count;
}

/** Writes one encoded-mode packet with repeated or alternating palette entries. */
static bool write_run(FILE *file, const uint8_t *indices, size_t count, unsigned depth)
{
    uint8_t value = indices[0];
    if (depth == 4) {
        value = (uint8_t)(value << 4 | (count > 1 ? indices[1] : indices[0]));
    }
    return fputc((int)count, file) != EOF && fputc(value, file) != EOF;
}

/** Writes one absolute-mode packet and its required word-alignment padding. */
static bool write_literal(FILE *file, const uint8_t *indices, size_t count, unsigned depth)
{
    if (fputc(0, file) == EOF || fputc((int)count, file) == EOF) {
        return false;
    }
    size_t bytes = depth == 8 ? count : (count + 1) / 2;
    for (size_t index = 0; index < bytes; index++) {
        uint8_t value = indices[index];
        if (depth == 4) {
            size_t first = index * 2;
            value = (uint8_t)(indices[first] << 4 |
                (first + 1 < count ? indices[first + 1] : 0));
        }
        if (fputc(value, file) == EOF) {
            return false;
        }
    }
    return !(bytes % 2) || fputc(0, file) != EOF;
}

/** Encodes one validated index row without quantization or cross-row delta packets. */
bool image_bmp_rle_write_row(FILE *file, const uint8_t *indices, size_t width, unsigned depth)
{
    if (!file || !indices || !width || (depth != 4 && depth != 8)) {
        return false;
    }
    for (size_t index = 0; index < width; index++) {
        if (depth == 4 && indices[index] > 15) {
            return false;
        }
    }
    size_t offset = 0;
    while (offset < width) {
        size_t run = run_length(indices + offset, width - offset, depth);
        if (run >= 3) {
            if (!write_run(file, indices + offset, run, depth)) {
                return false;
            }
            offset += run;
            continue;
        }
        size_t count = 1;
        while (count < 255 && count < width - offset &&
               run_length(indices + offset + count, width - offset - count, depth) < 3) {
            count++;
        }
        if (count >= 3) {
            if (!write_literal(file, indices + offset, count, depth)) {
                return false;
            }
        } else {
            for (size_t index = 0; index < count; index++) {
                if (!write_run(file, indices + offset + index, 1, depth)) {
                    return false;
                }
            }
        }
        offset += count;
    }
    return fputc(0, file) != EOF && fputc(0, file) != EOF;
}
