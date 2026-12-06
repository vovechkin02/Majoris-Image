#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ktx.h>

#include "collection-writer.h"
#include "ktx-basis.h"

#define BASIS_BYTE_LIMIT (128ULL * 1024 * 1024)
#define BASIS_SURFACE_LIMIT 128U
#define BASIS_LEVEL_LIMIT 15U

/** Describes the exact bounded two-dimensional texture arrangement and encoder. */
typedef struct {
    uint32_t width, height, levels, layers, faces;
    bool array, mip_array, mip, cube, uastc, zstd;
} BasisLayout;

/** Reads a little-endian 32-bit header field. */
static uint32_t read_number(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
        (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

/** Reads an unsigned little-endian KTX2 offset or length. */
static uint64_t read_wide(const uint8_t *bytes)
{
    return read_number(bytes) | (uint64_t)read_number(bytes + 4) << 32;
}

/** Returns a mip dimension, bounded below by one texel. */
static uint32_t edge(uint32_t value, unsigned level)
{
    value >>= level;
    return value ? value : 1;
}

/** Parses a fixed selector without accepting arbitrary compressor options. */
static bool parse_selector(const char *selector, BasisLayout *layout)
{
    if (strncmp(selector, "ktx2-", 5)) {
        return false;
    }
    const char *mode = selector + 5;
    static const struct { const char *prefix; bool array, cube, mip, mip_array; } arrangements[] = {
        {"cube-array-mip-chain-", true, true, true, true},
        {"mip-array-", true, false, true, true},
        {"cube-mip-chain-", false, true, true, false},
        {"cube-array-", true, true, false, false},
        {"cubemap-", false, true, false, false},
        {"mip-chain-", false, false, true, false},
    };
    memset(layout, 0, sizeof(*layout));
    for (unsigned index = 0; index < sizeof(arrangements) / sizeof(arrangements[0]); index++) {
        size_t length = strlen(arrangements[index].prefix);
        if (!strncmp(mode, arrangements[index].prefix, length)) {
            layout->array = arrangements[index].array;
            layout->cube = arrangements[index].cube;
            layout->mip = arrangements[index].mip;
            layout->mip_array = arrangements[index].mip_array;
            mode += length;
            break;
        }
    }
    layout->uastc = !strcmp(mode, "basis-uastc") || !strcmp(mode, "basis-uastc-zstd");
    layout->zstd = !strcmp(mode, "basis-uastc-zstd");
    return layout->uastc || !strcmp(mode, "basis-etc1s");
}

/** Checks aggregate surface count and uncompressed memory before library allocation. */
static bool valid_layout(const BasisLayout *layout)
{
    if (!layout->width || !layout->height || layout->width > 16384 ||
        layout->height > 16384 || !layout->layers || layout->layers > BASIS_SURFACE_LIMIT ||
        (layout->faces != 1 && layout->faces != 6) ||
        (layout->faces == 6 && layout->width != layout->height) || !layout->levels ||
        layout->levels > BASIS_LEVEL_LIMIT ||
        (uint64_t)layout->layers * layout->faces * layout->levels > BASIS_SURFACE_LIMIT) {
        return false;
    }
    uint64_t total = 0;
    for (unsigned level = 0; level < layout->levels; level++) {
        if (level && edge(layout->width, level - 1) == 1 && edge(layout->height, level - 1) == 1) {
            return false;
        }
        total += (uint64_t)edge(layout->width, level) * edge(layout->height, level) *
            layout->layers * layout->faces * 4;
    }
    return total <= BASIS_BYTE_LIMIT;
}

/** Recognizes Basis KTX2, validates its bounded geometry and reads its color descriptor. */
static bool inspect(const char *path, BasisLayout *layout, bool *linear, bool *premultiplied)
{
    FILE *file = fopen(path, "rb");
    uint8_t header[80], dfd[16];
    static const uint8_t magic[] = {0xab, 'K', 'T', 'X', ' ', '2', '0', 0xbb, 13, 10, 26, 10};
    bool valid = file && !fseek(file, 0, SEEK_END);
    long length = valid ? ftell(file) : -1;
    valid = valid && length >= 80 && (uint64_t)length <= BASIS_BYTE_LIMIT &&
        !fseek(file, 0, SEEK_SET) && fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header, magic, sizeof(magic)) && read_number(header + 12) == 0 &&
        read_number(header + 28) == 0 && read_number(header + 16) == 1;
    if (valid) {
        memset(layout, 0, sizeof(*layout));
        layout->width = read_number(header + 20);
        layout->height = read_number(header + 24);
        layout->layers = read_number(header + 32);
        layout->array = layout->layers != 0;
        layout->layers = layout->layers ? layout->layers : 1;
        layout->faces = read_number(header + 36);
        layout->levels = read_number(header + 40);
        uint32_t scheme = read_number(header + 44), offset = read_number(header + 48);
        uint32_t size = read_number(header + 52);
        valid = valid_layout(layout) && size >= 16 && size <= 1024 * 1024 &&
            offset >= 80 + 24 * layout->levels && (uint64_t)offset + size <= (uint64_t)length &&
            read_number(header + 60) <= 1024 * 1024 && !fseek(file, offset, SEEK_SET) &&
            fread(dfd, 1, sizeof(dfd), file) == sizeof(dfd) &&
            ((dfd[12] == 163 && scheme == 1) || (dfd[12] == 166 && (scheme == 0 || scheme == 2))) &&
            (dfd[13] == 0 || dfd[13] == 1) && (dfd[14] == 1 || dfd[14] == 2) &&
            (dfd[15] == 0 || dfd[15] == 1);
        if (valid) {
            uint64_t kvd_offset = read_number(header + 56), kvd_size = read_number(header + 60);
            uint64_t sgd_offset = read_wide(header + 64), sgd_size = read_wide(header + 72);
            valid = kvd_offset <= (uint64_t)length && kvd_size <= (uint64_t)length - kvd_offset &&
                sgd_offset <= (uint64_t)length && sgd_size <= (uint64_t)length - sgd_offset &&
                sgd_size <= BASIS_BYTE_LIMIT && !fseek(file, 80, SEEK_SET);
            for (unsigned level = 0; valid && level < layout->levels; level++) {
                uint8_t index[24];
                valid = fread(index, 1, sizeof(index), file) == sizeof(index);
                if (!valid) {
                    break;
                }
                uint64_t start = read_wide(index), stored = read_wide(index + 8);
                uint64_t expanded = read_wide(index + 16);
                uint64_t blocks = (uint64_t)((edge(layout->width, level) + 3) / 4) *
                    ((edge(layout->height, level) + 3) / 4) * layout->faces * layout->layers * 16;
                valid = start >= 80 + 24 * layout->levels && start <= (uint64_t)length &&
                    stored && stored <= (uint64_t)length - start &&
                    (scheme == 1 ? expanded == 0 : expanded == blocks) &&
                    (scheme != 0 || stored == expanded);
            }
        }
        if (valid) {
            *linear = dfd[14] == 1;
            *premultiplied = dfd[15] == 1;
        }
    }
    if (file) {
        fclose(file);
    }
    return valid;
}

/** Detects a Basis payload without invoking the expensive transcoder. */
bool image_basis_signature(const char *path)
{
    BasisLayout layout;
    bool linear, premultiplied;
    return inspect(path, &layout, &linear, &premultiplied);
}

/** Transcodes a bounded Basis level and normalizes orientation and transfer. */
uint8_t *image_basis_read(const char *path, unsigned page, uint32_t *width,
                          uint32_t *height, uint32_t *count)
{
    BasisLayout layout;
    bool linear, premultiplied;
    if (!inspect(path, &layout, &linear, &premultiplied) ||
        page >= layout.levels * layout.layers * layout.faces) {
        return NULL;
    }
    ktxTexture2 *texture = NULL;
    bool valid = ktxTexture2_CreateFromNamedFile(path, KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT,
        &texture) == KTX_SUCCESS && texture && ktxTexture2_NeedsTranscoding(texture);
    if (valid) {
        valid = texture->numDimensions == 2 && texture->baseDepth == 1 &&
            texture->baseWidth == layout.width && texture->baseHeight == layout.height &&
            texture->numLevels == layout.levels && texture->numLayers == layout.layers &&
            texture->numFaces == layout.faces &&
            ktxTexture2_TranscodeBasis(texture, KTX_TTF_RGBA32, 0) == KTX_SUCCESS;
    }
    unsigned surfaces = layout.layers * layout.faces;
    unsigned level = page / surfaces, surface = page % surfaces;
    uint32_t w = edge(layout.width, level), h = edge(layout.height, level);
    size_t size = (size_t)w * h * 4;
    ktx_size_t offset = 0;
    if (valid) {
        valid = ktxTexture_GetImageOffset(ktxTexture(texture), level, surface / layout.faces,
            surface % layout.faces, &offset) == KTX_SUCCESS &&
            texture->pData && offset <= texture->dataSize && size <= texture->dataSize - offset &&
            ktxTexture_GetImageSize(ktxTexture(texture), level) == size &&
            (texture->vkFormat == 37 || texture->vkFormat == 43);
    }
    uint8_t *pixels = valid ? malloc(size) : NULL;
    if (pixels) {
        const uint8_t *source = texture->pData + offset;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                uint32_t sx = texture->orientation.x == KTX_ORIENT_X_LEFT ? w - 1 - x : x;
                uint32_t sy = texture->orientation.y == KTX_ORIENT_Y_UP ? h - 1 - y : y;
                const uint8_t *input = source + ((size_t)sy * w + sx) * 4;
                uint8_t *output = pixels + ((size_t)y * w + x) * 4;
                output[3] = input[3];
                for (unsigned c = 0; c < 3; c++) {
                    double value = input[c] / 255.0;
                    if (premultiplied) {
                        value = input[3] ? fmin(1, value * 255 / input[3]) : 0;
                    }
                    if (linear) {
                        value = value <= 0.0031308 ? 12.92 * value :
                            1.055 * pow(value, 1.0 / 2.4) - 0.055;
                    }
                    output[c] = (uint8_t)lround(fmax(0, fmin(1, value)) * 255);
                }
            }
        }
        *width = w;
        *height = h;
        *count = layout.levels * surfaces;
    }
    if (texture) {
        ktxTexture_Destroy(ktxTexture(texture));
    }
    return pixels;
}

