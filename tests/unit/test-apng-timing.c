#define _POSIX_C_SOURCE 200809L
#include "apng-timing.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

/** Writes a network-order integer. */
static void put32(unsigned char *data, uint32_t value)
{
    data[0] = (unsigned char)(value >> 24);
    data[1] = (unsigned char)(value >> 16);
    data[2] = (unsigned char)(value >> 8);
    data[3] = (unsigned char)value;
}

/** Writes one PNG chunk with an optional damaged checksum. */
static void chunk(FILE *file, const char *type, const unsigned char *data,
                  unsigned size, bool damage)
{
    unsigned char header[8], checksum[4];
    put32(header, size);
    memcpy(header + 4, type, 4);
    uLong crc = crc32(0, header + 4, 4);
    if (size) {
        crc = crc32(crc, data, size);
    }
    put32(checksum, (uint32_t)crc ^ (damage ? 1u : 0u));
    assert(fwrite(header, 1, 8, file) == 8);
    if (size) {
        assert(fwrite(data, 1, size, file) == size);
    }
    assert(fwrite(checksum, 1, 4, file) == 4);
}

/** Constructs a small animation, including poster and malformed-container variants. */
static void fixture(const char *path, bool poster, unsigned defect)
{
    static const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    unsigned char ihdr[13] = {0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0};
    unsigned char actl[8] = {0, 0, 0, 2, 0, 0, 0, 1};
    unsigned char control[26] = {0};
    unsigned char scanline[5] = {0, 255, 0, 0, 255};
    unsigned char data[64];
    uLongf compressed = sizeof(data) - 4;
    assert(compress(data + 4, &compressed, scanline, sizeof(scanline)) == Z_OK);
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fwrite(signature, 1, 8, file) == 8);
    chunk(file, "IHDR", ihdr, sizeof(ihdr), false);
    chunk(file, "acTL", actl, sizeof(actl), false);
    unsigned sequence = 0;
    if (poster) {
        chunk(file, "IDAT", data + 4, defect == 6 ? 0 : (unsigned)compressed, false);
    }
    for (unsigned i = 0; i < 2; i++) {
        put32(control, sequence++);
        put32(control + 4, defect == 3 && i == 1 ? 2 : 1);
        put32(control + 8, 1);
        control[21] = defect == 2 && i == 1 ? 0 : i == 0 ? 4 : 7;
        // A zero denominator denotes the standard default of 100.
        control[23] = i == 0 ? 100 : 0;
        chunk(file, "fcTL", control, sizeof(control), defect == 1 && i == 1);
        if (i == 0 && !poster) {
            chunk(file, "IDAT", data + 4, (unsigned)compressed, false);
        } else {
            put32(data, sequence++ + (defect == 4 ? 1 : 0));
            chunk(file, "fdAT", data, (unsigned)compressed + 4, false);
        }
    }
    if (defect != 5) {
        chunk(file, "IEND", NULL, 0, false);
    }
    assert(fclose(file) == 0);
}

/** Qualifies timing extraction and refusal of malformed or incomplete streams. */
int main(void)
{
    char path[] = "/tmp/imagekit-apng-timing-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0);
    assert(close(descriptor) == 0);
    uint64_t timing[2] = {0};
    for (unsigned poster = 0; poster < 2; poster++) {
        fixture(path, poster != 0, 0);
        assert(image_apng_read_timing(path, 2, timing));
        assert(timing[0] == 40000 && timing[1] == 70000);
        assert(!image_apng_read_timing(path, 1, timing));
        assert(!image_apng_read_timing(path, 3, timing));
        for (unsigned defect = 1; defect <= 5; defect++) {
            fixture(path, poster != 0, defect);
            assert(!image_apng_read_timing(path, 2, timing));
        }
    }
    fixture(path, true, 6);
    assert(!image_apng_read_timing(path, 2, timing));
    assert(unlink(path) == 0);
    puts("APNG timing container regression passed");
    return 0;
}
