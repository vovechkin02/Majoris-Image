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

/** Verifies both ISO endpoints in native and working spaces, including the signed ratios. */
static void check_pair(const char *path, int transfer)
{
    size_t size;
    uint8_t *bytes = read_profile(path, &size);
    ImageIccPairProfile profile = {0};
    assert(image_icc_pair_init(&profile, bytes, size, transfer));
    assert(!image_icc_pair_init(&profile, bytes, size, transfer));
    const double low[] = {.65, .15, .02}, high[] = {2.6, .1, .4};
    double working_low[3], working_high[3];
    assert(image_codec_hdr_apply_matrix(profile.matrix.rgb, low, working_low));
    assert(image_codec_hdr_apply_matrix(profile.matrix.rgb, high, working_high));
    uint16_t codes[3], map[3];
    double peak;
    assert(image_icc_pair_author(&profile, working_low, working_high, codes, map, &peak));
    assert(fabs(peak - 2.6) < 1e-8);
    double decoded[3], gain[3], reconstructed[3];
    assert(image_icc_pair_decode(&profile, codes, decoded));
    for (unsigned c = 0; c < 3; c++) {
        gain[c] = map[c] / 65535.0;
        assert(fabs(decoded[c] - (transfer == 13 ? low[c] : high[c])) < .001);
    }
    uint8_t metadata[77];
    ImageGainMapMetadata parameters;
    assert(image_codec_gain_map_pack_pair(log2(peak), transfer != 13, metadata));
    assert(image_codec_gain_map_parse(metadata, sizeof(metadata), &parameters));
    double headroom = transfer == 13 ? parameters.alternate_headroom : parameters.base_headroom;
    assert(image_codec_gain_map_apply(&parameters, decoded, gain, headroom, reconstructed));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(reconstructed[c] - high[c]) < .002);
    }
    assert(image_codec_gain_map_apply(&parameters, decoded, gain, 0, reconstructed));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(reconstructed[c] - low[c]) < .002);
    }
    double invalid[3] = {NAN, 0, 0};
    assert(!image_icc_pair_author(&profile, invalid, working_high, codes, map, &peak));
    assert(!image_icc_pair_author(&profile, working_high, working_low, codes, map, &peak));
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
    puts("Custom ICC SDR/PQ/HLG native pair endpoints: passed");
    return 0;
}
