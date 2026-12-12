#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include <MagickWand/MagickWand.h>
#include <png.h>

#include "bridge.h"
#include "collection-writer.h"
#include "ktx-basis.h"
#include "texture-codecs.h"

/** Writes the big-endian staging record field. */
static void write_number(FILE *file, uint32_t number)
{
    uint8_t bytes[] = {number >> 24, number >> 16, number >> 8, number};
    assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
}

/** Returns one distinguishable color within the selected block format's channel contract. */
static void sample_color(unsigned index, const char *profile, uint8_t color[4])
{
    if (!strncmp(profile, "basis-", 6)) {
        static const uint8_t colors[][4] = {
            {240, 24, 24, 255}, {24, 240, 24, 255},
            {24, 24, 240, 255}, {224, 224, 224, 255},
        };
        memcpy(color, colors[index % 4], 4);
        return;
    }
    bool data = !strncmp(profile, "bc4", 3) || !strncmp(profile, "bc5", 3);
    color[0] = (uint8_t)(index * 31);
    color[1] = !strncmp(profile, "bc4", 3) ? 0 : 50;
    color[2] = data ? 0 : 160;
    color[3] = 255;
}

/** Generates staged surfaces in public level-first, face-second order. */
static void stage_images(const char *path, unsigned faces, unsigned levels, unsigned layers,
                         const char *profile, bool invalid)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    unsigned count = faces * levels * layers;
    write_number(file, 0x49415331);
    write_number(file, count);
    write_number(file, 0);
    for (unsigned index = 0; index < count; index++) {
        unsigned level = index / (faces * layers);
        unsigned width = (faces == 6 ? 7 : 9) >> level;
        unsigned height = (faces == 6 ? 7 : 5) >> level;
        width = width ? width : 1;
        height = height ? height : 1;
        if (invalid && index == 1) {
            width++;
        }
        uint8_t samples[9 * 7 * 4], color[4];
        sample_color(index, profile, color);
        for (unsigned pixel = 0; pixel < width * height; pixel++) {
            memcpy(samples + 4 * pixel, color, 4);
        }
        png_image image = {0};
        image.version = PNG_IMAGE_VERSION;
        image.width = width;
        image.height = height;
        image.format = PNG_FORMAT_RGBA;
        png_alloc_size_t size = 0;
        assert(png_image_write_to_memory(&image, NULL, &size, 0, samples, 0, NULL));
        uint8_t *encoded = g_try_malloc(size);
        assert(encoded && png_image_write_to_memory(&image, encoded, &size, 0, samples, 0, NULL));
        write_number(file, 0);
        write_number(file, size);
        assert(fwrite(encoded, 1, size, file) == size);
        g_free(encoded);
        png_image_free(&image);
    }
    assert(!fclose(file));
}

