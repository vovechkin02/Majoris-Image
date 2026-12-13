#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include <zlib.h>

#include "binary-fields.h"
#include "icon-container.h"
#include "icon-jpeg2000.h"
#include "icon-legacy.h"
#include "jp2-codestream.h"
#include "raster-variants.h"
#include "texture-fixtures.h"
#include "dds-fixtures.h"

/** Builds bounded legacy RGB RLE planes and checks valid and truncated input. */
static void legacy_reference(void)
{
    uint8_t data[] = {255, 220, 251, 220, 255, 80, 251, 80, 255, 30, 251, 30};
    uint8_t mask[256], pixels[1024];
    memset(mask, 128, sizeof(mask));
    assert(image_icon_legacy_decode(data, sizeof(data), 16, mask, sizeof(mask), pixels));
    for (size_t index = 0; index < 256; index++) {
        assert(!memcmp(pixels + index * 4, "\xdc\x50\x1e\x80", 4));
    }
    assert(!image_icon_legacy_decode(data, sizeof(data) - 1, 16, mask, sizeof(mask), pixels));
    assert(!image_icon_legacy_decode(data, sizeof(data), 16, mask, sizeof(mask) - 1, pixels));
    data[2] = 255;
    assert(!image_icon_legacy_decode(data, sizeof(data), 16, mask, sizeof(mask), pixels));
}

/** Round-trips the actual legacy 48-pixel ICNS writer and selected-image reader. */
static void icon_roundtrip(const char *path)
{
    uint8_t pixels[48 * 48 * 4], decoded[sizeof(pixels)];
    for (size_t index = 0; index < sizeof(pixels); index++) {
        pixels[index] = (uint8_t)(index * 17 + 53);
    }
    MagickWand *wand = NewMagickWand();
    assert(MagickConstituteImage(wand, 48, 48, "RGBA", CharPixel, pixels));
    assert(image_icon_write(wand, path));
    ClearMagickWand(wand);
    size_t pages = 0;
    assert(image_icon_read(wand, path, 0, &pages) && pages == 1);
    assert(MagickGetImageWidth(wand) == 48 && MagickGetImageHeight(wand) == 48);
    assert(MagickExportImagePixels(wand, 0, 0, 48, 48, "RGBA", CharPixel, decoded));
    assert(!memcmp(pixels, decoded, sizeof(pixels)));
    ClearMagickWand(wand);
    assert(!image_icon_read(wand, path, 1, &pages));
    DestroyMagickWand(wand);
}

/** Reads an independently encoded JPEG 2000 element and rejects incorrect geometry. */
static void jp2_icon_roundtrip(const char *path)
{
    const uint8_t blob[] = {
        0x00, 0x00, 0x00, 0x0c, 0x6a, 0x50, 0x20, 0x20, 0x0d, 0x0a, 0x87, 0x0a,
        0x00, 0x00, 0x00, 0x14, 0x66, 0x74, 0x79, 0x70, 0x6a, 0x70, 0x32, 0x20,
        0x00, 0x00, 0x00, 0x00, 0x6a, 0x70, 0x32, 0x20, 0x00, 0x00, 0x00, 0x4f,
        0x6a, 0x70, 0x32, 0x68, 0x00, 0x00, 0x00, 0x16, 0x69, 0x68, 0x64, 0x72,
        0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x20, 0x00, 0x04, 0x07, 0x07,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x63, 0x6f, 0x6c, 0x72, 0x01, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x22, 0x63, 0x64, 0x65,
        0x66, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x03, 0x00, 0x03, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0xba, 0x6a, 0x70, 0x32, 0x63, 0xff,
        0x4f, 0xff, 0x51, 0x00, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20, 0x00,
        0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x04, 0x07, 0x01, 0x01, 0x07, 0x01, 0x01, 0x07,
        0x01, 0x01, 0x07, 0x01, 0x01, 0xff, 0x52, 0x00, 0x0c, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x05, 0x04, 0x04, 0x00, 0x01, 0xff, 0x5c, 0x00, 0x13, 0x40,
        0x40, 0x48, 0x48, 0x50, 0x48, 0x48, 0x50, 0x48, 0x48, 0x50, 0x48, 0x48,
        0x50, 0x48, 0x48, 0x50, 0xff, 0x64, 0x00, 0x25, 0x00, 0x01, 0x43, 0x72,
        0x65, 0x61, 0x74, 0x65, 0x64, 0x20, 0x62, 0x79, 0x20, 0x4f, 0x70, 0x65,
        0x6e, 0x4a, 0x50, 0x45, 0x47, 0x20, 0x76, 0x65, 0x72, 0x73, 0x69, 0x6f,
        0x6e, 0x20, 0x32, 0x2e, 0x35, 0x2e, 0x34, 0xff, 0x90, 0x00, 0x0a, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x30, 0x00, 0x01, 0xff, 0x93, 0xcf, 0xb4, 0x08,
        0x08, 0xbf, 0xcf, 0xb4, 0x08, 0x07, 0x5f, 0xc0, 0x21, 0x07, 0x80, 0x80,
        0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
        0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0xff, 0xd9
    };
    uint8_t header[16] = {'i', 'c', 'n', 's', 0, 0, 0, 0, 'i', 'c', 'p', '5'};
    image_write_be32(header + 4, sizeof(blob) + 16);
    image_write_be32(header + 12, sizeof(blob) + 8);
    assert(image_icon_jp2_probe(blob, sizeof(blob), 32));
    assert(!image_icon_jp2_probe(blob, sizeof(blob), 64));
    MagickWand *wand = NewMagickWand();
    assert(!image_icon_jp2_decode(wand, blob, sizeof(blob) / 2, 32));
    ClearMagickWand(wand);
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(header, 1, sizeof(header), file) == sizeof(header));
    assert(fwrite(blob, 1, sizeof(blob), file) == sizeof(blob) && !fclose(file));
    size_t pages = 0;
    assert(image_icon_read(wand, path, 0, &pages) && pages == 1);
    uint8_t decoded[32 * 32 * 4];
    assert(MagickExportImagePixels(wand, 0, 0, 32, 32, "RGBA", CharPixel, decoded));
    for (size_t index = 0; index < 32 * 32; index++) {
        assert(!memcmp(decoded + 4 * index, "\x1f\x3f\x7f\x80", 4));
    }
    ClearMagickWand(wand);
    assert(!image_icon_read(wand, path, 1, &pages));
    DestroyMagickWand(wand);
}

