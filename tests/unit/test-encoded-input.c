#define _GNU_SOURCE
#include "decode-private.h"
#include "encoded-input.h"

#undef NDEBUG
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>

/** Maximum allocation request made by the production input reader. */
static size_t largest_allocation;
/** Largest permitted allocation, for deterministic exhaustion tests. */
static size_t allocation_limit;
/** Number of live reader allocations tracked by the linker wrappers. */
static unsigned int live_allocations;

/** Calls the actual C allocator. */
void *__real_malloc(size_t size);
/** Resizes an allocation through the actual C allocator. */
void *__real_realloc(void *memory, size_t size);
/** Releases an allocation through the actual C allocator. */
void __real_free(void *memory);

/** Records the input reader's allocation and supports deterministic failure. */
void *
__wrap_malloc(size_t size)
{
    if (size > largest_allocation) {
        largest_allocation = size;
    }
    if (size > allocation_limit) {
        return NULL;
    }
    void *memory = __real_malloc(size);
    if (memory) {
        live_allocations++;
    }
    return memory;
}

/** Records growth, leaving the original allocation available on failure. */
void *
__wrap_realloc(void *memory, size_t size)
{
    assert(memory != NULL && live_allocations == 1);
    if (size > largest_allocation) {
        largest_allocation = size;
    }
    return size <= allocation_limit ? __real_realloc(memory, size) : NULL;
}

/** Counts release of an allocation acquired by the input reader. */
void
__wrap_free(void *memory)
{
    if (memory) {
        assert(live_allocations == 1);
        live_allocations--;
    }
    __real_free(memory);
}

/** Synthetic non-seekable input with short reads and optional terminal error. */
typedef struct Source {
    /** Bytes remaining before EOF or the injected error. */
    size_t remaining;
    /** Number of bytes generated so far. */
    size_t offset;
    /** Whether the stream ends with an I/O error. */
    bool fail;
} Source;

/** Generates deterministic data without allocating a second encoded buffer. */
static ssize_t
read_source(void *data, char *buffer, size_t size)
{
    Source *source = data;
    if (!source->remaining && source->fail) {
        errno = EIO;
        return -1;
    }
    if (size > source->remaining) {
        size = source->remaining;
    }
    if (size > 4093) {
        size = 4093;
    }
    for (size_t index = 0; index < size; index++) {
        buffer[index] = (char)((source->offset + index) % 251);
    }
    source->offset += size;
    source->remaining -= size;
    return (ssize_t)size;
}

/** Verifies exact data, allocation ceilings, error classification and cleanup. */
static void
verify_input(size_t length, bool fail, size_t limit, int expected_status,
    size_t expected_capacity)
{
    Source source = {.remaining = length, .fail = fail};
    cookie_io_functions_t functions = {.read = read_source};
    FILE *stream = fopencookie(&source, "r", functions);
    assert(stream != NULL);
    allocation_limit = limit;
    largest_allocation = 0;
    assert(live_allocations == 0);
    uint8_t *data = NULL;
    size_t size = 0;
    int status = read_encoded_input(stream, &data, &size);
    assert(status == expected_status);
    assert(largest_allocation == expected_capacity);
    if (status == 0) {
        assert(data != NULL && size == length && live_allocations == 1);
        for (size_t index = 0; index < size; index++) {
            assert(data[index] == (uint8_t)(index % 251));
        }
        // Call the wrapper explicitly: the optimizer otherwise assumes free's
        // standard contract and may cache the allocation counter.
        __wrap_free(data);
    } else {
        assert(data == NULL && size == 0);
    }
    assert(live_allocations == 0);
    assert(fclose(stream) == 0);
}

/** Exercises the actual transport reader at both input limits and growth boundaries. */
int
main(void)
{
    const size_t chunk = 64U * 1024U;
    verify_input(0, false, MAX_INPUT_BYTES, 0, chunk);
    verify_input(1, false, MAX_INPUT_BYTES, 0, chunk);
    verify_input(chunk - 1, false, MAX_INPUT_BYTES, 0, chunk);
    verify_input(chunk, false, MAX_INPUT_BYTES, 0, chunk);
    verify_input(chunk + 1, false, MAX_INPUT_BYTES, 0, chunk * 2);
    verify_input(MAX_ENCODED_BYTES, false, MAX_INPUT_BYTES, 0, MAX_ENCODED_BYTES);
    verify_input(MAX_ENCODED_BYTES + 1, false, MAX_INPUT_BYTES, 0, MAX_INPUT_BYTES);
    verify_input(MAX_INPUT_BYTES, false, MAX_INPUT_BYTES, 0, MAX_INPUT_BYTES);
    verify_input(MAX_INPUT_BYTES + 1, false, MAX_INPUT_BYTES, STATUS_LIMIT, MAX_INPUT_BYTES);
    verify_input(chunk, true, MAX_INPUT_BYTES, STATUS_INVALID, chunk);
    verify_input(chunk + 17, true, MAX_INPUT_BYTES, STATUS_INVALID, chunk * 2);
    verify_input(1, false, 0, STATUS_LIMIT, chunk);
    verify_input(chunk + 1, false, chunk, STATUS_LIMIT, chunk * 2);
    puts("PASS bounded encoded input: exact bytes, capacity, errors and allocation cleanup");
    return 0;
}
