#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "tone-map.h"

/** Provides monotonic milliseconds for a measured pass. */
static double
milliseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
        exit(EXIT_FAILURE);
    }
    return now.tv_sec * 1000.0 + now.tv_nsec / 1000000.0;
}

/** Generates repeatable SDR, HDR and wide-gamut workloads without fixture files. */
static void
fill_pixels(float *pixels, size_t count, unsigned int workload)
{
    for (size_t i = 0; i < count; i++) {
        float value = (float)(i % 1024) / 1023.0f;
        pixels[i * 4] = workload == 0 ? value : value * 8.0f;
        pixels[i * 4 + 1] = workload == 2 ? value * 2.0f - 0.5f : value * 0.8f;
        pixels[i * 4 + 2] = workload == 2 ? 1.5f - value : value * 0.25f;
        pixels[i * 4 + 3] = i % 17 == 0 ? 0.0f : i % 3 == 0 ? 0.5f : 1.0f;
    }
}

/** Checksums numeric samples in a defined little-endian order. */
static uint64_t
checksum(const uint16_t *output, size_t count)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < count; i++) {
        hash = (hash ^ (output[i] & 255)) * UINT64_C(1099511628211);
        hash = (hash ^ (output[i] >> 8)) * UINT64_C(1099511628211);
    }
    return hash;
}

/** Runs three measured passes per workload; allocation, hashing and I/O are untimed. */
int
main(void)
{
    enum { SIDE = 4096, RUNS = 3 };
    const size_t count = (size_t)SIDE * SIDE;
    float *pixels = malloc(count * 4 * sizeof *pixels);
    uint16_t *output = malloc(count * 4 * sizeof *output);
    if (!pixels || !output) {
        free(pixels);
        free(output);
        return EXIT_FAILURE;
    }
    const char *const names[] = {"sdr", "hdr", "wide"};
    for (unsigned int workload = 0; workload < 3; workload++) {
        fill_pixels(pixels, count, workload);
        // Fault in output pages before measuring the mapping pass.
        if (!image_tone_map_sdr(pixels, SIDE * 4, SIDE, SIDE, 10, output, NULL, NULL)) {
            free(pixels);
            free(output);
            return EXIT_FAILURE;
        }
        for (unsigned int run = 0; run < RUNS; run++) {
            double peak = 1;
            double start = milliseconds();
            int measured = image_tone_map_measure(pixels, SIDE * 4, SIDE, SIDE,
                &peak, NULL, NULL);
            double midpoint = milliseconds();
            int mapped = image_tone_map_apply(pixels, SIDE * 4, SIDE, SIDE,
                peak, 10, output, NULL, NULL);
            double end = milliseconds();
            if (!measured || !mapped) {
                free(pixels);
                free(output);
                return EXIT_FAILURE;
            }
            printf("%s\t%u\t%.3f\t%.3f\t%a\t%016" PRIx64 "\n",
                names[workload], run + 1, midpoint - start, end - midpoint,
                peak, checksum(output, count * 4));
            fflush(stdout);
        }
    }
    free(pixels);
    free(output);
    return EXIT_SUCCESS;
}
