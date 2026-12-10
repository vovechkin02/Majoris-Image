#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <glib.h>

#include <zlib.h>
#include <zstd.h>

#include "texture-codecs.h"

#define TEXTURE_PIXEL_LIMIT (32ULL * 1024 * 1024)
#define TEXTURE_METADATA_LIMIT (1024 * 1024)
#define TEXTURE_LEVEL_BYTE_LIMIT (128U * 1024 * 1024)
#define TEXTURE_ZSTD_WINDOW_LOG 23
#define TEXTURE_STREAM_CHUNK_BYTES 32768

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

#define TEXTURE_SURFACE_LIMIT 128U
#define TEXTURE_MIP_LIMIT 15U

/** Returns one mip dimension, with the required minimum of one texel. */
static uint32_t mip_edge(uint32_t base, unsigned level)
{
    uint32_t edge = base >> level;
    return edge ? edge : 1;
}

/** Returns the maximum complete mip-chain length for the base geometry. */
static unsigned mip_count(uint32_t width, uint32_t height)
{
    unsigned count = 1;
    uint32_t edge = width > height ? width : height;
    while (edge > 1) {
        edge >>= 1;
        count++;
    }
    return count;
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
        uint8_t *entry = g_try_malloc(padded);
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
        g_free(entry);
        if (!valid) {
            return false;
        }
        length -= 4 + padded;
    }
    return true;
}

/** Reverses rows in place for bottom-up texture metadata. */
static void flip_layer(uint8_t *pixels, uint32_t width, uint32_t height, bool flip)
{
    if (flip) {
        size_t stride = (size_t)width * 4;
        for (uint32_t row = 0; row < height / 2; row++) {
            uint8_t *top = pixels + row * stride;
            uint8_t *bottom = pixels + (height - row - 1) * stride;
            for (size_t index = 0; index < stride; index++) {
                uint8_t sample = top[index];
                top[index] = bottom[index];
                bottom[index] = sample;
            }
        }
    }
}

/** Inflates exactly one bounded KTX2 level, retaining only the selected layer. */
static uint8_t *read_zlib_level(FILE *file, size_t compressed_size, size_t layer_size,
                                uint32_t layers, unsigned page, bool final_level)
{
    uint8_t input[32768], output[32768];
    uint8_t *pixels = g_try_malloc(layer_size);
    z_stream stream = {0};
    if (!pixels || inflateInit(&stream) != Z_OK) {
        g_free(pixels);
        return NULL;
    }
    size_t remaining = compressed_size;
    size_t decoded = 0;
    size_t total_size = layer_size * layers;
    size_t start = layer_size * page;
    size_t end = start + layer_size;
    int status = Z_OK;
    bool valid = true;
    while (status == Z_OK) {
        if (!stream.avail_in && remaining) {
            size_t count = remaining < sizeof(input) ? remaining : sizeof(input);
            if (fread(input, 1, count, file) != count) {
                valid = false;
                break;
            }
            remaining -= count;
            stream.next_in = input;
            stream.avail_in = (uInt)count;
        }
        stream.next_out = output;
        stream.avail_out = sizeof(output);
        size_t before = stream.avail_in;
        status = inflate(&stream, Z_NO_FLUSH);
        size_t count = sizeof(output) - stream.avail_out;
        if (count > total_size - decoded ||
            (status == Z_OK && !count && before == stream.avail_in)) {
            valid = false;
            break;
        }
        size_t first = decoded > start ? decoded : start;
        size_t last = decoded + count < end ? decoded + count : end;
        if (first < last) {
            memcpy(pixels + first - start, output + first - decoded, last - first);
        }
        decoded += count;
    }
    valid = valid && status == Z_STREAM_END && !remaining && !stream.avail_in &&
        decoded == total_size && (!final_level || fgetc(file) == EOF) && !ferror(file);
    inflateEnd(&stream);
    if (!valid) {
        g_free(pixels);
        return NULL;
    }
    return pixels;
}

/** Decodes one bounded Zstandard frame, retaining only the requested array layer. */
static uint8_t *read_zstd_level(FILE *file, size_t compressed_size, size_t layer_size,
                               uint32_t layers, unsigned page, bool final_level)
{
    uint8_t input[TEXTURE_STREAM_CHUNK_BYTES], output[TEXTURE_STREAM_CHUNK_BYTES];
    uint8_t *pixels = g_try_malloc(layer_size);
    ZSTD_DCtx *context = ZSTD_createDCtx();
    if (!pixels || !context || ZSTD_isError(ZSTD_DCtx_setParameter(
            context, ZSTD_d_windowLogMax, TEXTURE_ZSTD_WINDOW_LOG))) {
        g_free(pixels);
        ZSTD_freeDCtx(context);
        return NULL;
    }
    size_t remaining = compressed_size;
    size_t decoded = 0;
    size_t total_size = layer_size * layers;
    size_t start = layer_size * page;
    size_t end = start + layer_size;
    ZSTD_inBuffer source = {input, 0, 0};
    size_t status = 1;
    bool valid = true;
    while (status) {
        if (source.pos == source.size && remaining) {
            size_t count = remaining < sizeof(input) ? remaining : sizeof(input);
            if (fread(input, 1, count, file) != count) {
                valid = false;
                break;
            }
            remaining -= count;
            source.size = count;
            source.pos = 0;
        }
        ZSTD_outBuffer target = {output, sizeof(output), 0};
        size_t before = source.pos;
        status = ZSTD_decompressStream(context, &target, &source);
        if (ZSTD_isError(status) || target.pos > total_size - decoded ||
            (status && !target.pos && before == source.pos)) {
            valid = false;
            break;
        }
        size_t first = decoded > start ? decoded : start;
        size_t last = decoded + target.pos < end ? decoded + target.pos : end;
        if (first < last) {
            memcpy(pixels + first - start, output + first - decoded, last - first);
        }
        decoded += target.pos;
    }
    valid = valid && !status && !remaining && source.pos == source.size &&
        decoded == total_size && (!final_level || fgetc(file) == EOF) && !ferror(file);
    ZSTD_freeDCtx(context);
    if (!valid) {
        g_free(pixels);
        return NULL;
    }
    return pixels;
}

/** Separates a bounded explicit selector from its optional outer compression suffix. */
unsigned image_texture_split_supercompression(const char *selector, char base[64])
{
    size_t length = strlen(selector);
    if (!length || length >= 64) {
        base[0] = 0;
        return 0;
    }
    unsigned scheme = length > 5 && !strcmp(selector + length - 5, "-zstd") ? 2 :
        length > 5 && !strcmp(selector + length - 5, "-zlib") ? 3 : 0;
    size_t size = scheme ? length - 5 : length;
    memcpy(base, selector, size);
    base[size] = 0;
    return scheme;
}

/** Inflates a validated level boundary while retaining only the selected surface. */
uint8_t *image_texture_read_compressed_surface(FILE *file, unsigned scheme, size_t encoded,
    size_t stored, unsigned surfaces, unsigned page)
{
    if (!file || !stored || !surfaces || page >= surfaces ||
        stored > TEXTURE_LEVEL_BYTE_LIMIT / surfaces || !encoded ||
        (scheme == 2 && encoded > ZSTD_compressBound(stored * surfaces)) ||
        (scheme == 3 && encoded > compressBound(stored * surfaces))) {
        return NULL;
    }
    return scheme == 2 ? read_zstd_level(file, encoded, stored, surfaces, page, false) :
        scheme == 3 ? read_zlib_level(file, encoded, stored, surfaces, page, false) : NULL;
}

/** Returns the BC storage size for a previously validated surface. */
static size_t dds_layer_size(uint32_t format, uint32_t width, uint32_t height);
/** Decodes a validated BC surface into its allocated RGBA8 raster. */
static bool read_bc_layer(FILE *file, uint32_t width, uint32_t height, uint32_t format,
                          uint8_t *pixels);

/** Identifies the single- and dual-channel block formats. */
static bool is_bc_data(uint32_t format)
{
    return format == 80 || format == 81 || format == 83 || format == 84;
}

/** Identifies signed-normalized data blocks, distinct from unsigned color samples. */
static bool is_bc_signed(uint32_t format)
{
    return format == 81 || format == 84;
}

/** Identifies single-channel data blocks in either numeric representation. */
static bool is_bc_single(uint32_t format)
{
    return format == 80 || format == 81;
}

/** Returns the storage size of a supported compressed block. */
static size_t bc_block_size(uint32_t format)
{
    return format == 72 || is_bc_single(format) ? 8 : 16;
}

/** Maps a KTX base format to the number of stored color channels. */
static uint32_t ktx_base_format(uint32_t format)
{
    return is_bc_single(format) ? 0x1903 : is_bc_data(format) ? 0x8227 : 0x1908;
}

/** One shared mapping for legacy BC selectors and their standardized container identifiers. */
typedef struct {
    const char *selector;
    uint32_t dxgi, gl, vk;
} BcProfile;

static const BcProfile bc_profiles[] = {
    {"bc1", 72, 0x8c4d, 134},
    {"bc2", 75, 0x8c4e, 136},
    {"bc3", 78, 0x8c4f, 138},
    {"bc4", 80, 0x8dbb, 139},
    {"bc4-snorm", 81, 0x8dbc, 140},
    {"bc5", 83, 0x8dbd, 141},
    {"bc5-snorm", 84, 0x8dbe, 142},
};

/** Resolves an exact codec suffix, without accepting unknown layouts or prefixes. */
static const BcProfile *bc_profile(const char *selector)
{
    for (size_t index = 0; index < sizeof(bc_profiles) / sizeof(bc_profiles[0]); index++) {
        if (!strcmp(selector, bc_profiles[index].selector)) {
            return &bc_profiles[index];
        }
    }
    return NULL;
}

/** Maps explicit KTX 1 compressed formats to the shared BC decoder identifiers. */
static uint32_t ktx_bc_format(uint32_t internal)
{
    for (size_t index = 0; index < sizeof(bc_profiles) / sizeof(bc_profiles[0]); index++) {
        if (internal == bc_profiles[index].gl) {
            return bc_profiles[index].dxgi;
        }
    }
    return 0;
}

/** Maps an explicit KTX output selector to the shared block format. */
static uint32_t ktx_bc_internal(const char *format)
{
    const char *selector = !strncmp(format, "ktx-", 4) ? format + 4 :
        !strncmp(format, "ktx2-", 5) ? format + 5 : NULL;
    const BcProfile *profile = selector ? bc_profile(selector) : NULL;
    return profile ? profile->gl : 0;
}

