#ifndef IMAGE_CODEC_ICC_DECODE_BUDGET_H
#define IMAGE_CODEC_ICC_DECODE_BUDGET_H

#include <stddef.h>

/** Tracks outstanding allocations made by a compressed ICC decoder. */
typedef struct {
    size_t used_bytes;
    size_t limit_bytes;
} ImageIccDecodeBudget;

/** Allocates aligned memory within a shared live-byte budget, or returns NULL. */
void *image_codec_icc_budget_allocate(void *opaque, size_t size);

/** Releases decoder-owned storage and restores its allocation budget. */
void image_codec_icc_budget_free(void *opaque, void *address);

#endif
