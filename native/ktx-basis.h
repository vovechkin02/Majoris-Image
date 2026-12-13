#pragma once
#include <stdbool.h>
#include <stdint.h>

/** Identifies KTX2 Basis containers before the native explicit-format reader. */
bool image_basis_signature(const char *path);
/** Transcodes a selected level/layer/face to straight sRGB RGBA8; release with g_free(). */
uint8_t *image_basis_read(const char *path, unsigned page, uint32_t *width,
                          uint32_t *height, uint32_t *count);
