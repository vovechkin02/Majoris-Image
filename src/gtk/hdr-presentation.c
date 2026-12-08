#include "hdr-presentation.h"

#include <math.h>
#include <string.h>

#include "hdr-transfer.h"

#define MAX_PRESENTATION_BYTES (16777216u * 16u)

/** Maps a linear RGB color into a bounded destination gamut without channel-wise clipping. */
static bool convert_linear(const float pixel[4], int primaries, double ceiling, double result[3])
{
    const double rgb[] = {pixel[0], pixel[1], pixel[2]};
    if (!image_codec_hdr_convert_primaries(rgb, 1, primaries, result)) {
        return false;
    }
    // Most photographic samples already fit the target gamut. Avoid the
    // compression and clamp work without changing any in-range channel.
    if (result[0] > 0 && result[0] <= ceiling && result[1] > 0 &&
        result[1] <= ceiling && result[2] > 0 && result[2] <= ceiling) {
        return true;
    }
    double neutral = primaries == 12 ?
        .22897456 * result[0] + .69173852 * result[1] + .07928691 * result[2] :
        .26270021 * result[0] + .67799807 * result[1] + .05930172 * result[2];
    neutral = fmax(0, neutral);
    double minimum = fmin(result[0], fmin(result[1], result[2]));
    if (minimum < 0) {
        double saturation = neutral > 0 ? neutral / (neutral - minimum) : 0;
        for (unsigned channel = 0; channel < 3; channel++) {
            result[channel] = neutral + saturation * (result[channel] - neutral);
        }
    }
    double maximum = fmax(result[0], fmax(result[1], result[2]));
    double scale = maximum > ceiling ? ceiling / maximum : 1;
    for (unsigned channel = 0; channel < 3; channel++) {
        result[channel] = fmin(ceiling, fmax(0, result[channel] * scale));
    }
    return true;
}

/** Tone maps in the destination gamut, retaining luminance and fitting chroma around neutral. */
static bool tone_map_linear(const float pixel[4], int primaries, ImagePresentationTone tone,
    double result[3])
{
    const double rgb[] = {pixel[0], pixel[1], pixel[2]};
    if (!image_codec_hdr_convert_primaries(rgb, 1, primaries, result)) {
        return false;
    }
    double luminance = primaries == 12 ?
        .22897456 * result[0] + .69173852 * result[1] + .07928691 * result[2] :
        .26270021 * result[0] + .67799807 * result[1] + .05930172 * result[2];
    luminance = fmax(0, luminance);
    double placement = tone == IMAGE_TONE_HIGHLIGHTS ? .9 : tone == IMAGE_TONE_BRIGHT ? 2.4 : 1.6;
    double ratio = placement / (1 + placement * luminance);
    double mapped = luminance * ratio;
    double chroma[3];
    double scale = 1;
    for (unsigned channel = 0; channel < 3; channel++) {
        chroma[channel] = result[channel] * ratio - mapped;
        // A channel already within the mapped bounds cannot reduce scale.
        // Divide only for excursions; the original compression is unchanged.
        if (chroma[channel] > 0 && chroma[channel] > 1 - mapped) {
            scale = fmin(scale, (1 - mapped) / chroma[channel]);
        } else if (chroma[channel] < 0 && chroma[channel] < -mapped) {
            scale = fmin(scale, -mapped / chroma[channel]);
        }
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        result[channel] = fmin(1, fmax(0, mapped + scale * chroma[channel]));
    }
    return true;
}

