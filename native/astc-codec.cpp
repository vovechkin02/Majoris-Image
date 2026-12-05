#define ASTCENC_DYNAMIC_LIBRARY 1
#if __has_include(<astcenc/astcenc.h>)
#include <astcenc/astcenc.h>
#else
#include <astcenc.h>
#endif
#include <memory>

#include "texture-codecs.h"

namespace
{
/** Owns the library context using the ASTC-specific destroy operation. */
using Context = std::unique_ptr<astcenc_context, decltype(&astcenc_context_free)>;

/** Creates a single-threaded LDR context with a validated footprint. */
Context create_context(unsigned block_x, unsigned block_y, unsigned flags)
{
    astcenc_config config{};
    astcenc_context *context = nullptr;
    if (astcenc_config_init(ASTCENC_PRF_LDR_SRGB, block_x, block_y, 1,
                           ASTCENC_PRE_FAST, flags, &config) == ASTCENC_SUCCESS &&
        astcenc_context_alloc(&config, 1, &context) == ASTCENC_SUCCESS) {
        return Context(context, astcenc_context_free);
    }
    return Context(nullptr, astcenc_context_free);
}

constexpr astcenc_swizzle rgba{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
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
            info.is_error_block || info.is_hdr_block) {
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