/** Resolves a valid selector for the mandatory Basis encoder. */
bool image_basis_available(const char *selector)
{
    BasisLayout layout;
    return parse_selector(selector, &layout);
}

/** Allocates a libktx texture from an already bounded layout. */
static ktxTexture2 *create_texture(const BasisLayout *layout)
{
    if (!valid_layout(layout)) {
        return NULL;
    }
    ktxTextureCreateInfo info = {0};
    info.vkFormat = 43; // VK_FORMAT_R8G8B8A8_SRGB
    info.baseWidth = layout->width;
    info.baseHeight = layout->height;
    info.baseDepth = 1;
    info.numDimensions = 2;
    info.numLevels = layout->levels;
    info.numLayers = layout->layers;
    info.numFaces = layout->faces;
    info.isArray = layout->array;
    ktxTexture2 *texture = NULL;
    if (ktxTexture2_Create(&info, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &texture) != KTX_SUCCESS) {
        return NULL;
    }
    return texture;
}

/** Compresses a complete texture and verifies that its last surface is readable. */
static bool finish_texture(ktxTexture2 *texture, const BasisLayout *layout, const char *path)
{
    ktxBasisParams params = {0};
    params.structSize = sizeof(params);
    params.uastc = layout->uastc;
    params.threadCount = 1;
    params.compressionLevel = KTX_ETC1S_DEFAULT_COMPRESSION_LEVEL;
    params.qualityLevel = 128;
    params.uastcFlags = KTX_PACK_UASTC_LEVEL_DEFAULT;
    bool valid = ktxTexture2_CompressBasisEx(texture, &params) == KTX_SUCCESS &&
        (!layout->zstd || ktxTexture2_DeflateZstd(texture, 3) == KTX_SUCCESS) &&
        ktxTexture_WriteToNamedFile(ktxTexture(texture), path) == KTX_SUCCESS;
    if (valid) {
        uint32_t width, height, count;
        unsigned pages = layout->levels * layout->layers * layout->faces;
        uint8_t *pixels = image_basis_read(path, pages - 1, &width, &height, &count);
        valid = pixels && count == pages && width == edge(layout->width, layout->levels - 1) &&
            height == edge(layout->height, layout->levels - 1);
        free(pixels);
    }
    if (!valid) {
        remove(path);
    }
    return valid;
}

