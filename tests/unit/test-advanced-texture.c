#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include "advanced-texture.h"
#include "bptc-reference.h"
#include "texture-fixtures.h"

/** Exercises all finite binary16 bit patterns and round-to-nearest tie cases. */
static void verify_half(void)
{
    for (unsigned index = 0; index <= 65535; index++) {
        float value = image_texture_half_to_float((uint16_t)index);
        uint16_t result = 0;
        if ((index & 0x7c00) == 0x7c00) {
            assert(!image_texture_float_to_half(value, &result));
        } else {
            assert(image_texture_float_to_half(value, &result) && result == index);
        }
    }
    uint16_t bits;
    assert(image_texture_float_to_half(1 + 1.0f / 2048, &bits) && bits == 0x3c00);
    assert(image_texture_float_to_half(1 + 3.0f / 2048, &bits) && bits == 0x3c02);
    assert(!image_texture_float_to_half(65505, &bits));
    assert(!image_texture_float_to_half(INFINITY, &bits));
    assert(!image_texture_float_to_half(NAN, &bits));
}

/** Reads one little-endian container field for independent header checks. */
static unsigned field(const unsigned char *bytes)
{
    return bytes[0] | (unsigned)bytes[1] << 8 | (unsigned)bytes[2] << 16 |
        (unsigned)bytes[3] << 24;
}

/** Checks ordinary floating-point texture headers, samples and malformed payload rejection. */
static void verify_profile(const char *path, const char *family, ImageAdvancedTextureFormat profile)
{
    enum { WIDTH = 7, HEIGHT = 5 };
    float samples[WIDTH * HEIGHT * 4];
    assert(profile == IMAGE_TEXTURE_RGBA16F || profile == IMAGE_TEXTURE_RGBA32F);
    for (unsigned pixel = 0; pixel < WIDTH * HEIGHT; pixel++) {
        float value = (float)(pixel % 4) / 3;
        samples[4 * pixel] = -0.25f + value;
        samples[4 * pixel + 1] = 1.5f;
        samples[4 * pixel + 2] = 4.0f;
        samples[4 * pixel + 3] = 0.75f;
    }
    assert(image_advanced_texture_write(path, family, profile, WIDTH, HEIGHT, 4, samples));
    assert(image_advanced_texture_format(path, family) == profile);
    FILE *file = fopen(path, "rb");
    unsigned char header[148];
    assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
    unsigned index = (unsigned)profile - 1;
    const unsigned dxgi[] = {10, 2};
    const unsigned gl[] = {0x881a, 0x8814};
    const unsigned vk[] = {97, 109};
    if (!strcmp(family, "dds")) {
        assert(field(header + 128) == dxgi[index]);
    } else if (!strcmp(family, "ktx")) {
        assert(field(header + 28) == gl[index]);
    } else {
        assert(field(header + 12) == vk[index]);
        assert(header[104 + 14] == 1);
    }
    assert(!fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length > 148 && !fclose(file));
    uint32_t width, height, count;
    ImageAdvancedTextureFormat actual;
    float *decoded = image_advanced_texture_read(path, family, 0, &width, &height, &count, &actual);
    assert(decoded && width == WIDTH && height == HEIGHT && count == 1 && actual == profile);
    for (unsigned sample = 0; sample < WIDTH * HEIGHT * 4; sample++) {
        float tolerance = profile == IMAGE_TEXTURE_RGBA32F ? 0 : 0.0005f;
        assert(fabsf(decoded[sample] - samples[sample]) <= tolerance);
    }
    g_free(decoded);
    assert(!image_advanced_texture_read(path, family, 1, &width, &height, &count, &actual));
    assert(!truncate(path, length - 1));
    assert(!image_advanced_texture_read(path, family, 0, &width, &height, &count, &actual));
    assert(!unlink(path));
    samples[0] = NAN;
    assert(!image_advanced_texture_write(path, family, profile, WIDTH, HEIGHT, 4, samples));
    assert(access(path, F_OK) != 0);
    samples[0] = 1;
    samples[3] = 1.1f;
    assert(!image_advanced_texture_write(path, family, profile, WIDTH, HEIGHT, 4, samples));
    assert(access(path, F_OK) != 0);
}