/** Converts packed straight-alpha reference-white samples to a declared output encoding. */
bool image_presentation_convert_with_tone(const void *input, void *output, size_t size,
    ImagePresentationEncoding encoding, ImagePresentationTone tone,
    ImageHdrCanceled canceled, void *data)
{
    const unsigned char *source = input;
    unsigned char *target = output;
    if (!source || !target || !size || size > MAX_PRESENTATION_BYTES ||
        size % (4 * sizeof(float)) || encoding < IMAGE_PRESENTATION_PQ ||
        encoding > IMAGE_PRESENTATION_HLG_TONE_MAPPED || tone < IMAGE_TONE_AUTOMATIC ||
        tone > IMAGE_TONE_BRIGHT) {
        return false;
    }
    for (size_t offset = 0; offset < size; offset += 4 * sizeof(float)) {
        if (offset % 65536 == 0 && canceled && canceled(data)) {
            return false;
        }
        float pixel[4];
        double codes[3];
        memcpy(pixel, source + offset, sizeof(pixel));
        if (!isfinite(pixel[0]) || !isfinite(pixel[1]) || !isfinite(pixel[2]) ||
            !isfinite(pixel[3]) || pixel[3] < 0 || pixel[3] > 1) {
            return false;
        }
        bool converted;
        switch (encoding) {
        case IMAGE_PRESENTATION_PQ:
        case IMAGE_PRESENTATION_HLG:
            converted = image_codec_hdr_codes_policy(pixel,
                encoding == IMAGE_PRESENTATION_PQ ? 16 : 18, 203,
                encoding == IMAGE_PRESENTATION_PQ ? 10000 : 1000, "compress", codes);
            break;
        case IMAGE_PRESENTATION_HLG_SDR: {
            double bounded[3];
            converted = convert_linear(pixel, 9, 1, bounded) &&
                image_codec_hdr_hlg_encode_rec2020(bounded, codes);
            break;
        }
        case IMAGE_PRESENTATION_P3_TONE_MAPPED:
        case IMAGE_PRESENTATION_BT2020_TONE_MAPPED:
            converted = tone_map_linear(pixel,
                encoding == IMAGE_PRESENTATION_P3_TONE_MAPPED ? 12 : 9, tone, codes);
            break;
        case IMAGE_PRESENTATION_HLG_TONE_MAPPED: {
            double bounded[3];
            converted = tone_map_linear(pixel, 9, tone, bounded) &&
                image_codec_hdr_hlg_encode_rec2020(bounded, codes);
            break;
        }
        default:
            converted = convert_linear(pixel, encoding == IMAGE_PRESENTATION_P3 ? 12 : 9,
                encoding == IMAGE_PRESENTATION_LINEAR ? 10000.0 / 203 : 1, codes);
            break;
        }
        if (!converted) {
            return false;
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            pixel[channel] = (float)codes[channel];
        }
        memcpy(target + offset, pixel, sizeof(pixel));
    }
    return !canceled || !canceled(data);
}

/** Uses the default luminance placement for the existing conversion entry point. */
bool image_presentation_convert_rgba(const void *input, void *output, size_t size,
    ImagePresentationEncoding encoding, ImageHdrCanceled canceled, void *data)
{
    return image_presentation_convert_with_tone(input, output, size, encoding,
        IMAGE_TONE_AUTOMATIC, canceled, data);
}

/** Retains the original PQ conversion contract for existing callers. */
bool image_hdr_convert_rgba(const void *input, void *output, size_t size,
                            ImageHdrCanceled canceled, void *data)
{
    return image_presentation_convert_rgba(input, output, size, IMAGE_PRESENTATION_PQ,
        canceled, data);
}

/** Compares encoding chromaticities within the supported rounding tolerance. */
static bool matches_coordinates(const int32_t coordinates[8], const int32_t expected[8])
{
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

/** Checks the compositor's BT.2020 encoding independently of its target gamut. */
bool image_hdr_matches_bt2020(const int32_t coordinates[8])
{
    static const int32_t expected[] = {708000, 292000, 170000, 797000, 131000, 46000,
                                       312700, 329000};
    return matches_coordinates(coordinates, expected);
}

/** Checks the compositor's Display P3 encoding independently of its target gamut. */
bool image_hdr_matches_p3(const int32_t coordinates[8])
{
    static const int32_t expected[] = {680000, 320000, 265000, 690000, 150000, 60000,
                                       312700, 329000};
    return matches_coordinates(coordinates, expected);
}

/** Negotiates only completed, consistent, supported parametric color descriptions. */
int image_presentation_classify(const ImageOutputDescription *description)
{
    if (!description || !description->parametric || description->icc ||
        !description->primaries_valid || !description->transfer_supported || !description->transfer) {
        return 0;
    }
    bool valid_luminance = description->has_luminance && description->reference > 0 &&
        description->maximum >= description->reference && (uint64_t)description->reference * 10000 >
        description->minimum_1e4 && (uint64_t)description->maximum * 10000 >
        description->minimum_1e4;
    if (description->has_luminance && !valid_luminance) {
        return 0;
    }
    if (description->primaries == 9) {
        if (description->transfer == 16) {
            // PQ's absolute transfer is fixed. The compositor handles target-volume mapping.
            return !description->has_luminance ||
                (description->reference == 203 && description->maximum == 10000) ? 2 : 0;
        }
        if (description->transfer == 18) {
            // GTK's CICP color state cannot express a custom HLG reference display.
            return !description->has_luminance ||
                (description->reference == 203 && description->maximum == 1000) ? 4 : 0;
        }
        if (description->transfer == 8) {
            // A reference-relative extended-linear encoding needs actual advertised headroom.
            // Do not mistake a linear SDR preference for HDR, or retag arbitrary luminances.
            if (valid_luminance && description->maximum == description->reference &&
                description->target_maximum > description->reference) {
                return 3;
            }
            if (valid_luminance && (description->maximum > description->reference ||
                description->target_maximum > description->reference)) {
                return 0;
            }
            return 6;
        }
        if (description->transfer == 1 || description->transfer == 4 ||
            description->transfer == 13) {
            return 6;
        }
    }
    if (description->primaries == 12 && (description->transfer == 1 ||
        description->transfer == 4 || description->transfer == 8 ||
        description->transfer == 13)) {
        return 5;
    }
    return 1;
}
