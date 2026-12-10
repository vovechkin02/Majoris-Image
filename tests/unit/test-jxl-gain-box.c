#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include <brotli/encode.h>

#include "jxl-gain-box.h"

/** Encodes a bounded box size in network byte order. */
static void put_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value >> 24);
    data[1] = (uint8_t)(value >> 16);
    data[2] = (uint8_t)(value >> 8);
    data[3] = (uint8_t)value;
}

/** Checks compressed and plain gain boxes, duplicates, truncation and trailing bytes. */
static void check_boxes(void)
{
    const uint8_t signature[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10};
    uint8_t file[512] = {0};
    uint8_t original[10000];
    memset(original, 0x72, sizeof(original));
    memcpy(file, signature, sizeof(signature));
    memcpy(file + 16, "brobjhgm", 8);
    size_t encoded = sizeof(file) - 32;
    assert(BrotliEncoderCompress(5, 20, BROTLI_MODE_GENERIC, sizeof(original), original,
                                 &encoded, file + 24));
    put_u32(file + 12, (uint32_t)encoded + 12);
    size_t length = 24 + encoded;
    const uint8_t *payload;
    size_t size;
    uint8_t *owned;
    assert(image_codec_jxl_gain_box(file, length, &payload, &size, &owned) == 1);
    assert(owned == payload && size == sizeof(original));
    assert(!memcmp(payload, original, size));
    g_free(owned);
    assert(image_codec_jxl_gain_box(file, length - 1, &payload, &size, &owned) == -1);
    assert(!owned && !payload && !size);
    put_u32(file + 12, (uint32_t)encoded + 13);
    file[length] = 0;
    assert(image_codec_jxl_gain_box(file, length + 1, &payload, &size, &owned) == -1);
    put_u32(file + 12, (uint32_t)encoded + 12);
    put_u32(file + length, 9);
    memcpy(file + length + 4, "jhgmX", 5);
    assert(image_codec_jxl_gain_box(file, length + 9, &payload, &size, &owned) == -1);
    put_u32(file + 12, 9);
    memcpy(file + 16, "jhgmX", 5);
    assert(image_codec_jxl_gain_box(file, 21, &payload, &size, &owned) == 1);
    assert(!owned && size == 1 && payload[0] == 'X');
    assert(image_codec_jxl_gain_box(file, 12, &payload, &size, &owned) == 0);
    put_u32(file + 12, 10);
    memcpy(file + 16, "brobXX", 6);
    assert(image_codec_jxl_gain_box(file, 22, &payload, &size, &owned) == -1);
}

/** Confirms that a compressed stream exceeding the expansion budget is rejected. */
static void check_expansion_limit(void)
{
    const size_t length = 32u * 1024u * 1024u + 1;
    uint8_t *original = g_try_malloc0_n(length, 1);
    assert(original);
    size_t capacity = BrotliEncoderMaxCompressedSize(length);
    uint8_t *file = g_try_malloc(capacity + 24);
    assert(file);
    const uint8_t signature[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10};
    memcpy(file, signature, sizeof(signature));
    memcpy(file + 16, "brobjhgm", 8);
    assert(BrotliEncoderCompress(1, 20, BROTLI_MODE_GENERIC, length, original,
                                 &capacity, file + 24));
    put_u32(file + 12, (uint32_t)capacity + 12);
    const uint8_t *payload;
    size_t size;
    uint8_t *owned;
    assert(image_codec_jxl_gain_box(file, capacity + 24, &payload, &size, &owned) == -1);
    assert(!owned && !payload && !size);
    g_free(file);
    g_free(original);
}

/** Runs standalone gain-box framing and decompression regression checks. */
int main(void)
{
    check_boxes();
    check_expansion_limit();
    puts("JPEG XL gain-box framing and expansion budget: passed");
    return 0;
}