/** Reads independently framed one-bit ICNS colors and masks. */
static void monochrome_icon(const char *path)
{
    for (unsigned size = 16; size <= 48; size += 16) {
        uint8_t pixels[48 * 48 * 4], decoded[sizeof(pixels)];
        for (size_t index = 0; index < size * size; index++) {
            memset(pixels + 4 * index, index % 2 ? 255 : 0, 3);
            pixels[4 * index + 3] = index % 3 ? 255 : 0;
        }
        MagickWand *wand = NewMagickWand();
        uint8_t header[16] = {'i', 'c', 'n', 's'};
        uint8_t data[48 * 48 / 4] = {0};
        size_t count = size * size, length = count / 4;
        memcpy(header + 8, size == 16 ? "ics#" : size == 32 ? "ICN#" : "ich#", 4);
        image_write_be32(header + 4, length + 16);
        image_write_be32(header + 12, length + 8);
        for (size_t index = 0; index < count; index++) {
            uint8_t bit = 0x80U >> (index % 8);
            if (index % 2 == 0) {
                data[index / 8] |= bit;
            }
            if (index % 3) {
                data[count / 8 + index / 8] |= bit;
            }
        }
        FILE *file = fopen(path, "wb");
        assert(file && fwrite(header, 1, sizeof(header), file) == sizeof(header));
        assert(fwrite(data, 1, length, file) == length && !fclose(file));
        ClearMagickWand(wand);
        size_t pages = 0;
        assert(image_icon_read(wand, path, 0, &pages) && pages == 1);
        assert(MagickExportImagePixels(wand, 0, 0, size, size, "RGBA", CharPixel, decoded));
        assert(!memcmp(pixels, decoded, size * size * 4));
        DestroyMagickWand(wand);
    }
    FILE *file = fopen(path, "r+b");
    assert(file && !fseek(file, 15, SEEK_SET) && fputc(0, file) != EOF && !fclose(file));
    MagickWand *wand = NewMagickWand();
    size_t pages = 0;
    assert(!image_icon_read(wand, path, 0, &pages));
    DestroyMagickWand(wand);
}

/** Uses the one-bit mask when a legacy RGB icon has no matching eight-bit mask. */
static void monochrome_mask_fallback(const char *path)
{
    uint8_t header[] = {'i', 'c', 'n', 's', 0, 0, 4, 88,
                        'i', 's', '3', '2', 0, 0, 4, 8};
    uint8_t rgb[16 * 16 * 4] = {0};
    for (size_t index = 0; index < sizeof(rgb); index += 4) {
        rgb[index + 1] = 255;
    }
    uint8_t mono[72] = {'i', 'c', 's', '#', 0, 0, 0, 72};
    memset(mono + 40, 0xaa, 32);
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(header, 1, sizeof(header), file) == sizeof(header));
    assert(fwrite(rgb, 1, sizeof(rgb), file) == sizeof(rgb));
    assert(fwrite(mono, 1, sizeof(mono), file) == sizeof(mono) && !fclose(file));
    MagickWand *wand = NewMagickWand();
    size_t pages = 0;
    assert(image_icon_read(wand, path, 0, &pages) && pages == 2);
    uint8_t pixels[sizeof(rgb)];
    assert(MagickExportImagePixels(wand, 0, 0, 16, 16, "RGBA", CharPixel, pixels));
    for (size_t index = 0; index < 16 * 16; index++) {
        assert(pixels[4 * index] == 255 && pixels[4 * index + 3] == (index % 2 ? 0 : 255));
    }
    DestroyMagickWand(wand);
}

