#define _POSIX_C_SOURCE 200809L
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "advanced-texture.h"
#include "bptc-tables.h"
#include "collection-writer.h"
#include "texture-codecs.h"

#define ADVANCED_BYTE_LIMIT (128ULL * 1024 * 1024)
#define ADVANCED_MIP_LIMIT 15U
#define ADVANCED_SURFACE_LIMIT 128U
#define ADVANCED_METADATA_LIMIT (1024U * 1024)

_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24 &&
               FLT_MAX_EXP == 128, "Advanced textures require IEEE binary32 transport");

static const uint8_t ktx_magic[] = {0xab, 'K', 'T', 'X', ' ', '1', '1', 0xbb, 13, 10, 26, 10};
static const uint8_t ktx2_magic[] = {0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, 13, 10, 26, 10};
static const unsigned weights[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

/** Describes one native container's standardized format identifiers. */
typedef struct {
    ImageAdvancedTextureFormat format;
    uint32_t dxgi, gl, vk;
    unsigned bytes, model, transfer, block_x, block_y;
} TextureProfile;

static const TextureProfile profiles[] = {
    {IMAGE_TEXTURE_RGBA16F, 10, 0x881a, 97, 8, 1, 1, 1, 1},
    {IMAGE_TEXTURE_RGBA32F, 2, 0x8814, 109, 16, 1, 1, 1, 1},
    {IMAGE_TEXTURE_BC6H_UFLOAT, 95, 0x8e8f, 143, 16, 133, 1, 4, 4},
    {IMAGE_TEXTURE_BC6H_SFLOAT, 96, 0x8e8e, 144, 16, 133, 1, 4, 4},
    {IMAGE_TEXTURE_BC7_SRGB, 99, 0x8e8d, 146, 16, 134, 2, 4, 4},
    {IMAGE_TEXTURE_ASTC_HDR_4X4, 0, 0, 1000066000, 16, 162, 1, 4, 4},
    {IMAGE_TEXTURE_ASTC_HDR_5X4, 0, 0, 1000066001, 16, 162, 1, 5, 4},
    {IMAGE_TEXTURE_ASTC_HDR_5X5, 0, 0, 1000066002, 16, 162, 1, 5, 5},
    {IMAGE_TEXTURE_ASTC_HDR_6X5, 0, 0, 1000066003, 16, 162, 1, 6, 5},
    {IMAGE_TEXTURE_ASTC_HDR_6X6, 0, 0, 1000066004, 16, 162, 1, 6, 6},
    {IMAGE_TEXTURE_ASTC_HDR_8X5, 0, 0, 1000066005, 16, 162, 1, 8, 5},
    {IMAGE_TEXTURE_ASTC_HDR_8X6, 0, 0, 1000066006, 16, 162, 1, 8, 6},
    {IMAGE_TEXTURE_ASTC_HDR_8X8, 0, 0, 1000066007, 16, 162, 1, 8, 8},
    {IMAGE_TEXTURE_ASTC_HDR_10X5, 0, 0, 1000066008, 16, 162, 1, 10, 5},
    {IMAGE_TEXTURE_ASTC_HDR_10X6, 0, 0, 1000066009, 16, 162, 1, 10, 6},
    {IMAGE_TEXTURE_ASTC_HDR_10X8, 0, 0, 1000066010, 16, 162, 1, 10, 8},
    {IMAGE_TEXTURE_ASTC_HDR_10X10, 0, 0, 1000066011, 16, 162, 1, 10, 10},
    {IMAGE_TEXTURE_ASTC_HDR_12X10, 0, 0, 1000066012, 16, 162, 1, 12, 10},
    {IMAGE_TEXTURE_ASTC_HDR_12X12, 0, 0, 1000066013, 16, 162, 1, 12, 12},
    {IMAGE_TEXTURE_ASTC_SRGB_4X4, 0, 0x93d0, 158, 16, 162, 2, 4, 4},
    {IMAGE_TEXTURE_ASTC_SRGB_5X4, 0, 0x93d1, 160, 16, 162, 2, 5, 4},
    {IMAGE_TEXTURE_ASTC_SRGB_5X5, 0, 0x93d2, 162, 16, 162, 2, 5, 5},
    {IMAGE_TEXTURE_ASTC_SRGB_6X5, 0, 0x93d3, 164, 16, 162, 2, 6, 5},
    {IMAGE_TEXTURE_ASTC_SRGB_6X6, 0, 0x93d4, 166, 16, 162, 2, 6, 6},
    {IMAGE_TEXTURE_ASTC_SRGB_8X5, 0, 0x93d5, 168, 16, 162, 2, 8, 5},
    {IMAGE_TEXTURE_ASTC_SRGB_8X6, 0, 0x93d6, 170, 16, 162, 2, 8, 6},
    {IMAGE_TEXTURE_ASTC_SRGB_8X8, 0, 0x93d7, 172, 16, 162, 2, 8, 8},
    {IMAGE_TEXTURE_ASTC_SRGB_10X5, 0, 0x93d8, 174, 16, 162, 2, 10, 5},
    {IMAGE_TEXTURE_ASTC_SRGB_10X6, 0, 0x93d9, 176, 16, 162, 2, 10, 6},
    {IMAGE_TEXTURE_ASTC_SRGB_10X8, 0, 0x93da, 178, 16, 162, 2, 10, 8},
    {IMAGE_TEXTURE_ASTC_SRGB_10X10, 0, 0x93db, 180, 16, 162, 2, 10, 10},
    {IMAGE_TEXTURE_ASTC_SRGB_12X10, 0, 0x93dc, 182, 16, 162, 2, 12, 10},
    {IMAGE_TEXTURE_ASTC_SRGB_12X12, 0, 0x93dd, 184, 16, 162, 2, 12, 12},
    {IMAGE_TEXTURE_ASTC_LINEAR_4X4, 0, 0x93b0, 157, 16, 162, 1, 4, 4},
    {IMAGE_TEXTURE_ASTC_LINEAR_5X4, 0, 0x93b1, 159, 16, 162, 1, 5, 4},
    {IMAGE_TEXTURE_ASTC_LINEAR_5X5, 0, 0x93b2, 161, 16, 162, 1, 5, 5},
    {IMAGE_TEXTURE_ASTC_LINEAR_6X5, 0, 0x93b3, 163, 16, 162, 1, 6, 5},
    {IMAGE_TEXTURE_ASTC_LINEAR_6X6, 0, 0x93b4, 165, 16, 162, 1, 6, 6},
    {IMAGE_TEXTURE_ASTC_LINEAR_8X5, 0, 0x93b5, 167, 16, 162, 1, 8, 5},
    {IMAGE_TEXTURE_ASTC_LINEAR_8X6, 0, 0x93b6, 169, 16, 162, 1, 8, 6},
    {IMAGE_TEXTURE_ASTC_LINEAR_8X8, 0, 0x93b7, 171, 16, 162, 1, 8, 8},
    {IMAGE_TEXTURE_ASTC_LINEAR_10X5, 0, 0x93b8, 173, 16, 162, 1, 10, 5},
    {IMAGE_TEXTURE_ASTC_LINEAR_10X6, 0, 0x93b9, 175, 16, 162, 1, 10, 6},
    {IMAGE_TEXTURE_ASTC_LINEAR_10X8, 0, 0x93ba, 177, 16, 162, 1, 10, 8},
    {IMAGE_TEXTURE_ASTC_LINEAR_10X10, 0, 0x93bb, 179, 16, 162, 1, 10, 10},
    {IMAGE_TEXTURE_ASTC_LINEAR_12X10, 0, 0x93bc, 181, 16, 162, 1, 12, 10},
    {IMAGE_TEXTURE_ASTC_LINEAR_12X12, 0, 0x93bd, 183, 16, 162, 1, 12, 12},
    {IMAGE_TEXTURE_BC6H_UFLOAT_BALANCED, 95, 0x8e8f, 143, 16, 133, 1, 4, 4},
    {IMAGE_TEXTURE_BC6H_SFLOAT_BALANCED, 96, 0x8e8e, 144, 16, 133, 1, 4, 4},
    {IMAGE_TEXTURE_BC7_BALANCED, 99, 0x8e8d, 146, 16, 134, 2, 4, 4},
    {IMAGE_TEXTURE_BC7_LINEAR, 98, 0x8e8c, 145, 16, 134, 1, 4, 4},
    {IMAGE_TEXTURE_BC7_LINEAR_BALANCED, 98, 0x8e8c, 145, 16, 134, 1, 4, 4},
};

/** Represents bounded two-dimensional array, face and level geometry. */
typedef struct {
    uint32_t width, height, layers, faces, levels;
    bool array, flip, swap, mirror, premultiplied, opaque;
    /** Optional component mapping, stored as RGBA/constant character tokens. */
    char swizzle[5];
    const TextureProfile *profile;
    unsigned scheme;
    size_t encoded_length;
} TextureLayout;

/** Reads an unsigned little-endian field without alignment assumptions. */
static uint32_t read_le(const uint8_t *bytes, unsigned count)
{
    uint32_t value = 0;
    for (unsigned index = 0; index < count; index++) {
        value |= (uint32_t)bytes[index] << (8 * index);
    }
    return value;
}

/** Reads a KTX1 field or scalar with the indicated file byte order. */
static uint32_t read_ordered(const uint8_t *bytes, unsigned count, bool swap)
{
    if (!swap) {
        return read_le(bytes, count);
    }
    uint32_t value = 0;
    for (unsigned index = 0; index < count; index++) {
        value = (value << 8) | bytes[index];
    }
    return value;
}

/** Stores a little-endian field of at most eight bytes. */
static void write_le(uint8_t *bytes, uint64_t value, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

/** Determines the block-compressed storage geometry independently of sample depth. */
static bool is_block(const TextureProfile *profile)
{
    return profile->model != 1;
}

/** Finds a supported representation from its standard container identifier. */
static const TextureProfile *find_profile(const char *family, uint32_t identifier)
{
    for (unsigned index = 0; index < sizeof(profiles) / sizeof(profiles[0]); index++) {
        const TextureProfile *profile = &profiles[index];
        uint32_t value = !strcmp(family, "dds") ? profile->dxgi :
            !strcmp(family, "ktx") ? profile->gl : !strcmp(family, "ktx2") ? profile->vk : 0;
        if (value && value == identifier) {
            return profile;
        }
    }
    return NULL;
}

/** Resolves only named, explicitly supported export representations. */
ImageAdvancedTextureFormat image_advanced_texture_selector(const char *family, int depth,
                                                           const char *compression)
{
    if (strcmp(family, "dds") && strcmp(family, "ktx") && strcmp(family, "ktx2") &&
        strcmp(family, "astc")) {
        return IMAGE_TEXTURE_UNRECOGNIZED;
    }
    if (strcmp(family, "astc") && depth == 8 && !strcmp(compression, "bc7-linear")) {
        return IMAGE_TEXTURE_BC7_LINEAR_BALANCED;
    }
    if (strcmp(family, "astc") && depth == 8 && !strcmp(compression, "bc7-balanced")) {
        return IMAGE_TEXTURE_BC7_BALANCED;
    }
    if (strcmp(family, "astc") && depth == 16 && !strcmp(compression, "bc6h-ufloat-balanced")) {
        return IMAGE_TEXTURE_BC6H_UFLOAT_BALANCED;
    }
    if (strcmp(family, "astc") && depth == 16 && !strcmp(compression, "bc6h-sfloat-balanced")) {
        return IMAGE_TEXTURE_BC6H_SFLOAT_BALANCED;
    }
    if (strcmp(family, "astc") && depth == 8 && !strcmp(compression, "bc7-mode6")) {
        return IMAGE_TEXTURE_BC7_SRGB;
    }
    if (strcmp(family, "astc") && depth == 16 && !strcmp(compression, "bc6h-ufloat-mode11")) {
        return IMAGE_TEXTURE_BC6H_UFLOAT;
    }
    if (strcmp(family, "astc") && depth == 16 && !strcmp(compression, "bc6h-sfloat-mode11")) {
        return IMAGE_TEXTURE_BC6H_SFLOAT;
    }
    if ((!strcmp(family, "ktx") || !strcmp(family, "ktx2") || !strcmp(family, "astc"))) {
        static const char *footprints[] = {"4x4", "5x4", "5x5", "6x5", "6x6", "8x5", "8x6", "8x8", "10x5", "10x6", "10x8", "10x10", "12x10", "12x12"};
        const char *prefix = NULL;
        ImageAdvancedTextureFormat first = IMAGE_TEXTURE_UNRECOGNIZED;
        if (depth == 16 && strcmp(family, "ktx") && !strncmp(compression, "astc-hdr-", 9)) {
            prefix = "astc-hdr-";
            first = IMAGE_TEXTURE_ASTC_HDR_4X4;
        } else if (depth == 8 && !strncmp(compression, "astc-srgb-", 10)) {
            prefix = "astc-srgb-";
            first = IMAGE_TEXTURE_ASTC_SRGB_4X4;
        } else if (depth == 8 && strcmp(family, "astc") && !strncmp(compression, "astc-linear-", 12)) {
            prefix = "astc-linear-";
            first = IMAGE_TEXTURE_ASTC_LINEAR_4X4;
        }
        for (unsigned index = 0; prefix && index < sizeof(footprints) / sizeof(footprints[0]); index++) {
            if (!strcmp(compression + strlen(prefix), footprints[index])) {
                return (ImageAdvancedTextureFormat)(first + index);
            }
        }
    }
    if (!strcmp(family, "astc")) {
        return IMAGE_TEXTURE_UNRECOGNIZED;
    }
    if (!strcmp(compression, "none") || !strcmp(compression, "deflate") ||
        !strcmp(compression, "lzw")) {
        return depth == 16 ? IMAGE_TEXTURE_RGBA16F : depth == 32 ? IMAGE_TEXTURE_RGBA32F :
            IMAGE_TEXTURE_UNRECOGNIZED;
    }
    return IMAGE_TEXTURE_UNRECOGNIZED;
}

/** Distinguishes sRGB BC7 samples from linear floating-point formats. */
bool image_advanced_texture_is_sdr(ImageAdvancedTextureFormat format)
{
    return format == IMAGE_TEXTURE_BC7_SRGB || format == IMAGE_TEXTURE_BC7_BALANCED ||
        format == IMAGE_TEXTURE_BC7_LINEAR || format == IMAGE_TEXTURE_BC7_LINEAR_BALANCED ||
        (format >= IMAGE_TEXTURE_ASTC_SRGB_4X4 && format <= IMAGE_TEXTURE_ASTC_LINEAR_12X12);
}

/** Identifies SDR formats whose stored samples use a linear transfer. */
bool image_advanced_texture_is_linear_sdr(ImageAdvancedTextureFormat format)
{
    return format == IMAGE_TEXTURE_BC7_LINEAR || format == IMAGE_TEXTURE_BC7_LINEAR_BALANCED ||
        (format >= IMAGE_TEXTURE_ASTC_LINEAR_4X4 && format <= IMAGE_TEXTURE_ASTC_LINEAR_12X12);
}

/** Resolves an encoder effort selector to the standard on-disk representation. */
static ImageAdvancedTextureFormat stored_format(ImageAdvancedTextureFormat format)
{
    switch (format) {
    case IMAGE_TEXTURE_BC6H_UFLOAT_BALANCED:
        return IMAGE_TEXTURE_BC6H_UFLOAT;
    case IMAGE_TEXTURE_BC6H_SFLOAT_BALANCED:
        return IMAGE_TEXTURE_BC6H_SFLOAT;
    case IMAGE_TEXTURE_BC7_BALANCED:
        return IMAGE_TEXTURE_BC7_SRGB;
    case IMAGE_TEXTURE_BC7_LINEAR_BALANCED:
        return IMAGE_TEXTURE_BC7_LINEAR;
    default:
        return format;
    }
}

/** Selects an explicit ASTC library interpretation from a validated format. */
static unsigned astc_profile(ImageAdvancedTextureFormat format)
{
    return image_advanced_texture_is_linear_sdr(format) ? 1 :
        image_advanced_texture_is_sdr(format) ? 0 : 2;
}

/** Parses raw 2D ASTC, validates the exact length, and identifies HDR blocks. */
static const TextureProfile *raw_astc_profile(FILE *file, uint32_t *width, uint32_t *height)
{
    uint8_t header[16];
    if (fseek(file, 0, SEEK_SET) || fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "\x13\xab\xa1\x5c", 4) || header[6] != 1 ||
        read_le(header + 13, 3) != 1) {
        return NULL;
    }
    *width = read_le(header + 7, 3);
    *height = read_le(header + 10, 3);
    if (!*width || !*height || *width > 16384 || *height > 16384 ||
        (uint64_t)*width * *height > ADVANCED_BYTE_LIMIT / 16) {
        return NULL;
    }
    for (unsigned i = 0; i < sizeof(profiles) / sizeof(profiles[0]); i++) {
        const TextureProfile *profile = &profiles[i];
        if (profile->format < IMAGE_TEXTURE_ASTC_HDR_4X4 ||
            profile->format > IMAGE_TEXTURE_ASTC_HDR_12X12 ||
            profile->block_x != header[4] || profile->block_y != header[5]) {
            continue;
        }
        size_t size = (size_t)((*width + header[4] - 1) / header[4]) *
            ((*height + header[5] - 1) / header[5]) * 16;
        if (fseek(file, 0, SEEK_END) || ftell(file) != (long)(16 + size) ||
            fseek(file, 16, SEEK_SET)) {
            return NULL;
        }
        uint8_t *blocks = g_try_malloc(size);
        bool hdr = false;
        bool valid = blocks && fread(blocks, 1, size, file) == size &&
            image_texture_astc_has_hdr(*width, *height, header[4], header[5], blocks, size, &hdr);
        g_free(blocks);
        // Unsignaled LDR raw files keep the established sRGB interpretation.
        return valid ? hdr ? profile : find_profile("ktx", 0x93d0 +
            profile->format - IMAGE_TEXTURE_ASTC_HDR_4X4) : NULL;
    }
    return NULL;
}

/** Reads the canonical format field and leaves detailed validation to the decoder. */
static const TextureProfile *probe(FILE *file, const char *family)
{
    if (!strcmp(family, "astc")) {
        uint32_t width, height;
        return raw_astc_profile(file, &width, &height);
    }
    uint8_t header[148];
    size_t size = !strcmp(family, "dds") ? 148 : !strcmp(family, "ktx") ? 64 :
        !strcmp(family, "ktx2") ? 80 : 0;
    if (!size || fseek(file, 0, SEEK_SET) || fread(header, 1, size, file) != size) {
        return NULL;
    }
    if (size == 148 && !memcmp(header, "DDS ", 4) && !memcmp(header + 84, "DX10", 4)) {
        return find_profile(family, read_le(header + 128, 4));
    }
    if (size == 64 && !memcmp(header, ktx_magic, 12)) {
        uint32_t endian = read_le(header + 12, 4);
        if (endian != 0x04030201 && endian != 0x01020304) {
            return NULL;
        }
        return find_profile(family, read_ordered(header + 28, 4, endian == 0x01020304));
    }
    if (size == 80 && !memcmp(header, ktx2_magic, 12)) {
        return find_profile(family, read_le(header + 12, 4));
    }
    return NULL;
}

/** Reads a known advanced texture format identifier without decoding its payload. */
ImageAdvancedTextureFormat image_advanced_texture_format(const char *path, const char *family)
{
    if (strcmp(family, "dds") && strcmp(family, "ktx") && strcmp(family, "ktx2") &&
        strcmp(family, "astc")) {
        return IMAGE_TEXTURE_UNRECOGNIZED;
    }
    FILE *file = fopen(path, "rb");
    const TextureProfile *profile = file ? probe(file, family) : NULL;
    if (file) {
        fclose(file);
    }
    return profile ? profile->format : IMAGE_TEXTURE_UNRECOGNIZED;
}

/** Rounds a positive binary integer right using round-to-nearest, ties-to-even. */
static uint32_t rounded_shift(uint32_t value, unsigned shift)
{
    uint32_t remainder = value & ((1U << shift) - 1);
    uint32_t result = value >> shift;
    uint32_t midpoint = 1U << (shift - 1);
    return result + (remainder > midpoint || (remainder == midpoint && (result & 1)));
}

/** Encodes binary16 without silently clipping finite HDR highlights. */
bool image_texture_float_to_half(float value, uint16_t *encoded)
{
    if (!isfinite(value) || fabsf(value) > 65504.0f || !encoded) {
        return false;
    }
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    uint16_t sign = (uint16_t)((bits >> 16) & 0x8000);
    int exponent = (int)((bits >> 23) & 255) - 127;
    uint32_t fraction = bits & 0x7fffff;
    if (exponent < -25) {
        *encoded = sign;
    } else if (exponent < -14) {
        *encoded = sign | (uint16_t)rounded_shift(fraction | 0x800000, (unsigned)(-exponent - 1));
    } else {
        *encoded = sign | (uint16_t)(((unsigned)(exponent + 15) << 10) + rounded_shift(fraction, 13));
    }
    return true;
}

/** Expands binary16, including signed zero, subnormals and nonfinite encodings. */
float image_texture_half_to_float(uint16_t value)
{
    unsigned exponent = (value >> 10) & 31, fraction = value & 1023;
    float result = exponent == 31 ? (fraction ? NAN : INFINITY) : exponent ?
        ldexpf((float)(1024 + fraction), (int)exponent - 25) : ldexpf((float)fraction, -24);
    return value & 0x8000 ? -result : result;
}

/** Returns one mip dimension, saturating at one texel. */
static uint32_t edge(uint32_t value, unsigned level)
{
    return value >> level ? value >> level : 1;
}

/** Returns the exact byte count of one surface in the requested storage format. */
static uint64_t surface_bytes(const TextureProfile *profile, uint32_t width, uint32_t height)
{
    return is_block(profile) ? (uint64_t)((width + profile->block_x - 1) / profile->block_x) *
        ((height + profile->block_y - 1) / profile->block_y) * 16 :
        (uint64_t)width * height * profile->bytes;
}

/** Checks dimensions, page count and aggregate decoded/encoded memory budgets. */
static bool valid_layout(const TextureLayout *layout)
{
    if (!layout->width || !layout->height || layout->width > 16384 || layout->height > 16384 ||
        !layout->layers || layout->layers > ADVANCED_SURFACE_LIMIT ||
        (layout->faces != 1 && layout->faces != 6) ||
        (layout->faces == 6 && layout->width != layout->height) || !layout->levels ||
        layout->levels > ADVANCED_MIP_LIMIT ||
        (uint64_t)layout->layers * layout->faces * layout->levels > ADVANCED_SURFACE_LIMIT) {
        return false;
    }
    uint64_t total = 0;
    for (unsigned level = 0; level < layout->levels; level++) {
        if (level && edge(layout->width, level - 1) == 1 && edge(layout->height, level - 1) == 1) {
            return false;
        }
        total += (uint64_t)edge(layout->width, level) * edge(layout->height, level) * 16 *
            layout->layers * layout->faces;
        if (total > ADVANCED_BYTE_LIMIT) {
            return false;
        }
    }
    return true;
}

/** Constructs the canonical Khronos data format descriptor for the selected profile. */
static size_t descriptor(const TextureProfile *profile, uint8_t data[92])
{
    size_t size = is_block(profile) ? 44 : 92;
    memset(data, 0, 92);
    write_le(data, size, 4);
    write_le(data + 8, 2, 2);
    write_le(data + 10, size - 4, 2);
    data[12] = (uint8_t)profile->model;
    data[13] = 1;
    data[14] = (uint8_t)profile->transfer;
    data[16] = (uint8_t)(profile->block_x - 1);
    data[17] = (uint8_t)(profile->block_y - 1);
    data[20] = (uint8_t)profile->bytes;
    if (is_block(profile)) {
        data[30] = 127;
        data[31] = image_advanced_texture_is_sdr(profile->format) ? 0 :
            stored_format(profile->format) == IMAGE_TEXTURE_BC6H_SFLOAT || profile->model == 162 ? 0xc0 : 0x80;
        write_le(data + 36, stored_format(profile->format) == IMAGE_TEXTURE_BC6H_SFLOAT ||
            (profile->model == 162 && !image_advanced_texture_is_sdr(profile->format)) ? 0xbf800000 : 0, 4);
        write_le(data + 40, image_advanced_texture_is_sdr(profile->format) ? UINT32_MAX : 0x3f800000, 4);
    } else {
        unsigned bits = profile->bytes * 2;
        for (unsigned channel = 0; channel < 4; channel++) {
            uint8_t *sample = data + 28 + 16 * channel;
            write_le(sample, bits * channel, 2);
            sample[2] = (uint8_t)(bits - 1);
            sample[3] = (uint8_t)(0xc0 | (channel == 3 ? 15 : channel));
            write_le(sample + 8, 0xbf800000, 4);
            write_le(sample + 12, 0x3f800000, 4);
        }
    }
    return size;
}

/** Parses bounded KTX metadata and records explicit spatial and channel mappings. */
static bool metadata(FILE *file, uint32_t size, bool version2, TextureLayout *layout)
{
    bool orientation = false, swizzle = false;
    if (size > ADVANCED_METADATA_LIMIT || size % 4) {
        return false;
    }
    while (size) {
        uint8_t field[4];
        if (size < 4 || fread(field, 1, 4, file) != 4) {
            return false;
        }
        uint32_t length = read_ordered(field, 4, layout->swap);
        if (!length || length > size - 4) {
            return false;
        }
        uint32_t padded = (length + 3) & ~3U;
        if (padded > size - 4) {
            return false;
        }
        uint8_t *entry = g_try_malloc(padded);
        if (!entry) {
            return false;
        }
        bool valid = fread(entry, 1, padded, file) == padded;
        uint8_t *end = valid ? memchr(entry, 0, length) : NULL;
        valid = end && end != entry;
        if (valid && !strcmp((char *)entry, "KTXorientation")) {
            size_t bytes = length - (size_t)(end + 1 - entry);
            const uint8_t *value = end + 1;
            valid = !orientation && bytes == (version2 ? 3U : 8U) && !value[bytes - 1];
            if (valid && !version2) {
                valid = !memcmp(value, "S=", 2) && !memcmp(value + 3, ",T=", 3);
            }
            if (valid) {
                uint8_t horizontal = value[version2 ? 0 : 2];
                uint8_t vertical = value[version2 ? 1 : 6];
                valid = (horizontal == 'r' || horizontal == 'l') &&
                    (vertical == 'd' || vertical == 'u');
                layout->mirror = horizontal == 'l';
                layout->flip = vertical == 'u';
            }
            orientation = true;
        } else if (valid && !strcmp((char *)entry, "KTXswizzle")) {
            valid = !swizzle && length - (size_t)(end + 1 - entry) == 5 && !end[5];
            for (unsigned channel = 0; valid && channel < 4; channel++) {
                valid = end[1 + channel] && strchr("rgba01", end[1 + channel]);
            }
            if (valid && memcmp(end + 1, "rgba", 5)) {
                memcpy(layout->swizzle, end + 1, 5);
            }
            swizzle = true;
        }
        g_free(entry);
        if (!valid) {
            return false;
        }
        size -= 4 + padded;
    }
    return true;
}

/** Checks exact DDS geometry and determines the selected surface offset. */
static bool dds_layout(FILE *file, TextureLayout *layout, unsigned page, long *offset)
{
    uint8_t h[148];
    if (fseek(file, 0, SEEK_SET) || fread(h, 1, sizeof(h), file) != sizeof(h)) {
        return false;
    }
    layout->width = read_le(h + 16, 4);
    layout->height = read_le(h + 12, 4);
    layout->layers = read_le(h + 140, 4);
    uint32_t misc = read_le(h + 136, 4);
    layout->faces = misc == 4 ? 6 : 1;
    layout->levels = read_le(h + 28, 4);
    layout->levels = layout->levels ? layout->levels : 1;
    uint32_t alpha = read_le(h + 144, 4);
    bool bc6 = layout->profile->model == 133;
    if (!valid_layout(layout) || page >= layout->layers * layout->faces * layout->levels ||
        read_le(h + 4, 4) != 124 || read_le(h + 76, 4) != 32 ||
        read_le(h + 80, 4) != 4 || read_le(h + 132, 4) != 3 || read_le(h + 24, 4) ||
        (misc != 0 && misc != 4) || read_le(h + 112, 4) != (misc ? 0xfe00U : 0U) ||
        (bc6 ? (alpha != 0 && alpha != 3) : alpha > 3)) {
        return false;
    }
    uint32_t pitch = is_block(layout->profile) ?
        (uint32_t)surface_bytes(layout->profile, layout->width, layout->height) :
        layout->width * layout->profile->bytes;
    layout->premultiplied = alpha == 2;
    layout->opaque = alpha == 3 && !bc6;
    uint32_t flags = read_le(h + 8, 4);
    uint32_t declared_pitch = read_le(h + 20, 4);
    if ((flags & (is_block(layout->profile) ? 0x80000U : 8U)) ?
        declared_pitch != pitch : (declared_pitch && declared_pitch != pitch)) {
        return false;
    }
    unsigned surfaces = layout->layers * layout->faces;
    uint64_t chain = 0, selected = 0;
    for (unsigned level = 0; level < layout->levels; level++) {
        if (level == page / surfaces) {
            selected = chain;
        }
        chain += surface_bytes(layout->profile, edge(layout->width, level), edge(layout->height, level));
    }
    *offset = (long)(148 + chain * (page % surfaces) + selected);
    return !fseek(file, 0, SEEK_END) && ftell(file) == (long)(148 + chain * surfaces);
}

/** Checks KTX1/KTX2 framing and computes the selected level/layer/face offset. */
static bool ktx_layout(FILE *file, TextureLayout *layout, bool version2, unsigned page, long *offset)
{
    uint8_t h[80];
    size_t size = version2 ? 80 : 64;
    if (fseek(file, 0, SEEK_SET) || fread(h, 1, size, file) != size) {
        return false;
    }
    layout->swap = !version2 && read_le(h + 12, 4) == 0x01020304;
    if (layout->swap) {
        for (unsigned index = 12; index < 64; index += 4) {
            write_le(h + index, read_ordered(h + index, 4, true), 4);
        }
    }
    layout->width = read_le(h + (version2 ? 20 : 36), 4);
    layout->height = read_le(h + (version2 ? 24 : 40), 4);
    layout->layers = read_le(h + (version2 ? 32 : 48), 4);
    layout->array = layout->layers != 0;
    layout->layers = layout->layers ? layout->layers : 1;
    layout->faces = read_le(h + (version2 ? 36 : 52), 4);
    layout->levels = read_le(h + (version2 ? 40 : 56), 4);
    if (!layout->levels && (!version2 || !is_block(layout->profile))) {
        // Zero indicates a supplied base level with runtime mip generation requested.
        layout->levels = 1;
    }
    if (!valid_layout(layout) || page >= layout->layers * layout->faces * layout->levels ||
        read_le(h + (version2 ? 28 : 44), 4)) {
        return false;
    }
    unsigned surfaces = layout->layers * layout->faces;
    unsigned selected_level = page / surfaces, selected_surface = page % surfaces;
    const TextureProfile *profile = layout->profile;
    unsigned type_size = is_block(profile) ? 1 : profile->bytes / 4;
    uint32_t base = profile->model == 133 ? 0x1907 : 0x1908;
    if (!version2) {
        uint32_t type = is_block(profile) ? 0 : type_size == 2 ? 0x140b : 0x1406;
        if (read_le(h + 12, 4) != 0x04030201 || read_le(h + 16, 4) != type ||
            read_le(h + 20, 4) != type_size || read_le(h + 24, 4) != (is_block(profile) ? 0U : base) ||
            read_le(h + 32, 4) != base || !metadata(file, read_le(h + 60, 4), false, layout)) {
            return false;
        }
        for (unsigned level = 0; level < layout->levels; level++) {
            uint8_t field[4];
            uint64_t stored = surface_bytes(profile, edge(layout->width, level), edge(layout->height, level));
            uint64_t declared = !layout->array && layout->faces == 6 ? stored : stored * surfaces;
            if (fread(field, 1, 4, file) != 4 || read_ordered(field, 4, layout->swap) != declared) {
                return false;
            }
            long position = ftell(file);
            if (position < 0 || fseek(file, (long)(stored * surfaces), SEEK_CUR)) {
                return false;
            }
            if (level == selected_level) {
                *offset = position + (long)(stored * selected_surface);
            }
        }
    } else {
        uint8_t expected[92], actual[92];
        size_t dfd_size = descriptor(profile, expected);
        uint32_t dfd_offset = 80 + 24 * layout->levels;
        uint32_t metadata_start = dfd_offset + (uint32_t)dfd_size;
        uint32_t metadata_size = read_le(h + 60, 4);
        uint32_t offsets[ADVANCED_MIP_LIMIT], lengths[ADVANCED_MIP_LIMIT];
        layout->scheme = read_le(h + 44, 4);
        if (read_le(h + 16, 4) != type_size ||
            (layout->scheme != 0 && layout->scheme != 2 && layout->scheme != 3) ||
            read_le(h + 48, 4) != dfd_offset || read_le(h + 52, 4) != dfd_size ||
            metadata_size > ADVANCED_METADATA_LIMIT ||
            read_le(h + 56, 4) != (metadata_size ? metadata_start : 0) ||
            read_le(h + 64, 4) || read_le(h + 68, 4) || read_le(h + 72, 4) || read_le(h + 76, 4)) {
            return false;
        }
        for (unsigned level = 0; level < layout->levels; level++) {
            uint8_t index[24];
            uint64_t stored = surface_bytes(profile, edge(layout->width, level), edge(layout->height, level));
            if (fread(index, 1, sizeof(index), file) != sizeof(index) || read_le(index + 4, 4) ||
                read_le(index + 12, 4) || read_le(index + 20, 4) ||
                !read_le(index + 8, 4) || (!layout->scheme && read_le(index + 8, 4) != stored * surfaces) ||
                (layout->scheme == 2 && read_le(index + 8, 4) > ZSTD_compressBound(stored * surfaces)) ||
                (layout->scheme == 3 && read_le(index + 8, 4) > compressBound(stored * surfaces)) ||
                read_le(index + 16, 4) != stored * surfaces) {
                return false;
            }
            offsets[level] = read_le(index, 4);
            lengths[level] = read_le(index + 8, 4);
            if (level == selected_level) {
                *offset = (long)offsets[level] + (layout->scheme ? 0 : (long)(stored * selected_surface));
                layout->encoded_length = lengths[level];
            }
        }
        if (fread(actual, 1, dfd_size, file) != dfd_size || actual[15] > 1 ||
            (actual[15] && profile->model == 133)) {
            return false;
        }
        layout->premultiplied = actual[15] == 1;
        actual[15] = expected[15];
        if (memcmp(actual, expected, dfd_size) || !metadata(file, metadata_size, true, layout)) {
            return false;
        }
        uint32_t position = metadata_start + metadata_size;
        for (unsigned index = layout->levels; index > 0; index--) {
            unsigned level = index - 1;
            uint32_t aligned = layout->scheme ? position :
                (position + profile->bytes - 1) & ~(profile->bytes - 1);
            if (offsets[level] != aligned) {
                return false;
            }
            for (; position < aligned; position++) {
                if (fgetc(file) != 0) {
                    return false;
                }
            }
            if (fseek(file, lengths[level], SEEK_CUR)) {
                return false;
            }
            position += lengths[level];
        }
    }
    long end = ftell(file);
    return !(layout->faces == 6 && (layout->flip || layout->mirror)) &&
        !(layout->premultiplied && layout->swizzle[0]) &&
        !(layout->profile->model == 133 && layout->swizzle[0] &&
            layout->swizzle[3] != 'a' && layout->swizzle[3] != '1') && end >= 0 &&
        !fseek(file, 0, SEEK_END) && ftell(file) == end;
}

/** Reads low-bit-first fields from a fixed-size BPTC block. */
static unsigned get_bits(const uint8_t block[16], unsigned *position, unsigned count)
{
    unsigned result = 0;
    for (unsigned bit = 0; bit < count; bit++, (*position)++) {
        result |= (unsigned)((block[*position / 8] >> (*position % 8)) & 1) << bit;
    }
    return result;
}

/** Writes low-bit-first fields to a zero-initialized BPTC block. */
static void put_bits(uint8_t block[16], unsigned *position, unsigned count, unsigned value)
{
    for (unsigned bit = 0; bit < count; bit++, (*position)++) {
        block[*position / 8] |= (uint8_t)(((value >> bit) & 1) << (*position % 8));
    }
}

/** Converts a stored two's-complement field to a signed integer. */
static int sign_extend(unsigned value, unsigned bits)
{
    unsigned sign = 1U << (bits - 1);
    return (value & sign) ? (int)value - (int)(sign * 2) : (int)value;
}

/** Expands any BC6H endpoint precision into the interpolation domain. */
static int unquantize_bc6(unsigned encoded, unsigned bits, bool signed_mode)
{
    int value = signed_mode ? sign_extend(encoded, bits) : (int)encoded;
    if (bits >= (signed_mode ? 16U : 15U)) {
        return value;
    }
    unsigned magnitude = (unsigned)abs(value);
    unsigned scale = 1U << (bits - (signed_mode ? 1 : 0));
    unsigned maximum = signed_mode ? 32767U : 65535U;
    unsigned expanded = !magnitude ? 0 : magnitude >= scale - 1 ? maximum :
        signed_mode ? (magnitude * 32768U + 16384U) / scale :
            (magnitude * 65536U + 32768U) / scale;
    return value < 0 ? -(int)expanded : (int)expanded;
}

/** Expands the encoder's explicit ten-bit endpoint profile. */
static int bc6_endpoint(unsigned encoded, bool signed_mode)
{
    return unquantize_bc6(encoded, 10, signed_mode);
}

/** Returns a standard six-bit interpolation weight for a two-, three- or four-bit index. */
static unsigned interpolation_weight(unsigned bits, unsigned index)
{
    static const unsigned weights2[] = {0, 21, 43, 64};
    static const unsigned weights3[] = {0, 9, 18, 27, 37, 46, 55, 64};
    return bits == 2 ? weights2[index] : bits == 3 ? weights3[index] : weights[index];
}

/** Interpolates endpoints and finishes BC6H unquantization to a binary16 sample. */
static float interpolate_bc6(int a, int b, unsigned weight, bool signed_mode)
{
    int value = a * (int)(64 - weight) + b * (int)weight + 32;
    // Specify floor division rather than relying on signed right-shift behavior.
    value = value < 0 ? -((-value + 63) / 64) : value / 64;
    unsigned magnitude = (unsigned)abs(value) * 31 / (signed_mode ? 32 : 64);
    return image_texture_half_to_float((uint16_t)(magnitude | (value < 0 ? 0x8000 : 0)));
}

/** Interpolates endpoints using the encoder's four-bit indices. */
static float bc6_sample(int a, int b, unsigned index, bool signed_mode)
{
    return interpolate_bc6(a, b, weights[index], signed_mode);
}

/** Locates a pixel's subset in the standardized partition masks. */
static unsigned bptc_subset(unsigned subsets, unsigned partition, unsigned pixel)
{
    uint32_t mask = subsets == 1 ? 0 : subsets == 2 ? partition2[partition] : partition3[partition];
    return (mask >> (pixel * 2)) & 3;
}

/** Determines which indices omit their most significant bit. */
static bool bptc_anchor(unsigned subsets, unsigned partition, unsigned pixel)
{
    return pixel == 0 || (subsets == 2 && pixel == anchor2[partition]) ||
        (subsets == 3 && (pixel == anchor3a[partition] || pixel == anchor3b[partition]));
}

/** Describes one standardized BC6H block mode and its endpoint bit placements. */
typedef struct {
    unsigned code, endpoint_bits, delta[3], subsets;
    bool transformed;
    const uint16_t *fields;
    size_t count;
} Bc6Mode;

#define BC6_FIELDS(mode) bc6_fields_##mode, sizeof(bc6_fields_##mode) / sizeof(uint16_t)

static const Bc6Mode bc6_modes[] = {
    {0, 10, {5, 5, 5}, 2, true, BC6_FIELDS(0)},
    {1, 7, {6, 6, 6}, 2, true, BC6_FIELDS(1)},
    {2, 11, {5, 4, 4}, 2, true, BC6_FIELDS(2)},
    {6, 11, {4, 5, 4}, 2, true, BC6_FIELDS(6)},
    {10, 11, {4, 4, 5}, 2, true, BC6_FIELDS(10)},
    {14, 9, {5, 5, 5}, 2, true, BC6_FIELDS(14)},
    {18, 8, {6, 5, 5}, 2, true, BC6_FIELDS(18)},
    {22, 8, {5, 6, 5}, 2, true, BC6_FIELDS(22)},
    {26, 8, {5, 5, 6}, 2, true, BC6_FIELDS(26)},
    {30, 6, {6, 6, 6}, 2, false, BC6_FIELDS(30)},
    {3, 10, {10, 10, 10}, 1, false, BC6_FIELDS(3)},
    {7, 11, {9, 9, 9}, 1, true, BC6_FIELDS(7)},
    {11, 12, {8, 8, 8}, 1, true, BC6_FIELDS(11)},
    {15, 16, {4, 4, 4}, 1, true, BC6_FIELDS(15)},
};
#undef BC6_FIELDS

/** Reverses a bounded endpoint field used in the two highest-precision BC6H modes. */
static unsigned reverse_field(unsigned value, unsigned bits)
{
    unsigned reversed = 0;
    for (unsigned bit = 0; bit < bits; bit++) {
        reversed = (reversed << 1) | ((value >> bit) & 1);
    }
    return reversed;
}

/** Decodes every standardized BC6H mode; reserved mode codes fail explicitly. */
static bool decode_bc6(const uint8_t block[16], float samples[64], bool signed_mode)
{
    unsigned position = 0;
    unsigned code = get_bits(block, &position, 2);
    if (code >= 2) {
        code |= get_bits(block, &position, 3) << 2;
    }
    const Bc6Mode *mode = NULL;
    for (unsigned index = 0; index < sizeof(bc6_modes) / sizeof(bc6_modes[0]); index++) {
        if (bc6_modes[index].code == code) {
            mode = &bc6_modes[index];
            break;
        }
    }
    if (!mode) {
        return false;
    }
    unsigned encoded[12] = {0};
    for (size_t index = 0; index < mode->count; index++) {
        unsigned field = mode->fields[index];
        unsigned bits = (field & 15) + 1;
        unsigned value = get_bits(block, &position, bits);
        if (field & 0x1000) {
            value = reverse_field(value, bits);
        }
        encoded[(field >> 8) & 15] |= value << ((field >> 4) & 15);
    }
    unsigned partition = mode->subsets == 2 ? get_bits(block, &position, 5) : 0;
    unsigned mask = (1U << mode->endpoint_bits) - 1;
    int endpoints[4][3] = {{0}};
    for (unsigned endpoint = 0; endpoint < mode->subsets * 2; endpoint++) {
        for (unsigned channel = 0; channel < 3; channel++) {
            unsigned value = encoded[endpoint * 3 + channel];
            if (endpoint && mode->transformed) {
                value = (encoded[channel] + (unsigned)sign_extend(value, mode->delta[channel])) & mask;
            }
            endpoints[endpoint][channel] = unquantize_bc6(value, mode->endpoint_bits, signed_mode);
        }
    }
    unsigned bits = mode->subsets == 2 ? 3 : 4;
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        unsigned subset = bptc_subset(mode->subsets, partition, pixel);
        unsigned index = get_bits(block, &position, bits - bptc_anchor(mode->subsets, partition, pixel));
        unsigned weight = interpolation_weight(bits, index);
        for (unsigned channel = 0; channel < 3; channel++) {
            samples[4 * pixel + channel] = interpolate_bc6(endpoints[2 * subset][channel],
                endpoints[2 * subset + 1][channel], weight, signed_mode);
        }
        samples[4 * pixel + 3] = 1;
    }
    return position == 128;
}

