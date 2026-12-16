#include "decode-private.h"

// This release-gate test must execute its assertions even with -DNDEBUG.
#undef NDEBUG
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Counts allocation attempts; reset before each measured orientation call. */
static unsigned int allocation_count;
/** Denies allocation only while testing the orientation failure path. */
static bool deny_allocation;

/** Calls the real allocator through the test-only GNU linker wrapper. */
void *__real_malloc(size_t size);

/** Counts allocation attempts and optionally simulates exhaustion. */
void *
__wrap_malloc(size_t size)
{
    allocation_count++;
    if (deny_allocation) {
        return NULL;
    }
    return __real_malloc(size);
}

/** Maps destination coordinates to the original pixel for the EXIF reference. */
static size_t
reference_index(uint32_t x, uint32_t y, uint32_t width, uint32_t height,
    unsigned int orientation)
{
    switch (orientation) {
        case 1:
            return (size_t)y * width + x;
        case 2:
            return (size_t)y * width + width - 1 - x;
        case 3:
            return (size_t)(height - 1 - y) * width + width - 1 - x;
        case 4:
            return (size_t)(height - 1 - y) * width + x;
        case 5:
            return (size_t)x * width + y;
        case 6:
            return (size_t)(height - 1 - x) * width + y;
        case 7:
            return (size_t)(height - 1 - x) * width + width - 1 - y;
        case 8:
            return (size_t)x * width + width - 1 - y;
        default:
            abort();
    }
}

/** Verifies exact tuple bytes, dimensions, metadata and in-place ownership. */
static void
verify_orientation(uint32_t width, uint32_t height, uint32_t depth,
    unsigned int orientation)
{
    size_t tuple = depth / 8 * 4;
    size_t size = (size_t)width * height * tuple;
    unsigned char *source = malloc(size);
    assert(source != NULL);
    uint32_t state = UINT32_C(0x4d414a4f);
    // Opaque sample patterns include arbitrary alpha and float representations.
    for (size_t index = 0; index < size; index++) {
        state = state * UINT32_C(1664525) + UINT32_C(1013904223);
        source[index] = (unsigned char)(state >> 24);
    }
    Image image;
    memset(&image, 0, sizeof image);
    image.width = width;
    image.height = height;
    image.depth = depth == 32 ? 16 : depth;
    image.storage_depth = depth;
    image.format = FORMAT_TIFF;
    image.alpha = 1;
    image.hdr = depth == 32;
    image.primaries = 9;
    image.transfer = 8;
    image.mastering_max = 10000000;
    image.count = 3;
    image.requested = 1;
    image.selected = 1;
    image.duration = 40;
    image.plays = 2;
    image.pixels = malloc(size);
    assert(image.pixels != NULL);
    memcpy(image.pixels, source, size);
    Image before;
    memcpy(&before, &image, sizeof before);
    allocation_count = 0;
    assert(orient_image(&image, orientation) == 0);
    assert(allocation_count == (orientation <= 4 ? 0U : 1U));
    if (orientation <= 4) {
        assert(image.pixels == before.pixels);
    }
    uint32_t expected_width = orientation >= 5 ? height : width;
    uint32_t expected_height = orientation >= 5 ? width : height;
    assert(image.width == expected_width && image.height == expected_height);
    for (uint32_t y = 0; y < expected_height; y++) {
        for (uint32_t x = 0; x < expected_width; x++) {
            size_t index = reference_index(x, y, width, height, orientation);
            assert(memcmp(image.pixels + ((size_t)y * expected_width + x) * tuple,
                source + index * tuple, tuple) == 0);
        }
    }
    // Compare the complete metadata representation, ignoring only changed fields.
    before.pixels = image.pixels;
    before.width = expected_width;
    before.height = expected_height;
    assert(memcmp(&image, &before, sizeof image) == 0);
    free(image.pixels);
    free(source);
}

