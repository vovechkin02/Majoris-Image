#include "hdr-presentation.h"

#include <math.h>
#include <string.h>

#include "hdr-transfer.h"

#define MAX_PRESENTATION_BYTES (16777216u * 16u)

/** Converts packed straight-alpha reference-white samples to Rec.2100 PQ. */
bool image_hdr_convert_rgba(const void *input, void *output, size_t size,
                            ImageHdrCanceled canceled, void *data)
{
    const unsigned char *source = input;
    unsigned char *target = output;
    if (!source || !target || !size || size > MAX_PRESENTATION_BYTES ||
        size % (4 * sizeof(float))) {
        return false;
    }
    for (size_t offset = 0; offset < size; offset += 4 * sizeof(float)) {
        if (offset % 65536 == 0 && canceled && canceled(data)) {
            return false;
        }
        float pixel[4];
        double codes[3];
        memcpy(pixel, source + offset, sizeof(pixel));
        if (!isfinite(pixel[3]) || pixel[3] < 0 || pixel[3] > 1 ||
            !image_codec_hdr_codes_policy(pixel, 16, 203, 10000, "compress", codes)) {
            return false;
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            pixel[channel] = (float)codes[channel];
        }
        memcpy(target + offset, pixel, sizeof(pixel));
    }
    return !canceled || !canceled(data);
}

/** Checks the compositor's encoding primaries independently of its target display gamut. */
bool image_hdr_matches_bt2020(const int32_t coordinates[8])
{
    static const int32_t expected[] = {708000, 292000, 170000, 797000, 131000, 46000,
                                       312700, 329000};
    if (!coordinates) {
        return false;
    }
    for (size_t index = 0; index < 8; index++) {
        int64_t delta = (int64_t)coordinates[index] - expected[index];
        if (delta < -100 || delta > 100) {
            return false;
        }
    }
    return true;
}
