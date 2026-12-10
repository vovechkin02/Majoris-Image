#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <glib.h>

#include "advanced-texture.h"

/** Checks both explicit LDR transfer profiles in their standardized containers. */
static void verify_ldr(const char *path, const char *family, ImageAdvancedTextureFormat profile)
{
    float samples[13 * 15 * 4];
    for (unsigned index = 0; index < 13 * 15 * 4; index++) {
        samples[index] = index % 4 == 3 ? .75f : .5f;
    }
    assert(image_advanced_texture_write(path, family, profile, 13, 15, 4, samples));
    uint32_t width, height, count;
    ImageAdvancedTextureFormat actual;
    float *decoded = image_advanced_texture_read(path, family, 0, &width, &height, &count,
        &actual);
    assert(decoded && width == 13 && height == 15 && count == 1 && actual == profile);
    float expected = image_advanced_texture_is_linear_sdr(profile) ?
        powf((.5f + .055f) / 1.055f, 2.4f) : .5f;
    for (unsigned index = 0; index < 13 * 15 * 4; index++) {
        assert(fabsf(decoded[index] - (index % 4 == 3 ? .75f : expected)) < .025f);
    }
    g_free(decoded);
    assert(!unlink(path));
}

/** Exercises all standardized 2D HDR ASTC footprints using the actual ASTC library. */
int main(void)
{
    char path[] = "/tmp/imagekit-astc-hdr-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    float pixels[13 * 15 * 4];
    for (unsigned index = 0; index < 13 * 15; index++) {
        pixels[4 * index] = 2;
        pixels[4 * index + 1] = 0.5f;
        pixels[4 * index + 2] = 4;
        pixels[4 * index + 3] = 0.75f;
    }
    for (unsigned profile = IMAGE_TEXTURE_ASTC_HDR_4X4;
         profile <= IMAGE_TEXTURE_ASTC_HDR_12X12; profile++) {
        assert(image_advanced_texture_write(path, "ktx2", (ImageAdvancedTextureFormat)profile,
            13, 15, 4, pixels));
        uint32_t width, height, count;
        ImageAdvancedTextureFormat format;
        float *decoded = image_advanced_texture_read(path, "ktx2", 0,
            &width, &height, &count, &format);
        assert(decoded && width == 13 && height == 15 && count == 1 && format == profile);
        for (unsigned index = 0; index < 13 * 15 * 4; index++) {
            assert(fabsf(decoded[index] - pixels[index]) < 0.1f);
        }
        g_free(decoded);
        FILE *file = fopen(path, "rb");
        assert(file && !fseek(file, 0, SEEK_END));
        long size = ftell(file);
        assert(size > 0 && !fclose(file) && !truncate(path, size - 1));
        assert(!image_advanced_texture_read(path, "ktx2", 0, &width, &height, &count, &format));
    }
    assert(!unlink(path));
    for (unsigned index = 0; index < 14; index++) {
        ImageAdvancedTextureFormat srgb = (ImageAdvancedTextureFormat)
            (IMAGE_TEXTURE_ASTC_SRGB_4X4 + index);
        ImageAdvancedTextureFormat linear = (ImageAdvancedTextureFormat)
            (IMAGE_TEXTURE_ASTC_LINEAR_4X4 + index);
        verify_ldr(path, "ktx", srgb);
        verify_ldr(path, "ktx2", srgb);
        verify_ldr(path, "astc", srgb);
        verify_ldr(path, "ktx", linear);
        verify_ldr(path, "ktx2", linear);
        ImageAdvancedTextureFormat hdr = (ImageAdvancedTextureFormat)
            (IMAGE_TEXTURE_ASTC_HDR_4X4 + index);
        assert(image_advanced_texture_write(path, "astc", hdr, 13, 15, 4, pixels));
        uint32_t width, height, count;
        ImageAdvancedTextureFormat actual;
        float *decoded = image_advanced_texture_read(path, "astc", 0, &width, &height, &count,
            &actual);
        assert(decoded && width == 13 && height == 15 && count == 1 && actual == hdr);
        for (unsigned sample = 0; sample < 13 * 15 * 4; sample++) {
            assert(fabsf(decoded[sample] - pixels[sample]) < .1f);
        }
        g_free(decoded);
        assert(!unlink(path));
    }
    pixels[0] = -1;
    assert(!image_advanced_texture_write(path, "ktx2", IMAGE_TEXTURE_ASTC_HDR_4X4,
        13, 15, 4, pixels));
    assert(access(path, F_OK) != 0);
    return 0;
}
