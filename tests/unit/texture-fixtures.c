#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <glib.h>

#include <zlib.h>
#include <zstd.h>

#include "texture-fixtures.h"

#define TEXTURE_PIXEL_LIMIT (32ULL * 1024 * 1024)
#define TEXTURE_METADATA_LIMIT (1024 * 1024)
#define TEXTURE_LEVEL_BYTE_LIMIT (128U * 1024 * 1024)
#define TEXTURE_ZSTD_WINDOW_LOG 23
#define TEXTURE_STREAM_CHUNK_BYTES 32768

static const uint8_t ktx_magic[] = {0xab, 'K', 'T', 'X', ' ', '1', '1', 0xbb, 13, 10, 26, 10};
static const uint8_t ktx2_magic[] = {0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, 13, 10, 26, 10};


#define TEXTURE_SURFACE_LIMIT 128U
#define TEXTURE_MIP_LIMIT 15U

/** Stores an unsigned little-endian field of the requested width. */
static void write_le(uint8_t *bytes, uint64_t value, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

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

/** Constructs one independent legacy BC input for decoder regressions. */
bool fixture_texture_write(const char *path, const char *format, uint32_t width,
                           uint32_t height, const uint8_t *pixels)
{
    uint32_t dxgi = dds_dxgi(format);
    uint32_t internal = ktx_bc_internal(format);
    if (!internal && !is_bc_data(dxgi)) {
        return image_texture_write(path, format, width, height, pixels);
    }
    if (!pixel_bytes(width, height) || !pixels) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool valid = is_bc_data(dxgi) ? write_dds_header(file, width, height, 1, dxgi) :
        write_ktx_header(file, !strncmp(format, "ktx2-", 5), width, height,
            dds_layer_size(ktx_bc_format(internal), width, height), 1, internal);
    valid = valid && image_texture_write_bc_layer(file, width, height, pixels, format);
    valid = fclose(file) == 0 && valid;
    if (!valid) {
        remove(path);
    }
    return valid;
}
