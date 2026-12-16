#include "decode-private.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>

/** Measures monotonic elapsed time independently of wall-clock adjustments. */
static double
elapsed_ms(const struct timespec *start, const struct timespec *end)
{
    return (end->tv_sec - start->tv_sec) * 1000.0 +
        (end->tv_nsec - start->tv_nsec) / 1000000.0;
}

/** Benchmarks one large orientation in a fresh process, excluding setup and checksum. */
int
main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "Usage: %s depth(8|16|32) orientation(2|3|4)\n", argv[0]);
        return 1;
    }
    char *end = NULL;
    unsigned long depth = strtoul(argv[1], &end, 10);
    if (*end || (depth != 8 && depth != 16 && depth != 32)) {
        return 1;
    }
    unsigned long orientation = strtoul(argv[2], &end, 10);
    if (*end || orientation < 2 || orientation > 4) {
        return 1;
    }
    Image image = {.width = 4095, .height = 4093, .storage_depth = (uint32_t)depth};
    size_t size = (size_t)image.width * image.height * depth / 8 * 4;
    image.pixels = malloc(size);
    if (!image.pixels) {
        return 1;
    }
    // Deterministic pseudorandom bytes exercise full, touched pixel storage.
    uint32_t state = UINT32_C(0x4d414a4f);
    for (size_t index = 0; index < size; index++) {
        state = state * UINT32_C(1664525) + UINT32_C(1013904223);
        image.pixels[index] = (unsigned char)(state >> 24);
    }
    struct timespec start;
    struct timespec finish;
    struct rusage usage;
    if (clock_gettime(CLOCK_MONOTONIC, &start) != 0) {
        free(image.pixels);
        return 1;
    }
    int status = orient_image(&image, (unsigned int)orientation);
    if (clock_gettime(CLOCK_MONOTONIC, &finish) != 0 ||
        getrusage(RUSAGE_SELF, &usage) != 0 || status != 0) {
        free(image.pixels);
        return 1;
    }
    uint64_t checksum = UINT64_C(14695981039346656037);
    for (size_t index = 0; index < size; index++) {
        checksum = (checksum ^ image.pixels[index]) * UINT64_C(1099511628211);
    }
    printf("%lu\t%lu\t%.3f\t%ld\t%016" PRIx64 "\n", depth, orientation,
        elapsed_ms(&start, &finish), usage.ru_maxrss, checksum);
    free(image.pixels);
    return 0;
}