/** Writes one fixed-width little-endian container field for independent layout fixtures. */
static void set_field(uint8_t *bytes, unsigned value)
{
    for (unsigned index = 0; index < 4; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

/** Checks externally assembled two-layer, two-level float layouts and level-first selection. */
static void verify_layout(const char *path, const char *family)
{
    // Build from the standard still header, then independently assemble storage order.
    float samples[16] = {0};
    for (unsigned pixel = 0; pixel < 4; pixel++) {
        samples[4 * pixel + 3] = 1;
    }
    assert(image_advanced_texture_write(path, family, IMAGE_TEXTURE_RGBA32F, 2, 2, 4, samples));
    uint8_t header[208] = {0};
    size_t header_size = !strcmp(family, "dds") ? 148 : !strcmp(family, "ktx") ? 96 : 196;
    FILE *file = fopen(path, "rb");
    assert(file && fread(header, 1, header_size, file) == header_size && !fclose(file));
    file = fopen(path, "wb");
    assert(file);
    if (!strcmp(family, "dds")) {
        set_field(header + 8, 0x2100f);
        set_field(header + 28, 2);
        set_field(header + 108, 0x401008);
        set_field(header + 140, 2);
        assert(fwrite(header, 1, 148, file) == 148);
    } else if (!strcmp(family, "ktx")) {
        set_field(header + 48, 2);
        set_field(header + 56, 2);
        set_field(header + 92, 128);
        assert(fwrite(header, 1, 96, file) == 96);
    } else {
        uint8_t dfd[92], index[48] = {0}, padding[4] = {0};
        memcpy(dfd, header + 104, 92);
        set_field(header + 32, 2);
        set_field(header + 40, 2);
        set_field(header + 48, 128);
        set_field(index, 256);
        set_field(index + 8, 128);
        set_field(index + 16, 128);
        set_field(index + 24, 224);
        set_field(index + 32, 32);
        set_field(index + 40, 32);
        assert(fwrite(header, 1, 80, file) == 80);
        assert(fwrite(index, 1, 48, file) == 48);
        assert(fwrite(dfd, 1, 92, file) == 92);
        assert(fwrite(padding, 1, 4, file) == 4);
    }
    unsigned order[4] = {0, 2, 1, 3};
    if (!strcmp(family, "ktx")) {
        order[1] = 1;
        order[2] = 2;
    } else if (!strcmp(family, "ktx2")) {
        order[0] = 2;
        order[1] = 3;
        order[2] = 0;
        order[3] = 1;
    }
    for (unsigned item = 0; item < 4; item++) {
        unsigned page = order[item];
        unsigned pixels = page < 2 ? 4 : 1;
        if (!strcmp(family, "ktx") && item == 2) {
            uint8_t length[4] = {32, 0, 0, 0};
            assert(fwrite(length, 1, 4, file) == 4);
        }
        for (unsigned pixel = 0; pixel < pixels; pixel++) {
            float value[4] = {(float)page + 1, -0.25f, 2, 0.5f};
            uint8_t encoded[16];
            for (unsigned channel = 0; channel < 4; channel++) {
                uint32_t bits;
                memcpy(&bits, value + channel, 4);
                set_field(encoded + channel * 4, bits);
            }
            assert(fwrite(encoded, 1, sizeof(encoded), file) == sizeof(encoded));
        }
    }
    assert(!fclose(file));
    for (unsigned page = 0; page < 4; page++) {
        uint32_t width, height, count;
        ImageAdvancedTextureFormat format;
        float *decoded = image_advanced_texture_read(path, family, page,
            &width, &height, &count, &format);
        assert(decoded && count == 4 && width == (page < 2 ? 2 : 1) && height == width);
        assert(format == IMAGE_TEXTURE_RGBA32F);
        for (unsigned pixel = 0; pixel < width * height; pixel++) {
            assert(decoded[pixel * 4] == (float)page + 1 && decoded[pixel * 4 + 1] == -0.25f &&
                decoded[pixel * 4 + 2] == 2 && decoded[pixel * 4 + 3] == 0.5f);
        }
        g_free(decoded);
    }
    assert(!unlink(path));
}

/** Produces a deterministic byte stream for independent external decoder fixtures. */
static uint32_t random_word(uint32_t *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

/** Sets a small low-bit-first field in the fixture without using the production decoder. */
static void patch_bits(uint8_t block[16], unsigned offset, unsigned count, unsigned value)
{
    for (unsigned bit = 0; bit < count; bit++) {
        unsigned position = offset + bit;
        block[position / 8] &= (uint8_t)~(1U << (position % 8));
        block[position / 8] |= (uint8_t)(((value >> bit) & 1) << (position % 8));
    }
}

/** Compares every BPTC block mode to independent Mesa reference sample checksums. */
static void verify_bptc_modes(const char *path)
{
    static const unsigned bc6_codes[] = {0, 1, 2, 6, 10, 14, 18, 22, 26, 30, 3, 7, 11, 15};
    const unsigned identifiers[] = {99, 95, 96};
    const ImageAdvancedTextureFormat formats[] = {IMAGE_TEXTURE_BC7_SRGB,
        IMAGE_TEXTURE_BC6H_UFLOAT, IMAGE_TEXTURE_BC6H_SFLOAT};
    enum { BLOCKS = 128, WIDTH = BLOCKS * 4, HEIGHT = 4 };
    unsigned reference = 0;
    for (unsigned format = 0; format < 3; format++) {
        for (unsigned index = 0; index < (format ? 14U : 8U); index++) {
            unsigned code = format ? bc6_codes[index] : index;
            uint32_t state = 0x18d3a7c9U ^ (identifiers[format] << 16) ^ code;
            uint8_t header[148] = {'D', 'D', 'S', ' '};
            set_field(header + 4, 124);
            set_field(header + 8, 0x81007);
            set_field(header + 12, HEIGHT);
            set_field(header + 16, WIDTH);
            set_field(header + 20, BLOCKS * 16);
            set_field(header + 76, 32);
            set_field(header + 80, 4);
            memcpy(header + 84, "DX10", 4);
            set_field(header + 108, 0x1000);
            set_field(header + 128, identifiers[format]);
            set_field(header + 132, 3);
            set_field(header + 140, 1);
            set_field(header + 144, format ? 3 : 1);
            FILE *file = fopen(path, "wb");
            assert(file && fwrite(header, 1, sizeof(header), file) == sizeof(header));
            for (unsigned block_index = 0; block_index < BLOCKS; block_index++) {
                uint8_t block[16];
                for (unsigned byte = 0; byte < 16; byte++) {
                    block[byte] = (uint8_t)random_word(&state);
                }
                if (!format) {
                    patch_bits(block, 0, code + 1, 1U << code);
                    if (code == 0 || code == 1 || code == 2 || code == 3 || code == 7) {
                        unsigned bits = code ? 6 : 4;
                        patch_bits(block, code + 1, bits, block_index % (1U << bits));
                    }
                } else {
                    patch_bits(block, 0, code < 2 ? 2 : 5, code);
                    if (code != 3 && code != 7 && code != 11 && code != 15) {
                        patch_bits(block, 77, 5, block_index % 32);
                    }
                }
                assert(fwrite(block, 1, 16, file) == 16);
            }
            assert(!fclose(file));
            uint32_t width, height, pages;
            ImageAdvancedTextureFormat actual;
            float *pixels = image_advanced_texture_read(path, "dds", 0, &width, &height,
                &pages, &actual);
            assert(pixels && width == WIDTH && height == HEIGHT && pages == 1 &&
                actual == formats[format]);
            uint64_t hash = UINT64_C(0xcbf29ce484222325);
            for (size_t sample = 0; sample < (size_t)width * height * 4; sample++) {
                uint16_t value;
                if (format) {
                    assert(image_texture_float_to_half(pixels[sample] == 0 ? 0 : pixels[sample],
                        &value));
                } else {
                    value = (uint16_t)lroundf(pixels[sample] * 255);
                }
                hash = (hash ^ (value & 255)) * UINT64_C(0x100000001b3);
                if (format) {
                    hash = (hash ^ (value >> 8)) * UINT64_C(0x100000001b3);
                }
            }
            assert(hash == bptc_reference[reference++]);
            g_free(pixels);
        }
    }
    assert(reference == 36);
    FILE *file = fopen(path, "r+b");
    assert(file && !fseek(file, -16, SEEK_END) && fputc(19, file) != EOF && !fclose(file));
    uint32_t width, height, count;
    ImageAdvancedTextureFormat actual;
    assert(!image_advanced_texture_read(path, "dds", 0, &width, &height, &count, &actual));
    assert(!unlink(path));
}

/** Tests legacy RGBA8 and BC4 mip levels with each outer compressor. */
static void verify_legacy_supercompression(const char *path)
{
    uint8_t samples[8 * 8 * 4];
    for (unsigned index = 0; index < 64; index++) {
        samples[index * 4] = 128;
        samples[index * 4 + 1] = 0;
        samples[index * 4 + 2] = 0;
        samples[index * 4 + 3] = 255;
    }
    const char *formats[] = {"ktx2", "ktx2-bc4"};
    for (unsigned profile = 0; profile < 2; profile++) {
        for (unsigned scheme = 2; scheme <= 3; scheme++) {
            // Author a constant four-level fixture without resampling or generated mips.
            FILE *file = fopen(path, "wb");
            long offsets[128] = {0};
            assert(file && image_texture_write_surface_header(file, formats[profile],
                8, 8, 1, 4, offsets));
            for (unsigned level = 0; level < 4; level++) {
                unsigned edge = 8U >> level;
                assert(!fseek(file, offsets[level], SEEK_SET));
                if (profile == 0) {
                    assert(fwrite(samples, 4, edge * edge, file) == edge * edge);
                } else {
                    assert(image_texture_write_bc_layer(file, edge, edge, samples,
                        formats[profile]));
                }
            }
            assert(!fclose(file));
            assert(image_texture_supercompress_file(path, scheme));
            for (unsigned page = 0; page < 4; page++) {
                uint32_t width, height, count;
                uint8_t *pixels = image_texture_read_page(path, "ktx2", page,
                    &width, &height, &count);
                assert(pixels && width == (8U >> page) && height == width && count == 4);
                for (unsigned index = 0; index < width * height; index++) {
                    assert(abs((int)pixels[index * 4] - 128) <= 1);
                    assert(pixels[index * 4 + 1] == 0 && pixels[index * 4 + 2] == 0 &&
                        pixels[index * 4 + 3] == 255);
                }
                g_free(pixels);
            }
        }
    }
}

/** Reverses a single field in an independently constructed big-endian fixture. */
static void reverse_bytes(unsigned char *bytes, unsigned count)
{
    for (unsigned index = 0; index < count / 2; index++) {
        unsigned char temporary = bytes[index];
        bytes[index] = bytes[count - index - 1];
        bytes[count - index - 1] = temporary;
    }
}

/** Verifies external big-endian KTX1 headers, metadata, and float sample transport. */
static void verify_big_endian(const char *path, ImageAdvancedTextureFormat profile)
{
    float pixels[16] = {-0.25f, 2, 4, 1, 0.125f, 1, 3, 0.5f,
        0.5f, 2, 1, 0.25f, 1, 0, 8, 1};
    assert(image_advanced_texture_write(path, "ktx", profile, 2, 2, 4, pixels));
    FILE *file = fopen(path, "rb+");
    assert(file && !fseek(file, 0, SEEK_END));
    long size = ftell(file);
    unsigned char bytes[256];
    assert(size > 68 && size <= (long)sizeof(bytes) && !fseek(file, 0, SEEK_SET));
    assert(fread(bytes, 1, (size_t)size, file) == (size_t)size);
    unsigned metadata_length = field(bytes + 60);
    unsigned position = 64;
    while (position < 64 + metadata_length) {
        unsigned length = field(bytes + position);
        reverse_bytes(bytes + position, 4);
        position += 4 + ((length + 3) & ~3U);
    }
    assert(position == 64 + metadata_length);
    unsigned payload_size = field(bytes + position);
    assert(position + 4 + payload_size == (unsigned)size);
    for (unsigned index = 12; index < 64; index += 4) {
        reverse_bytes(bytes + index, 4);
    }
    // A zero mip count represents one stored base level.
    memset(bytes + 56, 0, 4);
    reverse_bytes(bytes + position, 4);
    unsigned scalar_size = profile == IMAGE_TEXTURE_RGBA16F ? 2 : 4;
    for (unsigned index = position + 4; index < (unsigned)size; index += scalar_size) {
        reverse_bytes(bytes + index, scalar_size);
    }
    assert(!fseek(file, 0, SEEK_SET));
    assert(fwrite(bytes, 1, (size_t)size, file) == (size_t)size && !fclose(file));
    uint32_t width, height, count;
    ImageAdvancedTextureFormat actual;
    float *decoded = image_advanced_texture_read(path, "ktx", 0, &width, &height, &count,
        &actual);
    assert(decoded && width == 2 && height == 2 && count == 1 && actual == profile);
    assert(!memcmp(decoded, pixels, sizeof(pixels)));
    g_free(decoded);
    assert(!unlink(path));
}

/** Exercises independent orientation, channel mapping and premultiplied-alpha fixtures. */
static void verify_external_metadata(const char *path)
{
    float samples[] = {0.125f, 0.25f, 0.5f, 0.5f, 0.25f, 0.125f, 1.0f, 0.5f};
    assert(image_advanced_texture_write(path, "ktx", IMAGE_TEXTURE_RGBA32F, 2, 1, 4, samples));
    uint8_t original[256], altered[256];
    FILE *file = fopen(path, "rb");
    assert(file);
    size_t length = fread(original, 1, sizeof(original), file);
    assert(length > 64 && !fclose(file));
    unsigned metadata = field(original + 60);
    unsigned position = 64 + metadata;
    assert(position + 4 + sizeof(samples) == length);
    memcpy(altered, original, position);
    // Replace the existing canonical orientation and append a separately framed swizzle.
    assert(!memcmp(altered + 68, "KTXorientation", 15));
    memcpy(altered + 83, "S=l,T=d", 8);
    const char entry[] = "KTXswizzle\0bgra";
    size_t padded = (sizeof(entry) + 3) & ~3U;
    set_field(altered + position, sizeof(entry));
    memset(altered + position + 4, 0, padded);
    memcpy(altered + position + 4, entry, sizeof(entry));
    set_field(altered + 60, metadata + 4 + padded);
    memcpy(altered + position + 4 + padded, original + position, length - position);
    file = fopen(path, "wb");
    assert(file && fwrite(altered, 1, length + 4 + padded, file) == length + 4 + padded &&
        !fclose(file));
    uint32_t width, height, count;
    ImageAdvancedTextureFormat actual;
    float *decoded = image_advanced_texture_read(path, "ktx", 0, &width, &height, &count, &actual);
    float expected[] = {1.0f, 0.125f, 0.25f, 0.5f, 0.5f, 0.25f, 0.125f, 0.5f};
    assert(decoded && !memcmp(decoded, expected, sizeof(expected)));
    g_free(decoded);
    // Reject malformed swizzle rather than silently interpreting channels.
    file = fopen(path, "r+b");
    assert(file && !fseek(file, position + 4 + 11, SEEK_SET) && fputc('x', file) != EOF &&
        !fclose(file));
    assert(!image_advanced_texture_read(path, "ktx", 0, &width, &height, &count, &actual));
    for (unsigned type = 0; type < 2; type++) {
        const char *family = type ? "ktx2" : "dds";
        assert(image_advanced_texture_write(path, family, IMAGE_TEXTURE_RGBA32F, 2, 1, 4, samples));
        file = fopen(path, "r+b");
        assert(file && !fseek(file, type ? 104 + 15 : 144, SEEK_SET) &&
            fputc(type ? 1 : 2, file) != EOF && !fclose(file));
        decoded = image_advanced_texture_read(path, family, 0, &width, &height, &count, &actual);
        float associated[] = {0.25f, 0.5f, 1, 0.5f, 0.5f, 0.25f, 2, 0.5f};
        assert(decoded && !memcmp(decoded, associated, sizeof(associated)));
        g_free(decoded);
    }
    // KTX2 uncompressed zero-level-count convention stores the base image.
    file = fopen(path, "r+b");
    assert(file && !fseek(file, 40, SEEK_SET) && fputc(0, file) != EOF && !fclose(file));
    decoded = image_advanced_texture_read(path, "ktx2", 0, &width, &height, &count, &actual);
    assert(decoded && count == 1);
    g_free(decoded);
    assert(!unlink(path));
}

/** Exercises every locally independent advanced still representation and selector. */
int main(void)
{
    char path[] = "/tmp/imagekit-advanced-texture-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    verify_half();
    verify_external_metadata(path);

    verify_big_endian(path, IMAGE_TEXTURE_RGBA16F);
    verify_big_endian(path, IMAGE_TEXTURE_RGBA32F);
    verify_legacy_supercompression(path);
    verify_bptc_modes(path);
    const char *families[] = {"dds", "ktx", "ktx2"};
    for (unsigned family = 0; family < 3; family++) {
        verify_layout(path, families[family]);

        for (unsigned profile = IMAGE_TEXTURE_RGBA16F; profile <= IMAGE_TEXTURE_RGBA32F; profile++) {
            ImageAdvancedTextureFormat format = (ImageAdvancedTextureFormat)profile;
            verify_profile(path, families[family], format);
        }
    }
    assert(image_advanced_texture_selector("dds", 8, "bc7-mode6") == IMAGE_TEXTURE_UNRECOGNIZED);
    assert(image_advanced_texture_selector("dds", 16, "bc6h-sfloat-mode11") == IMAGE_TEXTURE_UNRECOGNIZED);
    assert(image_advanced_texture_selector("ktx", 32, "none") == IMAGE_TEXTURE_RGBA32F);
    assert(image_advanced_texture_selector("ktx2", 16, "astc-hdr-12x12") == IMAGE_TEXTURE_UNRECOGNIZED);
    assert(image_advanced_texture_selector("ktx2", 32, "bc6h-sfloat-mode11") == IMAGE_TEXTURE_UNRECOGNIZED);
    assert(image_advanced_texture_selector("dds", 16, "astc-hdr-4x4") == IMAGE_TEXTURE_UNRECOGNIZED);
    return 0;
}