/** Writes a single explicit Basis texture from normalized RGBA8. */
bool image_basis_write(const char *path, const char *selector, uint32_t width,
                        uint32_t height, const uint8_t *pixels)
{
    BasisLayout layout;
    if (!parse_selector(selector, &layout) || layout.array || layout.cube || layout.mip || !pixels) {
        return false;
    }
    layout.width = width;
    layout.height = height;
    layout.layers = layout.faces = layout.levels = 1;
    ktxTexture2 *texture = create_texture(&layout);
    bool valid = texture && ktxTexture_SetImageFromMemory(ktxTexture(texture), 0, 0, 0,
        pixels, (size_t)width * height * 4) == KTX_SUCCESS && finish_texture(texture, &layout, path);
    if (texture) {
        ktxTexture_Destroy(ktxTexture(texture));
    }
    return valid;
}

/** Resolves supplied level/layer/face geometry using the first staged image. */
static bool collection_geometry(BasisLayout *layout, unsigned count)
{
    layout->faces = layout->cube ? 6 : 1;
    layout->levels = 1;
    if (layout->mip_array) {
        while (edge(layout->width, layout->levels - 1) > 1 ||
               edge(layout->height, layout->levels - 1) > 1) {
            layout->levels++;
        }
    } else if (layout->mip) {
        layout->levels = count / layout->faces;
    } else if (!layout->cube) {
        layout->array = true;
    }
    if (!layout->levels || (layout->mip && layout->levels < 2)) {
        return false;
    }
    layout->layers = layout->array ? count / (layout->levels * layout->faces) : 1;
    return (!layout->array || layout->layers >= 2) && valid_layout(layout) &&
        count == layout->layers * layout->faces * layout->levels;
}

