#undef NDEBUG
#include "icc-decode-budget.h"

#include <assert.h>
#include <stdint.h>

/** Exercises shared budget exhaustion, restoration, alignment, and overflow handling. */
int main(void)
{
    ImageIccDecodeBudget budget = {0, 1024};
    void *first = image_codec_icc_budget_allocate(&budget, 512);
    assert(first && (uintptr_t)first % _Alignof(max_align_t) == 0);
    assert(budget.used_bytes >= 512);
    assert(!image_codec_icc_budget_allocate(&budget, 512));
    assert(!image_codec_icc_budget_allocate(&budget, SIZE_MAX));
    void *second = image_codec_icc_budget_allocate(&budget, 64);
    assert(second);
    image_codec_icc_budget_free(&budget, first);
    first = image_codec_icc_budget_allocate(&budget, 512);
    assert(first);
    image_codec_icc_budget_free(&budget, second);
    image_codec_icc_budget_free(&budget, first);
    assert(budget.used_bytes == 0);
    void *empty = image_codec_icc_budget_allocate(&budget, 0);
    assert(empty);
    image_codec_icc_budget_free(&budget, empty);
    image_codec_icc_budget_free(&budget, NULL);
    assert(budget.used_bytes == 0);
    return 0;
}