/** Reads a little-endian container field for independent framing checks. */
static uint32_t read_number(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
        (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

/** Exercises real collection assembly, surface samples, and failed-output cleanup. */
static void verify_collection(const char *source, const char *target, const char *family,
                              unsigned faces, unsigned levels, unsigned layers, const char *profile)
{
    char format[48];
    const char *layout = layers > 1 ? (faces == 6 ?
        (levels > 1 ? "cube-array-mip-chain" : "cube-array") : "mip-array") : faces == 6 ?
        (levels == 1 ? "cubemap" : "cube-mip-chain") : "mip-chain";
    bool compressed = *profile != '\0';
    assert(snprintf(format, sizeof(format), "%s-%s%s%s", family, layout,
                    compressed ? "-" : "", profile) > 0);
    stage_images(source, faces, levels, layers, profile, false);
    assert(image_collection_available(format));
    assert(image_collection_write(source, target, format, 8, 13, 90, !compressed));
    if (layers > 1) {
        uint8_t header[148];
        FILE *header_file = fopen(target, "rb");
        assert(header_file && fread(header, 1, sizeof(header), header_file) == sizeof(header));
        assert(!fclose(header_file));
        if (!strcmp(family, "dds")) {
            assert(read_number(header + 140) == layers);
            assert(!!(read_number(header + 136) & 4) == (faces == 6));
        } else if (!strcmp(family, "ktx")) {
            assert(read_number(header + 48) == layers && read_number(header + 52) == faces);
        } else {
            assert(read_number(header + 32) == layers && read_number(header + 36) == faces);
        }
    }
    unsigned count = faces * levels * layers;
    unsigned tolerance = !compressed ? 0 : !strncmp(profile, "bc4", 3) ||
        !strncmp(profile, "bc5", 3) ? 2 : 9;
    for (unsigned index = 0; index < count; index++) {
        unsigned level = index / (faces * layers);
        unsigned w = (faces == 6 ? 7 : 9) >> level;
        unsigned h = (faces == 6 ? 7 : 5) >> level;
        uint32_t width, height, pages;
        uint8_t *pixels = image_texture_read_page(target, family, index, &width, &height, &pages);
        assert(pixels && width == (w ? w : 1) && height == (h ? h : 1) && pages == count);
        uint8_t color[4];
        sample_color(index, profile, color);
        for (unsigned pixel = 0; pixel < width * height; pixel++) {
            for (unsigned channel = 0; channel < 4; channel++) {
                assert(abs((int)pixels[4 * pixel + channel] - color[channel]) <= (int)tolerance);
            }
        }
        g_free(pixels);
    }
    uint32_t w, h, pages;
    assert(!image_texture_read_page(target, family, count, &w, &h, &pages));
    FILE *file = fopen(target, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length > 0 && !fclose(file) && !truncate(target, length - 1));
    assert(!image_texture_read_page(target, family, 0, &w, &h, &pages));
    stage_images(source, faces, levels, layers, profile, true);
    assert(!image_collection_write(source, target, format, 8, 13, 90, !compressed));
    assert(access(target, F_OK) != 0);
    if (compressed) {
        stage_images(source, faces, levels, layers, profile, false);
        assert(!image_collection_write(source, target, format, 8, 13, 90, true));
        assert(access(target, F_OK) != 0);
    }
}

/** Verifies the lossless outer stream preserves the exact encoded BC payload. */
static void verify_supercompression(const char *source, const char *target,
                                     const char *profile, bool zstd)
{
    char format[48], payload[24];
    assert(snprintf(format, sizeof(format), "ktx2-%s-%s", profile,
                    zstd ? "zstd" : "zlib") > 0);
    assert(snprintf(payload, sizeof(payload), "ktx2-%s", profile) > 0);
    assert(image_collection_available(format));
    for (unsigned layers = 1; layers <= 2; layers++) {
        uint8_t expected[192];
        size_t total = 0;
        for (unsigned layer = 0; layer < layers; layer++) {
            uint8_t color[4], samples[9 * 5 * 4];
            sample_color(layer, profile, color);
            for (unsigned pixel = 0; pixel < 45; pixel++) {
                memcpy(samples + 4 * pixel, color, 4);
            }
            size_t size = 0;
            uint8_t *blocks = image_texture_pack_bc_layer(9, 5, samples, payload, &size);
            assert(blocks && total + size <= sizeof(expected));
            memcpy(expected + total, blocks, size);
            total += size;
            g_free(blocks);
            if (layers == 1) {
                assert(image_texture_write(target, format, 9, 5, samples));
            }
        }
        if (layers > 1) {
            stage_images(source, 1, 1, layers, profile, false);
            assert(image_collection_write(source, target, format, 8, 13, 90, false));
        }
        FILE *file = fopen(target, "rb");
        uint8_t header[104];
        assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
        assert(read_number(header + 44) == (zstd ? 2U : 3U));
        assert(read_number(header + 32) == (layers == 1 ? 0U : layers));
        assert(read_number(header + 96) == total);
        uint32_t offset = read_number(header + 80);
        assert(offset == 104 + read_number(header + 52));
        size_t encoded_size = read_number(header + 88);
        uint8_t *encoded = g_try_malloc(encoded_size);
        assert(encoded && !fseek(file, offset, SEEK_SET));
        assert(fread(encoded, 1, encoded_size, file) == encoded_size && fgetc(file) == EOF);
        assert(!fclose(file));
        uint8_t actual[192];
        if (zstd) {
            assert(ZSTD_decompress(actual, sizeof(actual), encoded, encoded_size) == total);
        } else {
            uLongf actual_size = sizeof(actual);
            assert(uncompress(actual, &actual_size, encoded, encoded_size) == Z_OK);
            assert(actual_size == total);
        }
        assert(!memcmp(actual, expected, total));
        g_free(encoded);
        for (unsigned layer = 0; layer < layers; layer++) {
            uint32_t width, height, count;
            uint8_t color[4];
            sample_color(layer, profile, color);
            uint8_t *pixels = image_texture_read_page(target, "ktx2", layer,
                &width, &height, &count);
            assert(pixels && width == 9 && height == 5 && count == layers);
            for (unsigned pixel = 0; pixel < 45; pixel++) {
                for (unsigned channel = 0; channel < 4; channel++) {
                    assert(abs((int)pixels[4 * pixel + channel] - color[channel]) <= 9);
                }
            }
            g_free(pixels);
        }
        assert(!truncate(target, (off_t)(offset + encoded_size - 1)));
        uint32_t width, height, count;
        assert(!image_texture_read_page(target, "ktx2", 0, &width, &height, &count));
    }
    stage_images(source, 1, 1, 2, profile, true);
    assert(!image_collection_write(source, target, format, 8, 13, 90, false));
    assert(access(target, F_OK) != 0);
    stage_images(source, 1, 1, 2, profile, false);
    assert(!image_collection_write(source, target, format, 8, 13, 90, true));
    assert(access(target, F_OK) != 0);
}

/** Verifies each Basis collection geometry with distinct, independently selected surfaces. */
static void verify_basis_collection(const char *source, const char *target,
                                     const char *layout, const char *profile,
                                     unsigned faces, unsigned levels, unsigned layers)
{
    char selector[80];
    int length = snprintf(selector, sizeof(selector), "ktx2-%s%s", layout, profile);
    assert(length > 0 && (size_t)length < sizeof(selector));
    assert(image_collection_available(selector));
    stage_images(source, faces, levels, layers, profile, false);
    assert(image_collection_write(source, target, selector, 8, 13, 90, false));
    assert(image_basis_signature(target));
    unsigned count = faces * levels * layers;
    for (unsigned index = 0; index < count; index++) {
        unsigned level = index / (faces * layers);
        unsigned w = (faces == 6 ? 7 : 9) >> level;
        unsigned h = (faces == 6 ? 7 : 5) >> level;
        uint32_t width, height, pages;
        uint8_t *pixels = image_basis_read(target, index, &width, &height, &pages);
        assert(pixels && pages == count && width == (w ? w : 1) && height == (h ? h : 1));
        uint8_t expected[4];
        sample_color(index, profile, expected);
        for (unsigned pixel = 0; pixel < width * height; pixel++) {
            for (unsigned channel = 0; channel < 3; channel++) {
                assert(abs((int)pixels[4 * pixel + channel] - expected[channel]) <= 64);
            }
            assert(pixels[4 * pixel + 3] == 255);
        }
        g_free(pixels);
    }
    uint32_t width, height, pages;
    assert(!image_basis_read(target, count, &width, &height, &pages));
    assert(!unlink(target));
    stage_images(source, faces, levels, layers, profile, true);
    assert(!image_collection_write(source, target, selector, 8, 13, 90, false));
    assert(access(target, F_OK) != 0);
}

/** Runs all supported container, geometry, and block profiles on actual staged PNGs. */
int main(int argc, char **argv)
{
    (void)argc;
    if (VIPS_INIT(argv[0])) {
        return 1;
    }
    MagickWandGenesis();
    char source[] = "/tmp/image-texture-stage-XXXXXX";
    char target[] = "/tmp/image-texture-output-XXXXXX";
    int source_fd = mkstemp(source);
    int target_fd = mkstemp(target);
    assert(source_fd >= 0 && target_fd >= 0);
    assert(!close(source_fd) && !close(target_fd));
    const char *families[] = {"dds", "ktx", "ktx2"};
    const char *profiles[] = {"", "bc1", "bc2", "bc3", "bc4", "bc5", "bc4-snorm", "bc5-snorm"};
    for (unsigned family = 0; family < 3; family++) {
        for (unsigned profile = 0; profile < sizeof(profiles) / sizeof(profiles[0]); profile++) {
            verify_collection(source, target, families[family], 6, 1, 1, profiles[profile]);
            verify_collection(source, target, families[family], 1, 4, 1, profiles[profile]);
            verify_collection(source, target, families[family], 6, 3, 1, profiles[profile]);
            verify_collection(source, target, families[family], 6, 1, 2, profiles[profile]);
            verify_collection(source, target, families[family], 1, 4, 2, profiles[profile]);
            verify_collection(source, target, families[family], 6, 3, 2, profiles[profile]);
        }
    }
    for (unsigned profile = 1; profile < sizeof(profiles) / sizeof(profiles[0]); profile++) {
        verify_supercompression(source, target, profiles[profile], false);
        verify_supercompression(source, target, profiles[profile], true);
    }
    const char *basis_profiles[] = {"basis-etc1s", "basis-uastc", "basis-uastc-zstd"};
    for (unsigned index = 0; index < sizeof(basis_profiles) / sizeof(basis_profiles[0]); index++) {
        const char *profile = basis_profiles[index];
        verify_basis_collection(source, target, "", profile, 1, 1, 2);
        verify_basis_collection(source, target, "cubemap-", profile, 6, 1, 1);
        verify_basis_collection(source, target, "mip-chain-", profile, 1, 4, 1);
        verify_basis_collection(source, target, "cube-array-", profile, 6, 1, 2);
        verify_basis_collection(source, target, "cube-mip-chain-", profile, 6, 3, 1);
        verify_basis_collection(source, target, "mip-array-", profile, 1, 4, 2);
        verify_basis_collection(source, target, "cube-array-mip-chain-", profile, 6, 3, 2);
    }
    assert(image_codec_collection_available("dds"));
    assert(!image_codec_collection_available("dds-cubemap"));
    assert(!image_codec_collection_available("ktx2-cube-array-mip-chain-basis-uastc"));
    assert(!image_codec_collection_available("advanced-ktx2-cubemap-bc7-mode6"));
    assert(!image_collection_available("ktx2-bc9-zlib"));
    assert(!image_collection_available("dds-cube-mip-chain-bc9"));
    assert(!image_collection_available("ktx-cubemap-bc4-extra"));
    assert(!unlink(source));
    MagickWandTerminus();
    vips_shutdown();
    return 0;
}
