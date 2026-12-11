#include "hdr-transfer.h"

#include <float.h>
#include <math.h>
#include <string.h>

/** Returns the shared curve parameter without changing historical decode fallback. */
double image_codec_tone_placement(int mode)
{
    switch (mode) {
    case 1:
        return 0.9;
    case 2:
        return 2.4;
    default:
        return 1.6;
    }
}

/** Places HDR luminance without clipping chroma into the working RGB gamut. */
bool image_codec_tone_map_unbounded_rgb(const double rgb[3], int mode, double output[3])
{
    if (!rgb || !output || mode < 0 || mode > 2 ||
        !isfinite(rgb[0]) || !isfinite(rgb[1]) || !isfinite(rgb[2])) {
        return false;
    }
    double luminance = .2126 * rgb[0] + .7152 * rgb[1] + .0722 * rgb[2];
    if (!isfinite(luminance)) {
        return false;
    }
    const double placement = image_codec_tone_placement(mode);
    const double ratio = placement / (1 + placement * fmax(0, luminance));
    for (unsigned channel = 0; channel < 3; channel++) {
        output[channel] = rgb[channel] * ratio;
        if (!isfinite(output[channel]) || fabs(output[channel]) > FLT_MAX) {
            return false;
        }
    }
    return true;
}

/** Applies the reference curve in a linear RGB space with normalized luminance weights. */
bool image_codec_tone_map_weighted_rgb(const double rgb[3], const double weights[3],
                                       int mode, double output[3])
{
    if (!rgb || !weights || !output || mode < 0 || mode > 2) {
        return false;
    }
    double luminance = weights[0] * rgb[0] + weights[1] * rgb[1] + weights[2] * rgb[2];
    if (!isfinite(luminance)) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        if (!isfinite(rgb[channel])) {
            return false;
        }
    }
    luminance = fmax(0, luminance);
    const double placement = image_codec_tone_placement(mode);
    const double ratio = placement / (1 + placement * luminance);
    const double mapped = luminance * ratio;
    double chroma[3];
    double scale = 1;
    for (unsigned channel = 0; channel < 3; channel++) {
        chroma[channel] = rgb[channel] * ratio - mapped;
        if (chroma[channel] > 0 && chroma[channel] > 1 - mapped) {
            scale = fmin(scale, (1 - mapped) / chroma[channel]);
        } else if (chroma[channel] < 0 && chroma[channel] < -mapped) {
            scale = fmin(scale, -mapped / chroma[channel]);
        }
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        output[channel] = fmin(1, fmax(0, mapped + scale * chroma[channel]));
    }
    return true;
}

/** Selects the established CICP luminance weights without changing preview behavior. */
bool image_codec_tone_map_rgb(const double rgb[3], int primaries, int mode, double output[3])
{
    static const double srgb[] = {.2126, .7152, .0722};
    static const double rec2020[] = {.26270021, .67799807, .05930172};
    static const double p3[] = {.22897456, .69173852, .07928691};
    switch (primaries) {
    case 1:
        return image_codec_tone_map_weighted_rgb(rgb, srgb, mode, output);
    case 9:
        return image_codec_tone_map_weighted_rgb(rgb, rec2020, mode, output);
    case 12:
        return image_codec_tone_map_weighted_rgb(rgb, p3, mode, output);
    default:
        return false;
    }
}

/** Maps canonical linear sRGB in the destination gamut and returns working RGB. */
bool image_codec_tone_map_working_rgb(const double rgb[3], int primaries, int mode,
                                     double output[3])
{
    if (primaries == 1) {
        return image_codec_tone_map_rgb(rgb, primaries, mode, output);
    }
    double target[3];
    double mapped[3];
    return image_codec_hdr_convert_primaries(rgb, 1, primaries, target) &&
        image_codec_tone_map_rgb(target, primaries, mode, mapped) &&
        image_codec_hdr_convert_primaries(mapped, primaries, 1, output);
}

