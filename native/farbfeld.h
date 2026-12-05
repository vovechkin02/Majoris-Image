#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Maximum mapped input geometry, bounded independently of preview and output budgets. */
#define IMAGE_FARBFELD_INPUT_PIXELS 67108863ULL
/** Maximum encoded output geometry within the existing 256 MiB publication budget. */
#define IMAGE_FARBFELD_OUTPUT_PIXELS 33554430ULL

/** Validates the exact 16-byte header and complete mapped RGBA16 payload length. */
bool image_farbfeld_geometry(const uint8_t *header, uint64_t length,
                             uint32_t *width, uint32_t *height);
/** Writes a canonical header for bounded 16-bit output. */
bool image_farbfeld_header(uint8_t header[16], uint32_t width, uint32_t height);
/** Converts one native-endian RGB/RGBA16 row into big-endian RGBA16. */
void image_farbfeld_pack_row(const uint16_t *samples, uint8_t *row, size_t width,
                             unsigned bands);
