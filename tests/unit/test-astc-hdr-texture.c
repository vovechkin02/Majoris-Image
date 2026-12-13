#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include "advanced-texture.h"
#include "astc-fixtures.h"

/** Stores one little-endian fixture field. */
static void field(uint8_t *bytes, uint64_t value, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        bytes[index] = (uint8_t)(value >> (8 * index));
    }
}

/** Constructs existing ASTC variants without using the ordinary texture writer. */
static bool fixture_astc(const char *path, const char *family,
                         ImageAdvancedTextureFormat profile, const float *pixels)
{
    static const unsigned footprints[][2] = {{4,4},{5,4},{5,5},{6,5},{6,6},{8,5},
        {8,6},{8,8},{10,5},{10,6},{10,8},{10,10},{12,10},{12,12}};
    bool hdr = profile < IMAGE_TEXTURE_ASTC_SRGB_4X4;
    bool linear = profile >= IMAGE_TEXTURE_ASTC_LINEAR_4X4;
    unsigned index = profile - (hdr ? IMAGE_TEXTURE_ASTC_HDR_4X4 :
        linear ? IMAGE_TEXTURE_ASTC_LINEAR_4X4 : IMAGE_TEXTURE_ASTC_SRGB_4X4);
    if (index >= 14) {
        return false;
    }
    unsigned x = footprints[index][0], y = footprints[index][1];
    size_t size = ((13 + x - 1) / x) * ((15 + y - 1) / y) * 16;
    uint8_t blocks[256];
    float samples[13 * 15 * 4];
    memcpy(samples, pixels, sizeof(samples));
    if (linear) {
        for (unsigned sample = 0; sample < 13 * 15 * 4; sample++) {
            if (sample % 4 != 3) {
                float value = samples[sample];
                samples[sample] = value <= .04045f ? value / 12.92f :
                    powf((value + .055f) / 1.055f, 2.4f);
            }
        }
    }
    if (size > sizeof(blocks) || !fixture_astc_encode(13, 15, x, y,
        samples, blocks, size, hdr ? 2 : linear ? 1 : 0)) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    bool valid;
    if (!strcmp(family, "astc")) {
        uint8_t header[16] = {0x13,0xab,0xa1,0x5c,x,y,1,13,0,0,15,0,0,1,0,0};
        valid = fwrite(header, 1, sizeof(header), file) == sizeof(header);
    } else if (!strcmp(family, "ktx")) {
        uint8_t header[64] = {0xab,'K','T','X',' ','1','1',0xbb,13,10,26,10};
        uint8_t length[4];
        field(header + 12, 0x04030201, 4);
        field(header + 20, 1, 4);
        field(header + 28, (linear ? 0x93b0 : 0x93d0) + index, 4);
        field(header + 32, 0x1908, 4);
        field(header + 36, 13, 4);
        field(header + 40, 15, 4);
        field(header + 52, 1, 4);
        field(header + 56, 1, 4);
        field(length, size, 4);
        valid = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
            fwrite(length, 1, sizeof(length), file) == sizeof(length);
    } else {
        uint8_t header[104] = {0xab,'K','T','X',' ','2','0',0xbb,13,10,26,10};
        uint8_t dfd[44] = {0};
        field(header + 12, hdr ? 1000066000 + index : 157 + 2 * index + !linear, 4);
        field(header + 16, 1, 4);
        field(header + 20, 13, 4);
        field(header + 24, 15, 4);
        field(header + 36, 1, 4);
        field(header + 40, 1, 4);
        field(header + 48, 104, 4);
        field(header + 52, sizeof(dfd), 4);
        field(header + 80, 160, 8);
        field(header + 88, size, 8);
        field(header + 96, size, 8);
        field(dfd, sizeof(dfd), 4);
        field(dfd + 8, 2, 2);
        field(dfd + 10, sizeof(dfd) - 4, 2);
        dfd[12] = 162;
        dfd[13] = 1;
        dfd[14] = hdr || linear ? 1 : 2;
        dfd[16] = x - 1;
        dfd[17] = y - 1;
        dfd[20] = 16;
        dfd[30] = 127;
        dfd[31] = hdr ? 0xc0 : 0;
        field(dfd + 36, hdr ? 0xbf800000 : 0, 4);
        field(dfd + 40, hdr ? 0x3f800000 : UINT32_MAX, 4);
        valid = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
            fwrite(dfd, 1, sizeof(dfd), file) == sizeof(dfd) && !fseek(file, 160, SEEK_SET);
    }
    valid = valid && fwrite(blocks, 1, size, file) == size;
    valid = fclose(file) == 0 && valid;
    if (!valid) {
        remove(path);
    }
    return valid;
}

/** Checks both explicit LDR transfer profiles in their standardized containers. */
static void verify_ldr(const char *path, const char *family, ImageAdvancedTextureFormat profile)
{
    float samples[13 * 15 * 4];
    for (unsigned index = 0; index < 13 * 15 * 4; index++) {
        samples[index] = index % 4 == 3 ? .75f : .5f;
    }
    assert(fixture_astc(path, family, profile, samples));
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
        assert(fixture_astc(path, "ktx2", (ImageAdvancedTextureFormat)profile, pixels));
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
        assert(fixture_astc(path, "astc", hdr, pixels));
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
    assert(image_advanced_texture_write(path, "astc", IMAGE_TEXTURE_ASTC_HDR_4X4,
        13, 15, 4, pixels));
    assert(!unlink(path));
    assert(!image_advanced_texture_write(path, "astc", IMAGE_TEXTURE_ASTC_HDR_8X8,
        13, 15, 4, pixels));
    pixels[0] = -1;
    assert(!image_advanced_texture_write(path, "astc", IMAGE_TEXTURE_ASTC_HDR_4X4,
        13, 15, 4, pixels));
    assert(access(path, F_OK) != 0);
    return 0;
}
