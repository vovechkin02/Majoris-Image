#define ASTCENC_DYNAMIC_LIBRARY 1
#if __has_include(<astcenc/astcenc.h>)
#include <astcenc/astcenc.h>
#else
#include <astcenc.h>
#endif
#include "astc-fixtures.h"

/** Uses the external ASTC encoder only to create test decoder inputs. */
bool fixture_astc_encode(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const float *pixels, uint8_t *blocks, size_t size, unsigned profile)
{
    astcenc_config config{};
    astcenc_context *context = nullptr;
    astcenc_profile mode = profile == 0 ? ASTCENC_PRF_LDR_SRGB :
        profile == 1 ? ASTCENC_PRF_LDR : ASTCENC_PRF_HDR_RGB_LDR_A;
    if (astcenc_config_init(mode, block_x, block_y, 1, ASTCENC_PRE_FAST, 0, &config) !=
        ASTCENC_SUCCESS || astcenc_context_alloc(&config, 1, &context) != ASTCENC_SUCCESS) {
        return false;
    }
    void *planes[] = {const_cast<float *>(pixels)};
    astcenc_image image{width, height, 1, ASTCENC_TYPE_F32, planes};
    constexpr astcenc_swizzle rgba{ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A};
    bool valid = astcenc_compress_image(context, &image, &rgba, blocks, size, 0) == ASTCENC_SUCCESS;
    astcenc_context_free(context);
    return valid;
}
