#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "gain-map.h"
#include "hdr-icc-pair.h"

/** Reads a bounded independent ICC fixture. */
static uint8_t *read_profile(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length >= 132 && length <= 1024 * 1024 && !fseek(file, 0, SEEK_SET));
    uint8_t *bytes = g_try_malloc((size_t)length);
    assert(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length && !fclose(file));
    *size = (size_t)length;
    return bytes;
}

/** Verifies independently supplied ICC white endpoints in native light. */
static void check_pair(const char *path, int transfer)
{
    size_t size;
    uint8_t *bytes = read_profile(path, &size);
    ImageIccPairProfile profile = {0};
    assert(image_icc_pair_init(&profile, bytes, size, transfer));
    assert(!image_icc_pair_init(&profile, bytes, size, transfer));
    const uint16_t white[3] = {UINT16_MAX, UINT16_MAX, UINT16_MAX};
    double decoded[3];
    assert(image_icc_pair_decode(&profile, white, decoded));
    double expected = transfer == 13 ? 1 : transfer == 16 ? 10000.0 / 203 : 1000.0 / 203;
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(decoded[c] - expected) < .02);
    }
    image_icc_pair_clear(&profile);
    assert(!image_icc_pair_init(&profile, bytes, size - 1, transfer));
    assert(!image_icc_pair_init(&profile, bytes, size, transfer == 13 ? 16 : 13));
    // Reject a duplicate tag signature even when both records share the same valid payload.
    memcpy(bytes + 144, bytes + 132, 12);
    assert(!image_icc_pair_init(&profile, bytes, size, transfer));
    g_free(bytes);
}

/** Exercises SDR custom curves and explicitly signaled PQ/HLG profiles. */
int main(int argc, char **argv)
{
    assert(argc == 4);
    check_pair(argv[1], 13);
    check_pair(argv[2], 16);
    check_pair(argv[3], 18);
    puts("Custom ICC SDR/PQ/HLG decoding endpoints: passed");
    return 0;
}
