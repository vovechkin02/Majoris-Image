#include "input-memory.h"

#ifdef IMAGEVIEW_TEST
/** Remaining successful allocation attempts before deterministic denial. */
static gint allocation_allowance = -1;
/** Actual backing allocations, not references or logical byte counts. */
static gint live_allocations;

/** Sets allocation denial for serialized integration-test requests only. */
void
image_test_input_allow_allocations(gint attempts)
{
    g_atomic_int_set(&allocation_allowance, attempts);
}

/** Observes allocations that have not yet reached their actual destructor. */
gint
image_test_input_live_allocations(void)
{
    return g_atomic_int_get(&live_allocations);
}
#endif

/** Fallibly grows the caller-owned buffer without losing the old allocation. */
gpointer
image_input_resize(gpointer memory, gsize size)
{
#ifdef IMAGEVIEW_TEST
    gint allowance = g_atomic_int_get(&allocation_allowance);
    if (allowance == 0) {
        return NULL;
    }
    if (allowance > 0) {
        g_atomic_int_add(&allocation_allowance, -1);
    }
    gboolean first = memory == NULL;
#endif
    gpointer resized = g_try_realloc(memory, size);
#ifdef IMAGEVIEW_TEST
    if (resized && first) {
        g_atomic_int_inc(&live_allocations);
    }
#endif
    return resized;
}

/** Frees the allocation and records its actual destruction only in test builds. */
void
image_input_free(gpointer memory)
{
    if (memory) {
        g_free(memory);
#ifdef IMAGEVIEW_TEST
        g_atomic_int_add(&live_allocations, -1);
#endif
    }
}

/** Hands the buffer to GBytes; no encoded-byte copy is performed. */
GBytes *
image_input_take(gpointer memory, gsize size)
{
#ifdef IMAGEVIEW_TEST
    return g_bytes_new_with_free_func(memory, size, image_input_free, memory);
#else
    return g_bytes_new_take(memory, size);
#endif
}