/** Describes the number of endpoint, partition and index bits in a BC7 mode. */
typedef struct {
    unsigned subsets, partition, rotation, selection, color, alpha, endpoint_p, shared_p;
    unsigned indices, secondary;
} Bc7Mode;

static const Bc7Mode bc7_modes[] = {
    {3, 4, 0, 0, 4, 0, 1, 0, 3, 0},
    {2, 6, 0, 0, 6, 0, 0, 1, 3, 0},
    {3, 6, 0, 0, 5, 0, 0, 0, 2, 0},
    {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
    {1, 0, 2, 1, 5, 6, 0, 0, 2, 3},
    {1, 0, 2, 0, 7, 8, 0, 0, 2, 2},
    {1, 0, 0, 0, 7, 7, 1, 0, 4, 0},
    {2, 6, 0, 0, 5, 5, 1, 0, 2, 0},
};

/** Expands a quantized BC7 endpoint by replicating the most significant bits. */
static unsigned expand_unorm(unsigned value, unsigned bits)
{
    return (value << (8 - bits)) | (value >> (2 * bits - 8));
}

/** Decodes all eight BC7 modes including partition anchors, dual indices and rotation. */
static bool decode_bc7(const uint8_t block[16], float samples[64])
{
    unsigned position = 0, code = 0;
    while (code < 8 && !get_bits(block, &position, 1)) {
        code++;
    }
    if (code == 8) {
        return false;
    }
    const Bc7Mode *mode = &bc7_modes[code];
    unsigned partition = get_bits(block, &position, mode->partition);
    unsigned rotation = get_bits(block, &position, mode->rotation);
    unsigned selection = get_bits(block, &position, mode->selection);
    unsigned endpoints[6][4] = {{0}}, pbits[6] = {0};
    for (unsigned channel = 0; channel < 4; channel++) {
        for (unsigned endpoint = 0; endpoint < mode->subsets * 2; endpoint++) {
            endpoints[endpoint][channel] = get_bits(block, &position,
                channel == 3 ? mode->alpha : mode->color);
        }
    }
    if (mode->endpoint_p) {
        for (unsigned endpoint = 0; endpoint < mode->subsets * 2; endpoint++) {
            pbits[endpoint] = get_bits(block, &position, 1);
        }
    } else if (mode->shared_p) {
        for (unsigned subset = 0; subset < mode->subsets; subset++) {
            pbits[2 * subset] = pbits[2 * subset + 1] = get_bits(block, &position, 1);
        }
    }
    unsigned p = mode->endpoint_p || mode->shared_p;
    for (unsigned endpoint = 0; endpoint < mode->subsets * 2; endpoint++) {
        for (unsigned channel = 0; channel < 4; channel++) {
            unsigned bits = channel == 3 ? mode->alpha : mode->color;
            endpoints[endpoint][channel] = bits ? expand_unorm(
                (endpoints[endpoint][channel] << p) | pbits[endpoint], bits + p) : 255;
        }
    }
    unsigned primary[16], secondary[16] = {0};
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        primary[pixel] = get_bits(block, &position, mode->indices -
            bptc_anchor(mode->subsets, partition, pixel));
    }
    if (mode->secondary) {
        for (unsigned pixel = 0; pixel < 16; pixel++) {
            secondary[pixel] = get_bits(block, &position, mode->secondary - (pixel == 0));
        }
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        unsigned subset = bptc_subset(mode->subsets, partition, pixel);
        unsigned value[4];
        for (unsigned channel = 0; channel < 4; channel++) {
            bool alternate = mode->secondary && ((channel == 3) != (selection != 0));
            unsigned weight = alternate ? interpolation_weight(mode->secondary, secondary[pixel]) :
                interpolation_weight(mode->indices, primary[pixel]);
            value[channel] = (endpoints[2 * subset][channel] * (64 - weight) +
                endpoints[2 * subset + 1][channel] * weight + 32) / 64;
        }
        if (rotation) {
            unsigned alpha = value[3];
            value[3] = value[rotation - 1];
            value[rotation - 1] = alpha;
        }
        for (unsigned channel = 0; channel < 4; channel++) {
            samples[4 * pixel + channel] = value[channel] / 255.0f;
        }
    }
    return position == 128;
}

