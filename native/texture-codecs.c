#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texture-codecs.h"

#define TEXTURE_PIXEL_LIMIT (32ULL * 1024 * 1024)
#define TEXTURE_METADATA_LIMIT (1024 * 1024)

static const uint8_t ktx_magic[] = {0xab, 'K', 'T', 'X', ' ', '1', '1', 0xbb, 13, 10, 26, 10};
static const uint8_t ktx2_magic[] = {0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, 13, 10, 26, 10};
static const uint8_t astc_magic[] = {0x13, 0xab, 0xa1, 0x5c};

/** Reads an unsigned little-endian field without unaligned memory access. */
static uint32_t read_le(const uint8_t *bytes, unsigned count)
{
    uint32_t value = 0;
    for (unsigned index = 0; index < count; index++) {
        value |= (uint32_t)bytes[index] << (8 * index);
    }
    return value;
}

/** Stores an unsigned little-endian field of the requested width. */
static void write_le(uint8_t *bytes, uint64_t value, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

/** Returns the exact decoded byte length, or zero for excessive dimensions. */
static size_t pixel_bytes(uint32_t width, uint32_t height)
{
    if (!width || !height || width > 16384 || height > 16384 ||
        (uint64_t)width * height > TEXTURE_PIXEL_LIMIT) {
        return 0;
    }
    return (size_t)width * height * 4;
}

/** Builds the Khronos basic data format descriptor for straight-alpha sRGB RGBA8. */
static void rgba_descriptor(uint8_t descriptor[92])
{
    memset(descriptor, 0, 92);
    write_le(descriptor, 92, 4);
    write_le(descriptor + 8, 2, 2);
    write_le(descriptor + 10, 88, 2);
    descriptor[12] = 1; // RGBSDA
    descriptor[13] = 1; // BT.709 primaries
    descriptor[14] = 2; // sRGB transfer
    descriptor[20] = 4; // bytes per texel
    for (unsigned channel = 0; channel < 4; channel++) {
        uint8_t *sample = descriptor + 28 + 16 * channel;
        write_le(sample, 8 * channel, 2);
        sample[2] = 7; // bit length minus one
        sample[3] = channel == 3 ? 0x1f : channel; // linear alpha
        write_le(sample + 12, 255, 4);
    }
}

/** Validates key/value framing and accepts only supported texture orientation and swizzle. */
static bool read_metadata(FILE *file, uint32_t length, bool version2, bool *flip)
{
    if (length > TEXTURE_METADATA_LIMIT || length % 4) {
        return false;
    }
    bool seen_orientation = false;
    while (length) {
        uint8_t size_field[4];
        if (length < 4 || fread(size_field, 1, 4, file) != 4) {
            return false;
        }
        uint32_t size = read_le(size_field, 4);
        if (!size || size > length - 4) {
            return false;
        }
        uint32_t padded = (size + 3) & ~3U;
        if (padded > length - 4) {
            return false;
        }
        uint8_t *entry = malloc(padded);
        if (!entry) {
            return false;
        }
        bool valid = fread(entry, 1, padded, file) == padded;
        uint8_t *separator = valid ? memchr(entry, 0, size) : NULL;
        valid = separator && separator != entry;
        if (valid && !strcmp((char *)entry, "KTXorientation")) {
            const char *down = version2 ? "rd" : "S=r,T=d";
            const char *up = version2 ? "ru" : "S=r,T=u";
            size_t value_size = size - (size_t)(separator + 1 - entry);
            valid = !seen_orientation && value_size == strlen(down) + 1;
            if (valid && !memcmp(separator + 1, down, value_size)) {
                *flip = false;
            } else if (valid && !memcmp(separator + 1, up, value_size)) {
                *flip = true;
            } else {
                valid = false;
            }
            seen_orientation = true;
        } else if (valid && !strcmp((char *)entry, "KTXswizzle")) {
            valid = size - (size_t)(separator + 1 - entry) == 5 &&
                    !memcmp(separator + 1, "rgba", 5);
        }
        free(entry);
        if (!valid) {
            return false;
        }
        length -= 4 + padded;
    }
    return true;
}

/** Reads a single RGBA8 sRGB KTX level after validating every structural field. */
static uint8_t *read_ktx(FILE *file, bool version2, uint32_t *width, uint32_t *height,
                         unsigned page, uint32_t *count)
{
    uint8_t header[104];
    size_t header_size = version2 ? 104 : 64;
    if (fread(header, 1, header_size, file) != header_size ||
        memcmp(header, version2 ? ktx2_magic : ktx_magic, 12)) {
        return NULL;
    }
    bool flip = false;
    size_t size;
    uint32_t layers;
    if (version2) {
        *width = read_le(header + 20, 4);
        *height = read_le(header + 24, 4);
        size = pixel_bytes(*width, *height);
        layers = read_le(header + 32, 4);
        layers = layers ? layers : 1;
        uint32_t metadata_offset = read_le(header + 56, 4);
        uint32_t metadata_length = read_le(header + 60, 4);
        uint32_t offset = read_le(header + 80, 4);
        uint8_t actual[92], expected[92];
        rgba_descriptor(expected);
        if (!size || read_le(header + 12, 4) != 43 || read_le(header + 16, 4) != 1 ||
            read_le(header + 28, 4) || layers > 128 || page >= layers ||
            size > 134217728u / layers ||
            read_le(header + 36, 4) != 1 || read_le(header + 40, 4) != 1 ||
            read_le(header + 44, 4) || read_le(header + 48, 4) != 104 ||
            read_le(header + 52, 4) != sizeof(actual) ||
            read_le(header + 64, 4) || read_le(header + 68, 4) ||
            read_le(header + 72, 4) || read_le(header + 76, 4) ||
            read_le(header + 84, 4) || read_le(header + 88, 4) != size * layers ||
            read_le(header + 92, 4) || read_le(header + 96, 4) != size * layers ||
            read_le(header + 100, 4) || metadata_length > TEXTURE_METADATA_LIMIT ||
            (metadata_length ? metadata_offset != 196 : metadata_offset != 0) ||
            offset != 196 + metadata_length || offset % 4 ||
            fread(actual, 1, sizeof(actual), file) != sizeof(actual) ||
            memcmp(actual, expected, sizeof(actual)) ||
            !read_metadata(file, metadata_length, true, &flip)) {
            return NULL;
        }
    } else {
        *width = read_le(header + 36, 4);
        *height = read_le(header + 40, 4);
        size = pixel_bytes(*width, *height);
        layers = read_le(header + 48, 4);
        layers = layers ? layers : 1;
        uint8_t level_size[4];
        if (!size || read_le(header + 12, 4) != 0x04030201 ||
            read_le(header + 16, 4) != 0x1401 || read_le(header + 20, 4) != 1 ||
            read_le(header + 24, 4) != 0x1908 || read_le(header + 28, 4) != 0x8c43 ||
            read_le(header + 32, 4) != 0x1908 || read_le(header + 44, 4) ||
            layers > 128 || page >= layers || size > 134217728u / layers ||
            read_le(header + 52, 4) != 1 ||
            read_le(header + 56, 4) != 1 ||
            !read_metadata(file, read_le(header + 60, 4), false, &flip) ||
            fread(level_size, 1, 4, file) != 4 || read_le(level_size, 4) != size * layers) {
            return NULL;
        }
    }
    if (fseek(file, (long)(size * page), SEEK_CUR)) {
        return NULL;
    }
    uint8_t *pixels = malloc(size);
    if (!pixels) {
        return NULL;
    }
    size_t stride = (size_t)*width * 4;
    for (uint32_t row = 0; row < *height; row++) {
        uint32_t target = flip ? *height - 1 - row : row;
        if (fread(pixels + target * stride, 1, stride, file) != stride) {
            free(pixels);
            return NULL;
        }
    }
    long end = ftell(file);
    if (end < 0 || fseek(file, 0, SEEK_END) ||
        ftell(file) != end + (long)(size * (layers - page - 1))) {
        free(pixels);
        return NULL;
    }
    *count = layers;
    return pixels;
}

/** Writes an uncompressed, top-down, single-level sRGB KTX or KTX2 container. */
static bool write_ktx_header(FILE *file, bool version2, uint32_t width, uint32_t height,
                             size_t size, uint32_t layers)
{
    uint8_t header[104] = {0};
    if (version2) {
        memcpy(header, ktx2_magic, 12);
        write_le(header + 12, 43, 4); // VK_FORMAT_R8G8B8A8_SRGB
        write_le(header + 16, 1, 4);
        write_le(header + 20, width, 4);
        write_le(header + 24, height, 4);
        write_le(header + 32, layers > 1 ? layers : 0, 4);
        write_le(header + 36, 1, 4);
        write_le(header + 40, 1, 4);
        write_le(header + 48, 104, 4);
        write_le(header + 52, 92, 4);
        write_le(header + 80, 196, 8);
        write_le(header + 88, size * layers, 8);
        write_le(header + 96, size * layers, 8);
        uint8_t descriptor[92];
        rgba_descriptor(descriptor);
        if (fwrite(header, 1, sizeof(header), file) != sizeof(header) ||
            fwrite(descriptor, 1, sizeof(descriptor), file) != sizeof(descriptor)) {
            return false;
        }
    } else {
        memcpy(header, ktx_magic, 12);
        write_le(header + 12, 0x04030201, 4);
        write_le(header + 16, 0x1401, 4); // GL_UNSIGNED_BYTE
        write_le(header + 20, 1, 4);
        write_le(header + 24, 0x1908, 4); // GL_RGBA
        write_le(header + 28, 0x8c43, 4); // GL_SRGB8_ALPHA8
        write_le(header + 32, 0x1908, 4);
        write_le(header + 36, width, 4);
        write_le(header + 40, height, 4);
        write_le(header + 48, layers > 1 ? layers : 0, 4);
        write_le(header + 52, 1, 4);
        write_le(header + 56, 1, 4);
        const char orientation[] = "KTXorientation\0S=r,T=d";
        uint8_t metadata[28] = {0};
        write_le(metadata, sizeof(orientation), 4);
        memcpy(metadata + 4, orientation, sizeof(orientation));
        write_le(header + 60, sizeof(metadata), 4);
        uint8_t level[4];
        write_le(level, size * layers, 4);
        if (fwrite(header, 1, 64, file) != 64 ||
            fwrite(metadata, 1, sizeof(metadata), file) != sizeof(metadata) ||
            fwrite(level, 1, 4, file) != 4) {
            return false;
        }
    }
    return true;
}

/** Validates and decodes one 2D raw ASTC surface; the standalone file is assumed sRGB LDR. */
static uint8_t *read_astc(FILE *file, uint32_t *width, uint32_t *height)
{
    uint8_t header[16];
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, astc_magic, 4) || header[4] < 4 || header[4] > 12 ||
        header[5] < 4 || header[5] > 12 || header[6] != 1 || read_le(header + 13, 3) != 1) {
        return NULL;
    }
    *width = read_le(header + 7, 3);
    *height = read_le(header + 10, 3);
    size_t size = pixel_bytes(*width, *height);
    if (!size) {
        return NULL;
    }
    size_t length = (size_t)((*width + header[4] - 1) / header[4]) *
                    ((*height + header[5] - 1) / header[5]) * 16;
    uint8_t *blocks = malloc(length);
    uint8_t *pixels = malloc(size);
    bool valid = blocks && pixels && fread(blocks, 1, length, file) == length &&
                 fgetc(file) == EOF && !ferror(file) &&
                 image_texture_astc_decode(*width, *height, header[4], header[5],
                                           blocks, length, pixels);
    free(blocks);
    if (!valid) {
        free(pixels);
        return NULL;
    }
    return pixels;
}