/** Decodes a normalized SDR transfer value without changing its RGB primaries. */
double image_codec_sdr_transfer_decode(double value, int transfer)
{
    switch (transfer) {
    case 0: // Untagged samples already converted to working linear light.
    case 8:
        return value;
    case 13:
        return value <= .04045 ? value / 12.92 : pow((value + .055) / 1.055, 2.4);
    case 1:
    case 6:
    case 14:
    case 15: {
        double alpha = transfer == 15 ? 1.0993 : 1.099;
        double beta = transfer == 15 ? .0181 : .018;
        return value < 4.5 * beta ? value / 4.5 : pow((value + alpha - 1) / alpha, 1 / .45);
    }
    default:
        return NAN;
    }
}

/** Encodes absolute luminance using SMPTE ST 2084. */
double image_codec_hdr_pq_encode(double nits)
{
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32;
    const double c1 = 3424.0 / 4096, c2 = 2413.0 / 128, c3 = 2392.0 / 128;
    double p = pow(nits / IMAGE_PQ_PEAK_NITS, m1);
    return pow((c1 + c2 * p) / (1 + c3 * p), m2);
}

/** Converts a normalized PQ transfer value into linear light. */
double image_codec_pq_to_linear(double v)
{
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32, c1 = 3424.0 / 4096, c2 = 2413.0 / 128,
                 c3 = 2392.0 / 128;
    double p = pow((v < 0 ? 0 : v > 1 ? 1 : v), 1 / m2);
    return pow(fmax(p - c1, 0) / (c2 - c3 * p), 1 / m1) * IMAGE_PQ_PEAK_NITS;
}

/** Converts an HLG transfer value into linear light. */
double image_codec_hlg_to_linear(double v)
{
    return v <= 0.5 ? v * v / 3 : (exp((v - 0.55991073) / 0.17883277) + 0.28466892) / 12;
}

/** Encodes a scene-linear channel using the BT.2100 HLG OETF. */
static double hlg_encode(double value)
{
    return value <= 1.0 / 12 ? sqrt(3 * value) :
        .17883277 * log(12 * value - .28466892) + .55991073;
}

/** Computes Rec.2020 luminance in the same units as the supplied channels. */
static double luminance(const double values[3])
{
    return .2627 * values[0] + .6780 * values[1] + .0593 * values[2];
}

/** Inverts the reference-display OOTF and applies the shared HLG OETF. */
bool image_codec_hdr_hlg_encode_rec2020(const double rgb[3], double codes[3])
{
    const double peak_nits = IMAGE_HLG_PEAK_NITS;
    const double white_nits = IMAGE_WORKING_WHITE_NITS;
    const double gamma = 1.2;
    const double tolerance = 0.000001;
    if (!rgb || !codes) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        if (!isfinite(rgb[channel]) || rgb[channel] < 0 ||
            rgb[channel] > peak_nits / white_nits + tolerance) {
            return false;
        }
    }
    double light = luminance(rgb) * white_nits / peak_nits;
    double factor = light > 0 ? pow(light, 1 / gamma - 1) * white_nits / peak_nits : 0;
    double result[3];
    for (unsigned channel = 0; channel < 3; channel++) {
        double scene = rgb[channel] * factor;
        if (!isfinite(scene) || scene > 1 + tolerance) {
            return false;
        }
        result[channel] = fmin(1, hlg_encode(fmin(1, scene)));
    }
    memcpy(codes, result, sizeof(result));
    return true;
}

/** Computes the reference-display HLG OOTF in the declared RGB primaries. */
double image_codec_hlg_display_scale(const double scene[3], int primaries)
{
    double light;
    if (primaries == 1) {
        light = .2126 * scene[0] + .7152 * scene[1] + .0722 * scene[2];
    } else if (primaries == 12) {
        light = .22897456 * scene[0] + .69173852 * scene[1] + .07928691 * scene[2];
    } else {
        light = luminance(scene);
    }
    return pow(fmax(0, light), .2) * IMAGE_HLG_PEAK_NITS / IMAGE_WORKING_WHITE_NITS;
}