/** Quantizes one BC6H endpoint to the nearest representable finite value. */
static unsigned quantize_bc6_bits(float sample, bool signed_mode, unsigned bits)
{
    unsigned maximum = (1U << (bits - signed_mode)) - 1;
    unsigned low = 0, high = maximum;
    float magnitude = fabsf(sample);
    while (low < high) {
        unsigned middle = low + (high - low) / 2;
        int expanded = unquantize_bc6(middle, bits, signed_mode);
        if (bc6_sample(expanded, expanded, 0, signed_mode) < magnitude) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low) {
        int upper = unquantize_bc6(low, bits, signed_mode);
        int lower = unquantize_bc6(low - 1, bits, signed_mode);
        if (magnitude - bc6_sample(lower, lower, 0, signed_mode) <=
            bc6_sample(upper, upper, 0, signed_mode) - magnitude) {
            low--;
        }
    }
    return sample < 0 && low ? (1U << bits) - low : low;
}

/** Preserves the original ten-bit BC6H endpoint selector. */
static unsigned quantize_bc6(float sample, bool signed_mode)
{
    return quantize_bc6_bits(sample, signed_mode, 10);
}

/** Chooses the nearest shared interpolation index for a color vector. */
static unsigned best_index(const float *sample, const float palette[16][4], unsigned channels)
{
    double best = DBL_MAX;
    unsigned result = 0;
    for (unsigned index = 0; index < 16; index++) {
        double error = 0;
        for (unsigned channel = 0; channel < channels; channel++) {
            double delta = (double)sample[channel] - palette[index][channel];
            error += delta * delta;
        }
        if (error < best) {
            best = error;
            result = index;
        }
    }
    return result;
}