/** Resolves a single-level KTX2 BC selector and its outer lossless compressor. */
bool image_texture_supercompressed_bc(const char *format, char payload[24], bool *zstd)
{
    if (!format || strncmp(format, "ktx2-bc", 7)) {
        return false;
    }
    size_t length = strlen(format);
    if (length < 5 || length - 5 >= 24) {
        return false;
    }
    const char *suffix = format + length - 5;
    if (strcmp(suffix, "-zlib") && strcmp(suffix, "-zstd")) {
        return false;
    }
    memcpy(payload, format, length - 5);
    payload[length - 5] = 0;
    *zstd = !strcmp(suffix, "-zstd");
    return ktx_bc_internal(payload) != 0;
}

/** Maps supported Vulkan BC formats to the shared BC decoder identifiers. */
static uint32_t ktx2_bc_format(uint32_t vk_format)
{
    for (size_t index = 0; index < sizeof(bc_profiles) / sizeof(bc_profiles[0]); index++) {
        if (vk_format == bc_profiles[index].vk) {
            return bc_profiles[index].dxgi;
        }
    }
    return 0;
}

/** Maps a shared BC identifier to its Vulkan format, or the existing RGBA8 default. */
static uint32_t ktx2_vk_format(uint32_t dxgi)
{
    for (size_t index = 0; index < sizeof(bc_profiles) / sizeof(bc_profiles[0]); index++) {
        if (dxgi == bc_profiles[index].dxgi) {
            return bc_profiles[index].vk;
        }
    }
    return 43;
}

/** Builds a Khronos basic descriptor for a supported BC block format. */
static size_t bc_descriptor(uint8_t descriptor[92], uint32_t bc_format)
{
    size_t length = bc_block_size(bc_format) == 8 ? 44 : 60;
    memset(descriptor, 0, 92);
    write_le(descriptor, length, 4);
    write_le(descriptor + 8, 2, 2);
    write_le(descriptor + 10, length - 4, 2);
    descriptor[12] = bc_format == 72 ? 128 : bc_format == 75 ? 129 :
        bc_format == 78 ? 130 : is_bc_single(bc_format) ? 131 : 132;
    descriptor[13] = 1;
    descriptor[14] = is_bc_data(bc_format) ? 1 : 2;
    descriptor[16] = 3;
    descriptor[17] = 3;
    descriptor[20] = (uint8_t)bc_block_size(bc_format);
    descriptor[30] = 63;
    descriptor[31] = is_bc_data(bc_format) ? 0 : bc_format == 72 ? 1 : 0x1f;
    if (is_bc_signed(bc_format)) {
        descriptor[31] |= 0x40;
        write_le(descriptor + 36, UINT32_C(0x80000000), 4);
    }
    write_le(descriptor + 40, is_bc_signed(bc_format) ? INT32_MAX : UINT32_MAX, 4);
    if (length == 60) {
        write_le(descriptor + 44, 64, 2);
        descriptor[46] = 63;
        descriptor[47] = is_bc_data(bc_format) ? 1 : 0;
        if (is_bc_signed(bc_format)) {
            descriptor[47] |= 0x40;
            write_le(descriptor + 52, UINT32_C(0x80000000), 4);
        }
        write_le(descriptor + 56, is_bc_signed(bc_format) ? INT32_MAX : UINT32_MAX, 4);
    }
    return length;
}

/** Rounds a bounded KTX2 level offset up to its texel-block alignment. */
static uint32_t align_level(uint32_t offset, uint32_t alignment)
{
    return (offset + alignment - 1) & ~(alignment - 1);
}

/** Consumes only the zero padding required between metadata and a level. */
static bool read_level_padding(FILE *file, uint32_t length)
{
    for (uint32_t index = 0; index < length; index++) {
        if (fgetc(file) != 0) {
            return false;
        }
    }
    return true;
}

/** Reads one selected surface at a verified offset in a bounded layout. */
static uint8_t *read_surface(FILE *file, long offset, uint32_t width, uint32_t height,
                             uint32_t bc_format, bool flip)
{
    size_t size = pixel_bytes(width, height);
    uint8_t *pixels = size ? g_try_malloc(size) : NULL;
    if (!pixels || fseek(file, offset, SEEK_SET) ||
        !(bc_format ? read_bc_layer(file, width, height, bc_format, pixels) :
          fread(pixels, 1, size, file) == size)) {
        g_free(pixels);
        return NULL;
    }
    flip_layer(pixels, width, height, flip);
    return pixels;
}

/** Validates complete decoded geometry, page count and memory budget for a layout. */
static bool valid_layout(uint32_t width, uint32_t height, uint32_t layers,
                         uint32_t faces, uint32_t levels)
{
    if (!pixel_bytes(width, height) || !layers || layers > TEXTURE_SURFACE_LIMIT ||
        (faces != 1 && faces != 6) || (faces == 6 && width != height) || !levels ||
        levels > mip_count(width, height) || levels > TEXTURE_MIP_LIMIT ||
        (uint64_t)layers * faces * levels > TEXTURE_SURFACE_LIMIT) {
        return false;
    }
    uint64_t decoded = 0;
    for (unsigned level = 0; level < levels; level++) {
        decoded += (uint64_t)pixel_bytes(mip_edge(width, level), mip_edge(height, level)) *
            layers * faces;
    }
    return decoded <= TEXTURE_LEVEL_BYTE_LIMIT;
}

/** Reads uncompressed or BC KTX1/KTX2 cubemaps and mip chains in level-first page order. */
static uint8_t *read_ktx_layout(FILE *file, bool version2, uint32_t *width,
                                uint32_t *height, unsigned page, uint32_t *count)
{
    uint8_t header[80] = {0};
    size_t header_size = version2 ? 80 : 64;
    if (fseek(file, 0, SEEK_SET) || fread(header, 1, header_size, file) != header_size ||
        memcmp(header, version2 ? ktx2_magic : ktx_magic, 12)) {
        return NULL;
    }
    uint32_t base_width = read_le(header + (version2 ? 20 : 36), 4);
    uint32_t base_height = read_le(header + (version2 ? 24 : 40), 4);
    uint32_t layers = read_le(header + (version2 ? 32 : 48), 4);
    uint32_t faces = read_le(header + (version2 ? 36 : 52), 4);
    uint32_t levels = read_le(header + (version2 ? 40 : 56), 4);
    bool array = layers != 0;
    layers = layers ? layers : 1;
    if (!valid_layout(base_width, base_height, layers, faces, levels) ||
        page >= layers * faces * levels) {
        return NULL;
    }
    unsigned selected_level = page / (layers * faces);
    unsigned selected_surface = page % (layers * faces);
    uint32_t bc_format = version2 ? ktx2_bc_format(read_le(header + 12, 4)) :
        ktx_bc_format(read_le(header + 28, 4));
    uint32_t surface_width = mip_edge(base_width, selected_level);
    uint32_t surface_height = mip_edge(base_height, selected_level);
    long selected_offset = -1;
    bool flip = false;
    unsigned scheme = 0;
    size_t selected_length = 0;
    if (version2) {
        uint8_t actual[92], expected[92];
        size_t descriptor_size = sizeof(expected);
        if (bc_format) {
            descriptor_size = bc_descriptor(expected, bc_format);
        } else {
            rgba_descriptor(expected);
        }
        uint32_t dfd_offset = 80 + levels * 24;
        uint32_t metadata_start = dfd_offset + (uint32_t)descriptor_size;
        uint32_t metadata_length = read_le(header + 60, 4);
        scheme = read_le(header + 44, 4);
        uint32_t alignment = scheme ? 1 : bc_format ? (uint32_t)bc_block_size(bc_format) : 4;
        uint32_t offsets[TEXTURE_MIP_LIMIT], lengths[TEXTURE_MIP_LIMIT];
        if ((!bc_format && read_le(header + 12, 4) != 43) ||
            read_le(header + 16, 4) != 1 || read_le(header + 28, 4) ||
            (scheme != 0 && scheme != 2 && scheme != 3) || read_le(header + 48, 4) != dfd_offset ||
            read_le(header + 52, 4) != descriptor_size ||
            metadata_length > TEXTURE_METADATA_LIMIT ||
            read_le(header + 56, 4) != (metadata_length ? metadata_start : 0) ||
            read_le(header + 64, 4) || read_le(header + 68, 4) ||
            read_le(header + 72, 4) || read_le(header + 76, 4)) {
            return NULL;
        }
        for (unsigned level = 0; level < levels; level++) {
            uint8_t index[24];
            size_t stored = dds_layer_size(bc_format ? bc_format : 29,
                mip_edge(base_width, level), mip_edge(base_height, level));
            size_t length = stored * layers * faces;
            if (fread(index, 1, sizeof(index), file) != sizeof(index) ||
                read_le(index + 4, 4) || read_le(index + 12, 4) ||
                read_le(index + 20, 4) || !read_le(index + 8, 4) ||
                (!scheme && read_le(index + 8, 4) != length) ||
                (scheme == 2 && read_le(index + 8, 4) > ZSTD_compressBound(length)) ||
                (scheme == 3 && read_le(index + 8, 4) > compressBound(length)) ||
                read_le(index + 16, 4) != length) {
                return NULL;
            }
            offsets[level] = read_le(index, 4);
            lengths[level] = read_le(index + 8, 4);
            if (level == selected_level) {
                selected_offset = (long)offsets[level] + (scheme ? 0 : (long)(stored * selected_surface));
                selected_length = lengths[level];
            }
        }
        if (fread(actual, 1, descriptor_size, file) != descriptor_size ||
            memcmp(actual, expected, descriptor_size) ||
            !read_metadata(file, metadata_length, true, &flip) || (faces == 6 && flip)) {
            return NULL;
        }
        uint32_t position = metadata_start + metadata_length;
        for (unsigned index = levels; index > 0; index--) {
            unsigned level = index - 1;
            uint32_t aligned = align_level(position, alignment);
            if (offsets[level] != aligned || !read_level_padding(file, aligned - position) ||
                fseek(file, lengths[level], SEEK_CUR)) {
                return NULL;
            }
            position = aligned + lengths[level];
        }
    } else {
        if (read_le(header + 12, 4) != 0x04030201 ||
            read_le(header + 16, 4) != (bc_format ? 0U : 0x1401U) ||
            read_le(header + 20, 4) != 1 ||
            read_le(header + 24, 4) != (bc_format ? 0U : 0x1908U) ||
            (!bc_format && read_le(header + 28, 4) != 0x8c43) ||
            read_le(header + 32, 4) != ktx_base_format(bc_format) ||
            read_le(header + 44, 4) ||
            !read_metadata(file, read_le(header + 60, 4), false, &flip) || (faces == 6 && flip)) {
            return NULL;
        }
        for (unsigned level = 0; level < levels; level++) {
            uint8_t length[4];
            size_t stored = dds_layer_size(bc_format ? bc_format : 29,
                mip_edge(base_width, level), mip_edge(base_height, level));
            // KTX1's non-array cubemap imageSize is per face, not per level.
            size_t declared = !array && faces == 6 ? stored : stored * layers * faces;
            if (fread(length, 1, 4, file) != 4 || read_le(length, 4) != declared) {
                return NULL;
            }
            long position = ftell(file);
            if (position < 0 || fseek(file, (long)(stored * layers * faces), SEEK_CUR)) {
                return NULL;
            }
            if (level == selected_level) {
                selected_offset = position + (long)(stored * selected_surface);
            }
        }
    }
    long end = ftell(file);
    if (selected_offset < 0 || end < 0 || fseek(file, 0, SEEK_END) || ftell(file) != end) {
        return NULL;
    }
    uint8_t *pixels = NULL;
    if (scheme) {
        size_t stored = dds_layer_size(bc_format ? bc_format : 29, surface_width, surface_height);
        uint8_t *surface = !fseek(file, selected_offset, SEEK_SET) ?
            image_texture_read_compressed_surface(file, scheme, selected_length, stored,
                layers * faces, selected_surface) : NULL;
        if (surface) {
            FILE *record = fmemopen(surface, stored, "rb");
            pixels = record ? read_surface(record, 0, surface_width, surface_height,
                bc_format, flip) : NULL;
            if (record) {
                fclose(record);
            }
            g_free(surface);
        }
    } else {
        pixels = read_surface(file, selected_offset, surface_width, surface_height, bc_format, flip);
    }
    if (pixels) {
        *width = surface_width;
        *height = surface_height;
        *count = layers * faces * levels;
    }
    return pixels;
}