/** Compresses a single LDR image to a standard 4x4 ASTC surface. */
static bool write_astc(FILE *file, uint32_t width, uint32_t height, const uint8_t *pixels)
{
    uint8_t header[16] = {0x13, 0xab, 0xa1, 0x5c, 4, 4, 1};
    write_le(header + 7, width, 3);
    write_le(header + 10, height, 3);
    header[13] = 1;
    size_t length = (size_t)((width + 3) / 4) * ((height + 3) / 4) * 16;
    uint8_t *blocks = malloc(length);
    bool success = blocks && image_texture_astc_encode(width, height, pixels, blocks, length) &&
                   fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
                   fwrite(blocks, 1, length, file) == length;
    free(blocks);
    return success;
}

/** Writes a DX10 DDS header for an uncompressed straight-alpha sRGB texture array. */
static bool write_dds_header(FILE *file, uint32_t width, uint32_t height, uint32_t count)
{
    uint8_t header[148] = {'D', 'D', 'S', ' '};
    write_le(header + 4, 124, 4);
    write_le(header + 8, 0x100f, 4); // caps, height, width, pitch, pixel format
    write_le(header + 12, height, 4);
    write_le(header + 16, width, 4);
    write_le(header + 20, width * 4, 4);
    write_le(header + 76, 32, 4);
    write_le(header + 80, 4, 4); // FOURCC
    memcpy(header + 84, "DX10", 4);
    write_le(header + 108, 0x1008, 4); // texture and complex
    write_le(header + 128, 29, 4); // DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
    write_le(header + 132, 3, 4); // TEXTURE2D
    write_le(header + 140, count, 4);
    write_le(header + 144, 1, 4); // straight alpha
    return fwrite(header, 1, sizeof(header), file) == sizeof(header);
}