/** Chooses endpoint candidates from the most separated source color pair. */
static void endpoint_pair(const float samples[64], unsigned channels, unsigned *first, unsigned *last)
{
    double best = -1;
    *first = *last = 0;
    for (unsigned a = 0; a < 16; a++) {
        for (unsigned b = a; b < 16; b++) {
            double distance = 0;
            for (unsigned channel = 0; channel < channels; channel++) {
                double delta = (double)samples[4 * a + channel] - samples[4 * b + channel];
                distance += delta * delta;
            }
            if (distance > best) {
                best = distance;
                *first = a;
                *last = b;
            }
        }
    }
}

/** Encodes the standardized explicit single-subset BC6H mode 11. */
static void encode_bc6(const float samples[64], uint8_t block[16], bool signed_mode)
{
    unsigned first, last, endpoints[2][3], indices[16];
    endpoint_pair(samples, 3, &first, &last);
    float palette[16][4] = {{0}};
    for (unsigned channel = 0; channel < 3; channel++) {
        endpoints[0][channel] = quantize_bc6(samples[first * 4 + channel], signed_mode);
        endpoints[1][channel] = quantize_bc6(samples[last * 4 + channel], signed_mode);
        int a = bc6_endpoint(endpoints[0][channel], signed_mode);
        int b = bc6_endpoint(endpoints[1][channel], signed_mode);
        for (unsigned index = 0; index < 16; index++) {
            palette[index][channel] = bc6_sample(a, b, index, signed_mode);
        }
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        indices[pixel] = best_index(samples + 4 * pixel, palette, 3);
    }
    bool reverse = indices[0] >= 8;
    unsigned position = 0;
    memset(block, 0, 16);
    put_bits(block, &position, 5, 3);
    for (unsigned endpoint = 0; endpoint < 2; endpoint++) {
        for (unsigned channel = 0; channel < 3; channel++) {
            put_bits(block, &position, 10, endpoints[endpoint ^ reverse][channel]);
        }
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        put_bits(block, &position, pixel ? 4 : 3, reverse ? 15 - indices[pixel] : indices[pixel]);
    }
}

