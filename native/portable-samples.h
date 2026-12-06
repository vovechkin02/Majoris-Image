#pragma once
#include <stdbool.h>
#include <stdint.h>

/** Writes an explicit PGM, PPM or PAM sample grid, preserving exact neutral and alpha tuples. */
bool image_portable_write_samples(const char *path, const char *format, const char *layout,
                                  uint32_t width, uint32_t height, unsigned bands,
                                  unsigned depth, const void *pixels, bool lossless);
