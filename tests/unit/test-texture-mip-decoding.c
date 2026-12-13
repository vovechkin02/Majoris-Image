#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include <MagickWand/MagickWand.h>

#include "texture-fixtures.h"

/** Writes fixed per-level samples for decoder tests without generating reduced pixels. */
static void write_fixture(const char *path, const char *format, unsigned width,
                          unsigned height, unsigned levels, const uint8_t *const samples[],
                          bool compressed)
{
    FILE *file = fopen(path, "wb");
    long offsets[128] = {0};
    assert(file && image_texture_write_surface_header(file, format, width, height,
        1, levels, offsets));
    for (unsigned level = 0; level < levels; level++) {
        unsigned w = MAX(1U, width >> level);
        unsigned h = MAX(1U, height >> level);
        assert(!fseek(file, offsets[level], SEEK_SET));
        if (compressed) {
            assert(image_texture_write_bc_layer(file, w, h, samples[level], format));
        } else {
            assert(fwrite(samples[level], 4, w * h, file) == w * h);
        }
    }
    assert(!fclose(file));
}

/** Verifies independent mip surfaces with odd dimensions and transparent samples. */
static void verify_mipmaps(const char *path, const char *format)
{
    const uint8_t base[] = {
        255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255,
        255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255,
        255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255,
    };
    const uint8_t reduced[] = {188, 0, 188, 170};
    const uint8_t *samples[] = {base, reduced};
    write_fixture(path, format, 3, 3, 2, samples, false);
    for (unsigned level = 0; level < 2; level++) {
        uint32_t width, height, count;
        uint8_t *pixels = image_texture_read_page(path, format, level,
            &width, &height, &count);
        assert(pixels && count == 2 && width == (3U >> level) && height == width);
        assert(!memcmp(pixels, samples[level], width * height * 4));
        g_free(pixels);
    }
    uint32_t width, height, count;
    assert(!image_texture_read_page(path, format, 2, &width, &height, &count));
    assert(!unlink(path));
}

/** Verifies selected BC surfaces and partial blocks without a mip generation algorithm. */
static void verify_compressed(const char *path, const char *family, const char *profile)
{
    char format[32];
    assert(snprintf(format, sizeof(format), "%s-%s", family, profile) > 0);
    bool data = !strncmp(profile, "bc4", 3) || !strncmp(profile, "bc5", 3);
    bool single = !strncmp(profile, "bc4", 3);
    bool opaque = data || !strcmp(profile, "bc1");
    uint8_t base[7 * 5 * 4];
    for (unsigned index = 0; index < 35; index++) {
        base[index * 4] = 96;
        base[index * 4 + 1] = single ? 0 : 144;
        base[index * 4 + 2] = data ? 0 : 192;
        base[index * 4 + 3] = opaque ? 255 : 119;
    }
    const uint8_t *samples[] = {base, base, base};
    write_fixture(path, format, 7, 5, 3, samples, true);
    uint32_t width, height, count;
    for (unsigned level = 0; level < 3; level++) {
        uint8_t *pixels = image_texture_read_page(path, family, level, &width, &height, &count);
        assert(pixels && width == (7U >> level) && height == (5U >> level) && count == 3);
        for (unsigned index = 0; index < width * height; index++) {
            for (unsigned channel = 0; channel < 4; channel++) {
                assert(abs((int)pixels[index * 4 + channel] - base[channel]) <= (data ? 2 : 9));
            }
        }
        g_free(pixels);
    }
    assert(!image_texture_read_page(path, family, 3, &width, &height, &count));
    assert(!unlink(path));
}

/** Exercises existing mip surfaces in all three native containers. */
int main(void)
{
    char path[] = "/tmp/imagekit-mip-decoding-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    verify_mipmaps(path, "dds");
    verify_mipmaps(path, "ktx");
    verify_mipmaps(path, "ktx2");
    const char *families[] = {"dds", "ktx", "ktx2"};
    const char *profiles[] = {"bc1", "bc2", "bc3", "bc4", "bc5", "bc4-snorm", "bc5-snorm"};
    MagickWandGenesis();
    for (unsigned family = 0; family < 3; family++) {
        for (unsigned profile = 0; profile < 7; profile++) {
            verify_compressed(path, families[family], profiles[profile]);
        }
    }
    MagickWandTerminus();
    return 0;
}
