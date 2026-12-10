#define _POSIX_C_SOURCE 200809L

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <glib.h>

#include "hdr-presentation.h"

#define WIDTH 1920u
#define HEIGHT 1080u
#define SAMPLES 5u

/** Returns a monotonic elapsed-time sample independent of wall-clock changes. */
static double seconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        return -1;
    }
    return now.tv_sec + now.tv_nsec / 1e9;
}

/** Fills a reproducible mixed SDR/HDR workload with independent alpha and extended colors. */
static void fill_samples(float *pixels, size_t count)
{
    uint32_t state = 42;
    for (size_t i = 0; i < count; i++) {
        for (unsigned channel = 0; channel < 4; channel++) {
            state = state * 1664525u + 1013904223u;
            float value = (float)(state >> 8) / 16777216.f;
            pixels[i * 4 + channel] = channel == 3 ? value :
                (i % 4 == 0 ? value * 8.f - .5f : value);
        }
    }
}

/** Fingerprints every output byte outside the timed conversion. */
static uint64_t fingerprint(const void *pixels, size_t size)
{
    const unsigned char *bytes = pixels;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; i++) {
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    }
    return hash;
}

/** Times the complete conversion and rejects changes between repeated output samples. */
static bool measure(const float *input, float *output, size_t size,
    ImagePresentationEncoding encoding, ImagePresentationTone tone)
{
    uint64_t expected = 0;
    for (unsigned sample = 0; sample < SAMPLES; sample++) {
        double began = seconds();
        if (began < 0 || !image_presentation_convert_with_tone(input, output, size,
            encoding, tone, NULL, NULL)) {
            return false;
        }
        double ended = seconds();
        if (ended < began) {
            return false;
        }
        uint64_t hash = fingerprint(output, size);
        if (sample == 0) {
            expected = hash;
        } else if (hash != expected) {
            return false;
        }
        printf("%d %d %u %.9f %016" PRIx64 "\n", encoding, tone, sample,
            ended - began, hash);
    }
    return true;
}

/** Exercises every color encoding and every target-gamut tone-mapping mode. */
static bool run_benchmarks(void)
{
    const size_t count = (size_t)WIDTH * HEIGHT;
    const size_t size = count * 4 * sizeof(float);
    float *input = g_try_malloc(size);
    float *output = g_try_malloc(size);
    bool success = input && output;
    if (success) {
        fill_samples(input, count);
        for (int encoding = IMAGE_PRESENTATION_PQ;
            success && encoding <= IMAGE_PRESENTATION_HLG_TONE_MAPPED; encoding++) {
            int last_tone = encoding >= IMAGE_PRESENTATION_P3_TONE_MAPPED ?
                IMAGE_TONE_BRIGHT : IMAGE_TONE_AUTOMATIC;
            for (int tone = IMAGE_TONE_AUTOMATIC; success && tone <= last_tone; tone++) {
                success = measure(input, output, size, encoding, tone);
            }
        }
    }
    g_free(input);
    g_free(output);
    return success;
}

/** Runs the standalone presentation workload. */
int main(void)
{
    return run_benchmarks() ? EXIT_SUCCESS : EXIT_FAILURE;
}
