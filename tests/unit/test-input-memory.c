#include "input-memory.h"

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

/** Checks denial of both initial and growth allocations without losing the old buffer. */
static void
verify_denial(void)
{
    assert(image_test_input_live_allocations() == 0);
    image_test_input_allow_allocations(0);
    assert(!image_input_resize(NULL, 65536));
    assert(image_test_input_live_allocations() == 0);

    image_test_input_allow_allocations(1);
    unsigned char *memory = image_input_resize(NULL, 65536);
    assert(memory && image_test_input_live_allocations() == 1);
    memset(memory, 0x6d, 65536);
    assert(!image_input_resize(memory, 131072));
    assert(memory[0] == 0x6d && memory[65535] == 0x6d);
    image_input_free(memory);
    assert(image_test_input_live_allocations() == 0);
    image_test_input_allow_allocations(-1);
}

/** Checks exact backing transfer and destruction only after the last reference. */
static void
verify_transfer(void)
{
    unsigned char *memory = image_input_resize(NULL, 65536);
    assert(memory);
    memset(memory, 0x6d, 65536);
    unsigned char *grown = image_input_resize(memory, 131072);
    assert(grown && grown[65535] == 0x6d && image_test_input_live_allocations() == 1);
    GBytes *bytes = image_input_take(grown, 65536);
    gsize size;
    assert(g_bytes_get_data(bytes, &size) == grown && size == 65536);
    GBytes *reference = g_bytes_ref(bytes);
    g_bytes_unref(bytes);
    assert(image_test_input_live_allocations() == 1);
    g_bytes_unref(reference);
    assert(image_test_input_live_allocations() == 0);

    bytes = image_input_take(NULL, 0);
    g_bytes_unref(bytes);
    assert(image_test_input_live_allocations() == 0);
}

/** Runs the actual private host allocation and immutable ownership contract. */
int
main(void)
{
    verify_denial();
    verify_transfer();
    puts("PASS host encoded allocation denial, growth, no-copy transfer and final release");
    return 0;
}
