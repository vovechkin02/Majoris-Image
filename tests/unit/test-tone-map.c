#include "tone-map.h"

#include <glib.h>

#include <float.h>
#include <math.h>
#include <string.h>

/** Simulates a cancelled request without a GTK or GIO dependency. */
static int
cancelled(void *data)
{
    return *(int *)data;
}

/** Verifies strip boundaries preserve the full-image shoulder, precision and alpha. */
static void
test_strips(void)
{
    gboolean success;
    enum { WIDTH = 3, HEIGHT = 5, STRIDE = 16 };
    float pixels[HEIGHT * STRIDE] = {0};
    uint16_t contiguous[WIDTH * HEIGHT * 4];
    uint16_t strips[WIDTH * HEIGHT * 4];
    for (unsigned int y = 0; y < HEIGHT; y++) {
        for (unsigned int x = 0; x < WIDTH; x++) {
            float *pixel = pixels + y * STRIDE + x * 4;
            pixel[0] = 1.0f + (float)x / 2;
            pixel[1] = -0.1f;
            pixel[2] = 0.75f;
            pixel[3] = 0.5f;
        }
    }
    pixels[(HEIGHT - 1) * STRIDE] = 6;
    pixels[0] = 100;
    pixels[3] = 0;
    success = image_tone_map_sdr(pixels, STRIDE, WIDTH, HEIGHT, 8,
        contiguous, NULL, NULL);
    g_assert_true(success);
    double peak = 1.0;
    for (unsigned int y = 0; y < HEIGHT; y += 2) {
        unsigned int rows = HEIGHT - y < 2 ? HEIGHT - y : 2;
        success = image_tone_map_measure(pixels + y * STRIDE, STRIDE, WIDTH, rows,
            &peak, NULL, NULL);
        g_assert_true(success);
    }
    g_assert_cmpfloat(peak, ==, 6);
    for (unsigned int y = 0; y < HEIGHT; y += 2) {
        unsigned int rows = HEIGHT - y < 2 ? HEIGHT - y : 2;
        success = image_tone_map_apply(pixels + y * STRIDE, STRIDE, WIDTH, rows,
            peak, 8, strips + y * WIDTH * 4, NULL, NULL);
        g_assert_true(success);
    }
    g_assert_cmpmem(contiguous, sizeof contiguous, strips, sizeof strips);
    int stop = 1;
    success = image_tone_map_measure(pixels, STRIDE, WIDTH, 2, &peak, cancelled, &stop);
    g_assert_false(success);
    success = image_tone_map_apply(pixels, STRIDE, WIDTH, 2, peak, 8, strips,
        cancelled, &stop);
    g_assert_false(success);
    pixels[(HEIGHT - 1) * STRIDE + 1] = INFINITY;
    success = image_tone_map_measure(pixels + (HEIGHT - 1) * STRIDE, STRIDE, WIDTH, 1,
        &peak, NULL, NULL);
    g_assert_false(success);
}

/** Reference sRGB encoder from the pre-optimization numerical contract. */
static uint16_t
reference_encode(double value)
{
    value = fmax(0.0, fmin(value, 1.0));
    double encoded = value <= 0.0031308 ? 12.92 * value :
        1.055 * pow(value, 1.0 / 2.4) - 0.055;
    return (uint16_t)lround(encoded * 65535.0);
}

/** Keeps the original scalar formula as a test-only oracle for exact output. */
static void
reference_pixel(const float *pixel, double peak, double hint, uint16_t *target)
{
    const double knee = 0.75;
    double mapped_peak = fmax(peak, hint);
    double normalizer = mapped_peak > 1 ? -expm1(-(mapped_peak - knee) / (1 - knee)) : 1;
    double maximum = fmax(pixel[0], fmax(pixel[1], pixel[2]));
    double scale = 1;
    if (peak > 1 && maximum > knee) {
        double mapped = knee + (1 - knee) *
            -expm1(-(maximum - knee) / (1 - knee)) / normalizer;
        scale = fmin(1.0, mapped) / maximum;
    }
    double rgb[3] = {pixel[0] * scale, pixel[1] * scale, pixel[2] * scale};
    double neutral = fmax(0.0, fmin(1.0,
        0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2]));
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
        target[c] = reference_encode(neutral + chroma * (rgb[c] - neutral));
    }
    target[3] = (uint16_t)lround(pixel[3] * 65535.0);
}

/** Advances a fixed unsigned generator, independent of the platform's rand(). */
static uint32_t
next_bits(uint32_t *state)
{
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return *state;
}

