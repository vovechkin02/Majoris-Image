#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Decodes legacy ICNS RGB data and an optional exact-size mask into straight RGBA8. */
bool image_icon_legacy_decode(const uint8_t *data, size_t length, unsigned size,
                              const uint8_t *mask, size_t mask_length, uint8_t *rgba);

/** Decodes a legacy 4- or 8-bit fixed-palette icon with optional straight alpha. */
bool image_icon_indexed_decode(const uint8_t *data, size_t length, unsigned width,
                               unsigned height, unsigned depth, const uint8_t *mask,
                               size_t mask_length, uint8_t *rgba);
/** Encodes exact fixed-palette colors into an explicitly sized packed raster. */
bool image_icon_indexed_encode(const uint8_t *rgba, unsigned width, unsigned height,
                               unsigned depth, uint8_t *data, size_t length);
