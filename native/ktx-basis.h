#pragma once
#include <stdbool.h>
#include <stdint.h>

/** Identifies an explicit KTX2 Basis still or collection selector. */
bool image_basis_available(const char *selector);
/** Identifies KTX2 Basis containers before the native explicit-format reader. */
bool image_basis_signature(const char *path);
/** Transcodes a selected level/layer/face to straight sRGB RGBA8; release with g_free(). */
uint8_t *image_basis_read(const char *path, unsigned page, uint32_t *width,
                          uint32_t *height, uint32_t *count);
/** Writes a single sRGB RGBA8 Basis surface. */
bool image_basis_write(const char *path, const char *selector, uint32_t width,
                        uint32_t height, const uint8_t *pixels);
/** Writes a bounded normalized PNG collection into one Basis KTX2 texture. */
bool image_basis_collection_write(const char *source, const char *target, const char *selector);
