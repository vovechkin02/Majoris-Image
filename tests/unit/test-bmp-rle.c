#undef NDEBUG
#include <assert.h>
#include <string.h>

#include "bmp-rle.h"

/** Decodes a row independently and checks the stream's packet and padding boundaries. */
static void verify_row(const uint8_t *indices, size_t width, unsigned depth)
{
    FILE *file = tmpfile();
    assert(file && image_bmp_rle_write_row(file, indices, width, depth));
    rewind(file);
    size_t offset = 0;
    while (true) {
        int count = fgetc(file);
        int value = fgetc(file);
        assert(count != EOF && value != EOF);
        if (!count && !value) {
            break;
        }
        if (count) {
            assert((size_t)count <= width - offset);
            for (int index = 0; index < count; index++) {
                unsigned sample = depth == 8 ? (unsigned)value :
                    index % 2 ? (unsigned)value & 15 : (unsigned)value >> 4;
                assert(sample == indices[offset++]);
            }
        } else {
            assert(value >= 3 && (size_t)value <= width - offset);
            size_t bytes = depth == 8 ? (size_t)value : ((size_t)value + 1) / 2;
            for (size_t index = 0; index < bytes; index++) {
                int sample = fgetc(file);
                assert(sample != EOF);
                assert(indices[offset++] == (depth == 8 ? sample : sample >> 4));
                if (depth == 4 && index * 2 + 1 < (size_t)value) {
                    assert(indices[offset++] == (sample & 15));
                }
            }
            if (bytes % 2) {
                assert(fgetc(file) == 0);
            }
        }
    }
    assert(offset == width && fgetc(file) == EOF && !fclose(file));
}

/** Exercises long runs, alternating nibbles, odd literals and invalid palette indices. */
int main(void)
{
    uint8_t row[1027];
    for (unsigned depth = 4; depth <= 8; depth += 4) {
        memset(row, 3, sizeof(row));
        verify_row(row, sizeof(row), depth);
        for (size_t index = 0; index < sizeof(row); index++) {
            row[index] = (uint8_t)(index % 2 ? 4 : 11);
        }
        verify_row(row, sizeof(row), depth);
        for (size_t index = 0; index < sizeof(row); index++) {
            row[index] = (uint8_t)((index * 7 + index / 5) % (1U << depth));
        }
        for (size_t width = 1; width <= 257; width++) {
            verify_row(row, width, depth);
        }
        verify_row(row, sizeof(row), depth);
    }
    FILE *file = tmpfile();
    assert(file);
    row[0] = 16;
    assert(!image_bmp_rle_write_row(file, row, 1, 4));
    assert(!image_bmp_rle_write_row(file, row, 1, 1));
    assert(!image_bmp_rle_write_row(file, row, 0, 8));
    assert(ftell(file) == 0 && !fclose(file));
    return 0;
}