/** Rejects invalid requests without modifying the owned data or metadata. */
static void
verify_rejection(void)
{
    unsigned char pixels[16] = {1, 2, 3, 4};
    Image image;
    memset(&image, 0, sizeof image);
    image.width = 1;
    image.height = 1;
    image.storage_depth = 32;
    image.pixels = pixels;
    Image before;
    memcpy(&before, &image, sizeof before);
    assert(orient_image(&image, 0) == STATUS_INVALID);
    assert(orient_image(&image, 9) == STATUS_INVALID);
    assert(orient_image(&image, UINT32_MAX) == STATUS_INVALID);
    assert(memcmp(&image, &before, sizeof image) == 0);
    image.storage_depth = 64;
    before.storage_depth = 64;
    for (unsigned int orientation = 2; orientation <= 8; orientation++) {
        assert(orient_image(&image, orientation) == STATUS_INVALID);
        assert(memcmp(&image, &before, sizeof image) == 0);
    }
    image.storage_depth = 32;
    before.storage_depth = 32;
    image.width = 0;
    before.width = 0;
    for (unsigned int orientation = 2; orientation <= 8; orientation++) {
        assert(orient_image(&image, orientation) == STATUS_INVALID);
        assert(memcmp(&image, &before, sizeof image) == 0);
    }
    image.width = 1;
    before.width = 1;
    image.height = 0;
    before.height = 0;
    for (unsigned int orientation = 2; orientation <= 8; orientation++) {
        assert(orient_image(&image, orientation) == STATUS_INVALID);
        assert(memcmp(&image, &before, sizeof image) == 0);
    }
    image.height = 1;
    before.height = 1;
    image.pixels = NULL;
    before.pixels = NULL;
    for (unsigned int orientation = 2; orientation <= 8; orientation++) {
        assert(orient_image(&image, orientation) == STATUS_INVALID);
        assert(memcmp(&image, &before, sizeof image) == 0);
    }
    const unsigned char expected[16] = {1, 2, 3, 4};
    assert(memcmp(pixels, expected, sizeof pixels) == 0);
}

/** Verifies transactional failure for transposition and no allocation for flips. */
static void
verify_allocation_contract(uint32_t depth, unsigned int orientation)
{
    const uint32_t width = 3;
    const uint32_t height = 2;
    size_t tuple = depth / 8 * 4;
    size_t size = (size_t)width * height * tuple;
    unsigned char source[3 * 2 * 4 * sizeof(uint32_t)];
    for (size_t index = 0; index < size; index++) {
        source[index] = (unsigned char)(index + 1);
    }
    Image image;
    memset(&image, 0, sizeof image);
    image.width = width;
    image.height = height;
    image.storage_depth = depth;
    image.pixels = malloc(size);
    assert(image.pixels != NULL);
    memcpy(image.pixels, source, size);
    Image before;
    memcpy(&before, &image, sizeof before);
    allocation_count = 0;
    deny_allocation = true;
    int status = orient_image(&image, orientation);
    deny_allocation = false;
    assert(memcmp(&image, &before, sizeof image) == 0);
    if (orientation <= 4) {
        assert(status == 0);
        assert(allocation_count == 0);
        for (uint32_t y = 0; y < height; y++) {
            for (uint32_t x = 0; x < width; x++) {
                size_t index = reference_index(x, y, width, height, orientation);
                assert(memcmp(image.pixels + ((size_t)y * width + x) * tuple,
                    source + index * tuple, tuple) == 0);
            }
        }
    } else {
        assert(status == STATUS_LIMIT);
        assert(allocation_count == 1);
        assert(memcmp(image.pixels, source, size) == 0);
    }
    free(image.pixels);
}

/** Exercises all orientations, precisions, degenerate dimensions and odd centers. */
int
main(void)
{
    const uint32_t dimensions[][2] = {
        {1, 1}, {1, 2}, {2, 1}, {1, 7}, {7, 1}, {2, 2}, {3, 2}, {2, 3},
        {3, 3}, {4, 5}, {5, 4}, {17, 13}, {64, 63}, {63, 64},
        {8192, 3}, {3, 8192}
    };
    unsigned int cases = 0;
    for (uint32_t depth = 8; depth <= 32; depth *= 2) {
        for (size_t index = 0; index < sizeof dimensions / sizeof dimensions[0]; index++) {
            for (unsigned int orientation = 1; orientation <= 8; orientation++) {
                verify_orientation(dimensions[index][0], dimensions[index][1], depth,
                    orientation);
                cases++;
            }
        }
        for (unsigned int orientation = 1; orientation <= 8; orientation++) {
            verify_allocation_contract(depth, orientation);
        }
    }
    verify_rejection();
    printf("PASS %u exact orientation cases, 24 allocator-denial cases and invalid requests\n",
        cases);
    return 0;
}
