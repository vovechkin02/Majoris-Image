#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "pixel-transport-validation.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib/gstdio.h>

#include "binary-fields.h"
#include "pixel-transport-limits.h"

/** Reads exactly the requested bytes from a checked absolute file position. */
static int read_at(FILE *file, int64_t offset, void *data, size_t length)
{
    return offset >= 0 && fseeko(file, (off_t)offset, SEEK_SET) == 0 &&
           fread(data, 1, length, file) == length;
}

/** Obtains the length of an opened regular file, not a pathname estimate. */
static int64_t file_length(FILE *file)
{
    struct stat info;
    if (fstat(fileno(file), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0) {
        return -1;
    }
    return info.st_size;
}

/** Validates either media transport without allocating a second full frame. */
static int validate_media_pixels(const char *path, int staged)
{
    FILE *file = g_fopen(path, "rb");
    if (!file) {
        return 0;
    }
    unsigned char header[12];
    int64_t length = file_length(file);
    int ok = read_at(file, 0, header, sizeof(header)) && !memcmp(header, staged ? "MIF2" : "MIF1", 4);
    if (ok) {
        uint32_t width = image_read_be32(header + 4), height = image_read_be32(header + 8);
        uint64_t pixels = (uint64_t)width * height;
        uint32_t edge_limit = staged ? IMAGE_STAGED_EDGE_LIMIT : IMAGE_PREVIEW_EDGE_LIMIT;
        ok = width && height && width <= edge_limit && height <= edge_limit &&
             pixels <= (staged ? IMAGE_STAGED_PIXEL_LIMIT : IMAGE_PREVIEW_PIXEL_LIMIT) &&
             length == (int64_t)(12 + pixels * 16);
        float samples[4096];
        while (ok && pixels) {
            size_t count = pixels > 1024 ? 1024 : (size_t)pixels;
            if (fread(samples, 4 * sizeof(float), count, file) != count) {
                ok = 0;
                break;
            }
            for (size_t index = 0; index < count * 4; index++) {
                if (!isfinite(samples[index]) || (index % 4 == 3 &&
                    (samples[index] < 0 || samples[index] > 1))) {
                    ok = 0;
                    break;
                }
            }
            pixels -= count;
        }
    }
    fclose(file);
    return ok;
}

/** Validates the existing in-memory media frame transport. */
int image_media_validate_pixels(const char *path)
{
    return validate_media_pixels(path, 0);
}

/** Validates the bounded file-backed media frame transport. */
int image_media_validate_staged_pixels(const char *path)
{
    return validate_media_pixels(path, 1);
}
