#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/** Generates ASTC decoder fixture payloads using the external codec library. */
bool fixture_astc_encode(uint32_t width, uint32_t height, unsigned block_x,
    unsigned block_y, const float *pixels, uint8_t *blocks, size_t size, unsigned profile);
#ifdef __cplusplus
}
#endif
