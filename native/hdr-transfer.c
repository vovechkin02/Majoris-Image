#include "hdr-transfer.h"

#include <math.h>
#include <string.h>

/** Encodes absolute luminance using SMPTE ST 2084. */
double image_codec_hdr_pq_encode(double nits)
{
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32;
    const double c1 = 3424.0 / 4096, c2 = 2413.0 / 128, c3 = 2392.0 / 128;
    double p = pow(nits / 10000, m1);
    return pow((c1 + c2 * p) / (1 + c3 * p), m2);
}

/** Converts a normalized PQ transfer value into linear light. */
double image_codec_pq_to_linear(double v)
{
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32, c1 = 3424.0 / 4096, c2 = 2413.0 / 128,
                 c3 = 2392.0 / 128;
    double p = pow((v < 0 ? 0 : v > 1 ? 1 : v), 1 / m2);
    return pow(fmax(p - c1, 0) / (c2 - c3 * p), 1 / m1) * 10000;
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
    const double peak_nits = 1000.0;
    const double white_nits = 203.0;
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
    return pow(fmax(0, light), .2) * 1000.0 / 203.0;
}

/** Evaluates an explicit HLG reference-display OOTF in the working white units. */
bool image_codec_hlg_display_scale_configured(const double scene[3], int primaries,
                                               double peak_nits, double gamma, double *scale)
{
    if (!scene || !scale || !isfinite(peak_nits) || peak_nits < 100 || peak_nits > 10000 ||
        !isfinite(gamma) || gamma < 1 || gamma > 2 ||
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
    *scale = (gamma == 1 ? 1 : pow(light, gamma - 1)) * peak_nits / 203.0;
    return true;
}

/** Applies the BT.2100 peak-dependent system gamma used by JPEG XL. */
bool image_codec_hlg_display_scale_for_peak(const double scene[3], int primaries,
                                             double peak_nits, double *scale)
{
    if (!isfinite(peak_nits) || peak_nits < 100 || peak_nits > 10000) {
        return false;
    }
    double gamma = 1.2 * pow(1.111, log2(peak_nits / 1000));
    return image_codec_hlg_display_scale_configured(scene, primaries, peak_nits, gamma,
                                                     scale);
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
    const double to_xyz[][3][3] = {
        {{.41239080, .35758434, .18048079}, {.21263901, .71516868, .07219232},
         {.01933082, .11919478, .95053215}},
        {{.63695805, .14461690, .16888098}, {.26270021, .67799807, .05930172},
         {0, .02807269, 1.06098506}},
        {{.48657095, .26566769, .19821729}, {.22897456, .69173852, .07928691},
         {0, .04511338, 1.04394437}}
    };
    const double from_xyz[][3][3] = {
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