/** Identifies DX10 RGBA8 sRGB DDS arrays without taking over existing DDS variants. */
bool image_texture_is_dds_array(const char *path)
{
    FILE *file = fopen(path, "rb");
    uint8_t header[148];
    bool result = file && fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header, "DDS ", 4) && !memcmp(header + 84, "DX10", 4) &&
        read_le(header + 128, 4) == 29 && read_le(header + 140, 4) > 1;
    if (file) {
        fclose(file);
    }
    return result;
}

/** Reads one layer of a bounded, uncompressed DDS DX10 array. */
static uint8_t *read_dds_array(FILE *file, unsigned page, uint32_t *width,
                               uint32_t *height, uint32_t *count)
{
    uint8_t header[148];
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "DDS ", 4) || memcmp(header + 84, "DX10", 4)) {
        return NULL;
    }
    *height = read_le(header + 12, 4);
    *width = read_le(header + 16, 4);
    uint32_t layers = read_le(header + 140, 4);
    size_t size = pixel_bytes(*width, *height);
    if (!size || layers < 2 || layers > 128 || page >= layers ||
        size > 134217728u / layers || read_le(header + 4, 4) != 124 ||
        read_le(header + 8, 4) != 0x100f || read_le(header + 20, 4) != *width * 4 ||
        read_le(header + 24, 4) || read_le(header + 28, 4) ||
        read_le(header + 76, 4) != 32 || read_le(header + 80, 4) != 4 ||
        read_le(header + 112, 4) || read_le(header + 128, 4) != 29 ||
        read_le(header + 132, 4) != 3 || read_le(header + 136, 4) ||
        read_le(header + 144, 4) != 1 || fseek(file, 0, SEEK_END) ||
        ftell(file) != (long)(148 + size * layers) ||
        fseek(file, (long)(148 + size * page), SEEK_SET)) {
        return NULL;
    }
    uint8_t *pixels = malloc(size);
    if (!pixels || fread(pixels, 1, size, file) != size) {
        free(pixels);
        return NULL;
    }
    *count = layers;
    return pixels;
}