/** Resolves the BT.2100 peak-derived gamma or an explicit supported override. */
bool image_codec_hlg_resolve_gamma(double peak_nits, double requested, double *gamma)
{
    if (!gamma || !isfinite(peak_nits) || peak_nits < 100 || peak_nits > 10000 ||
        !isfinite(requested)) {
        return false;
    }
    double result = requested == 0 ? 1.2 * pow(1.111, log2(peak_nits / 1000)) : requested;
    if (result < 1 || result > 2) {
        return false;
    }
    *gamma = result;
    return true;
}

/** Evaluates an explicit HLG reference-display OOTF in the working white units. */
bool image_codec_hlg_display_scale_configured(const double scene[3], int primaries,
                                               double peak_nits, double gamma, double *scale)
{
    if (!scene || !scale || !image_codec_hlg_resolve_gamma(peak_nits, gamma, &gamma) ||
        (primaries != 1 && primaries != 9 && primaries != 12)) {
        return false;
    }
    for (int channel = 0; channel < 3; channel++) {
        if (!isfinite(scene[channel]) || scene[channel] < 0 || scene[channel] > 1.000001) {
            return false;
        }
    }
    double light;
    if (primaries == 1) {
        light = .2126 * scene[0] + .7152 * scene[1] + .0722 * scene[2];
    } else if (primaries == 12) {
        light = .22897456 * scene[0] + .69173852 * scene[1] + .07928691 * scene[2];
    } else {
        light = luminance(scene);
    }
    *scale = (gamma == 1 ? 1 : pow(light, gamma - 1)) * peak_nits / IMAGE_WORKING_WHITE_NITS;
    return true;
}

/** Applies the BT.2100 peak-dependent system gamma used by JPEG XL. */
bool image_codec_hlg_display_scale_for_peak(const double scene[3], int primaries,
                                             double peak_nits, double *scale)
{
    return image_codec_hlg_display_scale_configured(scene, primaries, peak_nits, 0, scale);
}

/** Selects a D65 RGB/XYZ matrix pair for a supported CICP primary set. */
static int primary_index(int primaries)
{
    switch (primaries) {
    case 1:
        return 0;
    case 9:
        return 1;
    case 12:
        return 2;
    default:
        return -1;
    }
}

/** Converts normalized linear RGB through D65 XYZ without clipping extended gamut. */
bool image_codec_hdr_convert_primaries(const double rgb[3], int source, int target,
                                       double output[3])
{
    static const double to_xyz[][3][3] = {
        {{.41239080, .35758434, .18048079}, {.21263901, .71516868, .07219232},
         {.01933082, .11919478, .95053215}},
        {{.63695805, .14461690, .16888098}, {.26270021, .67799807, .05930172},
         {0, .02807269, 1.06098506}},
        {{.48657095, .26566769, .19821729}, {.22897456, .69173852, .07928691},
         {0, .04511338, 1.04394437}}
    };
    static const double from_xyz[][3][3] = {
        {{3.24096994, -1.53738318, -.49861076}, {-.96924364, 1.87596750, .04155506},
         {.05563008, -.20397696, 1.05697151}},
        {{1.71665119, -.35567078, -.25336628}, {-.66668435, 1.61648124, .01576855},
         {.01763986, -.04277061, .94210312}},
        {{2.49349691, -.93138362, -.40271078}, {-.82948897, 1.76266406, .02362469},
         {.03584583, -.07617239, .95688452}}
    };
    int input_index = primary_index(source);
    int output_index = primary_index(target);
    if (!rgb || !output || input_index < 0 || output_index < 0) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        if (!isfinite(rgb[channel])) {
            return false;
        }
    }
    if (source == target) {
        memmove(output, rgb, 3 * sizeof(double));
        return true;
    }
    double xyz[3] = {0};
    double result[3] = {0};
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned channel = 0; channel < 3; channel++) {
            xyz[row] += to_xyz[input_index][row][channel] * rgb[channel];
        }
    }
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned channel = 0; channel < 3; channel++) {
            result[row] += from_xyz[output_index][row][channel] * xyz[channel];
        }
        if (!isfinite(result[row])) {
            return false;
        }
    }
    memcpy(output, result, sizeof(result));
    return true;
}