/** Writes a normalized staged Basis collection with bounded aggregate memory. */
bool image_basis_collection_write(const char *source, const char *target, const char *selector)
{
    BasisLayout layout;
    CollectionInput input;
    if (!parse_selector(selector, &layout) || !image_collection_open(&input, source)) {
        return false;
    }
    ktxTexture2 *texture = NULL;
    bool valid = true;
    uint64_t total = 0;
    for (unsigned index = 0; valid && index < input.count; index++) {
        uint32_t length = 0;
        uint8_t *data = image_collection_next(&input, &length);
        CollectionRaster raster = {0};
        valid = data && image_collection_decode_png(data, length, 8, 13, &raster, &total);
        if (valid && !index) {
            layout.width = raster.width;
            layout.height = raster.height;
            valid = collection_geometry(&layout, input.count);
            texture = valid ? create_texture(&layout) : NULL;
            valid = texture != NULL;
        }
        if (valid) {
            unsigned surfaces = layout.layers * layout.faces;
            unsigned level = index / surfaces, surface = index % surfaces;
            valid = raster.width == edge(layout.width, level) &&
                raster.height == edge(layout.height, level) &&
                ktxTexture_SetImageFromMemory(ktxTexture(texture), level, surface / layout.faces,
                    surface % layout.faces, raster.pixels, (size_t)raster.width * raster.height * 4) ==
                    KTX_SUCCESS;
        }
        free(data);
        free(raster.pixels);
    }
    valid = valid && image_collection_complete(&input) && finish_texture(texture, &layout, target);
    if (texture) {
        ktxTexture_Destroy(ktxTexture(texture));
    }
    image_collection_close(&input);
    if (!valid) {
        remove(target);
    }
    return valid;
}
