#ifndef IMAGE_CORE_INPUT_MEMORY_H
#define IMAGE_CORE_INPUT_MEMORY_H

#include <glib.h>

/** Fallibly resizes a nonempty encoded-input allocation, preserving it on failure. */
gpointer image_input_resize(gpointer memory, gsize size);

/** Releases an encoded-input allocation before or after immutable ownership transfer. */
void image_input_free(gpointer memory);

/** Transfers the allocation to immutable bytes without copying. */
GBytes *image_input_take(gpointer memory, gsize size);

#ifdef IMAGEVIEW_TEST
/** Denies allocation after the specified number of attempts; negative disables denial. */
void image_test_input_allow_allocations(gint attempts);

/** Counts live library-acquired encoded backing allocations, including immutable bytes. */
gint image_test_input_live_allocations(void);
#endif

#endif