/** Desaturates toward equal-energy RGB and scales excessive peaks uniformly. */
static void compress_gamut(double values[3], double peak_nits)
{
    double neutral = fmax(0, luminance(values));
    double minimum = fmin(values[0], fmin(values[1], values[2]));
    if (minimum < 0) {
        double saturation = neutral > 0 ? neutral / (neutral - minimum) : 0;
        for (int channel = 0; channel < 3; channel++) {
            values[channel] = neutral + saturation * (values[channel] - neutral);
        }
    }
    double maximum = fmax(values[0], fmax(values[1], values[2]));
    double scale = maximum > peak_nits ? peak_nits / maximum : 1;
    for (int channel = 0; channel < 3; channel++) {
        values[channel] = fmax(0, values[channel] * scale);
    }
}

/** Converts reference-white samples with an explicit gamut and highlight policy. */
bool image_codec_hdr_codes_policy(const float rgb[3], int transfer, double white_nits,
                                  double peak_nits, const char *policy, double codes[3])
{
    if (!rgb || !codes || !policy || (transfer != 16 && transfer != 18) ||
        !isfinite(white_nits) || !isfinite(peak_nits) || white_nits <= 0 ||
        peak_nits < white_nits || peak_nits > 10000 || (transfer == 18 && peak_nits > 1000) ||
        (strcmp(policy, "reject") && strcmp(policy, "clip") && strcmp(policy, "compress"))) {
        return false;
    }
    bool reject = !strcmp(policy, "reject");
    bool compress = !strcmp(policy, "compress");
    double values[3] = {
        .627404 * rgb[0] + .329283 * rgb[1] + .043313 * rgb[2],
        .069097 * rgb[0] + .919540 * rgb[1] + .011363 * rgb[2],
        .016391 * rgb[0] + .088013 * rgb[1] + .895596 * rgb[2]
    };
    for (int channel = 0; channel < 3; channel++) {
        values[channel] *= white_nits;
        if (!isfinite(values[channel]) || (reject &&
            (values[channel] < -.001 * white_nits ||
             values[channel] > peak_nits + .00001 * peak_nits))) {
            return false;
        }
    }
    if (compress) {
        compress_gamut(values, peak_nits);
    }
    for (int channel = 0; channel < 3; channel++) {
        values[channel] = fmin(peak_nits, fmax(0, values[channel]));
    }
    if (transfer == 18) {
        // The peak is an output cap, not a change to the interoperable HLG reference display.
        double light = luminance(values) / 1000;
        double factor = light > 0 ? pow(light, -1.0 / 6) / 1000 : 0;
        double maximum = fmax(values[0], fmax(values[1], values[2])) * factor;
        if (reject && maximum > 1.000001) {
            return false;
        }
        if (compress && maximum > 1) {
            factor /= maximum;
        }
        for (int channel = 0; channel < 3; channel++) {
            codes[channel] = fmin(1, hlg_encode(fmin(1, values[channel] * factor)));
        }
    } else {
        for (int channel = 0; channel < 3; channel++) {
            codes[channel] = image_codec_hdr_pq_encode(values[channel]);
        }
    }
    return true;
}

/** Preserves the strict, legacy reference-display conversion contract. */
bool image_codec_hdr_codes(const float rgb[3], int transfer, double white_nits,
                           double peak_nits, double codes[3])
{
    return (transfer != 18 || peak_nits == 1000) &&
        image_codec_hdr_codes_policy(rgb, transfer, white_nits, peak_nits, "reject", codes);
}