/** Round-trips an odd-width DIB-backed ICO, including aligned transparency masks. */
static void bitmap_icon(const char *path)
{
    enum { WIDTH = 17, HEIGHT = 19 };
    uint8_t pixels[WIDTH * HEIGHT * 4], decoded[sizeof(pixels)];
    for (size_t index = 0; index < WIDTH * HEIGHT; index++) {
        pixels[index * 4] = (uint8_t)(index * 3);
        pixels[index * 4 + 1] = (uint8_t)(index * 5);
        pixels[index * 4 + 2] = (uint8_t)(index * 7);
        pixels[index * 4 + 3] = index % 3 ? 128 : 0;
    }
    MagickWand *wand = NewMagickWand();
    assert(MagickConstituteImage(wand, WIDTH, HEIGHT, "RGBA", CharPixel, pixels));
    uint8_t dib[62] = {0};
    dib[2] = dib[4] = 1;
    dib[6] = WIDTH;
    dib[7] = HEIGHT;
    dib[10] = 1;
    dib[12] = 32;
    image_write_le32(dib + 14, 40 + (WIDTH * 4 + 4) * HEIGHT);
    image_write_le32(dib + 18, 22);
    image_write_le32(dib + 22, 40);
    image_write_le32(dib + 26, WIDTH);
    image_write_le32(dib + 30, HEIGHT * 2);
    dib[34] = 1;
    dib[36] = 32;
    FILE *fixture = fopen(path, "wb");
    assert(fixture && fwrite(dib, 1, sizeof(dib), fixture) == sizeof(dib));
    for (int y = HEIGHT - 1; y >= 0; y--) {
        for (unsigned x = 0; x < WIDTH; x++) {
            const uint8_t *pixel = pixels + (y * WIDTH + x) * 4;
            uint8_t bgra[] = {pixel[2], pixel[1], pixel[0], pixel[3]};
            assert(fwrite(bgra, 1, 4, fixture) == 4);
        }
    }
    for (int y = HEIGHT - 1; y >= 0; y--) {
        uint8_t mask[4] = {0};
        for (unsigned x = 0; x < WIDTH; x++) {
            if (!pixels[(y * WIDTH + x) * 4 + 3]) {
                mask[x / 8] |= 0x80U >> (x % 8);
            }
        }
        assert(fwrite(mask, 1, 4, fixture) == 4);
    }
    assert(!fclose(fixture));
    FILE *file = fopen(path, "rb");
    uint8_t header[62];
    assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
    assert(header[2] == 1 && header[4] == 1 && header[6] == WIDTH && header[7] == HEIGHT);
    assert(header[22] == 40 && header[30] == 2 * HEIGHT && header[36] == 32);
    assert(!fseek(file, 0, SEEK_END));
    assert(ftell(file) == 62 + (WIDTH * 4 + 4) * HEIGHT);
    assert(!fclose(file));
    ClearMagickWand(wand);
    char source[256];
    assert(snprintf(source, sizeof(source), "ICO:%s", path) > 0);
    assert(MagickReadImage(wand, source));
    assert(MagickGetImageWidth(wand) == WIDTH && MagickGetImageHeight(wand) == HEIGHT);
    assert(MagickExportImagePixels(wand, 0, 0, WIDTH, HEIGHT, "RGBA", CharPixel, decoded));
    for (size_t index = 0; index < WIDTH * HEIGHT; index++) {
        assert(decoded[index * 4 + 3] == pixels[index * 4 + 3]);
        if (pixels[index * 4 + 3]) {
            assert(!memcmp(pixels + index * 4, decoded + index * 4, 3));
        }
    }
    DestroyMagickWand(wand);
}

/** Checks RGB565 bitfields, row padding, color quantization, and opaque-only input. */
static void bitmap_rgb565(const char *path)
{
    const uint8_t pixels[] = {255, 0, 0, 0, 255, 0, 0, 0, 255,
                              128, 128, 128, 32, 64, 128, 255, 255, 255};
    uint8_t decoded[sizeof(pixels)];
    MagickWand *wand = NewMagickWand();
    assert(MagickConstituteImage(wand, 3, 2, "RGB", CharPixel, pixels));
    assert(image_raster_write_bmp_rgb565(wand, path));
    FILE *file = fopen(path, "rb");
    uint8_t header[66];
    assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
    assert(header[28] == 16 && header[30] == 3 && header[55] == 0xf8);
    assert(header[58] == 0xe0 && header[59] == 7 && header[62] == 31);
    assert(!fseek(file, 0, SEEK_END) && ftell(file) == 82 && !fclose(file));
    ClearMagickWand(wand);
    char source[256];
    assert(snprintf(source, sizeof(source), "BMP:%s", path) > 0);
    assert(MagickReadImage(wand, source));
    assert(MagickGetImageWidth(wand) == 3 && MagickGetImageHeight(wand) == 2);
    assert(MagickExportImagePixels(wand, 0, 0, 3, 2, "RGB", CharPixel, decoded));
    for (size_t index = 0; index < sizeof(pixels); index++) {
        assert(abs((int)pixels[index] - decoded[index]) <= 5);
    }
    uint8_t transparent[] = {255, 0, 0, 128};
    ClearMagickWand(wand);
    assert(MagickConstituteImage(wand, 1, 1, "RGBA", CharPixel, transparent));
    assert(!image_raster_write_bmp_rgb565(wand, path));
    assert(access(path, F_OK) != 0);
    DestroyMagickWand(wand);
}

