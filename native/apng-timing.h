#ifndef IMAGE_APNG_TIMING_H
#define IMAGE_APNG_TIMING_H

#include <stdbool.h>
#include <stdint.h>

/** Reads an APNG control timeline without allocating or inflating image pixels. */
bool image_apng_read_timing(const char *path, unsigned expected, uint64_t *durations);

#endif
