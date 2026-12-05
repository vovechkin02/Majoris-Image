#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "icon-container.h"
#include "icon-legacy.h"

/** Verifies independent known indices from the cube, primary ramps, gray ramp, and 16-color palette. */
static void verify_palette(void)
{
    uint8_t indices[256] = {0}, rgba[256 * 4], encoded[256];
    for (unsigned index = 0; index < 256; index++) {
        indices[index] = (uint8_t)index;
    }
    assert(image_icon_indexed_decode(indices, sizeof(indices), 16, 16, 8, NULL, 0, rgba));
    assert(!memcmp(rgba, "\xff\xff\xff\xff", 4));
    assert(!memcmp(rgba + 4 * 214, "\0\0\x33\xff", 4));
    assert(!memcmp(rgba + 4 * 215, "\xee\0\0\xff", 4));
    assert(!memcmp(rgba + 4 * 225, "\0\xee\0\xff", 4));
    assert(!memcmp(rgba + 4 * 235, "\0\0\xee\xff", 4));
    assert(!memcmp(rgba + 4 * 245, "\xee\xee\xee\xff", 4));
    assert(!memcmp(rgba + 4 * 255, "\0\0\0\xff", 4));
    assert(image_icon_indexed_encode(rgba, 16, 16, 8, encoded, sizeof(encoded)));
    assert(!memcmp(encoded, indices, sizeof(indices)));
    memset(indices, 0x12, 128);
    assert(image_icon_indexed_decode(indices, 128, 16, 16, 4, NULL, 0, rgba));
    assert(!memcmp(rgba, "\xfc\xf3\x05\xff\xff\x64\x02\xff", 8));
    assert(!image_icon_indexed_decode(indices, 127, 16, 16, 4, NULL, 0, rgba));
}

/** Round-trips each indexed element geometry, its exact alpha, and malformed lengths. */
static void verify_icon(const char *path, unsigned width, unsigned height, unsigned depth)
{
    size_t pixels = (size_t)width * height, length = pixels * depth / 8;
    uint8_t source[48 * 48 * 4], actual[sizeof(source)], mask[48 * 48], indices[48 * 48];
    bool mini = height == 12;
    for (size_t index = 0; index < pixels; index++) {
        indices[index] = (uint8_t)(index * 13);
        mask[index] = mini ? (index % 3 ? 255 : 0) : (uint8_t)(index * 19);
    }
    assert(image_icon_indexed_decode(indices, length, width, height, depth, mask, pixels, source));
    MagickWand *wand = NewMagickWand();
    assert(wand && MagickConstituteImage(wand, width, height, "RGBA", CharPixel, source));
    assert(image_icon_write_indexed(wand, path, depth));
    ClearMagickWand(wand);
    size_t pages = 0;
    assert(image_icon_read(wand, path, 0, &pages) && pages == (mini ? 2 : 1));
    assert(MagickGetImageWidth(wand) == width && MagickGetImageHeight(wand) == height);
    assert(MagickExportImagePixels(wand, 0, 0, width, height, "RGBA", CharPixel, actual));
    assert(!memcmp(source, actual, pixels * 4));
    if (mini) {
        ClearMagickWand(wand);
        assert(image_icon_read(wand, path, 1, &pages));
        assert(MagickGetImageWidth(wand) == 16 && MagickGetImageHeight(wand) == 12);
        assert(MagickExportImagePixels(wand, 0, 0, width, height, "RGBA", CharPixel, actual));
        for (size_t index = 0; index < pixels; index++) {
            assert(actual[index * 4 + 3] == mask[index]);
        }
    }
    ClearMagickWand(wand);
    source[0] = 1;
    source[1] = 2;
    source[2] = 3;
    assert(MagickConstituteImage(wand, width, height, "RGBA", CharPixel, source));
    assert(!image_icon_write_indexed(wand, path, depth));
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long size = ftell(file);
    assert(size > 0 && !fclose(file) && !truncate(path, size - 1));
    ClearMagickWand(wand);
    assert(!image_icon_read(wand, path, 0, &pages));
    DestroyMagickWand(wand);
}

/** Exercises palette and container code using all eight indexed size/depth combinations. */
int main(void)
{
    MagickWandGenesis();
    char path[] = "/tmp/image-indexed-icns-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    verify_palette();
    for (unsigned depth = 4; depth <= 8; depth += 4) {
        verify_icon(path, 16, 12, depth);
        for (unsigned size = 16; size <= 48; size += 16) {
            verify_icon(path, size, size, depth);
        }
    }
    assert(!unlink(path));
    MagickWandTerminus();
    return 0;
}
