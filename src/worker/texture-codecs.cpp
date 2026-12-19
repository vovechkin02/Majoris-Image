#include "decode-private.h"

#include <algorithm>

#include <cmath>
#include <cstring>
#include <memory>

#define ASTCENC_DYNAMIC_LIBRARY
#include <astcenc.h>
#include <ktx.h>
#include <detex.h>

#define BCDEC_IMPLEMENTATION
#define BCDEC_BC4BC5_PRECISE
#include <bcdec.h>

/** Decodes complex BC6H, BC7 and signed BC4/5 blocks through the upstream CPU decoder. */
extern "C" int
decode_extended_bc(const uint8_t *data, uint32_t width, uint32_t height, uint32_t format,
                   Image *image)
{
    bool hdr = format == 143 || format == 144;
    bool signed_channels = format == 140 || format == 142;
    bool alpha = format == 145 || format == 146;
    if (!hdr && !signed_channels && !alpha) {
        return STATUS_UNSUPPORTED;
    }
    int status = allocate_image(image, width, height, hdr ? 16 : 8,
        hdr ? 32 : 8, alpha);
    if (status) {
        return status;
    }
    unsigned int block_size = format == 140 ? 8 : 16;
    for (uint32_t y = 0; y < height; y += 4) {
        for (uint32_t x = 0; x < width; x += 4, data += block_size) {
            // The upstream header requires naturally aligned native little-endian block storage.
            alignas(8) uint8_t block[16] = {};
            std::memcpy(block, data, block_size);
            alignas(8) uint8_t rgba[64] = {};
            float rgb[48] = {};
            if (hdr) {
                unsigned int mode = block[0] & 31;
                if ((mode & 3) > 1 && (mode == 19 || mode == 23 || mode == 27 || mode == 31)) {
                    return STATUS_INVALID;
                }
                // bcdec's float pitch is measured in float samples, not bytes.
                bcdec_bc6h_float(block, rgb, 12, format == 144);
            } else if (signed_channels) {
                float samples[32] = {};
                if (format == 140) {
                    bcdec_bc4_float(block, samples, 4, 1);
                } else {
                    bcdec_bc5_float(block, samples, 8, 1);
                }
                for (unsigned int p = 0; p < 16; p++) {
                    unsigned int channels = format == 140 ? 1 : 2;
                    for (unsigned int c = 0; c < channels; c++) {
                        float value = samples[p * channels + c];
                        if (!std::isfinite(value) || value < -1 || value > 1) {
                            return STATUS_INVALID;
                        }
                        // Visualize signed normalized channels over their declared [-1,1] range.
                        rgba[p * 4 + c] = static_cast<uint8_t>(std::lround((value + 1) * 127.5f));
                    }
                    rgba[p * 4 + 3] = 255;
                }
            } else {
                if (!block[0]) {
                    return STATUS_INVALID;
                }
                bcdec_bc7(block, rgba, 16);
            }
            for (unsigned int row = 0; row < 4 && y + row < height; row++) {
                for (unsigned int col = 0; col < 4 && x + col < width; col++) {
                    size_t index = (static_cast<size_t>(y + row) * width + x + col) * 4;
                    unsigned int source = row * 4 + col;
                    if (hdr) {
                        float *pixel = reinterpret_cast<float *>(image->pixels) + index;
                        for (unsigned int c = 0; c < 3; c++) {
                            float value = rgb[source * 3 + c];
                            if (!std::isfinite(value)) {
                                return STATUS_INVALID;
                            }
                            pixel[c] = value;
                        }
                        pixel[3] = 1;
                    } else {
                        std::memcpy(image->pixels + index, rgba + source * 4, 4);
                    }
                }
            }
        }
    }
    image->hdr = hdr;
    image->primaries = 1;
    image->transfer = hdr ? 8 : 13;
    return 0;
}