/** Encodes mode 6 with a common p-bit chosen independently for each endpoint. */
static void encode_bc7(const float samples[64], uint8_t block[16])
{
    unsigned first, last, endpoints[2][4], indices[16], pbits[2];
    endpoint_pair(samples, 4, &first, &last);
    for (unsigned endpoint = 0; endpoint < 2; endpoint++) {
        const float *source = samples + 4 * (endpoint ? last : first);
        double best = DBL_MAX;
        for (unsigned p = 0; p < 2; p++) {
            unsigned values[4];
            double error = 0;
            for (unsigned channel = 0; channel < 4; channel++) {
                long q = lround((source[channel] * 255 - p) / 2);
                q = q < 0 ? 0 : q > 127 ? 127 : q;
                values[channel] = (unsigned)q * 2 + p;
                double delta = source[channel] * 255 - values[channel];
                error += delta * delta;
            }
            if (error < best) {
                best = error;
                pbits[endpoint] = p;
                memcpy(endpoints[endpoint], values, sizeof(values));
            }
        }
    }
    float palette[16][4];
    for (unsigned index = 0; index < 16; index++) {
        for (unsigned channel = 0; channel < 4; channel++) {
            unsigned value = (endpoints[0][channel] * (64 - weights[index]) +
                endpoints[1][channel] * weights[index] + 32) / 64;
            palette[index][channel] = value / 255.0f;
        }
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        indices[pixel] = best_index(samples + 4 * pixel, palette, 4);
    }
    bool reverse = indices[0] >= 8;
    unsigned position = 0;
    memset(block, 0, 16);
    put_bits(block, &position, 7, 64);
    for (unsigned channel = 0; channel < 4; channel++) {
        for (unsigned endpoint = 0; endpoint < 2; endpoint++) {
            put_bits(block, &position, 7, endpoints[endpoint ^ reverse][channel] / 2);
        }
    }
    put_bits(block, &position, 1, pbits[reverse]);
    put_bits(block, &position, 1, pbits[!reverse]);
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        put_bits(block, &position, pixel ? 4 : 3, reverse ? 15 - indices[pixel] : indices[pixel]);
    }
}

/** Finds endpoints for one standardized two-subset partition. */
static void subset_pair(const float samples[64], unsigned partition, unsigned subset,
                         unsigned channels, unsigned *first, unsigned *last)
{
    double best = -1;
    *first = *last = 0;
    for (unsigned a = 0; a < 16; a++) {
        if (bptc_subset(2, partition, a) != subset) {
            continue;
        }
        for (unsigned b = a; b < 16; b++) {
            if (bptc_subset(2, partition, b) != subset) {
                continue;
            }
            double distance = 0;
            for (unsigned c = 0; c < channels; c++) {
                double delta = (double)samples[a * 4 + c] - samples[b * 4 + c];
                distance += delta * delta;
            }
            if (distance > best) {
                *first = a;
                *last = b;
                best = distance;
            }
        }
    }
}

/** Measures the decoded block error in its actual sample domain. */
static double block_error(const float original[64], const float decoded[64], unsigned channels)
{
    double error = 0;
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        for (unsigned channel = 0; channel < channels; channel++) {
            double delta = (double)original[4 * pixel + channel] - decoded[4 * pixel + channel];
            error += delta * delta;
        }
    }
    return error;
}

/** Packs the direct two-subset BC6H mode 10 using its standardized field placements. */
static void encode_bc6_partition(const float samples[64], uint8_t block[16], bool signed_mode,
                                 unsigned partition)
{
    unsigned endpoints[4][3], indices[16] = {0};
    for (unsigned subset = 0; subset < 2; subset++) {
        unsigned first, last;
        subset_pair(samples, partition, subset, 3, &first, &last);
        for (unsigned c = 0; c < 3; c++) {
            endpoints[2 * subset][c] = quantize_bc6_bits(samples[4 * first + c], signed_mode, 6);
            endpoints[2 * subset + 1][c] = quantize_bc6_bits(samples[4 * last + c], signed_mode, 6);
        }
        for (unsigned pixel = 0; pixel < 16; pixel++) {
            if (bptc_subset(2, partition, pixel) != subset) {
                continue;
            }
            double best = DBL_MAX;
            for (unsigned index = 0; index < 8; index++) {
                double error = 0;
                for (unsigned c = 0; c < 3; c++) {
                    int a = unquantize_bc6(endpoints[2 * subset][c], 6, signed_mode);
                    int b = unquantize_bc6(endpoints[2 * subset + 1][c], 6, signed_mode);
                    float value = interpolate_bc6(a, b, interpolation_weight(3, index), signed_mode);
                    double delta = (double)samples[4 * pixel + c] - value;
                    error += delta * delta;
                }
                if (error < best) {
                    best = error;
                    indices[pixel] = index;
                }
            }
        }
        unsigned anchor = subset ? anchor2[partition] : 0;
        if (indices[anchor] >= 4) {
            for (unsigned c = 0; c < 3; c++) {
                unsigned value = endpoints[2 * subset][c];
                endpoints[2 * subset][c] = endpoints[2 * subset + 1][c];
                endpoints[2 * subset + 1][c] = value;
            }
            for (unsigned pixel = 0; pixel < 16; pixel++) {
                if (bptc_subset(2, partition, pixel) == subset) {
                    indices[pixel] = 7 - indices[pixel];
                }
            }
        }
    }
    memset(block, 0, 16);
    unsigned position = 0;
    put_bits(block, &position, 5, 30);
    for (unsigned i = 0; i < sizeof(bc6_fields_30) / sizeof(bc6_fields_30[0]); i++) {
        unsigned field = bc6_fields_30[i], endpoint = (field >> 8) & 15;
        put_bits(block, &position, (field & 15) + 1,
            endpoints[endpoint / 3][endpoint % 3] >> ((field >> 4) & 15));
    }
    put_bits(block, &position, 5, partition);
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        put_bits(block, &position, 3 - bptc_anchor(2, partition, pixel), indices[pixel]);
    }
}

/** Selects BC6H mode 11 or the best of all 32 direct mode-10 partitions. */
static void encode_bc6_balanced(const float samples[64], uint8_t block[16], bool signed_mode)
{
    encode_bc6(samples, block, signed_mode);
    float decoded[64];
    if (!decode_bc6(block, decoded, signed_mode)) {
        return;
    }
    double best = block_error(samples, decoded, 3);
    for (unsigned partition = 0; partition < 32 && best > 0; partition++) {
        uint8_t candidate[16];
        encode_bc6_partition(samples, candidate, signed_mode, partition);
        if (decode_bc6(candidate, decoded, signed_mode)) {
            double error = block_error(samples, decoded, 3);
            if (error < best) {
                best = error;
                memcpy(block, candidate, 16);
            }
        }
    }
}

