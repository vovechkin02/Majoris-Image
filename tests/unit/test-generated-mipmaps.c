#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include <MagickWand/MagickWand.h>

#include "texture-codecs.h"

/** Checks odd dimensions, premultiplied filtering, and lossless base storage. */
static void verify_mipmaps(const char *path, const char *format)
{
    const uint8_t pixels[] = {
        255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255,
        255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255,
        255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 255,
    };
    uint32_t width, height, count;
    assert(image_texture_generate_mipmaps(path, format, 3, 3, pixels));
    uint8_t *base = image_texture_read_page(path, format, 0, &width, &height, &count);
    assert(base && width == 3 && height == 3 && count == 2);
    assert(!memcmp(base, pixels, sizeof(pixels)));
    g_free(base);
    uint8_t *small = image_texture_read_page(path, format, 1, &width, &height, &count);
    assert(small && width == 1 && height == 1 && count == 2);
    // Red and blue contribute equally; the transparent green does not contribute.
    assert(small[0] == 188 && small[1] == 0 && small[2] == 188 && small[3] == 170);
    g_free(small);
    assert(!image_texture_read_page(path, format, 2, &width, &height, &count));
    assert(image_texture_generate_mipmaps(path, format, 1, 1, pixels));
    base = image_texture_read_page(path, format, 0, &width, &height, &count);
    assert(base && width == 1 && height == 1 && count == 1);
    assert(!memcmp(base, pixels, 4));
    g_free(base);
    uint8_t column[7 * 4] = {0};
    for (unsigned index = 0; index < 7; index++) {
        column[4 * index] = 255;
        column[4 * index + 3] = 255;
    }
    assert(image_texture_generate_mipmaps(path, format, 1, 7, column));
    for (unsigned level = 0; level < 3; level++) {
        base = image_texture_read_page(path, format, level, &width, &height, &count);
        assert(base && width == 1 && height == (7U >> level) && count == 3);
        for (unsigned index = 0; index < height; index++) {
            assert(!memcmp(base + index * 4, column, 4));
        }
        g_free(base);
    }
    assert(!image_texture_generate_mipmaps(path, format, 0, 7, column));
    assert(!image_texture_generate_mipmaps(path, format, 16384, 16384, column));
    assert(!image_texture_generate_mipmaps(path, format, 1, 1, NULL));
    assert(!image_texture_generate_mipmaps(path, "invalid", 1, 1, column));
    assert(!unlink(path));
}

/** Checks generated BC levels, partial blocks, normalized data and alpha contracts. */
static void verify_compressed(const char *path, const char *family, const char *profile)
{
    char format[32];
    assert(snprintf(format, sizeof(format), "%s-%s", family, profile) > 0);
    bool data = !strncmp(profile, "bc4", 3) || !strncmp(profile, "bc5", 3);
    bool single = !strncmp(profile, "bc4", 3);
    bool opaque = data || !strcmp(profile, "bc1");
    uint8_t pixels[7 * 5 * 4];
    for (unsigned index = 0; index < 35; index++) {
        pixels[index * 4] = 96;
        pixels[index * 4 + 1] = single ? 0 : 144;
        pixels[index * 4 + 2] = data ? 0 : 192;
        pixels[index * 4 + 3] = opaque ? 255 : 119;
    }
    assert(image_texture_generate_mipmaps(path, format, 7, 5, pixels));
    uint32_t width, height, count;
    for (unsigned level = 0; level < 3; level++) {
        uint8_t *actual = image_texture_read_page(path, family, level, &width, &height, &count);
        assert(actual && width == (7U >> level) && height == (5U >> level) && count == 3);
        for (unsigned index = 0; index < width * height; index++) {
            for (unsigned channel = 0; channel < 4; channel++) {
                assert(abs((int)actual[4 * index + channel] - pixels[channel]) <= (data ? 2 : 9));
            }
        }
        g_free(actual);
    }
    assert(!image_texture_read_page(path, family, 3, &width, &height, &count));
    assert(image_texture_generate_mipmaps(path, format, 1, 1, pixels));
    uint8_t *actual = image_texture_read_page(path, family, 0, &width, &height, &count);
    assert(actual && width == 1 && height == 1 && count == 1);
    g_free(actual);
    if (data) {
        // The last level averages normalized channel samples, not sRGB light.
        for (unsigned index = 0; index < 35; index++) {
            pixels[4 * index] = index < 17 ? 0 : 255;
        }
        assert(image_texture_generate_mipmaps(path, format, 7, 5, pixels));
        actual = image_texture_read_page(path, family, 2, &width, &height, &count);
        assert(actual && abs((int)actual[0] - 131) <= 3);
        g_free(actual);
        pixels[2] = 1;
        assert(!image_texture_generate_mipmaps(path, format, 7, 5, pixels));
        assert(access(path, F_OK) != 0);
    } else if (opaque) {
        pixels[3] = 1;
        assert(!image_texture_generate_mipmaps(path, format, 7, 5, pixels));
        assert(access(path, F_OK) != 0);
    }
    if (access(path, F_OK) == 0) {
        assert(!unlink(path));
    }
}

/** Exercises the same generated mip chain in all three native containers. */
int main(void)
{
    char path[] = "/tmp/imagekit-generated-mipmaps-XXXXXX";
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