/** Decodes ETC2/EAC blocks, preserving eleven-bit channels as normalized RGBA16. */
extern "C" int
decode_etc_surface(const uint8_t *data, uint32_t width, uint32_t height, uint32_t format,
                   Image *image)
{
    using Decoder = bool (*)(const uint8_t *, uint32_t, uint32_t, uint8_t *);
    Decoder decoder;
    switch (format) {
    case 147: case 148: decoder = detexDecompressBlockETC2; break;
    case 149: case 150: decoder = detexDecompressBlockETC2_PUNCHTHROUGH; break;
    case 151: case 152: decoder = detexDecompressBlockETC2_EAC; break;
    case 153: decoder = detexDecompressBlockEAC_R11; break;
    case 154: decoder = detexDecompressBlockEAC_SIGNED_R11; break;
    case 155: decoder = detexDecompressBlockEAC_RG11; break;
    case 156: decoder = detexDecompressBlockEAC_SIGNED_RG11; break;
    default: return STATUS_UNSUPPORTED;
    }
    bool eac = format >= 153;
    bool alpha = format >= 149 && format <= 152;
    bool signed_samples = format == 154 || format == 156;
    unsigned int channels = format >= 155 ? 2 : 1;
    unsigned int block_bytes = format <= 150 || format == 153 || format == 154 ? 8 : 16;
    int status = allocate_image(image, width, height, eac ? 11 : 8, eac ? 16 : 8, alpha);
    if (status) {
        return status;
    }
    for (uint32_t y = 0; y < height; y += 4) {
        for (uint32_t x = 0; x < width; x += 4, data += block_bytes) {
            alignas(8) uint8_t block[64] = {};
            if (!decoder(data, DETEX_MODE_MASK_ALL, 0, block)) {
                return STATUS_INVALID;
            }
            for (unsigned int row = 0; row < 4 && y + row < height; row++) {
                for (unsigned int col = 0; col < 4 && x + col < width; col++) {
                    size_t index = (static_cast<size_t>(y + row) * width + x + col) * 4;
                    unsigned int source = row * 4 + col;
                    if (!eac) {
                        std::memcpy(image->pixels + index, block + source * 4, 4);
                        continue;
                    }
                    uint16_t *pixel = reinterpret_cast<uint16_t *>(image->pixels) + index;
                    pixel[0] = pixel[1] = pixel[2] = 0;
                    pixel[3] = 65535;
                    for (unsigned int c = 0; c < channels; c++) {
                        uint16_t sample;
                        std::memcpy(&sample, block + (source * channels + c) * 2, 2);
                        if (signed_samples) {
                            int16_t value;
                            std::memcpy(&value, &sample, 2);
                            // Display signed normalized data over [-1, 1], like signed BC.
                            sample = static_cast<uint16_t>(std::lround(
                                (std::fmax(-1.0, value / 32767.0) + 1) * 32767.5));
                        }
                        pixel[c] = sample;
                    }
                }
            }
        }
    }
    return set_color(image, 1, 8);
}