/** Encodes BC7 mode 4 or 5 with independently interpolated color and alpha. */
static void encode_bc7_dual(const float samples[64], uint8_t block[16], unsigned rotation,
                            bool mode4, unsigned selection)
{
    float rotated[64];
    memcpy(rotated, samples, sizeof(rotated));
    unsigned first, last, endpoints[2][4], indices[2][16];
    if (rotation) {
        for (unsigned pixel = 0; pixel < 16; pixel++) {
            float value = rotated[pixel * 4 + 3];
            rotated[pixel * 4 + 3] = rotated[pixel * 4 + rotation - 1];
            rotated[pixel * 4 + rotation - 1] = value;
        }
    }
    unsigned color_bits = mode4 ? 5 : 7;
    unsigned alpha_bits = mode4 ? 6 : 8;
    unsigned color_max = (1U << color_bits) - 1;
    unsigned alpha_max = (1U << alpha_bits) - 1;
    unsigned index_bits[2] = {mode4 && selection ? 3 : 2,
        mode4 && !selection ? 3 : 2};
    endpoint_pair(rotated, 3, &first, &last);
    for (unsigned c = 0; c < 3; c++) {
        endpoints[0][c] = (unsigned)lroundf(rotated[4 * first + c] * color_max);
        endpoints[1][c] = (unsigned)lroundf(rotated[4 * last + c] * color_max);
    }
    endpoints[0][3] = alpha_max;
    endpoints[1][3] = 0;
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        unsigned alpha = (unsigned)lroundf(rotated[4 * pixel + 3] * alpha_max);
        if (alpha < endpoints[0][3]) {
            endpoints[0][3] = alpha;
        }
        if (alpha > endpoints[1][3]) {
            endpoints[1][3] = alpha;
        }
    }
    for (unsigned stream = 0; stream < 2; stream++) {
        unsigned start = stream ? 3 : 0, end = stream ? 4 : 3;
        unsigned bits = index_bits[stream], maximum = (1U << bits) - 1;
        for (unsigned pixel = 0; pixel < 16; pixel++) {
            double best = DBL_MAX;
            for (unsigned index = 0; index <= maximum; index++) {
                double error = 0;
                unsigned weight = interpolation_weight(bits, index);
                for (unsigned c = start; c < end; c++) {
                    unsigned a = expand_unorm(endpoints[0][c], c == 3 ? alpha_bits : color_bits);
                    unsigned b = expand_unorm(endpoints[1][c], c == 3 ? alpha_bits : color_bits);
                    unsigned value = (a * (64 - weight) + b * weight + 32) / 64;
                    double delta = rotated[4 * pixel + c] * 255 - value;
                    error += delta * delta;
                }
                if (error < best) {
                    best = error;
                    indices[stream][pixel] = index;
                }
            }
        }
        if (indices[stream][0] >= (1U << (bits - 1))) {
            for (unsigned c = start; c < end; c++) {
                unsigned value = endpoints[0][c];
                endpoints[0][c] = endpoints[1][c];
                endpoints[1][c] = value;
            }
            for (unsigned pixel = 0; pixel < 16; pixel++) {
                indices[stream][pixel] = maximum - indices[stream][pixel];
            }
        }
    }
    memset(block, 0, 16);
    unsigned position = 0;
    put_bits(block, &position, mode4 ? 5 : 6, mode4 ? 16 : 32);
    put_bits(block, &position, 2, rotation);
    if (mode4) {
        put_bits(block, &position, 1, selection);
    }
    for (unsigned c = 0; c < 4; c++) {
        for (unsigned endpoint = 0; endpoint < 2; endpoint++) {
            put_bits(block, &position, c == 3 ? alpha_bits : color_bits, endpoints[endpoint][c]);
        }
    }
    for (unsigned stream = 0; stream < 2; stream++) {
        unsigned component = stream ^ selection;
        for (unsigned pixel = 0; pixel < 16; pixel++) {
            put_bits(block, &position, index_bits[component] - (pixel == 0),
                indices[component][pixel]);
        }
    }
}

/** Selects the lowest-error candidate from mode 6 and both dual-index modes. */
static void encode_bc7_balanced(const float samples[64], uint8_t block[16])
{
    encode_bc7(samples, block);
    float decoded[64];
    if (!decode_bc7(block, decoded)) {
        return;
    }
    double best = block_error(samples, decoded, 4);
    for (unsigned rotation = 0; rotation < 4 && best > 0; rotation++) {
        for (unsigned choice = 0; choice < 3; choice++) {
            uint8_t candidate[16];
            encode_bc7_dual(samples, candidate, rotation, choice != 0, choice == 2);
            if (decode_bc7(candidate, decoded)) {
                double error = block_error(samples, decoded, 4);
                if (error < best) {
                    best = error;
                    memcpy(block, candidate, 16);
                }
            }
        }
    }
}

/** Validates finite color, alpha, and the numeric range of the selected representation. */
static bool valid_sample(float value, unsigned channel, ImageAdvancedTextureFormat format)
{
    format = stored_format(format);
    return isfinite(value) && (channel != 3 || (value >= 0 && value <= 1)) &&
        (format != IMAGE_TEXTURE_RGBA16F || fabsf(value) <= 65504) &&
        (format != IMAGE_TEXTURE_BC6H_SFLOAT || (fabsf(value) <= 65504 && (channel != 3 || value == 1))) &&
        (format != IMAGE_TEXTURE_BC6H_UFLOAT || (value >= 0 && value <= 65504 && (channel != 3 || value == 1))) &&
        (!image_advanced_texture_is_sdr(format) || (value >= 0 && value <= 1)) &&
        (!(format >= IMAGE_TEXTURE_ASTC_HDR_4X4 && format <= IMAGE_TEXTURE_ASTC_HDR_12X12) ||
            (value >= 0 && value <= 65504));
}

/** Reads one validated surface using the native BPTC or ASTC decoder. */
static bool read_samples(FILE *file, const TextureProfile *profile, uint32_t width, uint32_t height,
                         float *pixels, bool swap)
{
    if (profile->model == 162) {
        size_t size = (size_t)surface_bytes(profile, width, height);
        uint8_t *blocks = g_try_malloc(size);
        bool valid = blocks && fread(blocks, 1, size, file) == size &&
            image_texture_astc_decode_profile(width, height, profile->block_x, profile->block_y,
                blocks, size, astc_profile(profile->format), pixels);
        g_free(blocks);
        for (size_t index = 0; valid && index < (size_t)width * height * 4; index++) {
            valid = valid_sample(pixels[index], (unsigned)(index % 4), profile->format);
        }
        return valid;
    }
    if (is_block(profile)) {
        for (uint32_t y = 0; y < height; y += 4) {
            for (uint32_t x = 0; x < width; x += 4) {
                uint8_t block[16];
                float samples[64];
                if (fread(block, 1, sizeof(block), file) != sizeof(block) ||
                    !(profile->model == 134 ? decode_bc7(block, samples) :
                        decode_bc6(block, samples, stored_format(profile->format) == IMAGE_TEXTURE_BC6H_SFLOAT))) {
                    return false;
                }
                for (unsigned row = 0; row < 4 && y + row < height; row++) {
                    for (unsigned column = 0; column < 4 && x + column < width; column++) {
                        memcpy(pixels + ((size_t)(y + row) * width + x + column) * 4,
                            samples + (row * 4 + column) * 4, 4 * sizeof(float));
                    }
                }
            }
        }
    } else {
        unsigned bytes = profile->bytes / 4;
        for (size_t index = 0; index < (size_t)width * height * 4; index++) {
            uint8_t sample[4];
            if (fread(sample, 1, bytes, file) != bytes) {
                return false;
            }
            uint32_t bits = read_ordered(sample, bytes, swap);
            if (bytes == 2) {
                pixels[index] = image_texture_half_to_float((uint16_t)bits);
            } else {
                memcpy(pixels + index, &bits, 4);
            }
            if (!valid_sample(pixels[index], (unsigned)(index % 4), profile->format)) {
                return false;
            }
        }
    }
    return true;
}

/** Converts an encoded sRGB sample to linear light for texture interpretation. */
static float decode_srgb(float value)
{
    return value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
}

/** Converts linear light back to the normalized encoded sample contract. */
static float encode_srgb(float value)
{
    return value <= 0.0031308f ? value * 12.92f : 1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
}

/** Applies explicit texture alpha and swizzle semantics without changing the transfer contract. */
static bool normalize_surface(const TextureLayout *layout, float *pixels, size_t count)
{
    bool srgb = layout->profile->transfer == 2;
    for (size_t index = 0; index < count; index++) {
        float *pixel = pixels + 4 * index;
        if (layout->opaque && pixel[3] != 1) {
            return false;
        }
        if (layout->premultiplied) {
            for (unsigned channel = 0; channel < 3; channel++) {
                float value = srgb ? decode_srgb(pixel[channel]) : pixel[channel];
                value = pixel[3] > 0 ? value / pixel[3] : 0;
                // Block quantization can produce slight overshoot in associated SDR samples.
                if (image_advanced_texture_is_sdr(layout->profile->format)) {
                    value = fminf(1, fmaxf(0, value));
                }
                pixel[channel] = srgb ? encode_srgb(value) : value;
            }
        }
        if (layout->swizzle[0]) {
            float original[4];
            memcpy(original, pixel, sizeof(original));
            for (unsigned channel = 0; channel < 4; channel++) {
                char token = layout->swizzle[channel];
                const char *components = "rgba";
                const char *component = strchr(components, token);
                if (!component) {
                    pixel[channel] = token == '1' ? 1 : 0;
                } else {
                    unsigned source = (unsigned)(component - components);
                    float value = original[source];
                    if (srgb && source < 3 && channel == 3) {
                        value = decode_srgb(value);
                    } else if (srgb && source == 3 && channel < 3) {
                        value = encode_srgb(value);
                    }
                    pixel[channel] = value;
                }
            }
        }
        if (!isfinite(pixel[3]) || pixel[3] < 0 || pixel[3] > 1 ||
            !isfinite(pixel[0]) || !isfinite(pixel[1]) || !isfinite(pixel[2])) {
            return false;
        }
    }
    return true;
}

/** Reads an explicitly described advanced texture in level/layer/face order. */
float *image_advanced_texture_read(const char *path, const char *family, unsigned page,
                                  uint32_t *width, uint32_t *height, uint32_t *count,
                                  ImageAdvancedTextureFormat *format)
{
    FILE *file = fopen(path, "rb");
    TextureLayout layout = {0};
    layout.profile = file && strcmp(family, "astc") ? probe(file, family) : NULL;
    long offset = -1;
    bool valid;
    if (file && !strcmp(family, "astc")) {
        layout.profile = raw_astc_profile(file, &layout.width, &layout.height);
        layout.layers = layout.faces = layout.levels = 1;
        offset = 16;
        valid = layout.profile && !page && valid_layout(&layout);
    } else {
        valid = layout.profile && (!strcmp(family, "dds") ? dds_layout(file, &layout, page, &offset) :
            ktx_layout(file, &layout, !strcmp(family, "ktx2"), page, &offset));
    }
    float *pixels = NULL;
    if (valid && offset >= 0) {
        unsigned level = page / (layout.layers * layout.faces);
        uint32_t w = edge(layout.width, level), h = edge(layout.height, level);
        pixels = g_try_malloc((size_t)w * h * 4 * sizeof(float));
        valid = pixels && !fseek(file, offset, SEEK_SET);
        if (valid && layout.scheme) {
            size_t stored = (size_t)surface_bytes(layout.profile, w, h);
            uint8_t *surface = image_texture_read_compressed_surface(file, layout.scheme,
                layout.encoded_length, stored, layout.layers * layout.faces,
                page % (layout.layers * layout.faces));
            FILE *record = surface ? fmemopen(surface, stored, "rb") : NULL;
            valid = record && read_samples(record, layout.profile, w, h, pixels, false);
            if (record) {
                fclose(record);
            }
            g_free(surface);
        } else if (valid) {
            valid = read_samples(file, layout.profile, w, h, pixels, layout.swap);
        }
        if (valid && (layout.premultiplied || layout.opaque || layout.swizzle[0])) {
            valid = normalize_surface(&layout, pixels, (size_t)w * h);
        }
        if (valid && layout.mirror) {
            for (uint32_t y = 0; y < h; y++) {
                for (uint32_t x = 0; x < w / 2; x++) {
                    float *left = pixels + ((size_t)y * w + x) * 4;
                    float *right = pixels + ((size_t)y * w + w - x - 1) * 4;
                    for (unsigned channel = 0; channel < 4; channel++) {
                        float value = left[channel];
                        left[channel] = right[channel];
                        right[channel] = value;
                    }
                }
            }
        }
        if (valid && layout.flip) {
            for (uint32_t y = 0; y < h / 2; y++) {
                for (size_t x = 0; x < (size_t)w * 4; x++) {
                    size_t top = (size_t)y * w * 4 + x, bottom = (size_t)(h - y - 1) * w * 4 + x;
                    float sample = pixels[top];
                    pixels[top] = pixels[bottom];
                    pixels[bottom] = sample;
                }
            }
        }
        if (valid) {
            *width = w;
            *height = h;
            *count = layout.layers * layout.faces * layout.levels;
            *format = layout.profile->format;
        } else {
            g_free(pixels);
            pixels = NULL;
        }
    }
    if (file) {
        fclose(file);
    }
    return pixels;
}