/** Reads a single supported KTX level after validating every structural field. */
static uint8_t *read_ktx(FILE *file, bool version2, uint32_t *width, uint32_t *height,
                         unsigned page, uint32_t *count)
{
    uint8_t header[104];
    size_t header_size = version2 ? 104 : 64;
    if (fread(header, 1, header_size, file) != header_size ||
        memcmp(header, version2 ? ktx2_magic : ktx_magic, 12)) {
        return NULL;
    }
    if (read_le(header + (version2 ? 36 : 52), 4) == 6 ||
        read_le(header + (version2 ? 40 : 56), 4) > 1) {
        return read_ktx_layout(file, version2, width, height, page, count);
    }
    bool flip = false;
    size_t size;
    uint32_t bc_format = 0;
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
        uint32_t scheme = read_le(header + 44, 4);
        uint32_t encoded_size = read_le(header + 88, 4);
        uint32_t vk_format = read_le(header + 12, 4);
        bc_format = ktx2_bc_format(vk_format);
        uint8_t actual[92], expected[92];
        size_t descriptor_size = sizeof(expected);
        if (bc_format) {
            descriptor_size = bc_descriptor(expected, bc_format);
        } else {
            rgba_descriptor(expected);
        }
        uint32_t metadata_start = 104 + (uint32_t)descriptor_size;
        uint32_t alignment = scheme ? 1 : bc_format ? (uint32_t)bc_block_size(bc_format) : 4;
        size_t stored = bc_format && size ? dds_layer_size(bc_format, *width, *height) : size;
        if (!size || (!bc_format && vk_format != 43) || read_le(header + 16, 4) != 1 ||
            read_le(header + 28, 4) || layers > 128 || page >= layers ||
            size > TEXTURE_LEVEL_BYTE_LIMIT / layers ||
            read_le(header + 36, 4) != 1 || read_le(header + 40, 4) != 1 ||
            (scheme != 0 && scheme != 2 && scheme != 3) ||
            read_le(header + 48, 4) != 104 || read_le(header + 52, 4) != descriptor_size ||
            read_le(header + 64, 4) || read_le(header + 68, 4) ||
            read_le(header + 72, 4) || read_le(header + 76, 4) ||
            read_le(header + 84, 4) || !encoded_size ||
            (scheme == 0 && encoded_size != stored * layers) ||
            (scheme == 3 && encoded_size > compressBound(stored * layers)) ||
            (scheme == 2 && encoded_size > ZSTD_compressBound(stored * layers)) ||
            read_le(header + 92, 4) || read_le(header + 96, 4) != stored * layers ||
            read_le(header + 100, 4) || metadata_length > TEXTURE_METADATA_LIMIT ||
            (metadata_length ? metadata_offset != metadata_start : metadata_offset != 0) ||
            offset != align_level(metadata_start + metadata_length, alignment) ||
            fread(actual, 1, descriptor_size, file) != descriptor_size ||
            memcmp(actual, expected, descriptor_size) ||
            !read_metadata(file, metadata_length, true, &flip) ||
            !read_level_padding(file, offset - metadata_start - metadata_length)) {
            return NULL;
        }
        if (scheme == 2 || scheme == 3) {
            uint8_t *pixels = scheme == 2 ?
                read_zstd_level(file, encoded_size, stored, layers, page, true) :
                read_zlib_level(file, encoded_size, stored, layers, page, true);
            if (pixels && bc_format) {
                FILE *blocks = fmemopen(pixels, stored, "rb");
                uint8_t *rgba = g_try_malloc(size);
                bool valid = blocks && rgba && read_bc_layer(blocks, *width, *height,
                    bc_format, rgba);
                if (blocks) {
                    fclose(blocks);
                }
                g_free(pixels);
                if (!valid) {
                    g_free(rgba);
                    return NULL;
                }
                pixels = rgba;
            }
            if (pixels) {
                flip_layer(pixels, *width, *height, flip);
                *count = layers;
            }
            return pixels;
        }
    } else {
        *width = read_le(header + 36, 4);
        *height = read_le(header + 40, 4);
        size = pixel_bytes(*width, *height);
        layers = read_le(header + 48, 4);
        layers = layers ? layers : 1;
        uint8_t level_size[4];
        uint32_t internal = read_le(header + 28, 4);
        bc_format = ktx_bc_format(internal);
        size_t stored = bc_format && size ? dds_layer_size(bc_format, *width, *height) : size;
        if (!size || read_le(header + 12, 4) != 0x04030201 ||
            read_le(header + 16, 4) != (bc_format ? 0U : 0x1401U) ||
            read_le(header + 20, 4) != 1 ||
            read_le(header + 24, 4) != (bc_format ? 0U : 0x1908U) ||
            (!bc_format && internal != 0x8c43) ||
            read_le(header + 32, 4) != ktx_base_format(bc_format) || read_le(header + 44, 4) ||
            layers > 128 || page >= layers || size > 134217728u / layers ||
            read_le(header + 52, 4) != 1 ||
            read_le(header + 56, 4) != 1 ||
            !read_metadata(file, read_le(header + 60, 4), false, &flip) ||
            fread(level_size, 1, 4, file) != 4 || read_le(level_size, 4) != stored * layers) {
            return NULL;
        }
    }
    if (bc_format) {
        size_t stored = dds_layer_size(bc_format, *width, *height);
        long start = ftell(file);
        if (start < 0 || fseek(file, 0, SEEK_END) ||
            ftell(file) != start + (long)(stored * layers) ||
            fseek(file, start + (long)(stored * page), SEEK_SET)) {
            return NULL;
        }
        uint8_t *pixels = g_try_malloc(size);
        if (!pixels || !read_bc_layer(file, *width, *height, bc_format, pixels)) {
            g_free(pixels);
            return NULL;
        }
        flip_layer(pixels, *width, *height, flip);
        *count = layers;
        return pixels;
    }
    if (fseek(file, (long)(size * page), SEEK_CUR)) {
        return NULL;
    }
    uint8_t *pixels = g_try_malloc(size);
    if (!pixels) {
        return NULL;
    }
    size_t stride = (size_t)*width * 4;
    for (uint32_t row = 0; row < *height; row++) {
        uint32_t target = flip ? *height - 1 - row : row;
        if (fread(pixels + target * stride, 1, stride, file) != stride) {
            g_free(pixels);
            return NULL;
        }
    }
    long end = ftell(file);
    if (end < 0 || fseek(file, 0, SEEK_END) ||
        ftell(file) != end + (long)(size * (layers - page - 1))) {
        g_free(pixels);
        return NULL;
    }
    *count = layers;
    return pixels;
}

