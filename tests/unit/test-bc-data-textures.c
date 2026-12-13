#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include "texture-fixtures.h"

/** Generates exact endpoint samples with partial edge blocks and distinct layers. */
static void fill_layer(uint8_t pixels[140], unsigned channels, unsigned layer)
{
    for (unsigned index = 0; index < 35; index++) {
        pixels[4 * index] = index % 2 ? 220 - layer * 20 : 30 + layer * 20;
        pixels[4 * index + 1] = channels == 2 ? (index % 3 ? 100 : 200) : 0;
        pixels[4 * index + 2] = 0;
        pixels[4 * index + 3] = 255;
    }
}

/** Verifies exact endpoint round trips and rejects incompatible data samples. */
static void verify_container(const char *path, const char *format, const char *family,
                             unsigned channels)
{
    uint8_t source[140];
    fill_layer(source, channels, 0);
    assert(fixture_texture_write(path, format, 7, 5, source));
    uint32_t width, height, count;
    uint8_t *actual = image_texture_read_page(path, family, 0, &width, &height, &count);
    assert(actual && width == 7 && height == 5 && count == 1);
    assert(!memcmp(source, actual, sizeof(source)));
    g_free(actual);
    assert(!image_texture_read_page(path, family, 1, &width, &height, &count));
    if (!strcmp(family, "dds")) {
        assert(image_texture_is_dds_array(path));
    }
    FILE *file = fopen(path, "wb");
    assert(file && image_texture_write_array_header(file, format, 7, 5, 2));
    for (unsigned layer = 0; layer < 2; layer++) {
        fill_layer(source, channels, layer);
        assert(image_texture_write_bc_layer(file, 7, 5, source, format));
    }
    assert(!fclose(file));
    for (unsigned layer = 0; layer < 2; layer++) {
        fill_layer(source, channels, layer);
        actual = image_texture_read_page(path, family, layer, &width, &height, &count);
        assert(actual && width == 7 && height == 5 && count == 2);
        assert(!memcmp(source, actual, sizeof(source)));
        g_free(actual);
    }
    assert(!image_texture_read_page(path, family, 2, &width, &height, &count));
    file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length > 0 && !fclose(file));
    assert(!truncate(path, length - 1));
    assert(!image_texture_read_page(path, family, 0, &width, &height, &count));
    source[2] = 1;
    assert(!fixture_texture_write(path, format, 7, 5, source));
    source[2] = 0;
    source[3] = 254;
    assert(!fixture_texture_write(path, format, 7, 5, source));
    if (channels == 1) {
        source[3] = 255;
        source[1] = 1;
        assert(!fixture_texture_write(path, format, 7, 5, source));
    }
}

/** Checks independent BC4 and BC5 endpoint/index fixtures and container signaling. */
static void verify_blocks(const char *path, unsigned channels)
{
    const char *format = channels == 1 ? "ktx2-bc4" : "ktx2-bc5";
    FILE *file = fopen(path, "wb");
    assert(file && image_texture_write_array_header(file, format, 4, 4, 2));
    // Indices 6 and 7 exercise the six-value palette's exact 0 and 255 endpoints.
    const uint8_t block[8] = {20, 100, 0xfe, 0xff, 0xff, 0xff, 0xff, 0xff};
    const uint8_t green[8] = {200, 60, 0x02, 0, 0, 0, 0, 0};
    for (unsigned layer = 0; layer < 2; layer++) {
        assert(fwrite(block, 1, sizeof(block), file) == sizeof(block));
        if (channels == 2) {
            assert(fwrite(green, 1, sizeof(green), file) == sizeof(green));
        }
    }
    assert(!fclose(file));
    file = fopen(path, "rb");
    uint8_t header[148];
    assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
    assert(!fclose(file));
    assert(header[12] == (channels == 1 ? 139 : 141));
    assert(header[116] == 130 + channels && header[118] == 1);
    assert(header[124] == channels * 8 && header[135] == 0);
    uint32_t width, height, count;
    uint8_t *pixels = image_texture_read_page(path, "ktx2", 1, &width, &height, &count);
    assert(pixels && width == 4 && height == 4 && count == 2);
    assert(pixels[0] == 0 && pixels[4] == 255);
    assert(pixels[1] == (channels == 2 ? 180 : 0));
    assert(pixels[5] == (channels == 2 ? 200 : 0));
    g_free(pixels);
}

/** Runs the six unsigned data-texture profiles and independent block tests. */
int main(void)
{
    char path[] = "/tmp/imagekit-bc-data-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    const char *families[] = {"dds", "ktx", "ktx2"};
    for (unsigned family = 0; family < 3; family++) {
        for (unsigned channels = 1; channels <= 2; channels++) {
            char format[16];
            assert(snprintf(format, sizeof(format), "%s-bc%u", families[family], channels + 3) > 0);
            verify_container(path, format, families[family], channels);
        }
    }
    verify_blocks(path, 1);
    verify_blocks(path, 2);
    assert(!unlink(path));
    return 0;
}