/** Compares padded rows against the original peak and per-pixel arithmetic. */
static void
verify_reference_rows(const float *pixels, uint32_t width, uint32_t height,
    size_t stride, double hint, uint16_t *output)
{
    gboolean success;
    double expected_peak = 1;
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            const float *pixel = pixels + (size_t)y * stride + x * 4;
            if (pixel[3] > 0) {
                expected_peak = fmax(expected_peak, fmax(pixel[0], fmax(pixel[1], pixel[2])));
            }
        }
    }
    double peak = 1;
    success = image_tone_map_measure(pixels, stride, width, height, &peak, NULL, NULL);
    g_assert_true(success);
    g_assert_cmpfloat(peak, ==, expected_peak);
    success = image_tone_map_apply(pixels, stride, width, height, peak, hint,
        output, NULL, NULL);
    g_assert_true(success);
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            uint16_t expected[4];
            reference_pixel(pixels + (size_t)y * stride + x * 4, expected_peak, hint, expected);
            g_assert_cmpmem(output + ((size_t)y * width + x) * 4, sizeof expected,
                            expected, sizeof expected);
        }
    }
}

/** Tests finite random bit patterns, ordinary colors, hidden highlights and rounding edges. */
static void
test_exact_output(void)
{
    enum { WIDTH = 257, HEIGHT = 17, STRIDE = WIDTH * 4 + 4 };
    float pixels[HEIGHT * STRIDE];
    uint16_t output[WIDTH * HEIGHT * 4];
    uint32_t state = UINT32_C(0x4d414a4f);
    for (unsigned int mode = 0; mode < 4; mode++) {
        for (unsigned int run = 0; run < 24; run++) {
            for (unsigned int y = 0; y < HEIGHT; y++) {
                for (unsigned int x = 0; x < WIDTH; x++) {
                    float *pixel = pixels + y * STRIDE + x * 4;
                    for (unsigned int c = 0; c < 3; c++) {
                        uint32_t bits = next_bits(&state);
                        float fraction = (float)(bits >> 8) / 16777215.0f;
                        if (mode == 0) {
                            pixel[c] = fraction;
                        } else if (mode == 1) {
                            pixel[c] = fraction * 16.0f - 2.0f;
                        } else if (mode == 2) {
                            if ((bits & UINT32_C(0x7f800000)) == UINT32_C(0x7f800000)) {
                                bits &= ~UINT32_C(0x00800000);
                            }
                            memcpy(&pixel[c], &bits, sizeof bits);
                        } else {
                            // Probe near output code half-steps, including the sRGB toe.
                            double encoded = ((bits % 65535U) + 0.5) / 65535.0;
                            float linear = encoded <= 0.04045 ? encoded / 12.92 :
                                pow((encoded + 0.055) / 1.055, 2.4);
                            pixel[c] = nextafterf(linear, bits & 65536U ? 0.0f : 1.0f);
                        }
                    }
                    pixel[3] = x % 11 == 0 ? -0.0f :
                        (float)(next_bits(&state) >> 8) / 16777215.0f;
                }
                // Nonfinite padding is not a pixel and must not be visited.
                pixels[y * STRIDE + WIDTH * 4] = NAN;
            }
            const double hints[] = {0, 1, 4, DBL_MAX};
            verify_reference_rows(pixels, WIDTH, HEIGHT, STRIDE, hints[run % 4], output);
        }
    }
    const float edges[] = {
        -0.0f, 0, 1, 1,
        FLT_MAX, -FLT_MAX, FLT_TRUE_MIN, 0,
        -FLT_TRUE_MIN, FLT_TRUE_MIN, 0.0031308f, 1,
        0.75f, nextafterf(0.75f, 1), nextafterf(1, 0), 0.5f,
        FLT_MAX, -FLT_MAX, 0, 1,
        nextafterf(1, 2), 1, 0, FLT_TRUE_MIN,
        nextafterf(0.0031308f, 0), 0.0031308f, nextafterf(0.0031308f, 1), 1
    };
    verify_reference_rows(edges, 7, 1, 28, 10, output);
    verify_reference_rows(edges, 4, 1, 28, DBL_MAX, output);
    verify_reference_rows(edges + 24, 1, 1, 4, 0, output);
    // Identical RGB runs must not reuse alpha or cross a padded row boundary.
    const float runs[] = {
        4, -0.5f, 0.5f, 0, 4, -0.5f, 0.5f, 0.25f, 4, -0.5f, 0.5f, 1,
        NAN, NAN, NAN, NAN,
        -0.0f, 0.5f, 1, 1, 0.0f, 0.5f, 1, 0.5f, -0.0f, 0.5f, 1, 0,
        NAN, NAN, NAN, NAN
    };
    verify_reference_rows(runs, 3, 2, 16, 0, output);
    verify_reference_rows(runs, 3, 2, 16, 10, output);
}

/** Requests cancellation after the first row, retaining the original row checkpoint. */
static int
cancel_after_row(void *data)
{
    unsigned int *calls = data;
    return ++*calls > 1;
}