/** Writes a top-down single-level KTX or uncompressed KTX2 header. */
static bool write_ktx_header_mode(FILE *file, bool version2, uint32_t width, uint32_t height,
                             size_t size, uint32_t layers, uint32_t bc_internal, bool supercompressed)
{
    uint8_t header[104] = {0};
    if (version2) {
        uint32_t bc_format = ktx_bc_format(bc_internal);
        uint8_t descriptor[92];
        size_t descriptor_size = sizeof(descriptor);
        if (bc_format) {
            descriptor_size = bc_descriptor(descriptor, bc_format);
        } else {
            rgba_descriptor(descriptor);
        }
        uint32_t alignment = supercompressed ? 1 : bc_format ? (uint32_t)bc_block_size(bc_format) : 4;
        uint32_t descriptor_end = 104 + (uint32_t)descriptor_size;
        uint32_t offset = align_level(descriptor_end, alignment);
        uint8_t padding[16] = {0};
        memcpy(header, ktx2_magic, 12);
        write_le(header + 12, ktx2_vk_format(bc_format), 4);
        write_le(header + 16, 1, 4);
        write_le(header + 20, width, 4);
        write_le(header + 24, height, 4);
        write_le(header + 32, layers > 1 ? layers : 0, 4);
        write_le(header + 36, 1, 4);
        write_le(header + 40, 1, 4);
        write_le(header + 48, 104, 4);
        write_le(header + 52, descriptor_size, 4);
        write_le(header + 80, offset, 8);
        write_le(header + 88, size * layers, 8);
        write_le(header + 96, size * layers, 8);
        if (fwrite(header, 1, sizeof(header), file) != sizeof(header) ||
            fwrite(descriptor, 1, descriptor_size, file) != descriptor_size ||
            fwrite(padding, 1, offset - descriptor_end, file) != offset - descriptor_end) {
            return false;
        }
    } else {
        memcpy(header, ktx_magic, 12);
        write_le(header + 12, 0x04030201, 4);
        write_le(header + 16, bc_internal ? 0 : 0x1401, 4); // GL_UNSIGNED_BYTE or compressed
        write_le(header + 20, 1, 4);
        write_le(header + 24, bc_internal ? 0 : 0x1908, 4); // GL_RGBA or compressed
        write_le(header + 28, bc_internal ? bc_internal : 0x8c43, 4); // GL_SRGB8_ALPHA8
        write_le(header + 32, ktx_base_format(ktx_bc_format(bc_internal)), 4);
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

/** Writes the original uncompressed-level container header. */
static bool write_ktx_header(FILE *file, bool version2, uint32_t width, uint32_t height,
                             size_t size, uint32_t layers, uint32_t bc_internal)
{
    return write_ktx_header_mode(file, version2, width, height, size, layers, bc_internal,
                                  false);
}

/** Initializes a bounded streaming zlib level of RGBA8 samples or BC blocks. */
bool image_texture_zlib_begin_format(ImageTextureZlibWriter *writer, FILE *file, uint32_t width,
                              uint32_t height, uint32_t count, const char *format)
{
    memset(writer, 0, sizeof(*writer));
    size_t raster_size = pixel_bytes(width, height);
    uint32_t internal = format ? ktx_bc_internal(format) : 0;
    if (format && !internal) {
        return false;
    }
    size_t size = internal ? dds_layer_size(ktx_bc_format(internal), width, height) :
        raster_size;
    if (!raster_size || !size || !count || count > 128 || raster_size > 134217728u / count ||
        !write_ktx_header_mode(file, true, width, height, size, count, internal, true) ||
        deflateInit(&writer->stream, Z_DEFAULT_COMPRESSION) != Z_OK) {
        return false;
    }
    writer->active = true;
    writer->layer_size = size;
    writer->count = count;
    return true;
}

/** Starts a supercompressed RGBA8 level using the existing API. */
bool image_texture_zlib_begin(ImageTextureZlibWriter *writer, FILE *file, uint32_t width,
                              uint32_t height, uint32_t count)
{
    return image_texture_zlib_begin_format(writer, file, width, height, count, NULL);
}

/** Compresses one chunk without allocating an additional full-size raster. */
static bool compress_chunk(z_stream *stream, FILE *file, int flush)
{
    uint8_t output[32768];
    int status;
    do {
        stream->next_out = output;
        stream->avail_out = sizeof(output);
        status = deflate(stream, flush);
        size_t count = sizeof(output) - stream->avail_out;
        if ((status != Z_OK && status != Z_STREAM_END) ||
            fwrite(output, 1, count, file) != count) {
            return false;
        }
    } while (flush == Z_FINISH ? status != Z_STREAM_END : stream->avail_in != 0);
    return !stream->avail_in;
}

/** Appends exactly one layer in source order, retaining only the compressor state. */
bool image_texture_zlib_append(ImageTextureZlibWriter *writer, FILE *file,
                               const uint8_t *pixels, size_t size)
{
    if (!writer->active || !pixels || size != writer->layer_size ||
        writer->written >= writer->count) {
        return false;
    }
    writer->stream.next_in = (Bytef *)pixels;
    writer->stream.avail_in = (uInt)size;
    if (!compress_chunk(&writer->stream, file, Z_NO_FLUSH)) {
        return false;
    }
    writer->written++;
    return true;
}

/** Completes the level and updates the KTX2 supercompression scheme and byte length. */
bool image_texture_zlib_finish(ImageTextureZlibWriter *writer, FILE *file, bool valid)
{
    if (!writer->active) {
        return false;
    }
    valid = valid && writer->written == writer->count &&
        compress_chunk(&writer->stream, file, Z_FINISH);
    unsigned long encoded_size = writer->stream.total_out;
    valid = valid && encoded_size > 0 && encoded_size <= UINT32_MAX;
    deflateEnd(&writer->stream);
    writer->active = false;
    uint8_t scheme[4], length[8];
    write_le(scheme, 3, sizeof(scheme));
    write_le(length, encoded_size, sizeof(length));
    return valid && !fseek(file, 44, SEEK_SET) &&
        fwrite(scheme, 1, sizeof(scheme), file) == sizeof(scheme) &&
        !fseek(file, 88, SEEK_SET) && fwrite(length, 1, sizeof(length), file) == sizeof(length);
}

/** Initializes a checksummed RGBA8 or BC frame with an eight MiB maximum window. */
bool image_texture_zstd_begin_format(ImageTextureZstdWriter *writer, FILE *file, uint32_t width,
                              uint32_t height, uint32_t count, const char *format)
{
    memset(writer, 0, sizeof(*writer));
    size_t raster_size = pixel_bytes(width, height);
    uint32_t internal = format ? ktx_bc_internal(format) : 0;
    if (format && !internal) {
        return false;
    }
    size_t size = internal ? dds_layer_size(ktx_bc_format(internal), width, height) :
        raster_size;
    if (!raster_size || !size || !count || count > 128 || raster_size > TEXTURE_LEVEL_BYTE_LIMIT / count) {
        return false;
    }
    ZSTD_CCtx *context = ZSTD_createCCtx();
    if (!context || ZSTD_isError(ZSTD_CCtx_setParameter(context, ZSTD_c_checksumFlag, 1)) ||
        ZSTD_isError(ZSTD_CCtx_setParameter(context, ZSTD_c_windowLog,
                                          TEXTURE_ZSTD_WINDOW_LOG)) ||
        ZSTD_isError(ZSTD_CCtx_setPledgedSrcSize(context, size * count)) ||
        !write_ktx_header_mode(file, true, width, height, size, count, internal, true)) {
        ZSTD_freeCCtx(context);
        return false;
    }
    writer->context = context;
    writer->layer_size = size;
    writer->count = count;
    return true;
}

/** Starts a supercompressed RGBA8 level using the existing API. */
bool image_texture_zstd_begin(ImageTextureZstdWriter *writer, FILE *file, uint32_t width,
                              uint32_t height, uint32_t count)
{
    return image_texture_zstd_begin_format(writer, file, width, height, count, NULL);
}

/** Streams input and finalization output without a second full-size raster allocation. */
static bool write_zstd_chunk(ImageTextureZstdWriter *writer, FILE *file,
                             const uint8_t *pixels, size_t size, ZSTD_EndDirective directive)
{
    uint8_t output[TEXTURE_STREAM_CHUNK_BYTES];
    ZSTD_inBuffer source = {pixels, size, 0};
    size_t status;
    do {
        ZSTD_outBuffer target = {output, sizeof(output), 0};
        size_t before = source.pos;
        status = ZSTD_compressStream2(writer->context, &target, &source, directive);
        if (ZSTD_isError(status) || target.pos > UINT32_MAX - writer->encoded_size ||
            fwrite(output, 1, target.pos, file) != target.pos ||
            (source.pos == before && !target.pos &&
             (source.pos < source.size || (directive == ZSTD_e_end && status)))) {
            return false;
        }
        writer->encoded_size += target.pos;
    } while (source.pos < source.size || (directive == ZSTD_e_end && status));
    return true;
}

/** Appends one complete layer, rejecting excess or incorrectly sized input. */
bool image_texture_zstd_append(ImageTextureZstdWriter *writer, FILE *file,
                               const uint8_t *pixels, size_t size)
{
    if (!writer->context || !pixels || size != writer->layer_size ||
        writer->written >= writer->count ||
        !write_zstd_chunk(writer, file, pixels, size, ZSTD_e_continue)) {
        return false;
    }
    writer->written++;
    return true;
}

/** Finalizes one frame and records the standardized KTX2 Zstandard scheme number. */
bool image_texture_zstd_finish(ImageTextureZstdWriter *writer, FILE *file, bool valid)
{
    if (!writer->context) {
        return false;
    }
    valid = valid && writer->written == writer->count &&
        write_zstd_chunk(writer, file, NULL, 0, ZSTD_e_end) && writer->encoded_size > 0;
    ZSTD_freeCCtx(writer->context);
    writer->context = NULL;
    uint8_t scheme[4], length[8];
    write_le(scheme, 2, sizeof(scheme));
    write_le(length, writer->encoded_size, sizeof(length));
    return valid && !fseek(file, 44, SEEK_SET) &&
        fwrite(scheme, 1, sizeof(scheme), file) == sizeof(scheme) &&
        !fseek(file, 88, SEEK_SET) && fwrite(length, 1, sizeof(length), file) == sizeof(length);
}

/** Writes one Zstandard-compressed still using the same level writer as arrays. */
static bool write_ktx_zstd(FILE *file, uint32_t width, uint32_t height,
                           size_t size, const uint8_t *pixels)
{
    ImageTextureZstdWriter writer;
    if (!image_texture_zstd_begin(&writer, file, width, height, 1)) {
        return false;
    }
    bool valid = image_texture_zstd_append(&writer, file, pixels, size);
    return image_texture_zstd_finish(&writer, file, valid);
}

/** Writes a single compressed KTX2 image using the shared streaming level writer. */
static bool write_ktx_zlib(FILE *file, uint32_t width, uint32_t height,
                           size_t size, const uint8_t *pixels)
{
    ImageTextureZlibWriter writer;
    if (!image_texture_zlib_begin(&writer, file, width, height, 1)) {
        return false;
    }
    bool valid = image_texture_zlib_append(&writer, file, pixels, size);
    return image_texture_zlib_finish(&writer, file, valid);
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
    uint8_t *blocks = g_try_malloc(length);
    uint8_t *pixels = g_try_malloc(size);
    bool valid = blocks && pixels && fread(blocks, 1, length, file) == length &&
                 fgetc(file) == EOF && !ferror(file) &&
                 image_texture_astc_decode(*width, *height, header[4], header[5],
                                           blocks, length, pixels);
    g_free(blocks);
    if (!valid) {
        g_free(pixels);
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
    uint8_t *blocks = g_try_malloc(length);
    bool success = blocks && image_texture_astc_encode(width, height, pixels, blocks, length) &&
                   fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
                   fwrite(blocks, 1, length, file) == length;
    g_free(blocks);
    return success;
}

/** Maps supported DDS format tokens to explicit DXGI formats. */
static uint32_t dds_dxgi(const char *format)
{
    if (!strcmp(format, "dds")) {
        return 29; // R8G8B8A8_UNORM_SRGB
    }
    const BcProfile *profile = !strncmp(format, "dds-", 4) ? bc_profile(format + 4) : NULL;
    return profile ? profile->dxgi : 0;
}

/** Calculates one exact stored layer length for supported DXGI formats. */
static size_t dds_layer_size(uint32_t format, uint32_t width, uint32_t height)
{
    if (format == 29) {
        return pixel_bytes(width, height);
    }
    if (format != 72 && format != 75 && format != 78 && !is_bc_data(format)) {
        return 0;
    }
    return (size_t)((width + 3) / 4) * ((height + 3) / 4) * bc_block_size(format);
}

/** Writes a DX10 DDS header for one explicitly encoded straight-alpha texture array. */
static bool write_dds_header(FILE *file, uint32_t width, uint32_t height, uint32_t count,
                             uint32_t format)
{
    size_t size = dds_layer_size(format, width, height);
    if (!size) {
        return false;
    }
    bool compressed = format != 29;
    uint8_t header[148] = {'D', 'D', 'S', ' '};
    write_le(header + 4, 124, 4);
    write_le(header + 8, compressed ? 0x81007 : 0x100f, 4);
    write_le(header + 12, height, 4);
    write_le(header + 16, width, 4);
    write_le(header + 20, compressed ? size : width * 4, 4);
    write_le(header + 76, 32, 4);
    write_le(header + 80, 4, 4); // FOURCC
    memcpy(header + 84, "DX10", 4);
    write_le(header + 108, 0x1008, 4); // texture and complex
    write_le(header + 128, format, 4);
    write_le(header + 132, 3, 4); // TEXTURE2D
    write_le(header + 140, count, 4);
    write_le(header + 144, format == 72 || is_bc_data(format) ? 3 : 1, 4); // opaque or straight alpha
    return fwrite(header, 1, sizeof(header), file) == sizeof(header);
}

/** Identifies canonical DX10 DDS layouts and native data-texture stills. */
bool image_texture_is_dds_array(const char *path)
{
    FILE *file = fopen(path, "rb");
    uint8_t header[148];
    bool result = file && fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header, "DDS ", 4) && !memcmp(header + 84, "DX10", 4) &&
        dds_layer_size(read_le(header + 128, 4), 4, 4) &&
        (read_le(header + 140, 4) > 1 ||
         (read_le(header + 128, 4) == 29 && read_le(header + 144, 4) == 1) ||
         is_bc_data(read_le(header + 128, 4)) ||
         read_le(header + 136, 4) == 4 || read_le(header + 28, 4) > 1);
    if (file) {
        fclose(file);
    }
    return result;
}

/** Expands one RGB565 endpoint into full-range RGBA8. */
static void decode_565(uint16_t value, uint8_t rgba[4])
{
    unsigned red = (value >> 11) & 31;
    unsigned green = (value >> 5) & 63;
    unsigned blue = value & 31;
    rgba[0] = (uint8_t)((red << 3) | (red >> 2));
    rgba[1] = (uint8_t)((green << 2) | (green >> 4));
    rgba[2] = (uint8_t)((blue << 3) | (blue >> 2));
    rgba[3] = 255;
}

/** Builds the eight unsigned endpoint interpolation values shared by BC3 through BC5. */
static void bc_channel_palette(uint8_t first, uint8_t second, uint8_t palette[8])
{
    palette[0] = first;
    palette[1] = second;
    unsigned steps = first > second ? 7 : 5;
    for (unsigned index = 1; index < steps; index++) {
        palette[index + 1] = (uint8_t)(((steps - index) * first + index * second) / steps);
    }
    if (steps == 5) {
        palette[6] = 0;
        palette[7] = 255;
    }
}

/** Decodes one unsigned block to a single interleaved output channel. */
static void decode_bc_channel(const uint8_t block[8], uint8_t *rgba, unsigned channel)
{
    uint8_t palette[8];
    bc_channel_palette(block[0], block[1], palette);
    uint64_t indices = 0;
    for (unsigned index = 0; index < 6; index++) {
        indices |= (uint64_t)block[index + 2] << (8 * index);
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        rgba[4 * pixel + channel] = palette[(indices >> (3 * pixel)) & 7];
    }
}

/** Encodes a channel using extrema and nearest interpolated samples. */
static void encode_bc_channel(const uint8_t samples[16], uint8_t block[8])
{
    uint8_t low = 255;
    uint8_t high = 0;
    for (unsigned index = 0; index < 16; index++) {
        if (samples[index] < low) {
            low = samples[index];
        }
        if (samples[index] > high) {
            high = samples[index];
        }
    }
    block[0] = high;
    block[1] = low;
    uint8_t palette[8];
    bc_channel_palette(high, low, palette);
    uint64_t indices = 0;
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        unsigned best = 0;
        int distance = 256;
        for (unsigned index = 0; index < 8; index++) {
            int error = abs((int)samples[pixel] - palette[index]);
            if (error < distance) {
                best = index;
                distance = error;
            }
        }
        indices |= (uint64_t)best << (3 * pixel);
    }
    write_le(block + 2, indices, 6);
}

/** Interprets a two's-complement endpoint, clamping the redundant negative extreme. */
static int signed_endpoint(uint8_t value)
{
    int endpoint = value < 128 ? value : (int)value - 256;
    return endpoint < -127 ? -127 : endpoint;
}

/** Builds the signed interpolation palette as normalized display bytes. */
static void signed_palette(uint8_t first, uint8_t second, uint8_t palette[8])
{
    int a = signed_endpoint(first);
    int b = signed_endpoint(second);
    unsigned steps = a > b ? 7 : 5;
    palette[0] = (uint8_t)(((a + 127) * 255 + 127) / 254);
    palette[1] = (uint8_t)(((b + 127) * 255 + 127) / 254);
    for (unsigned index = 1; index < steps; index++) {
        int numerator = ((int)(steps - index) * a + (int)index * b +
                         127 * (int)steps) * 255;
        int denominator = 254 * (int)steps;
        palette[index + 1] = (uint8_t)((numerator + denominator / 2) / denominator);
    }
    if (steps == 5) {
        palette[6] = 0;
        palette[7] = 255;
    }
}

/** Encodes display bytes to the explicit signed range using nearest palette entries. */
static void encode_signed_channel(const uint8_t samples[16], uint8_t block[8])
{
    int low = 127;
    int high = -127;
    for (unsigned index = 0; index < 16; index++) {
        int value = ((int)samples[index] * 254 + 127) / 255 - 127;
        if (value < low) {
            low = value;
        }
        if (value > high) {
            high = value;
        }
    }
    block[0] = (uint8_t)high;
    block[1] = (uint8_t)low;
    uint8_t palette[8];
    signed_palette(block[0], block[1], palette);
    uint64_t indices = 0;
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        unsigned best = 0;
        int distance = 256;
        for (unsigned index = 0; index < 8; index++) {
            int error = abs((int)samples[pixel] - palette[index]);
            if (error < distance) {
                best = index;
                distance = error;
            }
        }
        indices |= (uint64_t)best << (3 * pixel);
    }
    write_le(block + 2, indices, 6);
}

