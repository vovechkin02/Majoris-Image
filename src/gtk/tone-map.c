#include <math.h>
#include "tone-map.h"

/** Encodes a bounded linear SDR channel using the sRGB transfer function. */
static uint16_t
encode_srgb(double value)
{
    value = fmax(0.0, fmin(value, 1.0));
    double encoded = value <= 0.0031308 ? 12.92 * value : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
    return (uint16_t)lround(encoded * 65535.0);
}

/** Accumulates the visible peak across validated linear RGB rows. */
int
image_tone_map_measure(const float *pixels, size_t stride, uint32_t width,
    uint32_t height, double *visible_peak, ToneMapCancelled cancelled, void *data)
{
    if (!pixels || !visible_peak || !width || !height || stride < (size_t)width * 4 ||
        !isfinite(*visible_peak) || *visible_peak < 1) {
        return 0;
    }
    double peak = *visible_peak;
    for (uint32_t y = 0; y < height; y++) {
        if (cancelled && cancelled(data)) {
            return 0;
        }
        const float *row = pixels + (size_t)y * stride;
        for (uint32_t x = 0; x < width; x++) {
            const float *pixel = row + (size_t)x * 4;
            for (unsigned int c = 0; c < 4; c++) {
                if (!isfinite(pixel[c])) {
                    return 0;
                }
            }
            if (pixel[3] < 0 || pixel[3] > 1) {
                return 0;
            }
            if (pixel[3] > 0) {
                peak = fmax(peak, fmax(pixel[0], fmax(pixel[1], pixel[2])));
            }
        }
    }
    *visible_peak = peak;
    return 1;
}

/** Maps previously validated rows using the single image-wide visible peak. */
int
image_tone_map_apply(const float *pixels, size_t stride, uint32_t width,
    uint32_t height, double peak, double peak_hint, uint16_t *output,
    ToneMapCancelled cancelled, void *data)
{
    if (!pixels || !output || !width || !height || stride < (size_t)width * 4 ||
        !isfinite(peak) || peak < 1 || !isfinite(peak_hint) || peak_hint < 0) {
        return 0;
    }
    // A mastering hint may widen the shoulder but must not dim an image whose
    // actual visible pixels fit in SDR. Reference white is 203 cd/m² for PQ/HLG.
    double knee = 0.75;
    double mapped_peak = fmax(peak, peak_hint);
    double normalizer = mapped_peak > 1 ? -expm1(-(mapped_peak - knee) / (1 - knee)) : 1;
    for (uint32_t y = 0; y < height; y++) {
        if (cancelled && cancelled(data)) {
            return 0;
        }
        const float *row = pixels + (size_t)y * stride;
        for (uint32_t x = 0; x < width; x++) {
            const float *pixel = row + (size_t)x * 4;
            uint16_t *target = output + ((size_t)y * width + x) * 4;
            double maximum = fmax(pixel[0], fmax(pixel[1], pixel[2]));
            double scale = 1;
            if (peak > 1 && maximum > knee) {
                double mapped = knee + (1 - knee) * -expm1(-(maximum - knee) / (1 - knee)) / normalizer;
                scale = fmin(1.0, mapped) / maximum;
            }
            // Bring out-of-gamut colors toward equal-luminance neutral before encoding.
            // In-gamut SDR colors are unchanged; saturated HDR colors avoid channel clipping.
            double rgb[3] = {pixel[0] * scale, pixel[1] * scale, pixel[2] * scale};
            double neutral = fmax(0.0, fmin(1.0, 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]));
            double chroma = 1.0;
            for (unsigned int c = 0; c < 3; c++) {
                double difference = rgb[c] - neutral;
                if (rgb[c] < 0 && difference < 0) {
                    chroma = fmin(chroma, -neutral / difference);
                } else if (rgb[c] > 1 && difference > 0) {
                    chroma = fmin(chroma, (1 - neutral) / difference);
                }
            }
            for (unsigned int c = 0; c < 3; c++) {
                target[c] = encode_srgb(neutral + chroma * (rgb[c] - neutral));
            }
            target[3] = (uint16_t)lround(pixel[3] * 65535.0);
        }
    }
    return 1;
}

/** Convenience path for contiguous linear data; shares both strip operations. */
int
image_tone_map_sdr(const float *pixels, size_t stride, uint32_t width,
    uint32_t height, double peak_hint, uint16_t *output, ToneMapCancelled cancelled, void *data)
{
    double peak = 1.0;
    return image_tone_map_measure(pixels, stride, width, height, &peak, cancelled, data) &&
        image_tone_map_apply(pixels, stride, width, height, peak, peak_hint, output,
            cancelled, data);
}

/** Rejects unknown or SDR destination descriptions rather than guessing from the backend. */
int
image_output_has_hdr(int extended_range, int icc_only, uint32_t reference, uint32_t peak)
{
    return extended_range && !icc_only && reference > 0 && peak > reference;
}
