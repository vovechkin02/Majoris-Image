#include "portable-samples.h"

#include <stdio.h>
#include <string.h>

#include <glib.h>

#define PORTABLE_SAMPLE_LIMIT (16ULL * 1024 * 1024)

/** Parses a canonical explicit MAXVAL selector with no sign, whitespace or suffix. */
static unsigned parse_maxval(const char *text)
{
    unsigned value = 0;
    if (!*text || *text == '0') {
        return 0;
    }
    for (; *text; text++) {
        if (*text < '0' || *text > '9') {
            return 0;
        }
        value = value * 10 + (unsigned)(*text - '0');
        if (value > 65535) {
            return 0;
        }
    }
    return value;
}

/** Reads one unsigned normalized source sample. */
static unsigned get_sample(const void *pixels, size_t index, unsigned depth)
{
    return depth == 8 ? ((const uint8_t *)pixels)[index] : ((const uint16_t *)pixels)[index];
}

/** Serializes one explicit portable sample tuple using Netpbm big-endian sample order. */
bool image_portable_write_samples(const char *path, const char *format, const char *layout,
                                  uint32_t width, uint32_t height, unsigned bands,
                                  unsigned depth, const void *pixels, bool lossless)
{
    if (!path || !format || !layout || !pixels || !width || !height ||
        (uint64_t)width * height > PORTABLE_SAMPLE_LIMIT || (bands != 3 && bands != 4) ||
        (depth != 8 && depth != 16)) {
        return false;
    }
    bool pam = !strcmp(format, "pam"), pgm = !strcmp(format, "pgm");
    if (!pam && !pgm && strcmp(format, "ppm")) {
        return false;
    }
    bool binary = pam && (!strcmp(layout, "blackandwhite") ||
                          !strcmp(layout, "blackandwhite-alpha"));
    bool gray = pgm || binary || (pam && (!strncmp(layout, "gray-maxval-", 12) ||
                                          !strncmp(layout, "gray-alpha-maxval-", 18)));
    bool alpha = pam && (!strcmp(layout, "blackandwhite-alpha") ||
                         !strncmp(layout, "gray-alpha-maxval-", 18) ||
                         (!gray && bands == 4));
    const char *number = !strncmp(layout, "maxval-", 7) ? layout + 7 :
        pam && !strncmp(layout, "gray-maxval-", 12) ? layout + 12 :
        pam && !strncmp(layout, "gray-alpha-maxval-", 18) ? layout + 18 : NULL;
    unsigned maximum = binary ? 1 : number ? parse_maxval(number) : 0;
    if (!maximum) {
        return false;
    }
    unsigned source_max = depth == 8 ? 255 : 65535;
    unsigned channels = (gray ? 1 : 3) + (alpha ? 1 : 0);
    unsigned bytes = maximum < 256 ? 1 : 2;
    size_t row_size = (size_t)width * channels * bytes;
    uint8_t *row = g_try_malloc(row_size);
    FILE *file = row ? fopen(path, "wb") : NULL;
    const char *tuple = binary ? (alpha ? "BLACKANDWHITE_ALPHA" : "BLACKANDWHITE") :
        gray ? (alpha ? "GRAYSCALE_ALPHA" : "GRAYSCALE") : alpha ? "RGB_ALPHA" : "RGB";
    bool valid = file && (pam ? fprintf(file, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH %u\nMAXVAL %u\n"
        "TUPLTYPE %s\nENDHDR\n", width, height, channels, maximum, tuple) :
        fprintf(file, "%s\n%u %u\n%u\n", pgm ? "P5" : "P6", width, height, maximum)) > 0;
    for (uint32_t y = 0; valid && y < height; y++) {
        size_t position = 0;
        for (uint32_t x = 0; valid && x < width; x++) {
            size_t index = ((size_t)y * width + x) * bands;
            unsigned red = get_sample(pixels, index, depth);
            unsigned opacity = bands == 4 ? get_sample(pixels, index + 3, depth) : source_max;
            if ((gray && (red != get_sample(pixels, index + 1, depth) ||
                          red != get_sample(pixels, index + 2, depth))) ||
                (!alpha && opacity != source_max)) {
                valid = false;
                break;
            }
            for (unsigned channel = 0; channel < channels; channel++) {
                unsigned sample = alpha && channel == channels - 1 ? opacity :
                    get_sample(pixels, index + channel, depth);
                unsigned value = (sample * maximum + source_max / 2) / source_max;
                if ((lossless || binary) && value * source_max != sample * maximum) {
                    valid = false;
                    break;
                }
                if (bytes == 2) {
                    row[position++] = (uint8_t)(value >> 8);
                }
                row[position++] = (uint8_t)value;
            }
        }
        valid = valid && position == row_size && fwrite(row, 1, position, file) == position;
    }
    g_free(row);
    if (file) {
        valid = fclose(file) == 0 && valid;
        if (!valid) {
            remove(path);
        }
    }
    return valid;
}