/** Decodes signed interpolation indices without treating negative endpoints as unsigned. */
static void decode_signed_channel(const uint8_t block[8], uint8_t *rgba, unsigned channel)
{
    uint8_t palette[8];
    signed_palette(block[0], block[1], palette);
    uint64_t indices = 0;
    for (unsigned index = 0; index < 6; index++) {
        indices |= (uint64_t)block[index + 2] << (8 * index);
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        rgba[4 * pixel + channel] = palette[(indices >> (3 * pixel)) & 7];
    }
}

/** Writes BC4/BC5 data blocks, rejecting unrepresentable channels before output. */
static bool write_bc_data(FILE *file, uint32_t width, uint32_t height,
                          const uint8_t *rgba, uint32_t format)
{
    size_t size = pixel_bytes(width, height);
    if (!size || !rgba || !is_bc_data(format)) {
        return false;
    }
    for (size_t index = 0; index < size; index += 4) {
        if (rgba[index + 3] != 255 || rgba[index + 2] ||
            (is_bc_single(format) && rgba[index + 1])) {
            return false;
        }
    }
    unsigned channels = is_bc_single(format) ? 1 : 2;
    for (uint32_t y = 0; y < height; y += 4) {
        for (uint32_t x = 0; x < width; x += 4) {
            uint8_t block[16];
            for (unsigned channel = 0; channel < channels; channel++) {
                uint8_t samples[16];
                for (unsigned row = 0; row < 4; row++) {
                    uint32_t sy = y + row < height ? y + row : height - 1;
                    for (unsigned col = 0; col < 4; col++) {
                        uint32_t sx = x + col < width ? x + col : width - 1;
                        samples[4 * row + col] = rgba[((size_t)sy * width + sx) * 4 + channel];
                    }
                }
                if (is_bc_signed(format)) {
                    encode_signed_channel(samples, block + 8 * channel);
                } else {
                    encode_bc_channel(samples, block + 8 * channel);
                }
            }
            if (fwrite(block, 8, channels, file) != channels) {
                return false;
            }
        }
    }
    return true;
}

/** Dispatches block payload writing to the appropriate native or Magick codec. */
bool image_texture_write_bc_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format)
{
    uint32_t dxgi = dds_dxgi(format);
    if (!dxgi) {
        dxgi = ktx_bc_format(ktx_bc_internal(format));
    }
    if (is_bc_data(dxgi)) {
        return write_bc_data(file, width, height, rgba, dxgi);
    }
    return image_raster_write_dds_layer(file, width, height, rgba, format);
}

