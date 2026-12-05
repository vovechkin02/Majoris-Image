#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "texture-codecs.h"

/** Appends independently defined constant-color BC blocks, including partial edge blocks. */
static void append_layer(FILE *file, unsigned mode, bool blue)
{
    uint8_t block[16] = {0};
    size_t color_offset = mode ? 8 : 0;
    if (mode == 1) {
        memset(block, 0x44, 8);
    } else if (mode == 2) {
        block[0] = 68;
    }
    block[color_offset] = blue ? 31 : 0;
    block[color_offset + 1] = blue ? 0 : 248;
    for (unsigned index = 0; index < 4; index++) {
        assert(fwrite(block, 1, color_offset + 8, file) == color_offset + 8);
    }
}

/** Verifies the native reader and writer's framing independently of BC encoding. */
static void verify_layout(const char *path, unsigned mode)
{
    const char *formats[] = {"ktx2-bc1", "ktx2-bc2", "ktx2-bc3"};
    FILE *file = fopen(path, "wb");
    assert(file && image_texture_write_array_header(file, formats[mode], 7, 5, 2));
    long offset = mode ? 176 : 152;
    assert(ftell(file) == offset);
    append_layer(file, mode, false);
    append_layer(file, mode, true);
    assert(!fclose(file));
    file = fopen(path, "rb");
    uint8_t header[148];
    assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
    assert(header[12] == 134 + mode * 2 && header[32] == 2);
    assert(header[52] == (mode ? 60 : 44) && header[80] == offset);
    assert(header[116] == 128 + mode && header[117] == 1 && header[118] == 2);
    assert(header[120] == 3 && header[121] == 3 && header[124] == (mode ? 16 : 8));
    assert(header[134] == 63 && header[135] == (mode ? 0x1f : 1));
    assert(!fclose(file));
    uint32_t width, height, count;
    for (unsigned layer = 0; layer < 2; layer++) {
        uint8_t *pixels = image_texture_read_page(path, "ktx2", layer, &width, &height, &count);
        assert(pixels && width == 7 && height == 5 && count == 2);
        for (size_t index = 0; index < 7 * 5; index++) {
            assert(pixels[index * 4] == (layer ? 0 : 255));
            assert(pixels[index * 4 + 1] == 0);
            assert(pixels[index * 4 + 2] == (layer ? 255 : 0));
            assert(pixels[index * 4 + 3] == (mode ? 68 : 255));
        }
        free(pixels);
    }
    assert(!image_texture_read_page(path, "ktx2", 2, &width, &height, &count));
    // Reject descriptors that disagree with the Vulkan format and nonzero level padding.
    file = fopen(path, "r+b");
    assert(file && !fseek(file, 116, SEEK_SET) && fputc(1, file) != EOF && !fclose(file));
    assert(!image_texture_read_page(path, "ktx2", 0, &width, &height, &count));
    file = fopen(path, "r+b");
    assert(file && !fseek(file, 116, SEEK_SET));
    assert(fputc((int)(128 + mode), file) != EOF && !fseek(file, offset - 1, SEEK_SET));
    assert(fputc(1, file) != EOF && !fclose(file));
    assert(!image_texture_read_page(path, "ktx2", 0, &width, &height, &count));
    file = fopen(path, "r+b");
    assert(file && !fseek(file, offset - 1, SEEK_SET) && fputc(0, file) != EOF && !fclose(file));
    assert(!truncate(path, offset + (mode ? 128 : 64) - 1));
    assert(!image_texture_read_page(path, "ktx2", 0, &width, &height, &count));
}

/** Runs independent KTX2 BC framing checks without generating blocks through a codec. */
int main(void)
{
    char path[] = "/tmp/imagekit-ktx2-layout-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    for (unsigned mode = 0; mode < 3; mode++) {
        verify_layout(path, mode);
    }
    assert(!unlink(path));
    return 0;
}
