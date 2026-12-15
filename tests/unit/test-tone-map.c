#include <assert.h>
#include <math.h>
#include <string.h>
#include "tone-map.h"

/** Simulates a cancelled request without a GTK or GIO dependency. */
static int
cancelled(void *data)
{
    return *(int *)data;
}

/** Verifies strip boundaries preserve the full-image shoulder, precision and alpha. */
static void
verify_strips(void)
{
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
    assert(image_tone_map_sdr(pixels, STRIDE, WIDTH, HEIGHT, 8,
        contiguous, NULL, NULL));
    double peak = 1.0;
    for (unsigned int y = 0; y < HEIGHT; y += 2) {
        unsigned int rows = HEIGHT - y < 2 ? HEIGHT - y : 2;
        assert(image_tone_map_measure(pixels + y * STRIDE, STRIDE, WIDTH, rows,
            &peak, NULL, NULL));
    }
    assert(peak == 6);
    for (unsigned int y = 0; y < HEIGHT; y += 2) {
        unsigned int rows = HEIGHT - y < 2 ? HEIGHT - y : 2;
        assert(image_tone_map_apply(pixels + y * STRIDE, STRIDE, WIDTH, rows,
            peak, 8, strips + y * WIDTH * 4, NULL, NULL));
    }
    assert(memcmp(contiguous, strips, sizeof strips) == 0);
    int stop = 1;
    assert(!image_tone_map_measure(pixels, STRIDE, WIDTH, 2, &peak, cancelled, &stop));
    assert(!image_tone_map_apply(pixels, STRIDE, WIDTH, 2, peak, 8, strips,
        cancelled, &stop));
    pixels[(HEIGHT - 1) * STRIDE + 1] = INFINITY;
    assert(!image_tone_map_measure(pixels + (HEIGHT - 1) * STRIDE, STRIDE, WIDTH, 1,
        &peak, NULL, NULL));
}

/** Exercises the bounded SDR fallback independently of GTK or a monitor. */
int
main(void)
{
    verify_strips();
    float pixels[] = {0.25f, 0.25f, 0.25f, 0.5f, 1, 1, 1, 1, 2, 2, 2, 1, 4, 4, 4, 1};
    uint16_t output[16];
    assert(image_tone_map_sdr(pixels, 16, 4, 1, 4, output, NULL, NULL));
    assert(output[0] < output[4] && output[4] < output[8] && output[8] < output[12]);
    assert(output[3] == 32768 && output[7] == 65535);
    assert(image_tone_map_sdr(pixels, 16, 1, 1, 10, output, NULL, NULL));
    assert(output[0] == 35199 || output[0] == 35200);
    // A wide-gamut red with a negative green must compress toward neutral, not clip independently.
    const float wide[] = {0.9f, -0.1f, 0.5f, 0.25f};
    assert(image_tone_map_sdr(wide, 4, 1, 1, 0, output, NULL, NULL));
    assert(output[0] < 62000 && output[1] == 0 && output[2] > 0 && output[3] == 16384);
    const float sdr[] = {0.25f, 0.5f, 0.75f, 1};
    assert(image_tone_map_sdr(sdr, 4, 1, 1, 10, output, NULL, NULL));
    assert(output[0] == 35199 || output[0] == 35200);
    assert(output[1] == 48192 && output[2] == 57725 && output[3] == 65535);
    int stop = 1;
    assert(!image_tone_map_sdr(sdr, 4, 1, 1, 10, output, cancelled, &stop));
    pixels[0] = NAN;
    assert(!image_tone_map_sdr(pixels, 16, 4, 1, 4, output, NULL, NULL));
    pixels[0] = 0;
    pixels[3] = 2;
    assert(!image_tone_map_sdr(pixels, 16, 4, 1, 4, output, NULL, NULL));
    // Unknown, HDR, and SDR reports may arrive successively on the same surface.
    assert(!image_output_has_hdr(0, 0, 0, 0));
    assert(image_output_has_hdr(1, 0, 203, 1000));
    assert(!image_output_has_hdr(1, 0, 203, 203));
    assert(!image_output_has_hdr(1, 0, 203, 0));
    assert(!image_output_has_hdr(1, 1, 203, 1000));
    assert(!image_output_has_hdr(0, 0, 203, 1000));
    return 0;
}