/** Checks exact indexed BMP/ICO colors, binary masks, padding and palette overflow. */
static void indexed_bitmap_roundtrip(const char *path)
{
    enum { WIDTH = 19, HEIGHT = 17 };
    const unsigned depths[] = {1, 4, 8};
    uint8_t pixels[WIDTH * HEIGHT * 4], decoded[sizeof(pixels)];
    MagickWand *wand = NewMagickWand();
    for (unsigned mode = 0; mode < 3; mode++) {
        unsigned depth = depths[mode];
        for (unsigned icon = 0; icon < 1; icon++) {
            for (size_t index = 0; index < WIDTH * HEIGHT; index++) {
                unsigned color = index % (1U << depth);
                pixels[index * 4] = (uint8_t)color;
                pixels[index * 4 + 1] = (uint8_t)(color * 53);
                pixels[index * 4 + 2] = (uint8_t)(color * 107);
                pixels[index * 4 + 3] = icon && index % 3 == 0 ? 0 : 255;
            }
            ClearMagickWand(wand);
            assert(MagickConstituteImage(wand, WIDTH, HEIGHT, "RGBA", CharPixel, pixels));
            assert(image_raster_write_indexed(wand, path, depth));
            FILE *file = fopen(path, "rb");
            uint8_t header[62];
            assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
            assert(header[icon ? 36 : 28] == depth);
            assert(!fclose(file));
            ClearMagickWand(wand);
            char source[256];
            assert(snprintf(source, sizeof(source), "%s:%s", icon ? "ICO" : "BMP", path) > 0);
            assert(MagickReadImage(wand, source));
            assert(MagickGetImageWidth(wand) == WIDTH && MagickGetImageHeight(wand) == HEIGHT);
            assert(MagickExportImagePixels(wand, 0, 0, WIDTH, HEIGHT, "RGBA", CharPixel, decoded));
            for (size_t index = 0; index < WIDTH * HEIGHT; index++) {
                assert(decoded[index * 4 + 3] == pixels[index * 4 + 3]);
                if (pixels[index * 4 + 3]) {
                    assert(!memcmp(pixels + index * 4, decoded + index * 4, 3));
                }
            }
        }
    }
    assert(!unlink(path));
    const uint8_t too_many[] = {0, 0, 0, 255, 1, 2, 3, 255, 4, 5, 6, 255};
    ClearMagickWand(wand);
    assert(MagickConstituteImage(wand, 3, 1, "RGBA", CharPixel, too_many));
    assert(!image_raster_write_indexed(wand, path, 1));
    assert(access(path, F_OK) != 0);
    const uint8_t partial[] = {10, 20, 30, 128};
    ClearMagickWand(wand);
    assert(MagickConstituteImage(wand, 1, 1, "RGBA", CharPixel, partial));
    assert(!image_raster_write_indexed(wand, path, 8));
    assert(!image_raster_write_indexed(wand, path, 2));
    assert(access(path, F_OK) != 0);
    DestroyMagickWand(wand);
}

/** Round-trips exact RLE4 and RLE8 BMP colors using the external bitmap decoder. */
static void rle_bitmap_roundtrip(const char *path)
{
    enum { WIDTH = 263, HEIGHT = 5, SIZE = WIDTH * HEIGHT * 4 };
    uint8_t pixels[SIZE], decoded[SIZE];
    MagickWand *wand = NewMagickWand();
    for (unsigned depth = 4; depth <= 8; depth += 4) {
        for (size_t index = 0; index < WIDTH * HEIGHT; index++) {
            unsigned color = index % WIDTH < 200 ? index % 2 : index % (1U << depth);
            pixels[index * 4] = (uint8_t)color;
            pixels[index * 4 + 1] = (uint8_t)(color * 53);
            pixels[index * 4 + 2] = (uint8_t)(color * 107);
            pixels[index * 4 + 3] = 255;
        }
        ClearMagickWand(wand);
        assert(MagickConstituteImage(wand, WIDTH, HEIGHT, "RGBA", CharPixel, pixels));
        assert(image_raster_write_bmp_rle(wand, path, depth));
        FILE *file = fopen(path, "rb");
        uint8_t header[54];
        assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
        assert(header[28] == depth && header[30] == (depth == 4 ? 2 : 1));
        assert(!fclose(file));
        ClearMagickWand(wand);
        char source[256];
        assert(snprintf(source, sizeof(source), "BMP:%s", path) > 0);
        assert(MagickReadImage(wand, source));
        assert(MagickGetImageWidth(wand) == WIDTH && MagickGetImageHeight(wand) == HEIGHT);
        assert(MagickExportImagePixels(wand, 0, 0, WIDTH, HEIGHT, "RGBA", CharPixel, decoded));
        assert(!memcmp(pixels, decoded, SIZE));
    }
    assert(!unlink(path));
    pixels[3] = 128;
    ClearMagickWand(wand);
    assert(MagickConstituteImage(wand, WIDTH, HEIGHT, "RGBA", CharPixel, pixels));
    assert(!image_raster_write_bmp_rle(wand, path, 8));
    assert(access(path, F_OK) != 0);
    DestroyMagickWand(wand);
}