/** Packs one BC layer for the outer lossless compressor without staging a file. */
uint8_t *image_texture_pack_bc_layer(uint32_t width, uint32_t height, const uint8_t *rgba,
                                     const char *format, size_t *size)
{
    uint32_t bc = ktx_bc_format(ktx_bc_internal(format));
    size_t expected = bc && pixel_bytes(width, height) ?
        dds_layer_size(bc, width, height) : 0;
    if (!expected || !rgba || !size) {
        return NULL;
    }
    *size = 0;
    // fmemopen reserves one byte for its terminating NUL, outside the payload.
    uint8_t *bytes = g_try_malloc(expected + 1);
    if (!bytes) {
        return NULL;
    }
    FILE *stream = fmemopen(bytes, expected + 1, "wb");
    if (!stream) {
        g_free(bytes);
        return NULL;
    }
    bool valid = image_texture_write_bc_layer(stream, width, height, rgba, format);
    long written = ftell(stream);
    valid = fclose(stream) == 0 && valid && written >= 0 && (size_t)written == expected;
    if (!valid) {
        g_free(bytes);
        return NULL;
    }
    *size = expected;
    return bytes;
}

/** Expands supported BC blocks into sixteen RGBA visualization samples. */
static void decode_bc_block(const uint8_t *block, uint32_t format, uint8_t rgba[64])
{
    if (is_bc_data(format)) {
        memset(rgba, 0, 64);
        for (unsigned pixel = 0; pixel < 16; pixel++) {
            rgba[4 * pixel + 3] = 255;
        }
        if (is_bc_signed(format)) {
            decode_signed_channel(block, rgba, 0);
            if (!is_bc_single(format)) {
                decode_signed_channel(block + 8, rgba, 1);
            }
        } else {
            decode_bc_channel(block, rgba, 0);
            if (!is_bc_single(format)) {
                decode_bc_channel(block + 8, rgba, 1);
            }
        }
        return;
    }
    const uint8_t *color = block + (format == 72 ? 0 : 8);
    uint16_t first = (uint16_t)read_le(color, 2);
    uint16_t second = (uint16_t)read_le(color + 2, 2);
    uint8_t palette[4][4];
    decode_565(first, palette[0]);
    decode_565(second, palette[1]);
    bool four = format != 72 || first > second;
    for (unsigned channel = 0; channel < 3; channel++) {
        palette[2][channel] = four ?
            (uint8_t)((2 * palette[0][channel] + palette[1][channel]) / 3) :
            (uint8_t)((palette[0][channel] + palette[1][channel]) / 2);
        palette[3][channel] = four ?
            (uint8_t)((palette[0][channel] + 2 * palette[1][channel]) / 3) : 0;
    }
    palette[2][3] = 255;
    palette[3][3] = four ? 255 : 0;
    uint32_t indices = read_le(color + 4, 4);
    uint8_t alpha[8] = {block[0], block[1]};
    uint64_t alpha_indices = 0;
    if (format == 78) {
        if (alpha[0] > alpha[1]) {
            for (unsigned index = 1; index <= 6; index++) {
                alpha[index + 1] = (uint8_t)(((7 - index) * alpha[0] + index * alpha[1]) / 7);
            }
        } else {
            for (unsigned index = 1; index <= 4; index++) {
                alpha[index + 1] = (uint8_t)(((5 - index) * alpha[0] + index * alpha[1]) / 5);
            }
            alpha[6] = 0;
            alpha[7] = 255;
        }
        for (unsigned index = 0; index < 6; index++) {
            alpha_indices |= (uint64_t)block[index + 2] << (8 * index);
        }
    }
    for (unsigned pixel = 0; pixel < 16; pixel++) {
        memcpy(rgba + pixel * 4, palette[(indices >> (2 * pixel)) & 3], 4);
        if (format == 75) {
            rgba[pixel * 4 + 3] = (uint8_t)(((block[pixel / 2] >> (4 * (pixel % 2))) & 15) * 17);
        } else if (format == 78) {
            rgba[pixel * 4 + 3] = alpha[(alpha_indices >> (3 * pixel)) & 7];
        }
    }
}

/** Decodes only the selected block-compressed surface, clipping partial edge blocks. */
static bool read_bc_layer(FILE *file, uint32_t width, uint32_t height, uint32_t format,
                           uint8_t *pixels)
{
    size_t block_size = bc_block_size(format);
    for (uint32_t y = 0; y < height; y += 4) {
        for (uint32_t x = 0; x < width; x += 4) {
            uint8_t block[16], rgba[64];
            if (fread(block, 1, block_size, file) != block_size) {
                return false;
            }
            decode_bc_block(block, format, rgba);
            uint32_t rows = height - y < 4 ? height - y : 4;
            uint32_t columns = width - x < 4 ? width - x : 4;
            for (uint32_t row = 0; row < rows; row++) {
                memcpy(pixels + ((size_t)(y + row) * width + x) * 4, rgba + row * 16,
                       columns * 4);
            }
        }
    }
    return true;
}

/** Reads DX10 DDS layouts, including selected mip levels and complete cubemaps. */
static uint8_t *read_dds_layout(FILE *file, unsigned page, uint32_t *width,
                                uint32_t *height, uint32_t *count)
{
    uint8_t header[148];
    if (fseek(file, 0, SEEK_SET) || fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "DDS ", 4) || memcmp(header + 84, "DX10", 4)) {
        return NULL;
    }
    uint32_t base_width = read_le(header + 16, 4);
    uint32_t base_height = read_le(header + 12, 4);
    uint32_t layers = read_le(header + 140, 4);
    uint32_t format = read_le(header + 128, 4);
    uint32_t misc = read_le(header + 136, 4);
    uint32_t faces = misc == 4 ? 6 : 1;
    uint32_t levels = read_le(header + 28, 4);
    levels = levels ? levels : 1;
    uint32_t flags = read_le(header + 8, 4);
    uint32_t alpha = read_le(header + 144, 4);
    if (!valid_layout(base_width, base_height, layers, faces, levels)) {
        return NULL;
    }
    size_t base_size = dds_layer_size(format, base_width, base_height);
    bool compressed = format != 29;
    uint32_t caps2 = read_le(header + 112, 4);
    if (!base_size ||
        page >= layers * faces * levels || (misc != 0 && misc != 4) ||
        read_le(header + 4, 4) != 124 || read_le(header + 76, 4) != 32 ||
        read_le(header + 80, 4) != 4 || read_le(header + 132, 4) != 3 ||
        read_le(header + 24, 4) || (caps2 != (faces == 6 ? 0xfe00U : 0U)) ||
        flags != ((compressed ? 0x81007U : 0x100fU) | (levels > 1 ? 0x20000U : 0U)) ||
        read_le(header + 20, 4) != (compressed ? base_size : base_width * 4) ||
        (alpha != 1 && !((format == 72 || is_bc_data(format)) && alpha == 3) &&
         !(is_bc_data(format) && alpha == 0))) {
        return NULL;
    }
    unsigned selected_level = page / (layers * faces);
    unsigned selected_surface = page % (layers * faces);
    size_t chain_size = 0;
    size_t selected = 0;
    for (unsigned level = 0; level < levels; level++) {
        if (level == selected_level) {
            selected = chain_size;
        }
        chain_size += dds_layer_size(format, mip_edge(base_width, level),
                                     mip_edge(base_height, level));
    }
    if (fseek(file, 0, SEEK_END) || ftell(file) != (long)(148 + chain_size * layers * faces)) {
        return NULL;
    }
    uint32_t surface_width = mip_edge(base_width, selected_level);
    uint32_t surface_height = mip_edge(base_height, selected_level);
    uint8_t *pixels = read_surface(file, (long)(148 + chain_size * selected_surface + selected),
        surface_width, surface_height, compressed ? format : 0, false);
    if (pixels && format == 72 && alpha == 3) {
        size_t size = pixel_bytes(surface_width, surface_height);
        for (size_t index = 3; index < size; index += 4) {
            if (pixels[index] != 255) {
                g_free(pixels);
                return NULL;
            }
        }
    }
    if (pixels) {
        *width = surface_width;
        *height = surface_height;
        *count = layers * faces * levels;
    }
    return pixels;
}

/** Reads a bounded selected layer of a supported single-level DX10 DDS. */
static uint8_t *read_dds_array(FILE *file, unsigned page, uint32_t *width,
                               uint32_t *height, uint32_t *count)
{
    uint8_t header[148];
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "DDS ", 4) || memcmp(header + 84, "DX10", 4)) {
        return NULL;
    }
    if (read_le(header + 136, 4) == 4 || read_le(header + 28, 4) > 1 ||
        read_le(header + 140, 4) == 1) {
        return read_dds_layout(file, page, width, height, count);
    }
    *height = read_le(header + 12, 4);
    *width = read_le(header + 16, 4);
    uint32_t layers = read_le(header + 140, 4);
    uint32_t format = read_le(header + 128, 4);
    size_t size = pixel_bytes(*width, *height);
    size_t stored = size ? dds_layer_size(format, *width, *height) : 0;
    bool compressed = format != 29;
    uint32_t alpha = read_le(header + 144, 4);
    if (!size || !stored || !layers || (!is_bc_data(format) && layers < 2) || layers > 128 || page >= layers ||
        size > TEXTURE_LEVEL_BYTE_LIMIT / layers || read_le(header + 4, 4) != 124 ||
        read_le(header + 8, 4) != (compressed ? 0x81007U : 0x100fU) ||
        read_le(header + 20, 4) != (compressed ? stored : *width * 4) ||
        read_le(header + 24, 4) || read_le(header + 28, 4) > (compressed ? 1U : 0U) ||
        read_le(header + 76, 4) != 32 || read_le(header + 80, 4) != 4 ||
        read_le(header + 112, 4) || read_le(header + 132, 4) != 3 ||
        read_le(header + 136, 4) || (alpha != 1 && !((format == 72 || is_bc_data(format)) && alpha == 3) &&
         !(is_bc_data(format) && alpha == 0)) ||
        fseek(file, 0, SEEK_END) || ftell(file) != (long)(148 + stored * layers) ||
        fseek(file, (long)(148 + stored * page), SEEK_SET)) {
        return NULL;
    }
    uint8_t *pixels = g_try_malloc(size);
    if (!pixels || !(compressed ? read_bc_layer(file, *width, *height, format, pixels) :
        fread(pixels, 1, size, file) == size)) {
        g_free(pixels);
        return NULL;
    }
    if (format == 72 && alpha == 3) {
        for (size_t index = 3; index < size; index += 4) {
            if (pixels[index] != 255) {
                g_free(pixels);
                return NULL;
            }
        }
    }
    *count = layers;
    return pixels;
}