/** Writes the standard container framing and returns offsets in level/layer/face order. */
static bool write_layout_header(FILE *file, const char *family, const TextureLayout *layout,
                                long offsets[ADVANCED_SURFACE_LIMIT])
{
    const TextureProfile *profile = layout->profile;
    uint32_t width = layout->width, height = layout->height;
    unsigned surfaces = layout->layers * layout->faces;
    uint64_t stored = surface_bytes(profile, width, height);
    bool cube = layout->faces == 6;
    if (!strcmp(family, "astc")) {
        uint8_t header[16] = {0x13, 0xab, 0xa1, 0x5c, profile->block_x, profile->block_y, 1};
        write_le(header + 7, width, 3);
        write_le(header + 10, height, 3);
        write_le(header + 13, 1, 3);
        offsets[0] = sizeof(header);
        return fwrite(header, 1, sizeof(header), file) == sizeof(header);
    }
    if (!strcmp(family, "dds")) {
        uint8_t h[148] = {'D', 'D', 'S', ' '};
        write_le(h + 4, 124, 4);
        write_le(h + 8, (is_block(profile) ? 0x81007 : 0x100f) |
            (layout->levels > 1 ? 0x20000 : 0), 4);
        write_le(h + 12, height, 4);
        write_le(h + 16, width, 4);
        write_le(h + 20, is_block(profile) ? stored : width * profile->bytes, 4);
        write_le(h + 28, layout->levels > 1 ? layout->levels : 0, 4);
        write_le(h + 76, 32, 4);
        write_le(h + 80, 4, 4);
        memcpy(h + 84, "DX10", 4);
        write_le(h + 108, 0x1000 | (surfaces > 1 || layout->levels > 1 ? 8 : 0) |
            (layout->levels > 1 ? 0x400000 : 0), 4);
        write_le(h + 112, cube ? 0xfe00 : 0, 4);
        write_le(h + 128, profile->dxgi, 4);
        write_le(h + 132, 3, 4);
        write_le(h + 136, cube ? 4 : 0, 4);
        write_le(h + 140, layout->layers, 4);
        write_le(h + 144, profile->model == 133 ? 3 : 1, 4);
        uint64_t chain = 0;
        for (unsigned level = 0; level < layout->levels; level++) {
            offsets[level * surfaces] = (long)(148 + chain);
            chain += surface_bytes(profile, edge(width, level), edge(height, level));
        }
        for (unsigned level = 0; level < layout->levels; level++) {
            for (unsigned surface = 1; surface < surfaces; surface++) {
                offsets[level * surfaces + surface] = offsets[level * surfaces] +
                    (long)(chain * surface);
            }
        }
        return fwrite(h, 1, sizeof(h), file) == sizeof(h);
    }
    unsigned type_size = is_block(profile) ? 1 : profile->bytes / 4;
    if (!strcmp(family, "ktx")) {
        uint8_t h[64] = {0}, kv[28] = {0}, field[4];
        const char orientation[] = "KTXorientation\0S=r,T=d";
        memcpy(h, ktx_magic, 12);
        write_le(h + 12, 0x04030201, 4);
        write_le(h + 16, is_block(profile) ? 0 : type_size == 2 ? 0x140b : 0x1406, 4);
        write_le(h + 20, type_size, 4);
        write_le(h + 24, is_block(profile) ? 0 : 0x1908, 4);
        write_le(h + 28, profile->gl, 4);
        write_le(h + 32, profile->model == 133 ? 0x1907 : 0x1908, 4);
        write_le(h + 36, width, 4);
        write_le(h + 40, height, 4);
        write_le(h + 48, layout->array ? layout->layers : 0, 4);
        write_le(h + 52, layout->faces, 4);
        write_le(h + 56, layout->levels, 4);
        write_le(h + 60, sizeof(kv), 4);
        write_le(kv, sizeof(orientation), 4);
        memcpy(kv + 4, orientation, sizeof(orientation));
        if (fwrite(h, 1, sizeof(h), file) != sizeof(h) ||
            fwrite(kv, 1, sizeof(kv), file) != sizeof(kv)) {
            return false;
        }
        long position = sizeof(h) + sizeof(kv);
        for (unsigned level = 0; level < layout->levels; level++) {
            uint64_t size = surface_bytes(profile, edge(width, level), edge(height, level));
            write_le(field, !layout->array && cube ? size : size * surfaces, 4);
            if (fseek(file, position, SEEK_SET) || fwrite(field, 1, 4, file) != 4) {
                return false;
            }
            position += 4;
            for (unsigned surface = 0; surface < surfaces; surface++) {
                offsets[level * surfaces + surface] = position;
                position += (long)size;
            }
        }
        return true;
    }
    uint8_t h[80] = {0}, dfd[92], indices[ADVANCED_MIP_LIMIT][24] = {{0}};
    size_t dfd_size = descriptor(profile, dfd);
    uint32_t dfd_offset = sizeof(h) + 24 * layout->levels;
    uint64_t position = dfd_offset + dfd_size;
    memcpy(h, ktx2_magic, 12);
    write_le(h + 12, profile->vk, 4);
    write_le(h + 16, type_size, 4);
    write_le(h + 20, width, 4);
    write_le(h + 24, height, 4);
    write_le(h + 32, layout->array ? layout->layers : 0, 4);
    write_le(h + 36, layout->faces, 4);
    write_le(h + 40, layout->levels, 4);
    write_le(h + 48, dfd_offset, 4);
    write_le(h + 52, dfd_size, 4);
    for (unsigned index = layout->levels; index > 0; index--) {
        unsigned level = index - 1;
        uint64_t size = surface_bytes(profile, edge(width, level), edge(height, level));
        position = (position + profile->bytes - 1) & ~(uint64_t)(profile->bytes - 1);
        write_le(indices[level], position, 8);
        write_le(indices[level] + 8, size * surfaces, 8);
        write_le(indices[level] + 16, size * surfaces, 8);
        for (unsigned surface = 0; surface < surfaces; surface++) {
            offsets[level * surfaces + surface] = (long)(position + size * surface);
        }
        position += size * surfaces;
    }
    return fwrite(h, 1, sizeof(h), file) == sizeof(h) &&
        fwrite(indices, 24, layout->levels, file) == layout->levels &&
        fwrite(dfd, 1, dfd_size, file) == dfd_size;
}

/** Writes one already validated surface into its selected container payload. */
static bool write_surface(FILE *file, const TextureProfile *profile, uint32_t width,
                          uint32_t height, unsigned bands, const float *samples)
{
    bool valid = true;
    ImageAdvancedTextureFormat format = profile->format;
    if (profile->model == 162) {
        size_t size = (size_t)surface_bytes(profile, width, height);
        uint8_t *blocks = valid ? g_try_malloc(size) : NULL;
        bool linear = image_advanced_texture_is_linear_sdr(format);
        float *rgba = (bands == 3 || linear) && valid ? g_try_malloc((size_t)width * height * 16) : NULL;
        if (rgba) {
            for (size_t pixel = 0; pixel < (size_t)width * height; pixel++) {
                for (unsigned channel = 0; channel < 3; channel++) {
                    float value = samples[pixel * bands + channel];
                    rgba[pixel * 4 + channel] = linear ? (value <= 0.04045f ? value / 12.92f :
                        powf((value + 0.055f) / 1.055f, 2.4f)) : value;
                }
                rgba[pixel * 4 + 3] = bands == 4 ? samples[pixel * bands + 3] : 1;
            }
        }
        valid = valid && blocks && ((bands == 4 && !linear) || rgba) &&
            image_texture_astc_encode_profile(width, height, profile->block_x, profile->block_y,
                rgba ? rgba : samples, blocks, size, astc_profile(format)) &&
            fwrite(blocks, 1, size, file) == size;
        g_free(rgba);
        g_free(blocks);
    } else if (is_block(profile)) {
        for (uint32_t y = 0; valid && y < height; y += 4) {
            for (uint32_t x = 0; valid && x < width; x += 4) {
                float block_samples[64];
                uint8_t block[16];
                for (unsigned row = 0; row < 4; row++) {
                    for (unsigned column = 0; column < 4; column++) {
                        uint32_t sy = y + row < height ? y + row : height - 1;
                        uint32_t sx = x + column < width ? x + column : width - 1;
                        const float *pixel = samples + ((size_t)sy * width + sx) * bands;
                        float *destination = block_samples + (row * 4 + column) * 4;
                        memcpy(destination, pixel, bands * sizeof(float));
                        if (image_advanced_texture_is_linear_sdr(format)) {
                            for (unsigned channel = 0; channel < 3; channel++) {
                                float value = destination[channel];
                                destination[channel] = value <= 0.04045f ? value / 12.92f :
                                    powf((value + 0.055f) / 1.055f, 2.4f);
                            }
                        }
                        if (bands == 3) {
                            destination[3] = 1;
                        }
                    }
                }
                if (profile->model == 134) {
                    if (format == IMAGE_TEXTURE_BC7_BALANCED ||
                        format == IMAGE_TEXTURE_BC7_LINEAR_BALANCED) {
                        encode_bc7_balanced(block_samples, block);
                    } else {
                        encode_bc7(block_samples, block);
                    }
                } else if (format == IMAGE_TEXTURE_BC6H_UFLOAT_BALANCED ||
                    format == IMAGE_TEXTURE_BC6H_SFLOAT_BALANCED) {
                    encode_bc6_balanced(block_samples, block, format == IMAGE_TEXTURE_BC6H_SFLOAT_BALANCED);
                } else {
                    encode_bc6(block_samples, block, format == IMAGE_TEXTURE_BC6H_SFLOAT);
                }
                valid = fwrite(block, 1, sizeof(block), file) == sizeof(block);
            }
        }
    } else {
        unsigned bytes = profile->bytes / 4;
        uint8_t row[4096];
        size_t used = 0;
        for (size_t pixel = 0; valid && pixel < (size_t)width * height; pixel++) {
            for (unsigned channel = 0; valid && channel < 4; channel++) {
                float value = channel == 3 && bands == 3 ? 1 : samples[pixel * bands + channel];
                uint32_t bits;
                if (bytes == 2) {
                    uint16_t half = 0;
                    valid = image_texture_float_to_half(value, &half);
                    bits = half;
                } else {
                    memcpy(&bits, &value, 4);
                }
                write_le(row + used, bits, bytes);
                used += bytes;
                if (used == sizeof(row)) {
                    valid = valid && fwrite(row, 1, used, file) == used;
                    used = 0;
                }
            }
        }
        valid = valid && fwrite(row, 1, used, file) == used;
    }
    return valid;
}

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Reduces an advanced surface with alpha-weighted, exact-footprint area filtering. */
static float *reduce_surface(const float *source, uint32_t width, uint32_t height,
                             unsigned bands, uint32_t next_width, uint32_t next_height,
                             bool srgb)
{
    float *output = g_try_malloc((size_t)next_width * next_height * bands * sizeof(float));
    if (!output) {
        return NULL;
    }
    for (uint32_t y = 0; y < next_height; y++) {
        uint64_t top = (uint64_t)y * height, bottom = (uint64_t)(y + 1) * height;
        for (uint32_t x = 0; x < next_width; x++) {
            uint64_t left = (uint64_t)x * width, right = (uint64_t)(x + 1) * width;
            double sum[4] = {0};
            for (uint32_t sy = (uint32_t)(top / next_height);
                 sy < (bottom + next_height - 1) / next_height; sy++) {
                uint64_t y0 = (uint64_t)sy * next_height, y1 = y0 + next_height;
                uint64_t wy = (bottom < y1 ? bottom : y1) - (top > y0 ? top : y0);
                for (uint32_t sx = (uint32_t)(left / next_width);
                     sx < (right + next_width - 1) / next_width; sx++) {
                    uint64_t x0 = (uint64_t)sx * next_width, x1 = x0 + next_width;
                    uint64_t wx = (right < x1 ? right : x1) - (left > x0 ? left : x0);
                    const float *sample = source + ((size_t)sy * width + sx) * bands;
                    double weight = (double)wx * wy * (bands == 4 ? sample[3] : 1);
                    sum[3] += weight;
                    for (unsigned c = 0; c < 3; c++) {
                        double value = sample[c];
                        if (srgb) {
                            value = value <= 0.04045 ? value / 12.92 :
                                pow((value + 0.055) / 1.055, 2.4);
                        }
                        sum[c] += value * weight;
                    }
                }
            }
            float *sample = output + ((size_t)y * next_width + x) * bands;
            for (unsigned c = 0; c < 3; c++) {
                double value = sum[3] ? sum[c] / sum[3] : 0;
                if (srgb) {
                    value = value <= 0.0031308 ? value * 12.92 :
                        1.055 * pow(value, 1.0 / 2.4) - 0.055;
                    value = fmax(0, fmin(1, value));
                }
                sample[c] = (float)value;
            }
            if (bands == 4) {
                sample[3] = (float)(sum[3] / ((double)width * height));
            }
        }
    }
    return output;
}
#endif