/** Verifies actual 8- and 16-bit merged transparency in PSD and PSB. */
static void adobe_roundtrip(const char *path, const char *format)
{
    uint16_t pixels[] = {65535, 0, 0, 32896, 0, 65535, 0, 16448,
                         0, 0, 65535, 65535, 32896, 16448, 8224, 0};
    uint16_t decoded[16];
    char target[256];
    assert(snprintf(target, sizeof(target), "%s:%s", format, path) > 0);
    for (unsigned depth = 8; depth <= 16; depth += 8) {
        if (depth == 16) {
            pixels[0] = 65432;
            pixels[3] = 32769;
            pixels[12] = 12345;
        }
        MagickWand *wand = NewMagickWand();
        assert(MagickConstituteImage(wand, 2, 2, "RGBA", ShortPixel, pixels));
        assert(MagickSetImageColorspace(wand, sRGBColorspace));
        assert(MagickSetImageDepth(wand, depth));
        assert(MagickSetImageFormat(wand, format));
        assert(MagickStripImage(wand));
        assert(image_raster_configure_adobe(wand, true, false));
        assert(MagickWriteImage(wand, target));
        ClearMagickWand(wand);
        char source[260];
        assert(snprintf(source, sizeof(source), "%s[0]", target) > 0);
        assert(MagickPingImage(wand, source));
        assert(MagickGetNumberImages(wand) == 1);
        ClearMagickWand(wand);
        assert(MagickReadImage(wand, source));
        assert(MagickGetNumberImages(wand) == 1);
        assert(MagickGetImageDepth(wand) == depth);
        assert(MagickGetImageAlphaChannel(wand));
        assert(MagickExportImagePixels(wand, 0, 0, 2, 2, "RGBA", ShortPixel, decoded));
        for (size_t index = 0; index < 16; index++) {
            unsigned alpha = pixels[index / 4 * 4 + 3];
            unsigned error = (unsigned)abs((int)pixels[index] - decoded[index]);
            // White-matte quantization bounds the error of visible RGB, not
            // hidden color in completely transparent merged pixels.
            if (index % 4 == 3) {
                assert(error <= (depth == 8 ? 257U : 1U));
            } else {
                assert((uint64_t)error * alpha <=
                    (uint64_t)(depth == 8 ? 257U : 2U) * UINT16_MAX);
            }
        }
        DestroyMagickWand(wand);
    }
}

/** Checks DDS FourCC verification against the actual Magick BC1, BC2, and BC3 outputs. */
static void dds_roundtrip(const char *path)
{
    uint8_t pixels[8 * 8 * 4];
    for (size_t index = 0; index < sizeof(pixels); index += 4) {
        pixels[index] = 255;
        pixels[index + 1] = pixels[index + 2] = 0;
        pixels[index + 3] = 128;
    }
    char target[256];
    assert(snprintf(target, sizeof(target), "DDS:%s", path) > 0);
    const char *modes[] = {"dxt1", "dxt3", "dxt5"};
    for (unsigned index = 0; index < 3; index++) {
        const char *compression = modes[index];
        MagickWand *wand = NewMagickWand();
        assert(MagickConstituteImage(wand, 8, 8, "RGBA", CharPixel, pixels));
        if (!index) {
            assert(MagickSetImageType(wand, TrueColorType));
        }
        assert(image_raster_configure_dds(wand, compression));
        assert(index == 1 ? image_raster_write_dds_bc2(wand, path) :
            MagickWriteImage(wand, target));
        assert(image_raster_verify_dds(path, 8, 8, compression));
        assert(!image_raster_verify_dds(path, 4, 8, compression));
        assert(!image_raster_verify_dds(path, 8, 8, modes[(index + 1) % 3]));
        ClearMagickWand(wand);
        assert(MagickReadImage(wand, target));
        uint8_t decoded[sizeof(pixels)];
        assert(MagickExportImagePixels(wand, 0, 0, 8, 8, "RGBA", CharPixel, decoded));
        for (size_t pixel = 0; pixel < sizeof(decoded); pixel += 4) {
            assert(decoded[pixel] >= 248 && decoded[pixel + 1] <= 7 && decoded[pixel + 2] <= 7);
            assert(abs((int)decoded[pixel + 3] - (index ? 128 : 255)) <= 9);
        }
        DestroyMagickWand(wand);
    }
}

/** Round-trips three DX10 array profiles, including odd edges and separate layer alpha. */
static void dds_arrays(const char *path)
{
    enum { WIDTH = 7, HEIGHT = 5, SIZE = WIDTH * HEIGHT * 4 };
    const char *formats[] = {"dds-bc1", "dds-bc2", "dds-bc3"};
    uint8_t samples[2][SIZE];
    for (unsigned mode = 0; mode < 3; mode++) {
        for (unsigned layer = 0; layer < 2; layer++) {
            for (size_t pixel = 0; pixel < SIZE; pixel += 4) {
                samples[layer][pixel] = layer ? 0 : 255;
                samples[layer][pixel + 1] = 0;
                samples[layer][pixel + 2] = layer ? 255 : 0;
                samples[layer][pixel + 3] = mode ? (layer ? 187 : 68) : 255;
            }
        }
        FILE *file = fopen(path, "wb");
        assert(file && image_texture_write_array_header(file, formats[mode], WIDTH, HEIGHT, 2));
        if (!mode) {
            samples[0][3] = 127;
            assert(!image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[0], formats[mode]));
            samples[0][3] = 255;
        }
        assert(image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[0], formats[mode]));
        assert(image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[1], formats[mode]));
        assert(!fclose(file) && image_texture_is_dds_array(path));
        uint32_t width, height, count;
        for (unsigned layer = 0; layer < 2; layer++) {
            uint8_t *pixels = image_texture_read_page(path, "dds", layer, &width, &height, &count);
            assert(pixels && width == WIDTH && height == HEIGHT && count == 2);
            for (size_t sample = 0; sample < SIZE; sample++) {
                assert(abs((int)pixels[sample] - samples[layer][sample]) <= 8);
            }
            g_free(pixels);
        }
        assert(!image_texture_read_page(path, "dds", 2, &width, &height, &count));
        file = fopen(path, "ab");
        assert(file && fputc(0, file) != EOF && !fclose(file));
        assert(!image_texture_read_page(path, "dds", 1, &width, &height, &count));
    }
}