/** Writes one validated array header before the caller streams its layers. */
bool image_texture_write_array_header(FILE *file, const char *format, uint32_t width,
                                      uint32_t height, uint32_t count)
{
    size_t size = pixel_bytes(width, height);
    if (!size || count < 2 || count > 128 || size > 134217728u / count) {
        return false;
    }
    if (!strcmp(format, "dds")) {
        return write_dds_header(file, width, height, count);
    }
    return (!strcmp(format, "ktx") || !strcmp(format, "ktx2")) &&
        write_ktx_header(file, !strcmp(format, "ktx2"), width, height, size, count);
}

/** Decodes one selected texture layer with checked geometry and payload length. */
uint8_t *image_texture_read_page(const char *path, const char *format, unsigned page,
                                 uint32_t *width, uint32_t *height, uint32_t *count)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return NULL;
    }
    uint8_t *pixels = NULL;
    *count = 1;
    if (!strcmp(format, "astc") && page == 0) {
        pixels = read_astc(file, width, height);
    } else if (!strcmp(format, "ktx") || !strcmp(format, "ktx2")) {
        pixels = read_ktx(file, !strcmp(format, "ktx2"), width, height, page, count);
    } else if (!strcmp(format, "dds")) {
        pixels = read_dds_array(file, page, width, height, count);
    }
    fclose(file);
    return pixels;
}

/** Decodes a supported texture file with checked geometry and exact payload length. */
uint8_t *image_texture_read(const char *path, const char *format, uint32_t *width,
                            uint32_t *height)
{
    uint32_t count;
    return image_texture_read_page(path, format, 0, width, height, &count);
}

/** Encodes a validated texture; removes an incomplete result if any write fails. */
bool image_texture_write(const char *path, const char *format, uint32_t width,
                         uint32_t height, const uint8_t *pixels)
{
    size_t size = pixel_bytes(width, height);
    if (!size || !pixels || (strcmp(format, "astc") && strcmp(format, "ktx") &&
                             strcmp(format, "ktx2"))) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool success = !strcmp(format, "astc") ? write_astc(file, width, height, pixels) :
        (write_ktx_header(file, !strcmp(format, "ktx2"), width, height, size, 1) &&
         fwrite(pixels, 1, size, file) == size);
    if (fclose(file) != 0) {
        success = false;
    }
    if (!success) {
        remove(path);
    }
    return success;
}
