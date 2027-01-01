#include "input-memory.h"

#include <string.h>

/** Rejects the first allocation without retaining a backing buffer. */
static void
test_initial_denial(void)
{
    g_assert_cmpint(image_test_input_live_allocations(), ==, 0);
    image_test_input_allow_allocations(0);
    gpointer memory = image_input_resize(NULL, 65536);
    image_test_input_allow_allocations(-1);

    g_assert_null(memory);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 0);
}

/** Failed growth must preserve the original contents and ownership. */
static void
test_growth_denial(void)
{
    image_test_input_allow_allocations(1);
    guint8 *memory = image_input_resize(NULL, 65536);
    g_assert_nonnull(memory);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 1);
    memset(memory, 0x6d, 65536);

    gpointer grown = image_input_resize(memory, 131072);
    image_test_input_allow_allocations(-1);
    g_assert_null(grown);
    g_assert_cmpuint(memory[0], ==, 0x6d);
    g_assert_cmpuint(memory[65535], ==, 0x6d);
    image_input_free(memory);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 0);
}

/** GBytes takes the same allocation and releases it after the last reference. */
static void
test_transfer(void)
{
    guint8 *memory = image_input_resize(NULL, 65536);
    g_assert_nonnull(memory);
    memset(memory, 0x6d, 65536);
    guint8 *grown = image_input_resize(memory, 131072);
    g_assert_nonnull(grown);
    g_assert_cmpuint(grown[65535], ==, 0x6d);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 1);

    GBytes *bytes = image_input_take(grown, 65536);
    gsize size;
    gconstpointer data = g_bytes_get_data(bytes, &size);
    g_assert_true(data == grown);
    g_assert_cmpuint(size, ==, 65536);
    GBytes *reference = g_bytes_ref(bytes);
    g_bytes_unref(bytes);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 1);
    g_bytes_unref(reference);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 0);
}

/** Empty input creates a valid immutable value without a backing allocation. */
static void
test_empty_transfer(void)
{
    GBytes *bytes = image_input_take(NULL, 0);
    g_assert_nonnull(bytes);
    g_assert_cmpuint(g_bytes_get_size(bytes), ==, 0);
    g_bytes_unref(bytes);
    g_assert_cmpint(image_test_input_live_allocations(), ==, 0);
}

/** Registers allocation failure and immutable ownership contracts. */
int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/input-memory/allocation/initial-denial", test_initial_denial);
    g_test_add_func("/input-memory/allocation/growth-denial", test_growth_denial);
    g_test_add_func("/input-memory/ownership/no-copy-transfer", test_transfer);
    g_test_add_func("/input-memory/ownership/empty-transfer", test_empty_transfer);
    return g_test_run();
}