/** Checks sRGB BC1–BC3 KTX stills and arrays using independent header assertions. */
static void ktx_bc_roundtrip(const char *path)
{
    enum { WIDTH = 7, HEIGHT = 5, SIZE = WIDTH * HEIGHT * 4 };
    const char *formats[] = {"ktx-bc1", "ktx-bc2", "ktx-bc3"};
    uint8_t samples[2][SIZE];
    for (unsigned mode = 0; mode < 3; mode++) {
        for (unsigned layer = 0; layer < 2; layer++) {
            for (size_t index = 0; index < SIZE; index += 4) {
                samples[layer][index] = layer ? 0 : 255;
                samples[layer][index + 1] = 0;
                samples[layer][index + 2] = layer ? 255 : 0;
                samples[layer][index + 3] = mode ? (layer ? 187 : 68) : 255;
            }
        }
        assert(fixture_texture_write(path, formats[mode], WIDTH, HEIGHT, samples[0]));
        uint32_t width, height, count;
        uint8_t *pixels = image_texture_read_page(path, "ktx", 0, &width, &height, &count);
        assert(pixels && width == WIDTH && height == HEIGHT && count == 1);
        for (size_t index = 0; index < SIZE; index++) {
            assert(abs((int)pixels[index] - samples[0][index]) <= 8);
        }
        g_free(pixels);
        FILE *file = fopen(path, "wb");
        assert(file && image_texture_write_array_header(file, formats[mode], WIDTH, HEIGHT, 2));
        assert(image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[0], formats[mode]));
        assert(image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[1], formats[mode]));
        assert(!fclose(file));
        file = fopen(path, "rb");
        uint8_t header[96];
        assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
        assert(!memcmp(header + 16, "\0\0\0\0\1\0\0\0\0\0\0\0", 12));
        assert(header[28] == 0x4d + mode && header[29] == 0x8c);
        assert(header[48] == 2 && header[52] == 1 && header[56] == 1);
        assert(header[92] == (mode ? 128 : 64));
        assert(!fseek(file, 0, SEEK_END) && ftell(file) == (mode ? 224 : 160));
        assert(!fclose(file));
        for (unsigned layer = 0; layer < 2; layer++) {
            pixels = image_texture_read_page(path, "ktx", layer, &width, &height, &count);
            assert(pixels && width == WIDTH && height == HEIGHT && count == 2);
            for (size_t index = 0; index < SIZE; index++) {
                assert(abs((int)pixels[index] - samples[layer][index]) <= 8);
            }
            g_free(pixels);
        }
        assert(!image_texture_read_page(path, "ktx", 2, &width, &height, &count));
        file = fopen(path, "ab");
        assert(file && fputc(0, file) != EOF && !fclose(file));
        assert(!image_texture_read_page(path, "ktx", 1, &width, &height, &count));
        assert(!truncate(path, mode ? 223 : 159));
        assert(!image_texture_read_page(path, "ktx", 0, &width, &height, &count));
    }
}

/** Checks KTX2 BC still and array output, alignment, descriptors and decoded layers. */
static void ktx2_bc_roundtrip(const char *path)
{
    enum { WIDTH = 7, HEIGHT = 5, SIZE = WIDTH * HEIGHT * 4 };
    const char *formats[] = {"ktx2-bc1", "ktx2-bc2", "ktx2-bc3"};
    for (unsigned mode = 0; mode < 3; mode++) {
        uint8_t samples[2][SIZE];
        for (unsigned layer = 0; layer < 2; layer++) {
            for (size_t index = 0; index < SIZE; index += 4) {
                samples[layer][index] = layer ? 0 : 255;
                samples[layer][index + 1] = 0;
                samples[layer][index + 2] = layer ? 255 : 0;
                samples[layer][index + 3] = mode ? 68 : 255;
            }
        }
        assert(fixture_texture_write(path, formats[mode], WIDTH, HEIGHT, samples[0]));
        uint32_t width, height, count;
        uint8_t *pixels = image_texture_read_page(path, "ktx2", 0, &width, &height, &count);
        assert(pixels && width == WIDTH && height == HEIGHT && count == 1);
        for (size_t index = 0; index < SIZE; index++) {
            assert(abs((int)pixels[index] - samples[0][index]) <= 8);
        }
        g_free(pixels);
        FILE *file = fopen(path, "wb");
        assert(file && image_texture_write_array_header(file, formats[mode], WIDTH, HEIGHT, 2));
        assert(image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[0], formats[mode]));
        assert(image_raster_write_dds_layer(file, WIDTH, HEIGHT, samples[1], formats[mode]));
        assert(!fclose(file));
        file = fopen(path, "rb");
        uint8_t header[148];
        assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
        assert(header[12] == 134 + mode * 2 && header[32] == 2);
        assert(header[52] == (mode ? 60 : 44) && header[80] == (mode ? 176 : 152));
        assert(header[116] == 128 + mode && header[118] == 2 && header[120] == 3);
        assert(!fclose(file));
        for (unsigned layer = 0; layer < 2; layer++) {
            pixels = image_texture_read_page(path, "ktx2", layer, &width, &height, &count);
            assert(pixels && width == WIDTH && height == HEIGHT && count == 2);
            for (size_t index = 0; index < SIZE; index++) {
                assert(abs((int)pixels[index] - samples[layer][index]) <= 8);
            }
            g_free(pixels);
        }
        assert(!image_texture_read_page(path, "ktx2", 2, &width, &height, &count));
        file = fopen(path, "ab");
        assert(file && fputc(0, file) != EOF && !fclose(file));
        assert(!image_texture_read_page(path, "ktx2", 0, &width, &height, &count));
        assert(!truncate(path, mode ? 303 : 215));
        assert(!image_texture_read_page(path, "ktx2", 0, &width, &height, &count));
    }
}

