#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include "texture-fixtures.h"

/** Writes and checks all surfaces of a single cube or mip chain in public page order. */
static void verify_layout(const char *path, const char *format, bool cube)
{
    uint32_t width = cube ? 7 : 9;
    uint32_t height = cube ? 7 : 5;
    uint32_t count = cube ? 6 : 4;
    long offsets[128];
    FILE *file = fopen(path, "wb");
    assert(file && image_texture_write_layout_header(file, format, width, height, count,
                                                     cube, offsets));
    for (unsigned page = 0; page < count; page++) {
        unsigned level = cube ? 0 : page;
        unsigned w = width >> level ? width >> level : 1;
        unsigned h = height >> level ? height >> level : 1;
        uint8_t sample[4] = {page * 29, 90, 210, 255};
        assert(!fseek(file, offsets[page], SEEK_SET));
        for (unsigned pixel = 0; pixel < w * h; pixel++) {
            assert(fwrite(sample, 1, 4, file) == 4);
        }
    }
    assert(!fclose(file));
    for (unsigned page = 0; page < count; page++) {
        unsigned level = cube ? 0 : page;
        unsigned w = width >> level ? width >> level : 1;
        unsigned h = height >> level ? height >> level : 1;
        uint32_t actual_width, actual_height, actual_count;
        uint8_t *pixels = image_texture_read_page(path, format, page, &actual_width,
                                                  &actual_height, &actual_count);
        assert(pixels && actual_width == w && actual_height == h && actual_count == count);
        for (unsigned pixel = 0; pixel < w * h; pixel++) {
            assert(pixels[4 * pixel] == page * 29 && pixels[4 * pixel + 1] == 90 &&
                pixels[4 * pixel + 2] == 210 && pixels[4 * pixel + 3] == 255);
        }
        g_free(pixels);
    }
    uint32_t w, h, pages;
    assert(!image_texture_read_page(path, format, count, &w, &h, &pages));
    file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long size = ftell(file);
    assert(size > 0 && !fclose(file));
    assert(!truncate(path, size - 1));
    assert(!image_texture_read_page(path, format, 0, &w, &h, &pages));
    file = fopen(path, "wb");
    assert(file && !image_texture_write_layout_header(file, format, 7, 5, 6, true, offsets));
    assert(!image_texture_write_layout_header(file, format, 7, 5, 4, false, offsets));
    assert(!image_texture_write_layout_header(file, format, 7, 7, 5, true, offsets));
    assert(!fclose(file));
}

/** Verifies signed block endpoints and both interpolation branches in each container. */
static void verify_signed(const char *path, const char *family, unsigned channels)
{
    char format[32];
    assert(snprintf(format, sizeof(format), "%s-bc%u-snorm", family, channels + 3) > 0);
    uint8_t source[7 * 5 * 4];
    for (unsigned pixel = 0; pixel < 35; pixel++) {
        source[4 * pixel] = pixel % 2 ? 255 : 0;
        source[4 * pixel + 1] = channels == 2 && pixel % 3 ? 128 : 0;
        source[4 * pixel + 2] = 0;
        source[4 * pixel + 3] = 255;
    }
    assert(fixture_texture_write(path, format, 7, 5, source));
    uint32_t w, h, count;
    uint8_t *pixels = image_texture_read_page(path, family, 0, &w, &h, &count);
    assert(pixels && w == 7 && h == 5 && count == 1);
    assert(!memcmp(pixels, source, sizeof(source)));
    g_free(pixels);
    FILE *file = fopen(path, "wb");
    assert(file && image_texture_write_array_header(file, format, 4, 4, 2));
    // Signed endpoints -127 and +127; indices 6 and 7 represent the extremes.
    const uint8_t block[] = {129, 127, 0xfe, 0xff, 0xff, 0xff, 0xff, 0xff};
    // Signed endpoints +127 and -127; index 2 gives +5/7 -> 219.
    const uint8_t green[] = {127, 129, 2, 0, 0, 0, 0, 0};
    for (unsigned layer = 0; layer < 2; layer++) {
        assert(fwrite(block, 1, 8, file) == 8);
        if (channels == 2) {
            assert(fwrite(green, 1, 8, file) == 8);
        }
    }
    assert(!fclose(file));
    pixels = image_texture_read_page(path, family, 1, &w, &h, &count);
    assert(pixels && w == 4 && h == 4 && count == 2);
    assert(pixels[0] == 0 && pixels[4] == 255 && pixels[1] == (channels == 2 ? 219 : 0));
    assert(pixels[5] == (channels == 2 ? 255 : 0));
    g_free(pixels);
    if (!strcmp(family, "ktx2")) {
        file = fopen(path, "rb");
        uint8_t header[164];
        assert(file && fread(header, 1, 148, file) == 148);
        assert(header[12] == (channels == 1 ? 140 : 142));
        assert(header[135] == 0x40 && header[143] == 0x80 && header[147] == 0x7f);
        if (channels == 2) {
            assert(fread(header + 148, 1, 16, file) == 16);
            assert(header[151] == 0x41 && header[159] == 0x80 && header[163] == 0x7f);
        }
        assert(!fclose(file));
    }
    source[2] = 1;
    assert(!fixture_texture_write(path, format, 7, 5, source));
}

/** Exercises the supported layout and signed-normalized profiles without external codecs. */
int main(void)
{
    char path[] = "/tmp/imagekit-texture-layout-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    const char *formats[] = {"dds", "ktx", "ktx2"};
    for (unsigned index = 0; index < 3; index++) {
        verify_layout(path, formats[index], true);
        verify_layout(path, formats[index], false);
        verify_signed(path, formats[index], 1);
        verify_signed(path, formats[index], 2);
    }
    // The rejected encoder removes its incomplete output.
    assert(access(path, F_OK) != 0);
    return 0;
}