/** Decompresses an ASTC surface with at most one live upstream context. */
extern "C" int
decode_astc_surface(const uint8_t *data, size_t size, uint32_t width, uint32_t height,
                    unsigned int block_x, unsigned int block_y, int profile, Image *image)
{
    int status = check_raster_dimensions(width, height, image->count == 1 && profile != 2);
    if (status) {
        return status;
    }
    if (block_x < 4 || block_x > 12 || block_y < 4 || block_y > 12 ||
        size != static_cast<size_t>((width + block_x - 1) / block_x) *
            ((height + block_y - 1) / block_y) * 16) {
        return STATUS_INVALID;
    }
    astcenc_config config;
    // Inspect in HDR mode so endpoint classification cannot depend on an LDR profile.
    if (astcenc_config_init(ASTCENC_PRF_HDR, block_x, block_y, 1, ASTCENC_PRE_FASTEST,
        ASTCENC_FLG_DECOMPRESS_ONLY, &config) != ASTCENC_SUCCESS) {
        return STATUS_INVALID;
    }
    astcenc_context *raw = nullptr;
    if (astcenc_context_alloc(&config, 1, &raw) != ASTCENC_SUCCESS) {
        return STATUS_LIMIT;
    }
    std::unique_ptr<astcenc_context, decltype(&astcenc_context_free)> context(raw,
        astcenc_context_free);
    bool hdr = profile == 2;
    for (size_t offset = 0; offset < size; offset += 16) {
        astcenc_block_info info;
        if (astcenc_get_block_info(raw, data + offset, &info) != ASTCENC_SUCCESS ||
            info.is_error_block) {
            return STATUS_INVALID;
        }
        // Void extent FP16 constants report their type in bit 9 of the block mode.
        bool block_hdr = info.is_hdr_block || (info.is_constant_block && (data[offset + 1] & 2));
        if (block_hdr && (profile == 0 || profile == 1)) {
            return STATUS_INVALID;
        }
        if (block_hdr && (uint64_t)width * height > MAX_PIXELS) {
            return STATUS_LIMIT;
        }
        hdr = hdr || block_hdr;
    }
    if (!hdr) {
        // Raw LDR ASTC uses the viewer's sRGB convention, including ASTC interpolation.
        // Explicit linear KTX ASTC instead uses the linear LDR profile.
        context.reset();
        astcenc_profile requested = profile == 0 || profile == ASTC_PROFILE_INFER_LINEAR ?
            ASTCENC_PRF_LDR : ASTCENC_PRF_LDR_SRGB;
        if (astcenc_config_init(requested, block_x, block_y, 1, ASTCENC_PRE_FASTEST,
            ASTCENC_FLG_DECOMPRESS_ONLY, &config) != ASTCENC_SUCCESS) {
            return STATUS_INVALID;
        }
        raw = nullptr;
        if (astcenc_context_alloc(&config, 1, &raw) != ASTCENC_SUCCESS) {
            return STATUS_LIMIT;
        }
        context.reset(raw);
    }
    status = allocate_image(image, width, height, hdr ? 16 : 8, hdr ? 32 : 8, 1);
    if (status) {
        return status;
    }
    void *slice = image->pixels;
    astcenc_image output = {width, height, 1, hdr ? ASTCENC_TYPE_F32 : ASTCENC_TYPE_U8, &slice};
    astcenc_swizzle swizzle = {ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    if (astcenc_decompress_image(raw, data, size, &output, &swizzle, 0) != ASTCENC_SUCCESS) {
        return STATUS_INVALID;
    }
    if (hdr) {
        const float *samples = reinterpret_cast<const float *>(image->pixels);
        size_t count = static_cast<size_t>(width) * height * 4;
        for (size_t i = 0; i < count; i++) {
            if (!std::isfinite(samples[i]) || (i % 4 == 3 && (samples[i] < 0 || samples[i] > 1))) {
                return STATUS_INVALID;
            }
        }
    }
    image->hdr = hdr;
    image->primaries = 1;
    image->transfer = hdr || profile == 0 || profile == ASTC_PROFILE_INFER_LINEAR ? 8 : 13;
    return 0;
}

/** Releases the libktx texture through its virtual destruction API. */
static void
release_ktx(ktxTexture2 *texture)
{
    ktxTexture_Destroy(ktxTexture(texture));
}

/** Transcodes qualified BasisLZ/ETC1S and UASTC KTX2 images to straight pixel samples. */
extern "C" int
decode_basis_ktx2(const uint8_t *data, size_t size, uint32_t level, uint32_t slice, Image *image)
{
    ktxTexture2 *raw = nullptr;
    if (ktxTexture2_CreateFromMemory(data, size, KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT,
        &raw) != KTX_SUCCESS) {
        return STATUS_INVALID;
    }
    std::unique_ptr<ktxTexture2, decltype(&release_ktx)> texture(raw, release_ktx);
    if (!ktxTexture2_NeedsTranscoding(raw) || raw->numDimensions < 1 ||
        raw->numDimensions > 3 || !raw->numLayers ||
        (raw->numFaces != 1 && raw->numFaces != 6)) {
        return STATUS_UNSUPPORTED;
    }
    int status = check_raster_dimensions(raw->baseWidth, raw->baseHeight, image->count == 1);
    if (status) {
        return status;
    }
    if (ktxTexture2_TranscodeBasis(raw, KTX_TTF_RGBA32, 0) != KTX_SUCCESS) {
        return STATUS_UNSUPPORTED;
    }
    if (level >= raw->numLevels || level >= 32) {
        return STATUS_INVALID;
    }
    uint32_t width = std::max(1U, raw->baseWidth >> level);
    uint32_t height = std::max(1U, raw->baseHeight >> level);
    uint32_t depth = std::max(1U, raw->baseDepth >> level);
    uint32_t slices = raw->numFaces * depth;
    ktx_size_t offset;
    if (!slices || slice / slices >= raw->numLayers ||
        ktxTexture_GetImageOffset(ktxTexture(raw), level, slice / slices,
                                  slice % slices, &offset) != KTX_SUCCESS) {
        return STATUS_INVALID;
    }
    size_t length = static_cast<size_t>(width) * height * 4;
    if (offset > raw->dataSize || length > raw->dataSize - offset || !raw->pData) {
        return STATUS_INVALID;
    }
    status = allocate_image(image, width, height, 8, 8, 1);
    if (!status) {
        std::memcpy(image->pixels, raw->pData + offset, length);
        image->primaries = 1;
        image->transfer = raw->vkFormat == 43 ? 13 : 8;
    }
    return status;
}
