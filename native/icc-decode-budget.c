#include "icc-decode-budget.h"

#include <glib.h>

/** Stores the charged allocation size while preserving maximum C alignment. */
typedef union {
    max_align_t alignment;
    size_t charged_bytes;
} AllocationHeader;

/** Accounts for allocation overhead as well as requested decoder storage. */
void *image_codec_icc_budget_allocate(void *opaque, size_t size)
{
    ImageIccDecodeBudget *budget = opaque;
    if (!budget || budget->used_bytes > budget->limit_bytes) {
        return NULL;
    }
    size_t remaining = budget->limit_bytes - budget->used_bytes;
    if (remaining < sizeof(AllocationHeader) || size > remaining - sizeof(AllocationHeader)) {
        return NULL;
    }
    size_t charged = sizeof(AllocationHeader) + size;
    AllocationHeader *header = g_try_malloc(charged);
    if (!header) {
        return NULL;
    }
    header->charged_bytes = charged;
    budget->used_bytes += charged;
    return header + 1;
}

/** Frees an allocation originating from this budget, including zero-size requests. */
void image_codec_icc_budget_free(void *opaque, void *address)
{
    if (!address) {
        return;
    }
    ImageIccDecodeBudget *budget = opaque;
    AllocationHeader *header = (AllocationHeader *)address - 1;
    budget->used_bytes -= header->charged_bytes;
    g_free(header);
}
