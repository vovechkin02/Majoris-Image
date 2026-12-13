#include "binary-fields.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>

#include <ktx.h>

#include "ktx-basis.h"

#define BASIS_BYTE_LIMIT (128ULL * 1024 * 1024)
#define BASIS_SURFACE_LIMIT 128U
#define BASIS_LEVEL_LIMIT 15U

/** Describes the exact bounded two-dimensional texture arrangement and encoder. */
typedef struct {
    uint32_t width, height, levels, layers, faces;
    bool array;
} BasisLayout;

/** Returns a mip dimension, bounded below by one texel. */
static uint32_t edge(uint32_t value, unsigned level)
{
    value >>= level;
    return value ? value : 1;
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
        !memcmp(header, magic, sizeof(magic)) && image_read_le32(header + 12) == 0 &&
        image_read_le32(header + 28) == 0 && image_read_le32(header + 16) == 1;
    if (valid) {
        memset(layout, 0, sizeof(*layout));
        layout->width = image_read_le32(header + 20);
        layout->height = image_read_le32(header + 24);
        layout->layers = image_read_le32(header + 32);
        layout->array = layout->layers != 0;
        layout->layers = layout->layers ? layout->layers : 1;
        layout->faces = image_read_le32(header + 36);
        layout->levels = image_read_le32(header + 40);
        uint32_t scheme = image_read_le32(header + 44), offset = image_read_le32(header + 48);
        uint32_t size = image_read_le32(header + 52);
        valid = valid_layout(layout) && size >= 16 && size <= 1024 * 1024 &&
            offset >= 80 + 24 * layout->levels && (uint64_t)offset + size <= (uint64_t)length &&
            image_read_le32(header + 60) <= 1024 * 1024 && !fseek(file, offset, SEEK_SET) &&
            fread(dfd, 1, sizeof(dfd), file) == sizeof(dfd) &&
            ((dfd[12] == 163 && scheme == 1) || (dfd[12] == 166 && (scheme == 0 || scheme == 2))) &&
            (dfd[13] == 0 || dfd[13] == 1) && (dfd[14] == 1 || dfd[14] == 2) &&
            (dfd[15] == 0 || dfd[15] == 1);
        if (valid) {
            uint64_t kvd_offset = image_read_le32(header + 56), kvd_size = image_read_le32(header + 60);
            uint64_t sgd_offset = image_read_le64(header + 64), sgd_size = image_read_le64(header + 72);
            valid = kvd_offset <= (uint64_t)length && kvd_size <= (uint64_t)length - kvd_offset &&
                sgd_offset <= (uint64_t)length && sgd_size <= (uint64_t)length - sgd_offset &&
                sgd_size <= BASIS_BYTE_LIMIT && !fseek(file, 80, SEEK_SET);
            for (unsigned level = 0; valid && level < layout->levels; level++) {
                uint8_t index[24];
                valid = fread(index, 1, sizeof(index), file) == sizeof(index);
                if (!valid) {
                    break;
                }
                uint64_t start = image_read_le64(index), stored = image_read_le64(index + 8);
                uint64_t expanded = image_read_le64(index + 16);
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
    uint8_t *pixels = valid ? g_try_malloc(size) : NULL;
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