/** Checks exact zlib KTX2 round-trip and rejection of trailing compressed bytes. */
static void texture_roundtrip(const char *path)
{
    uint8_t pixels[16 * 12 * 4];
    for (size_t index = 0; index < sizeof(pixels); index++) {
        pixels[index] = (uint8_t)(index * 7);
    }
    assert(image_texture_write(path, "ktx2-zlib", 16, 12, pixels));
    uint32_t width, height, count;
    uint8_t *decoded = image_texture_read_page(path, "ktx2", 0, &width, &height, &count);
    assert(decoded && width == 16 && height == 12 && count == 1);
    assert(!memcmp(pixels, decoded, sizeof(pixels)));
    g_free(decoded);
    FILE *file = fopen(path, "ab");
    assert(file && fputc(0, file) != EOF && !fclose(file));
    assert(!image_texture_read(path, "ktx2", &width, &height));
}

/** Constructs a two-layer zlib KTX2 fixture and checks bounded layer selection. */
static void compressed_array(const char *path)
{
    uint8_t samples[128];
    memset(samples, 17, 64);
    memset(samples + 64, 191, 64);
    uint8_t compressed[256];
    unsigned long length = sizeof(compressed);
    assert(compress2(compressed, &length, samples, sizeof(samples), Z_BEST_SPEED) == Z_OK);
    assert(length < 256);
    FILE *file = fopen(path, "wb");
    assert(file && image_texture_write_array_header(file, "ktx2", 4, 4, 2));
    assert(fwrite(compressed, 1, length, file) == length);
    assert(!fseek(file, 44, SEEK_SET) && fputc(3, file) != EOF);
    assert(!fseek(file, 88, SEEK_SET) && fputc((int)length, file) != EOF);
    assert(!fclose(file));
    for (unsigned page = 0; page < 2; page++) {
        uint32_t width, height, count;
        uint8_t *pixels = image_texture_read_page(path, "ktx2", page, &width, &height, &count);
        assert(pixels && width == 4 && height == 4 && count == 2);
        assert(!memcmp(pixels, samples + page * 64, 64));
        g_free(pixels);
    }
    uint32_t width, height, count;
    assert(!image_texture_read_page(path, "ktx2", 2, &width, &height, &count));
    file = fopen(path, "r+b");
    assert(file && !fseek(file, 96, SEEK_SET) && fputc(127, file) != EOF && !fclose(file));
    assert(!image_texture_read_page(path, "ktx2", 0, &width, &height, &count));
}

/** Authors two compressed layers and verifies exact selected samples and count. */
static void write_compressed_array(const char *path)
{
    uint8_t samples[2][64];
    memset(samples[0], 29, 64);
    memset(samples[1], 203, 64);
    FILE *file = fopen(path, "wb");
    ImageTextureZlibWriter writer;
    assert(file && image_texture_zlib_begin(&writer, file, 4, 4, 2));
    assert(!image_texture_zlib_append(&writer, file, samples[0], 63));
    assert(image_texture_zlib_append(&writer, file, samples[0], 64));
    assert(image_texture_zlib_append(&writer, file, samples[1], 64));
    assert(!image_texture_zlib_append(&writer, file, samples[1], 64));
    assert(image_texture_zlib_finish(&writer, file, true) && !fclose(file));
    for (unsigned page = 0; page < 2; page++) {
        uint32_t width, height, count;
        uint8_t *pixels = image_texture_read_page(path, "ktx2", page, &width, &height, &count);
        assert(pixels && width == 4 && height == 4 && count == 2);
        assert(!memcmp(pixels, samples[page], 64));
        g_free(pixels);
    }
    file = fopen(path, "wb");
    assert(file && image_texture_zlib_begin(&writer, file, 4, 4, 2));
    assert(image_texture_zlib_append(&writer, file, samples[0], 64));
    assert(!image_texture_zlib_finish(&writer, file, true) && !writer.active && !fclose(file));
}