/** Measures the actual output codes using the CTA maxRGB light-level definition. */
bool image_hdr_light_add(ImageHdrLightMeasurement *measurement, const double codes[3],
                         int transfer)
{
    if (!measurement || !codes || (transfer != 16 && transfer != 18) ||
        measurement->pixels >= 33554432u) {
        return false;
    }
    double light[3];
    for (unsigned c = 0; c < 3; c++) {
        if (!isfinite(codes[c]) || codes[c] < 0 || codes[c] > 1) {
            return false;
        }
        light[c] = transfer == 16 ? image_codec_pq_to_linear(codes[c]) :
            image_codec_hlg_to_linear(codes[c]);
    }
    double value = fmax(light[0], fmax(light[1], light[2]));
    if (transfer == 18) {
        value *= image_codec_hlg_display_scale(light, 9) * IMAGE_WORKING_WHITE_NITS;
    }
    value = fmin(transfer == 16 ? 10000 : 1000, value);
    if (!isfinite(value) || value < 0) {
        return false;
    }
    measurement->maximum_nits = fmax(measurement->maximum_nits, value);
    measurement->sum_nits += value;
    measurement->pixels++;
    return true;
}

/** Measures the final quantized RGB codes without using alpha as a color channel. */
bool image_hdr_light_measure_rgba16(const uint8_t *pixels, size_t count, int depth,
    int transfer, int *cll, int *fall)
{
    if (!pixels || !count || count > 33554432u ||
        (depth != 10 && depth != 12 && depth != 16) ||
        (transfer != 16 && transfer != 18) || !cll || !fall) {
        return false;
    }
    ImageHdrLightMeasurement measurement = {0};
    unsigned maximum = (1u << depth) - 1;
    for (size_t i = 0; i < count; i++) {
        double codes[3];
        const uint8_t *pixel = pixels + i * 8;
        for (unsigned channel = 0; channel < 3; channel++) {
            unsigned value = ((unsigned)pixel[channel * 2] << 8) | pixel[channel * 2 + 1];
            codes[channel] = (((uint64_t)value * maximum + 32767) / 65535) / (double)maximum;
        }
        if (!image_hdr_light_add(&measurement, codes, transfer)) {
            return false;
        }
    }
    return image_hdr_light_finish(&measurement, cll, fall);
}

/** Rounds upward to avoid understating the measured content-light levels. */
bool image_hdr_light_finish(const ImageHdrLightMeasurement *measurement, int *cll, int *fall)
{
    if (!measurement || !cll || !fall || !measurement->pixels ||
        !isfinite(measurement->sum_nits) || !isfinite(measurement->maximum_nits) ||
        measurement->sum_nits < 0 || measurement->maximum_nits < 0 ||
        measurement->maximum_nits > 10000 ||
        measurement->sum_nits / measurement->pixels > measurement->maximum_nits + 1e-7) {
        return false;
    }
    *cll = (int)ceil(measurement->maximum_nits);
    *fall = (int)ceil(fmin(measurement->maximum_nits,
        measurement->sum_nits / measurement->pixels));
    return true;
}

/** Computes one ICC curve entry for PQ or reference-display HLG gray. */
uint16_t image_codec_hdr_gray_curve_sample(int transfer, unsigned index)
{
    if (index > 4095 || (transfer != 16 && transfer != 18)) {
        return 0;
    }
    double code = index / 4095.0;
    double relative = transfer == 16 ? image_codec_pq_to_linear(code) / 10000 :
        pow(image_codec_hlg_to_linear(code), 1.2);
    return (uint16_t)lround(fmin(1, fmax(0, relative)) * 65535);
}

/** Reads one unaligned big-endian ICC field. */
static uint32_t read_icc_number(const uint8_t *data, unsigned size)
{
    uint32_t value = 0;
    for (unsigned index = 0; index < size; index++) {
        value = value << 8 | data[index];
    }
    return value;
}