/** Verifies rejected samples, transactional peak and untouched output after cancellation. */
static void
test_validation(void)
{
    gboolean success;
    float pixels[] = {2, 1, 0, 1, 4, 0, 1, 0};
    uint16_t output[8] = {0};
    for (unsigned int c = 0; c < 4; c++) {
        const float invalid[] = {NAN, INFINITY, -INFINITY};
        for (unsigned int i = 0; i < 3; i++) {
            float previous = pixels[4 + c];
            pixels[4 + c] = invalid[i];
            double peak = 1;
            success = image_tone_map_measure(pixels, 4, 1, 2, &peak, NULL, NULL);
            g_assert_false(success);
            g_assert_cmpfloat(peak, ==, 1);
            pixels[4 + c] = previous;
        }
    }
    const float bad_alpha[] = {-FLT_TRUE_MIN, nextafterf(1, 2)};
    for (unsigned int i = 0; i < 2; i++) {
        pixels[7] = bad_alpha[i];
        double peak = 1;
        success = image_tone_map_sdr(pixels, 4, 1, 2, 0, output, NULL, NULL);
        g_assert_false(success);
        success = image_tone_map_measure(pixels, 4, 1, 2, &peak, NULL, NULL);
        g_assert_false(success);
        g_assert_cmpfloat(peak, ==, 1);
    }
    pixels[7] = 0;
    double peak = 1;
    unsigned int calls = 0;
    success = image_tone_map_measure(pixels, 4, 1, 2, &peak, cancel_after_row, &calls);
    g_assert_false(success);
    g_assert_true(calls == 2 && peak == 1);
    success = image_tone_map_measure(pixels, 4, 1, 2, &peak, NULL, NULL);
    g_assert_true(success);
    g_assert_cmpfloat(peak, ==, 2);
    calls = 0;
    memset(output, 0xa5, sizeof output);
    success = image_tone_map_apply(pixels, 4, 1, 2, peak, 0, output, cancel_after_row, &calls);
    g_assert_false(success);
    g_assert_cmpuint(calls, ==, 2);
    for (unsigned int c = 4; c < 8; c++) {
        g_assert_cmpuint(output[c], ==, 0xa5a5);
    }
}

/** Exercises the bounded SDR fallback independently of GTK or a monitor. */
static void
test_sdr_output(void)
{
    gboolean success;
    float pixels[] = {0.25f, 0.25f, 0.25f, 0.5f, 1, 1, 1, 1, 2, 2, 2, 1, 4, 4, 4, 1};
    uint16_t output[16];
    success = image_tone_map_sdr(pixels, 16, 4, 1, 4, output, NULL, NULL);
    g_assert_true(success);
    g_assert_true(output[0] < output[4] && output[4] < output[8] && output[8] < output[12]);
    g_assert_true(output[3] == 32768 && output[7] == 65535);
    success = image_tone_map_sdr(pixels, 16, 1, 1, 10, output, NULL, NULL);
    g_assert_true(success);
    g_assert_true(output[0] == 35199 || output[0] == 35200);
    // A wide-gamut red with a negative green must compress toward neutral, not clip independently.
    const float wide[] = {0.9f, -0.1f, 0.5f, 0.25f};
    success = image_tone_map_sdr(wide, 4, 1, 1, 0, output, NULL, NULL);
    g_assert_true(success);
    g_assert_true(output[0] < 62000 && output[1] == 0 && output[2] > 0 && output[3] == 16384);
    const float sdr[] = {0.25f, 0.5f, 0.75f, 1};
    success = image_tone_map_sdr(sdr, 4, 1, 1, 10, output, NULL, NULL);
    g_assert_true(success);
    g_assert_true(output[0] == 35199 || output[0] == 35200);
    g_assert_true(output[1] == 48192 && output[2] == 57725 && output[3] == 65535);
    int stop = 1;
    success = image_tone_map_sdr(sdr, 4, 1, 1, 10, output, cancelled, &stop);
    g_assert_false(success);
    pixels[0] = NAN;
    success = image_tone_map_sdr(pixels, 16, 4, 1, 4, output, NULL, NULL);
    g_assert_false(success);
    pixels[0] = 0;
    pixels[3] = 2;
    success = image_tone_map_sdr(pixels, 16, 4, 1, 4, output, NULL, NULL);
    g_assert_false(success);
}

/** Only explicit HDR feedback with positive headroom enables HDR output. */
static void
test_hdr_feedback(void)
{
    gboolean success;
    success = image_output_has_hdr(0, 0, 0, 0);
    g_assert_false(success);
    success = image_output_has_hdr(1, 0, 203, 1000);
    g_assert_true(success);
    success = image_output_has_hdr(1, 0, 203, 203);
    g_assert_false(success);
    success = image_output_has_hdr(1, 0, 203, 0);
    g_assert_false(success);
    success = image_output_has_hdr(1, 1, 203, 1000);
    g_assert_false(success);
    success = image_output_has_hdr(0, 0, 203, 1000);
    g_assert_false(success);
}

/** Registers the numerical and output-selection contracts for release builds. */
int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/tone-map/strips/whole-image-peak", test_strips);
    g_test_add_func("/tone-map/output/scalar-reference", test_exact_output);
    g_test_add_func("/tone-map/validation/samples-and-cancellation", test_validation);
    g_test_add_func("/tone-map/output/sdr", test_sdr_output);
    g_test_add_func("/tone-map/output/hdr-feedback", test_hdr_feedback);
    return g_test_run();
}