/** Writes a bounded still or generated full mip chain without intermediate file staging. */
bool image_advanced_texture_write_levels(const char *path, const char *family,
    ImageAdvancedTextureFormat format, uint32_t width, uint32_t height, unsigned bands,
    const float *samples, bool generate)
{
    const TextureProfile *profile = NULL;
    for (unsigned index = 0; index < sizeof(profiles) / sizeof(profiles[0]); index++) {
        if (profiles[index].format == format) {
            profile = &profiles[index];
        }
    }
    TextureLayout layout = {.width = width, .height = height, .layers = 1, .faces = 1,
        .levels = 1, .profile = profile};
#ifdef IMAGE_CODEC_TEST_FIXTURES
    if (generate && width && height) {
        while (edge(width, layout.levels - 1) > 1 || edge(height, layout.levels - 1) > 1) {
            layout.levels++;
        }
    }
#else
    if (generate) {
        return false;
    }
#endif
    if (!profile || !samples || (bands != 3 && bands != 4) || !valid_layout(&layout) ||
        (strcmp(family, "dds") && strcmp(family, "ktx") && strcmp(family, "ktx2") &&
            strcmp(family, "astc")) ||
        (!strcmp(family, "dds") && !profile->dxgi) ||
        (!strcmp(family, "ktx") && !profile->gl) ||
        (!strcmp(family, "astc") && (generate || profile->model != 162 ||
            image_advanced_texture_is_linear_sdr(format)))) {
        return false;
    }
    for (size_t index = 0; index < (size_t)width * height * bands; index++) {
        if (!valid_sample(samples[index], (unsigned)(index % bands), format)) {
            return false;
        }
    }
    FILE *file = fopen(path, "wb");
    long offsets[ADVANCED_SURFACE_LIMIT];
    bool valid = file && write_layout_header(file, family, &layout, offsets);
#ifdef IMAGE_CODEC_TEST_FIXTURES
    float *owned = NULL;
    const float *current = samples;
    for (unsigned level = 0; valid && level < layout.levels; level++) {
        valid = !fseek(file, offsets[level], SEEK_SET) &&
            write_surface(file, profile, width, height, bands, current);
        if (valid && level + 1 < layout.levels) {
            uint32_t next_width = edge(width, 1), next_height = edge(height, 1);
            float *next = reduce_surface(current, width, height, bands, next_width, next_height,
                image_advanced_texture_is_sdr(format));
            g_free(owned);
            owned = next;
            current = next;
            width = next_width;
            height = next_height;
            valid = next != NULL;
        }
    }
    g_free(owned);
#else
    valid = valid && !fseek(file, offsets[0], SEEK_SET) &&
        write_surface(file, profile, width, height, bands, samples);
#endif
    if (file) {
        valid = fclose(file) == 0 && valid;
        if (valid && !strcmp(family, "astc")) {
            // Do not publish a raw HDR stream that would reopen under the LDR policy.
            valid = image_advanced_texture_format(path, family) == format;
        }
        if (!valid) {
            remove(path);
        }
    }
    return valid;
}

/** Preserves the established single-surface writer interface. */
bool image_advanced_texture_write(const char *path, const char *family,
                                  ImageAdvancedTextureFormat format, uint32_t width,
                                  uint32_t height, unsigned bands, const float *samples)
{
    return image_advanced_texture_write_levels(path, family, format, width, height, bands,
        samples, false);
}

/** Identifies the arrangement of an explicitly staged advanced texture collection. */
typedef enum {
    ADVANCED_ARRAY,
    ADVANCED_CUBE,
    ADVANCED_MIPS,
    ADVANCED_CUBE_MIPS,
    ADVANCED_CUBE_ARRAY,
    ADVANCED_MIP_ARRAY,
    ADVANCED_CUBE_MIP_ARRAY,
} AdvancedArrangement;

/** Holds the exact native collection selector and its validated storage profile. */
typedef struct {
    const char *family;
    ImageAdvancedTextureFormat format;
    AdvancedArrangement arrangement;
    unsigned scheme;
} AdvancedCollection;

/** Parses only known advanced collection identifiers, independent of input geometry. */
static bool collection_selector(const char *id, int depth, AdvancedCollection *collection)
{
    if (!id || strncmp(id, "advanced-", 9)) {
        return false;
    }
    const char *mode = id + 9;
    collection->family = !strncmp(mode, "dds-", 4) ? "dds" :
        !strncmp(mode, "ktx2-", 5) ? "ktx2" : !strncmp(mode, "ktx-", 4) ? "ktx" : NULL;
    if (!collection->family) {
        return false;
    }
    mode += strlen(collection->family) + 1;
    static const struct {
        const char *name;
        AdvancedArrangement arrangement;
    } arrangements[] = {
        {"cube-array-mip-chain-", ADVANCED_CUBE_MIP_ARRAY},
        {"cube-mip-chain-", ADVANCED_CUBE_MIPS}, {"cube-array-", ADVANCED_CUBE_ARRAY},
        {"mip-array-", ADVANCED_MIP_ARRAY}, {"mip-chain-", ADVANCED_MIPS},
        {"cubemap-", ADVANCED_CUBE}, {"array-", ADVANCED_ARRAY},
    };
    for (unsigned index = 0; index < sizeof(arrangements) / sizeof(arrangements[0]); index++) {
        size_t length = strlen(arrangements[index].name);
        if (!strncmp(mode, arrangements[index].name, length)) {
            collection->arrangement = arrangements[index].arrangement;
            char selector[64];
            collection->scheme = image_texture_split_supercompression(mode + length, selector);
            if (collection->scheme && strcmp(collection->family, "ktx2")) {
                return false;
            }
            collection->format = image_advanced_texture_selector(collection->family, depth,
                selector);
            return collection->format != IMAGE_TEXTURE_UNRECOGNIZED;
        }
    }
    return false;
}

/** Reports whether the compiled advanced writer recognizes an exact collection selector. */
bool image_advanced_collection_available(const char *id)
{
    AdvancedCollection collection;
    return collection_selector(id, 8, &collection) || collection_selector(id, 16, &collection) ||
        collection_selector(id, 32, &collection);
}

/** Resolves the first surface and count to one bounded level/layer/face layout. */
static bool collection_geometry(TextureLayout *layout, AdvancedArrangement arrangement,
                                unsigned count)
{
    layout->faces = arrangement == ADVANCED_CUBE || arrangement == ADVANCED_CUBE_MIPS ||
        arrangement == ADVANCED_CUBE_ARRAY || arrangement == ADVANCED_CUBE_MIP_ARRAY ? 6 : 1;
    unsigned levels = 1;
    if (arrangement == ADVANCED_MIPS || arrangement == ADVANCED_CUBE_MIPS) {
        levels = count / layout->faces;
        if (levels < 2) {
            return false;
        }
    } else if (arrangement == ADVANCED_MIP_ARRAY || arrangement == ADVANCED_CUBE_MIP_ARRAY) {
        while (edge(layout->width, levels - 1) > 1 || edge(layout->height, levels - 1) > 1) {
            levels++;
        }
        if (levels < 2) {
            return false;
        }
    }
    bool array = arrangement == ADVANCED_ARRAY || arrangement == ADVANCED_CUBE_ARRAY ||
        arrangement == ADVANCED_MIP_ARRAY || arrangement == ADVANCED_CUBE_MIP_ARRAY;
    layout->levels = levels;
    layout->layers = array ? count / (layout->faces * levels) : 1;
    layout->array = array;
    return (!array || layout->layers >= 2) && count == layout->layers * layout->faces * levels &&
        valid_layout(layout);
}

/** Assembles validated single-surface records, preserving their already encoded payloads. */
bool image_advanced_collection_write(const char *source, const char *target, const char *id,
                                     int depth, int transfer, bool lossless)
{
    AdvancedCollection collection;
    if (!collection_selector(id, depth, &collection) || transfer != 13 ||
        (lossless && collection.format != IMAGE_TEXTURE_RGBA32F)) {
        return false;
    }
    CollectionInput input;
    if (!image_collection_open(&input, source)) {
        return false;
    }
    FILE *output = fopen(target, "wb");
    TextureLayout layout = {0};
    long offsets[ADVANCED_SURFACE_LIMIT];
    bool valid = output != NULL;
    for (unsigned page = 0; valid && page < input.count; page++) {
        uint32_t length = 0;
        unsigned char *data = image_collection_next(&input, &length);
        FILE *record = data ? fmemopen(data, length, "rb") : NULL;
        TextureLayout staged = {0};
        long offset = -1;
        staged.profile = record ? probe(record, collection.family) : NULL;
        valid = staged.profile && staged.profile->format == stored_format(collection.format) &&
            (!strcmp(collection.family, "dds") ? dds_layout(record, &staged, 0, &offset) :
                ktx_layout(record, &staged, !strcmp(collection.family, "ktx2"), 0, &offset)) &&
            staged.layers == 1 && staged.faces == 1 && staged.levels == 1 && !staged.flip &&
            !staged.scheme && !staged.swap && !staged.mirror && !staged.premultiplied &&
            !staged.opaque && !staged.swizzle[0];
        if (valid && page == 0) {
            layout = staged;
            valid = collection_geometry(&layout, collection.arrangement, input.count) &&
                write_layout_header(output, collection.family, &layout, offsets);
        }
        if (valid) {
            unsigned level = page / (layout.layers * layout.faces);
            valid = staged.width == edge(layout.width, level) &&
                staged.height == edge(layout.height, level);
        }
        if (valid) {
            size_t size = (size_t)surface_bytes(staged.profile, staged.width, staged.height);
            float *samples = g_try_malloc((size_t)staged.width * staged.height * 16);
            valid = samples && offset >= 0 && (uint64_t)offset + size == length &&
                !fseek(record, offset, SEEK_SET) &&
                read_samples(record, staged.profile, staged.width, staged.height, samples, false) &&
                !fseek(output, offsets[page], SEEK_SET) &&
                fwrite(data + offset, 1, size, output) == size;
            g_free(samples);
        }
        if (record) {
            fclose(record);
        }
        g_free(data);
    }
    valid = valid && image_collection_complete(&input);
    image_collection_close(&input);
    if (output) {
        valid = fclose(output) == 0 && valid;
    }
    if (valid && collection.scheme) {
        valid = image_texture_supercompress_file(target, collection.scheme);
    }
    if (valid) {
        output = fopen(target, "rb");
        TextureLayout verified = {0};
        long offset;
        verified.profile = output ? probe(output, collection.family) : NULL;
        valid = verified.profile == layout.profile &&
            (!strcmp(collection.family, "dds") ? dds_layout(output, &verified, 0, &offset) :
                ktx_layout(output, &verified, !strcmp(collection.family, "ktx2"), 0, &offset)) &&
            verified.width == layout.width && verified.height == layout.height &&
            verified.layers == layout.layers && verified.faces == layout.faces &&
            verified.levels == layout.levels && verified.scheme == collection.scheme;
        if (output) {
            fclose(output);
        }
    }
    if (!valid) {
        remove(target);
    }
    return valid;
}