/** Verifies streaming Zstandard layer selection, frame integrity, and writer cleanup. */
static void zstd_roundtrip(const char *path)
{
    enum { WIDTH = 257, HEIGHT = 129, SIZE = WIDTH * HEIGHT * 4 };
    uint8_t *samples = g_try_malloc(SIZE * 2);
    assert(samples);
    uint32_t state = 1;
    for (size_t index = 0; index < SIZE * 2; index++) {
        state = state * 1664525U + 1013904223U;
        samples[index] = (uint8_t)(state >> 24);
    }
    uint32_t width, height, count;
    assert(image_texture_write(path, "ktx2-zstd", WIDTH, HEIGHT, samples));
    uint8_t *pixels = image_texture_read_page(path, "ktx2", 0, &width, &height, &count);
    assert(pixels && width == WIDTH && height == HEIGHT && count == 1);
    assert(!memcmp(pixels, samples, SIZE));
    g_free(pixels);
    FILE *file = fopen(path, "wb");
    ImageTextureZstdWriter writer;
    assert(file && image_texture_zstd_begin(&writer, file, WIDTH, HEIGHT, 2));
    assert(!image_texture_zstd_append(&writer, file, samples, SIZE - 1));
    assert(image_texture_zstd_append(&writer, file, samples, SIZE));
    assert(image_texture_zstd_append(&writer, file, samples + SIZE, SIZE));
    assert(!image_texture_zstd_append(&writer, file, samples, SIZE));
    assert(image_texture_zstd_finish(&writer, file, true) && !writer.context && !fclose(file));
    for (unsigned page = 0; page < 2; page++) {
        pixels = image_texture_read_page(path, "ktx2", page, &width, &height, &count);
        assert(pixels && width == WIDTH && height == HEIGHT && count == 2);
        assert(!memcmp(pixels, samples + page * SIZE, SIZE));
        g_free(pixels);
    }
    assert(!image_texture_read_page(path, "ktx2", 2, &width, &height, &count));
    file = fopen(path, "r+b");
    assert(file && !fseek(file, -1, SEEK_END));
    int checksum = fgetc(file);
    assert(checksum != EOF && !fseek(file, -1, SEEK_END));
    assert(fputc(checksum ^ 1, file) != EOF && !fclose(file));
    assert(!image_texture_read(path, "ktx2", &width, &height));
    assert(image_texture_write(path, "ktx2-zstd", WIDTH, HEIGHT, samples));
    file = fopen(path, "ab");
    assert(file && fputc(0, file) != EOF && !fclose(file));
    assert(!image_texture_read(path, "ktx2", &width, &height));
    file = fopen(path, "wb");
    assert(file && image_texture_zstd_begin(&writer, file, WIDTH, HEIGHT, 2));
    assert(image_texture_zstd_append(&writer, file, samples, SIZE));
    assert(!image_texture_zstd_finish(&writer, file, true) && !writer.context && !fclose(file));
    g_free(samples);
}

/** Checks extended-length JP2 extraction and malformed marker rejection. */
static void codestream_framing(const char *source, const char *target)
{
    uint8_t box[] = {0, 0, 0, 12, 'j', 'P', ' ', ' ', 13, 10, 135, 10,
                     0, 0, 0, 1, 'j', 'p', '2', 'c', 0, 0, 0, 0, 0, 0, 0, 22,
                     255, 79, 255, 81, 255, 217};
    FILE *file = fopen(source, "wb");
    assert(file && fwrite(box, 1, sizeof(box), file) == sizeof(box) && !fclose(file));
    assert(image_jp2_extract_codestream(source, target));
    uint8_t actual[6];
    file = fopen(target, "rb");
    assert(file && fread(actual, 1, sizeof(actual), file) == sizeof(actual));
    assert(fgetc(file) == EOF && !fclose(file));
    assert(!memcmp(actual, box + sizeof(box) - 6, sizeof(actual)));
    box[sizeof(box) - 1] = 0;
    file = fopen(source, "wb");
    assert(file && fwrite(box, 1, sizeof(box), file) == sizeof(box) && !fclose(file));
    assert(!image_jp2_extract_codestream(source, target));
}

/** Runs the focused native variant regressions in a private temporary directory. */
int main(void)
{
    char directory[] = "/tmp/imagekit-variants-XXXXXX";
    assert(mkdtemp(directory));
    char source[128], target[128];
    assert(snprintf(source, sizeof(source), "%s/source", directory) > 0);
    assert(snprintf(target, sizeof(target), "%s/target", directory) > 0);
    MagickWandGenesis();
    legacy_reference();
    icon_roundtrip(target);
    jp2_icon_roundtrip(target);
    monochrome_icon(target);
    monochrome_mask_fallback(target);
    bitmap_icon(target);
    bitmap_rgb565(target);
    indexed_bitmap_roundtrip(target);
    rle_bitmap_roundtrip(target);
    adobe_roundtrip(target, "PSD");
    adobe_roundtrip(target, "PSB");
    dds_roundtrip(target);
    dds_arrays(target);
    ktx_bc_roundtrip(target);
    ktx2_bc_roundtrip(target);
    texture_roundtrip(target);
    compressed_array(target);
    write_compressed_array(target);
    zstd_roundtrip(target);
    codestream_framing(source, target);
    MagickWandTerminus();
    assert(!unlink(source) && !unlink(target) && !rmdir(directory));
    return 0;
}