/** Writes array layers, faces and mip levels in level-first public page order. */
bool image_texture_write_layered_header(FILE *file, const char *format, uint32_t width,
                                        uint32_t height, uint32_t layers, uint32_t faces,
                                        uint32_t levels, long offsets[128])
{
    if (!valid_layout(width, height, layers, faces, levels) || layers * faces * levels < 2) {
        return false;
    }
    uint32_t surfaces = layers * faces;
    uint32_t dxgi = dds_dxgi(format);
    uint32_t internal = ktx_bc_internal(format);
    uint32_t bc = dxgi == 29 ? 0 : dxgi;
    if (!dxgi) {
        bc = ktx_bc_format(internal);
    }
    uint32_t stored_format = bc ? bc : 29;
    bool cube = faces == 6;
    if (dxgi) {
        if (!write_dds_header(file, width, height, layers, dxgi)) {
            return false;
        }
        uint8_t number[4];
        write_le(number, (bc ? 0x81007U : 0x100fU) | (levels > 1 ? 0x20000U : 0), 4);
        if (fseek(file, 8, SEEK_SET) || fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        write_le(number, levels > 1 ? levels : 0, 4);
        if (fseek(file, 28, SEEK_SET) || fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        write_le(number, 0x1008U | (levels > 1 ? 0x400000U : 0), 4);
        if (fseek(file, 108, SEEK_SET) || fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        write_le(number, cube ? 0xfe00U : 0, 4);
        if (fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        write_le(number, cube ? 4 : 0, 4);
        if (fseek(file, 136, SEEK_SET) || fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        // DDS stores all levels of one face before the next face.
        long chain_size = 0;
        for (unsigned level = 0; level < levels; level++) {
            offsets[level * surfaces] = 148 + chain_size;
            chain_size += (long)dds_layer_size(stored_format, mip_edge(width, level),
                                                mip_edge(height, level));
        }
        for (unsigned level = 0; level < levels; level++) {
            for (unsigned face = 1; face < surfaces; face++) {
                offsets[level * surfaces + face] = offsets[level * surfaces] + chain_size * face;
            }
        }
        return true;
    }
    if (!strcmp(format, "ktx") || (!strncmp(format, "ktx-", 4) && internal)) {
        size_t base_size = dds_layer_size(stored_format, width, height);
        if (!write_ktx_header(file, false, width, height,
                              layers > 1 ? base_size * faces : base_size, layers, internal)) {
            return false;
        }
        uint8_t number[4];
        write_le(number, faces, 4);
        if (fseek(file, 52, SEEK_SET) || fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        write_le(number, levels, 4);
        if (fwrite(number, 1, 4, file) != 4) {
            return false;
        }
        long position = 96;
        for (unsigned level = 0; level < levels; level++) {
            size_t size = dds_layer_size(stored_format, mip_edge(width, level),
                                         mip_edge(height, level));
            if (level) {
                write_le(number, layers > 1 ? size * surfaces : size, 4);
                if (fseek(file, position, SEEK_SET) || fwrite(number, 1, 4, file) != 4) {
                    return false;
                }
                position += 4;
            }
            for (unsigned face = 0; face < surfaces; face++) {
                offsets[level * surfaces + face] = position;
                position += (long)size;
            }
        }
        return true;
    }
    if (strcmp(format, "ktx2") && (strncmp(format, "ktx2-", 5) || !internal)) {
        return false;
    }
    uint8_t header[80] = {0}, descriptor[92], index[TEXTURE_MIP_LIMIT][24] = {{0}};
    size_t descriptor_size = sizeof(descriptor);
    if (bc) {
        descriptor_size = bc_descriptor(descriptor, bc);
    } else {
        rgba_descriptor(descriptor);
    }
    uint32_t alignment = bc ? (uint32_t)bc_block_size(bc) : 4;
    uint32_t dfd_offset = 80 + 24 * levels;
    uint32_t position = dfd_offset + (uint32_t)descriptor_size;
    memcpy(header, ktx2_magic, 12);
    write_le(header + 12, ktx2_vk_format(bc), 4);
    write_le(header + 16, 1, 4);
    write_le(header + 20, width, 4);
    write_le(header + 24, height, 4);
    write_le(header + 32, layers > 1 ? layers : 0, 4);
    write_le(header + 36, faces, 4);
    write_le(header + 40, levels, 4);
    write_le(header + 48, dfd_offset, 4);
    write_le(header + 52, descriptor_size, 4);
    // KTX2 stores the smallest mip level first; sparse gaps are zero padding.
    for (unsigned entry = levels; entry > 0; entry--) {
        unsigned level = entry - 1;
        size_t size = dds_layer_size(stored_format, mip_edge(width, level),
                                     mip_edge(height, level));
        position = align_level(position, alignment);
        write_le(index[level], position, 8);
        write_le(index[level] + 8, size * surfaces, 8);
        write_le(index[level] + 16, size * surfaces, 8);
        for (unsigned face = 0; face < surfaces; face++) {
            offsets[level * surfaces + face] = position + (long)(size * face);
        }
        position += (uint32_t)(size * surfaces);
    }
    return fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
        fwrite(index, 24, levels, file) == levels &&
        fwrite(descriptor, 1, descriptor_size, file) == descriptor_size;
}

/** Preserves the non-array surface header contract. */
bool image_texture_write_surface_header(FILE *file, const char *format, uint32_t width,
                                        uint32_t height, uint32_t faces, uint32_t levels,
                                        long offsets[128])
{
    return image_texture_write_layered_header(file, format, width, height, 1, faces,
                                              levels, offsets);
}

/** Preserves the original separate cube/mip header contract. */
bool image_texture_write_layout_header(FILE *file, const char *format, uint32_t width,
                                       uint32_t height, uint32_t count, bool cube,
                                       long offsets[128])
{
    if ((cube && count != 6) || (!cube && count < 2)) {
        return false;
    }
    return image_texture_write_surface_header(file, format, width, height,
                                               cube ? 6 : 1, cube ? 1 : count, offsets);
}

/** Writes one validated array header before the caller streams its layers. */
bool image_texture_write_array_header(FILE *file, const char *format, uint32_t width,
                                      uint32_t height, uint32_t count)
{
    size_t size = pixel_bytes(width, height);
    if (!size || count < 2 || count > 128 || size > 134217728u / count) {
        return false;
    }
    uint32_t dxgi = dds_dxgi(format);
    if (dxgi) {
        return write_dds_header(file, width, height, count, dxgi);
    }
    uint32_t internal = ktx_bc_internal(format);
    if (internal) {
        size_t stored = dds_layer_size(ktx_bc_format(internal), width, height);
        return write_ktx_header(file, !strncmp(format, "ktx2-", 5), width, height, stored,
                                count, internal);
    }
    return (!strcmp(format, "ktx") || !strcmp(format, "ktx2")) &&
        write_ktx_header(file, !strcmp(format, "ktx2"), width, height, size, count, 0);
}

/** Decodes one selected texture surface with checked geometry and payload length. */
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

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Converts one linear-light sample to the nearest sRGB byte. */
static uint8_t linear_to_srgb(double value)
{
    double encoded = value <= 0.0031308 ? value * 12.92 :
        1.055 * pow(value, 1.0 / 2.4) - 0.055;
    return (uint8_t)lround(fmin(1.0, fmax(0.0, encoded)) * 255.0);
}

/** Resamples one level in linear light, weighting straight RGB by alpha and area. */
static uint8_t *reduce_mip(const uint8_t *source, uint32_t width, uint32_t height,
                           uint32_t next_width, uint32_t next_height,
                           const double linear[256], bool data)
{
    uint8_t *output = g_try_malloc(pixel_bytes(next_width, next_height));
    if (!output) {
        return NULL;
    }
    for (uint32_t y = 0; y < next_height; y++) {
        uint32_t top = y * height, bottom = (y + 1) * height;
        for (uint32_t x = 0; x < next_width; x++) {
            uint32_t left = x * width, right = (x + 1) * width;
            double rgba[4] = {0};
            for (uint32_t sy = top / next_height; sy < (bottom + next_height - 1) /
                 next_height; sy++) {
                uint32_t y0 = sy * next_height, y1 = y0 + next_height;
                uint32_t wy = (bottom < y1 ? bottom : y1) - (top > y0 ? top : y0);
                for (uint32_t sx = left / next_width; sx < (right + next_width - 1) /
                     next_width; sx++) {
                    uint32_t x0 = sx * next_width, x1 = x0 + next_width;
                    uint32_t wx = (right < x1 ? right : x1) - (left > x0 ? left : x0);
                    const uint8_t *pixel = source + ((size_t)sy * width + sx) * 4;
                    double weight = (double)wx * wy * pixel[3];
                    rgba[3] += weight;
                    for (unsigned c = 0; c < 3; c++) {
                        rgba[c] += weight * linear[pixel[c]];
                    }
                }
            }
            uint8_t *pixel = output + ((size_t)y * next_width + x) * 4;
            pixel[3] = (uint8_t)lround(rgba[3] / ((double)width * height));
            for (unsigned c = 0; c < 3; c++) {
                double value = pixel[3] ? rgba[c] / rgba[3] : 0;
                pixel[c] = data ? (uint8_t)lround(value * 255.0) : linear_to_srgb(value);
            }
        }
    }
    return output;
}

/** Writes a full generated RGBA8 mip chain without retaining all reduced levels. */
bool image_texture_generate_mipmaps(const char *path, const char *format, uint32_t width,
                                    uint32_t height, const uint8_t *pixels)
{
    uint32_t dxgi = dds_dxgi(format);
    uint32_t internal = ktx_bc_internal(format);
    uint32_t block = dxgi == 29 ? 0 : dxgi;
    if (!dxgi) {
        block = ktx_bc_format(internal);
    }
    bool data = is_bc_data(block);
    if (!pixels || !pixel_bytes(width, height) ||
        (!dxgi && !internal && strcmp(format, "ktx") && strcmp(format, "ktx2"))) {
        return false;
    }
    unsigned levels = mip_count(width, height);
    if (!valid_layout(width, height, 1, 1, levels)) {
        return false;
    }
    if (levels == 1 && !dxgi) {
        return image_texture_write(path, format, width, height, pixels);
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    long offsets[TEXTURE_SURFACE_LIMIT] = {148};
    bool success = levels == 1 ? write_dds_header(file, width, height, 1, dxgi) :
        image_texture_write_surface_header(file, format, width, height, 1, levels, offsets);
    double linear[256];
    for (unsigned index = 0; index < 256; index++) {
        double value = index / 255.0;
        linear[index] = data ? value : value <= 0.04045 ? value / 12.92 :
            pow((value + 0.055) / 1.055, 2.4);
    }
    uint8_t *owned = NULL;
    const uint8_t *current = pixels;
    for (unsigned level = 0; success && level < levels; level++) {
        size_t size = pixel_bytes(width, height);
        success = !fseek(file, offsets[level], SEEK_SET) &&
            (block ? image_texture_write_bc_layer(file, width, height, current, format) :
             fwrite(current, 1, size, file) == size);
        if (success && level + 1 < levels) {
            uint32_t next_width = mip_edge(width, 1), next_height = mip_edge(height, 1);
            uint8_t *next = reduce_mip(current, width, height, next_width, next_height, linear, data);
            g_free(owned);
            owned = next;
            current = next;
            width = next_width;
            height = next_height;
            success = next != NULL;
        }
    }
    g_free(owned);
    if (fclose(file)) {
        success = false;
    }
    if (!success) {
        remove(path);
    }
    return success;
}
#endif

/** Writes a single BC surface inside a lossless KTX2 supercompressed level. */
static bool write_supercompressed_bc(FILE *file, const char *payload, bool zstd,
                                      uint32_t width, uint32_t height, const uint8_t *pixels)
{
    size_t size = 0;
    uint8_t *blocks = image_texture_pack_bc_layer(width, height, pixels, payload, &size);
    if (!blocks) {
        return false;
    }
    bool valid;
    if (zstd) {
        ImageTextureZstdWriter writer;
        valid = image_texture_zstd_begin_format(&writer, file, width, height, 1, payload);
        if (valid) {
            valid = image_texture_zstd_append(&writer, file, blocks, size);
            valid = image_texture_zstd_finish(&writer, file, valid);
        }
    } else {
        ImageTextureZlibWriter writer;
        valid = image_texture_zlib_begin_format(&writer, file, width, height, 1, payload);
        if (valid) {
            valid = image_texture_zlib_append(&writer, file, blocks, size);
            valid = image_texture_zlib_finish(&writer, file, valid);
        }
    }
    g_free(blocks);
    return valid;
}

/** Encodes a validated texture; removes an incomplete result if any write fails. */
bool image_texture_write(const char *path, const char *format, uint32_t width,
                         uint32_t height, const uint8_t *pixels)
{
    size_t size = pixel_bytes(width, height);
    uint32_t internal = ktx_bc_internal(format);
    uint32_t dxgi = dds_dxgi(format);
    char payload[24];
    bool zstd = false;
    bool supercompressed = image_texture_supercompressed_bc(format, payload, &zstd);
    if (!size || !pixels || (!supercompressed && !is_bc_data(dxgi) && !internal && strcmp(format, "astc") && strcmp(format, "ktx") &&
                             strcmp(format, "ktx2") && strcmp(format, "ktx2-zlib") &&
                             strcmp(format, "ktx2-zstd"))) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool success;
    if (supercompressed) {
        success = write_supercompressed_bc(file, payload, zstd, width, height, pixels);
    } else if (!strcmp(format, "astc")) {
        success = write_astc(file, width, height, pixels);
    } else if (!strcmp(format, "ktx2-zlib")) {
        success = write_ktx_zlib(file, width, height, size, pixels);
    } else if (!strcmp(format, "ktx2-zstd")) {
        success = write_ktx_zstd(file, width, height, size, pixels);
    } else if (is_bc_data(dxgi)) {
        success = write_dds_header(file, width, height, 1, dxgi) &&
            write_bc_data(file, width, height, pixels, dxgi);
    } else if (internal) {
        size_t stored = dds_layer_size(ktx_bc_format(internal), width, height);
        success = write_ktx_header(file, !strncmp(format, "ktx2-", 5), width, height, stored,
                                   1, internal) &&
            image_texture_write_bc_layer(file, width, height, pixels, format);
    } else {
        success = write_ktx_header(file, !strcmp(format, "ktx2"), width, height, size, 1, 0) &&
            fwrite(pixels, 1, size, file) == size;
    }
    if (fclose(file) != 0) {
        success = false;
    }
    if (!success) {
        remove(path);
    }
    return success;
}

/** Streams one raw KTX2 level through the selected bounded outer compressor. */
static bool compress_level(FILE *source, FILE *target, size_t length, unsigned scheme)
{
    uint8_t buffer[TEXTURE_STREAM_CHUNK_BYTES];
    ImageTextureZstdWriter zstd = {0};
    z_stream zlib = {0};
    bool valid;
    if (scheme == 2) {
        zstd.context = ZSTD_createCCtx();
        valid = zstd.context &&
            !ZSTD_isError(ZSTD_CCtx_setParameter(zstd.context, ZSTD_c_checksumFlag, 1)) &&
            !ZSTD_isError(ZSTD_CCtx_setParameter(zstd.context, ZSTD_c_windowLog,
                TEXTURE_ZSTD_WINDOW_LOG)) &&
            !ZSTD_isError(ZSTD_CCtx_setPledgedSrcSize(zstd.context, length));
    } else {
        valid = deflateInit(&zlib, Z_DEFAULT_COMPRESSION) == Z_OK;
    }
    bool initialized = valid;
    while (valid && length) {
        size_t count = length < sizeof(buffer) ? length : sizeof(buffer);
        valid = fread(buffer, 1, count, source) == count;
        if (valid && scheme == 2) {
            valid = write_zstd_chunk(&zstd, target, buffer, count, ZSTD_e_continue);
        } else if (valid) {
            zlib.next_in = buffer;
            zlib.avail_in = (uInt)count;
            valid = compress_chunk(&zlib, target, Z_NO_FLUSH);
        }
        length -= count;
    }
    if (valid) {
        valid = scheme == 2 ? write_zstd_chunk(&zstd, target, NULL, 0, ZSTD_e_end) :
            compress_chunk(&zlib, target, Z_FINISH);
    }
    if (scheme == 2) {
        ZSTD_freeCCtx(zstd.context);
    } else if (initialized) {
        deflateEnd(&zlib);
    }
    return valid;
}

/** Reframes a canonical uncompressed KTX2 output into independently compressed levels. */
bool image_texture_supercompress_file(const char *path, unsigned scheme)
{
    if (!path || (scheme != 2 && scheme != 3)) {
        return false;
    }
    FILE *source = fopen(path, "rb");
    uint8_t header[80], indices[15][24];
    bool valid = source && fread(header, 1, sizeof(header), source) == sizeof(header) &&
        !memcmp(header, ktx2_magic, 12) && read_le(header + 44, 4) == 0 &&
        !read_le(header + 64, 4) && !read_le(header + 68, 4) &&
        !read_le(header + 72, 4) && !read_le(header + 76, 4);
    unsigned levels = valid ? read_le(header + 40, 4) : 0;
    valid = valid && levels >= 1 && levels <= 15 &&
        fread(indices, 24, levels, source) == levels;
    uint32_t metadata_offset = valid ? read_le(header + 56, 4) : 0;
    uint32_t metadata_size = valid ? read_le(header + 60, 4) : 0;
    uint32_t dfd_size = valid ? read_le(header + 52, 4) : 0;
    uint32_t dfd_offset = 80 + 24 * levels;
    uint64_t prefix = (uint64_t)dfd_offset + dfd_size + metadata_size;
    valid = valid && read_le(header + 48, 4) == dfd_offset && dfd_size >= 28 &&
        dfd_size <= 1024 && metadata_size <= TEXTURE_METADATA_LIMIT &&
        metadata_offset == (metadata_size ? dfd_offset + dfd_size : 0);
    uint64_t raw_total = 0, previous_end = prefix;
    for (unsigned index = levels; valid && index > 0; index--) {
        const uint8_t *entry = indices[index - 1];
        uint32_t offset = read_le(entry, 4), length = read_le(entry + 8, 4);
        valid = !read_le(entry + 4, 4) && !read_le(entry + 12, 4) &&
            !read_le(entry + 20, 4) && read_le(entry + 16, 4) == length && length &&
            offset >= previous_end && offset - previous_end < 16 &&
            (raw_total += length) <= TEXTURE_LEVEL_BYTE_LIMIT;
        previous_end = (uint64_t)offset + length;
    }
    valid = valid && !fseek(source, 0, SEEK_END) && ftell(source) == (long)previous_end;
    size_t path_length = strlen(path);
    char *temporary = valid && path_length < 4096 ? g_try_malloc(path_length + 12) : NULL;
    FILE *target = NULL;
    bool created = false;
    if (temporary) {
        snprintf(temporary, path_length + 12, "%s.sc-XXXXXX", path);
        int descriptor = mkstemp(temporary);
        if (descriptor >= 0) {
            created = true;
            target = fdopen(descriptor, "w+b");
            if (!target) {
                close(descriptor);
                unlink(temporary);
            }
        }
    }
    valid = valid && target && !fseek(source, dfd_offset, SEEK_SET);
    write_le(header + 44, scheme, 4);
    if (valid) {
        valid = fwrite(header, 1, sizeof(header), target) == sizeof(header) &&
            fwrite(indices, 24, levels, target) == levels;
    }
    uint8_t bytes[TEXTURE_STREAM_CHUNK_BYTES];
    for (uint64_t left = dfd_size + metadata_size; valid && left;) {
        size_t count = left < sizeof(bytes) ? (size_t)left : sizeof(bytes);
        valid = fread(bytes, 1, count, source) == count &&
            fwrite(bytes, 1, count, target) == count;
        left -= count;
    }
    for (unsigned index = levels; valid && index > 0; index--) {
        uint8_t *entry = indices[index - 1];
        long position = ftell(target);
        valid = position >= 0 && !fseek(source, read_le(entry, 4), SEEK_SET) &&
            compress_level(source, target, read_le(entry + 8, 4), scheme);
        long end = ftell(target);
        valid = valid && end > position && (unsigned long)end <= UINT32_MAX;
        if (valid) {
            write_le(entry, (uint64_t)position, 8);
            write_le(entry + 8, (uint64_t)(end - position), 8);
        }
    }
    valid = valid && !fseek(target, 80, SEEK_SET) &&
        fwrite(indices, 24, levels, target) == levels;
    if (target) {
        valid = fclose(target) == 0 && valid;
    }
    if (source) {
        fclose(source);
    }
    if (temporary) {
        if (valid) {
            valid = rename(temporary, path) == 0;
        }
        if (!valid && created) {
            unlink(temporary);
        }
        g_free(temporary);
    }
    return valid;
}
