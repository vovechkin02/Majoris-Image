#define ASTCENC_DYNAMIC_LIBRARY 1
#if __has_include(<astcenc/astcenc.h>)
#include <astcenc/astcenc.h>
#else
#include <astcenc.h>
#endif
#include <cmath>
#include <memory>

#include "advanced-texture.h"
#include "texture-codecs.h"

namespace
{
/** Owns the library context using the ASTC-specific destroy operation. */
using Context = std::unique_ptr<astcenc_context, decltype(&astcenc_context_free)>;

/** Creates a single-threaded ASTC context with a validated profile and footprint. */
Context create_context(unsigned block_x, unsigned block_y, unsigned flags,
                       astcenc_profile profile = ASTCENC_PRF_LDR_SRGB)
{
    astcenc_config config{};
    astcenc_context *context = nullptr;
    if (astcenc_config_init(profile, block_x, block_y, 1,
                           ASTCENC_PRE_FAST, flags, &config) == ASTCENC_SUCCESS &&
        astcenc_context_alloc(&config, 1, &context) == ASTCENC_SUCCESS) {
        return Context(context, astcenc_context_free);
    }
    return Context(nullptr, astcenc_context_free);
}

constexpr astcenc_swizzle rgba{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};

/** Detects HDR endpoint modes and FP16 void-extent blocks. */
bool is_hdr_block(const astcenc_block_info &info, const uint8_t *block)
{
    return info.is_hdr_block || (info.is_constant_block && (block[1] & 2));
}
}

/** Decodes a validated raw ASTC surface using the library's LDR sRGB profile. */
bool image_texture_astc_decode(uint32_t width, uint32_t height, unsigned block_x,
                               unsigned block_y, const uint8_t *blocks, size_t size,
                               uint8_t *pixels)
{
    auto context = create_context(block_x, block_y, ASTCENC_FLG_DECOMPRESS_ONLY);
    if (!context) {
        return false;
    }
    for (size_t offset = 0; offset < size; offset += 16) {
        astcenc_block_info info{};
        if (astcenc_get_block_info(context.get(), blocks + offset, &info) != ASTCENC_SUCCESS ||
            info.is_error_block || is_hdr_block(info, blocks + offset)) {
            return false;
        }
    }
    void *planes[] = {pixels};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_U8, planes};
    return astcenc_decompress_image(context.get(), blocks, size, &image, &rgba, 0) ==
        ASTCENC_SUCCESS;
}

/** Compresses straight-alpha sRGB RGBA8 using the required ASTC library. */
bool image_texture_astc_encode(uint32_t width, uint32_t height, const uint8_t *pixels,
                               uint8_t *blocks, size_t size)
{
    auto context = create_context(4, 4, 0);
    if (!context) {
        return false;
    }
    void *planes[] = {const_cast<uint8_t *>(pixels)};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_U8, planes};
    return astcenc_compress_image(context.get(), &image, &rgba, blocks, size, 0) == ASTCENC_SUCCESS;
}

/** Validates HDR ASTC geometry and payload length before entering the codec library. */
static bool valid_hdr_astc(uint32_t width, uint32_t height, unsigned block_x,
                           unsigned block_y, size_t size)
{
    return width && height && width <= 16384 && height <= 16384 &&
        static_cast<uint64_t>(width) * height <= 8ULL * 1024 * 1024 &&
        block_x >= 4 && block_x <= 12 && block_y >= 4 && block_y <= 12 &&
        size == static_cast<size_t>((width + block_x - 1) / block_x) *
            ((height + block_y - 1) / block_y) * 16;
}

/** Maps explicit transport policies to the corresponding astcenc profiles. */
static astcenc_profile codec_profile(unsigned profile, bool encode)
{
    return profile == 0 ? ASTCENC_PRF_LDR_SRGB : profile == 1 ? ASTCENC_PRF_LDR :
        encode ? ASTCENC_PRF_HDR_RGB_LDR_A : ASTCENC_PRF_HDR;
}

/** Validates every block using the HDR decoder, including raw HDR detection. */
bool image_texture_astc_has_hdr(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const uint8_t *blocks, size_t size, bool *hdr)
{
    if (!blocks || !hdr || !valid_hdr_astc(width, height, block_x, block_y, size)) {
        return false;
    }
    auto context = create_context(block_x, block_y, ASTCENC_FLG_DECOMPRESS_ONLY, ASTCENC_PRF_HDR);
    if (!context) {
        return false;
    }
    *hdr = false;
    for (size_t offset = 0; offset < size; offset += 16) {
        astcenc_block_info info{};
        if (astcenc_get_block_info(context.get(), blocks + offset, &info) != ASTCENC_SUCCESS ||
            info.is_error_block) {
            return false;
        }
        *hdr = *hdr || is_hdr_block(info, blocks + offset);
    }
    return true;
}

/** Decodes an explicit ASTC profile with normalized float transport. */
bool image_texture_astc_decode_profile(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const uint8_t *blocks, size_t size, unsigned profile, float *pixels)
{
    if (!pixels || !blocks || profile > 2 ||
        !valid_hdr_astc(width, height, block_x, block_y, size)) {
        return false;
    }
    auto context = create_context(block_x, block_y, ASTCENC_FLG_DECOMPRESS_ONLY,
        codec_profile(profile, false));
    if (!context) {
        return false;
    }
    for (size_t offset = 0; offset < size; offset += 16) {
        astcenc_block_info info{};
        if (astcenc_get_block_info(context.get(), blocks + offset, &info) != ASTCENC_SUCCESS ||
            info.is_error_block || (profile != 2 && is_hdr_block(info, blocks + offset))) {
            return false;
        }
    }
    void *planes[] = {pixels};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_F32, planes};
    return astcenc_decompress_image(context.get(), blocks, size, &image, &rgba, 0) ==
        ASTCENC_SUCCESS;
}

/** Encodes an explicit ASTC profile with normalized float transport. */
bool image_texture_astc_encode_profile(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const float *pixels, uint8_t *blocks, size_t size, unsigned profile)
{
    if (!pixels || !blocks || profile > 2 ||
        !valid_hdr_astc(width, height, block_x, block_y, size)) {
        return false;
    }
    for (size_t index = 0; index < static_cast<size_t>(width) * height * 4; index++) {
        float maximum = profile == 2 && index % 4 != 3 ? 65504 : 1;
        if (!std::isfinite(pixels[index]) || pixels[index] < 0 || pixels[index] > maximum) {
            return false;
        }
    }
    auto context = create_context(block_x, block_y, 0, codec_profile(profile, true));
    if (!context) {
        return false;
    }
    void *planes[] = {const_cast<float *>(pixels)};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_F32, planes};
    return astcenc_compress_image(context.get(), &image, &rgba, blocks, size, 0) == ASTCENC_SUCCESS;
}

/** Preserves the existing explicit HDR decoder entry point. */
bool image_texture_astc_hdr_decode(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const uint8_t *blocks, size_t size, float *pixels)
{
    return image_texture_astc_decode_profile(width, height, block_x, block_y, blocks, size, 2,
        pixels);
}

/** Preserves the existing explicit HDR encoder entry point. */
bool image_texture_astc_hdr_encode(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const float *pixels, uint8_t *blocks, size_t size)
{
    return image_texture_astc_encode_profile(width, height, block_x, block_y, pixels, blocks,
        size, 2);
}