/** Recognizes only the exact gray ICC transfer/luminance contract emitted by the writer. */
int image_codec_hdr_gray_profile(const void *data, size_t size)
{
    const uint8_t *profile = data;
    if (!profile || size < 132 || size > 4U * 1024 * 1024 ||
        read_icc_number(profile, 4) != size || memcmp(profile + 12, "mntrGRAYXYZ ", 12) ||
        memcmp(profile + 36, "acsp", 4)) {
        return 0;
    }
    uint32_t count = read_icc_number(profile + 128, 4);
    if (count > 128 || count > (size - 132) / 12) {
        return 0;
    }
    size_t table_end = 132 + 12 * count;
    const uint8_t *curve = NULL, *luminance = NULL, *white = NULL;
    for (unsigned index = 0; index < count; index++) {
        const uint8_t *entry = profile + 132 + 12 * index;
        uint32_t offset = read_icc_number(entry + 4, 4);
        uint32_t length = read_icc_number(entry + 8, 4);
        if (offset < table_end || offset % 4 || offset > size || length > size - offset ||
            !memcmp(entry, "cicp", 4) || !memcmp(entry, "A2B", 3) ||
            !memcmp(entry, "D2B", 3) || !memcmp(entry, "B2A", 3) || !memcmp(entry, "B2D", 3)) {
            return 0;
        }
        if (!memcmp(entry, "kTRC", 4)) {
            if (curve || length != 12 + 4096 * 2 || memcmp(profile + offset, "curv", 4) ||
                read_icc_number(profile + offset + 8, 4) != 4096) {
                return 0;
            }
            curve = profile + offset + 12;
        } else if (!memcmp(entry, "lumi", 4) || !memcmp(entry, "wtpt", 4)) {
            const uint8_t **field = !memcmp(entry, "lumi", 4) ? &luminance : &white;
            if (*field || length != 20 || memcmp(profile + offset, "XYZ ", 4)) {
                return 0;
            }
            *field = profile + offset + 8;
        }
    }
    if (!curve || !luminance || !white || read_icc_number(white, 4) < 63185 ||
        read_icc_number(white, 4) > 63200 || read_icc_number(white + 4, 4) != 65536 ||
        read_icc_number(white + 8, 4) < 54050 || read_icc_number(white + 8, 4) > 54080) {
        return 0;
    }
    uint32_t peak = read_icc_number(luminance + 4, 4);
    int transfer = peak == 10000U * 65536 ? 16 : peak == 1000U * 65536 ? 18 : 0;
    if (!transfer) {
        return 0;
    }
    for (unsigned index = 0; index < 4096; index++) {
        unsigned value = read_icc_number(curve + 2 * index, 2);
        unsigned expected = image_codec_hdr_gray_curve_sample(transfer, index);
        if (value != expected) {
            return 0;
        }
    }
    return transfer;
}

/** Validates metadata without changing the transfer-defined intensity target. */
bool image_codec_jxl_tone_valid(double target, double minimum, double threshold,
                                bool relative)
{
    return isfinite(target) && target > 0 && isfinite(minimum) && minimum >= 0 &&
        minimum <= target && minimum <= 10000 && isfinite(threshold) && threshold >= 0 &&
        threshold <= (relative ? 1 : fmin(target, 10000));
}

/** Allows bounded rounding of serialized JPEG XL floating-point fields. */
bool image_codec_jxl_tone_matches(double expected, double actual)
{
    if (!isfinite(expected) || !isfinite(actual)) {
        return false;
    }
    if (expected == 0) {
        return actual == 0;
    }
    return actual > 0 && fabs(expected - actual) <= fabs(expected) / 512 + 0.00000006;
}

/** Converts quantized Rec.2020 RGB to the reference display's luminance in nits. */
double image_codec_hdr_code_luminance(const double codes[3], int transfer)
{
    if (!codes || (transfer != 16 && transfer != 18)) {
        return NAN;
    }
    double light[3];
    for (unsigned c = 0; c < 3; c++) {
        if (!isfinite(codes[c]) || codes[c] < 0 || codes[c] > 1) {
            return NAN;
        }
        light[c] = transfer == 16 ? image_codec_pq_to_linear(codes[c]) :
            image_codec_hlg_to_linear(codes[c]);
    }
    return transfer == 16 ? luminance(light) : 1000 * pow(luminance(light), 1.2);
}
