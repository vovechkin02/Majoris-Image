#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "decode-private.h"

/** Expands a binary16 sample, including subnormal values and nonfinite markers. */
float
half_to_float(uint16_t value)
{
    unsigned int exponent = (value >> 10) & 31U;
    unsigned int fraction = value & 1023U;
    float sample = exponent == 31 ? (fraction ? NAN : INFINITY) :
        exponent == 0 ? ldexpf((float)fraction, -24) :
        ldexpf((float)(1024 + fraction), (int)exponent - 25);
    return value & 0x8000U ? -sample : sample;
}

/** Retains qualified H.273 primaries and transfer codes for the RGB texture. */
int
set_color(Image *image, unsigned int primaries, unsigned int transfer)
{
    if (primaries == 2) {
        primaries = 1;
    }
    if (transfer == 2) {
        transfer = 13;
    }
    // BT.2020 10/12-bit transfer codes use the same SDR curve as BT.709.
    if (transfer == 14 || transfer == 15) {
        transfer = 1;
    }
    if ((primaries != 1 && primaries != 9 && primaries != 12) ||
        (transfer != 1 && transfer != 8 && transfer != 13 && transfer != 16 && transfer != 18)) {
        return STATUS_UNSUPPORTED;
    }
    image->primaries = primaries;
    image->transfer = transfer;
    image->hdr = transfer == 16 || transfer == 18;
    return 0;
}

/** Reads a short ASCII header line, allowing CRLF but not embedded NUL bytes. */
static int
read_line(const unsigned char *data, size_t size, size_t *offset, char *line, size_t capacity)
{
    size_t length = 0;
    while (*offset < size && data[*offset] != '\n') {
        if (length + 1 >= capacity || !data[*offset]) {
            return 0;
        }
        line[length++] = (char)data[(*offset)++];
    }
    if (*offset == size) {
        return 0;
    }
    (*offset)++;
    if (length && line[length - 1] == '\r') {
        length--;
    }
    line[length] = 0;
    return 1;
}

/** Reads a PFM header line, ignoring optional comments and empty lines. */
static int
pfm_line(const unsigned char *data, size_t size, size_t *offset, char *line, size_t capacity)
{
    while (read_line(data, size, offset, line, capacity)) {
        char *comment = strchr(line, '#');
        if (comment) {
            *comment = 0;
        }
        if (line[strspn(line, " \t")]) {
            return 1;
        }
    }
    return 0;
}

/** Decodes bottom-up RGB or grayscale PFM and applies its signed scale factor. */
int
decode_pfm(const unsigned char *data, size_t size, Image *image)
{
    size_t offset = 0;
    char line[256];
    char extra;
    unsigned int width;
    unsigned int height;
    if (!pfm_line(data, size, &offset, line, sizeof line) ||
        (strcmp(line, "PF") && strcmp(line, "Pf"))) {
        return STATUS_INVALID;
    }
    unsigned int channels = line[1] == 'F' ? 3 : 1;
    if (!pfm_line(data, size, &offset, line, sizeof line) ||
        sscanf(line, "%u %u %c", &width, &height, &extra) != 2 ||
        !pfm_line(data, size, &offset, line, sizeof line)) {
        return STATUS_INVALID;
    }
    char *end;
    errno = 0;
    double scale = strtod(line, &end);
    if (end == line || errno || !isfinite(scale) || scale == 0 ||
        end[strspn(end, " \t")]) {
        return STATUS_INVALID;
    }
    int status = check_dimensions(width, height);
    if (status != 0) {
        return status;
    }
    if (size - offset != (size_t)width * height * channels * 4) {
        return STATUS_INVALID;
    }
    status = allocate_image(image, width, height, 32, 32, 0);
    if (status != 0) {
        return status;
    }
    image->hdr = 1;
    image->primaries = 1;
    image->transfer = 8;
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            float *pixel = (float *)image->pixels + ((size_t)(height - 1 - y) * width + x) * 4;
            for (unsigned int channel = 0; channel < channels; channel++) {
                uint32_t bits = 0;
                for (unsigned int index = 0; index < 4; index++) {
                    bits |= (uint32_t)data[offset++] << (8 * (scale < 0 ? index : 3 - index));
                }
                float sample;
                memcpy(&sample, &bits, sizeof sample);
                pixel[channel] = (float)(sample * fabs(scale));
            }
            if (channels == 1) {
                pixel[1] = pixel[2] = pixel[0];
            }
            pixel[3] = 1;
        }
    }
    return 0;
}

/** Decodes one modern planar-RLE or legacy interleaved RGBE scanline. */
static int
rgbe_scanline(const unsigned char *data, size_t size, size_t *offset,
              unsigned char *row, uint32_t count)
{
    if (size - *offset < 4) {
        return 0;
    }
    const unsigned char *first = data + *offset;
    if (count >= 8 && count <= 32767 && first[0] == 2 && first[1] == 2 && !(first[2] & 128)) {
        if (((unsigned int)first[2] * 256 + first[3]) != count) {
            return 0;
        }
        *offset += 4;
        for (unsigned int channel = 0; channel < 4; channel++) {
            uint32_t x = 0;
            while (x < count) {
                if (*offset >= size) {
                    return 0;
                }
                unsigned int code = data[(*offset)++];
                unsigned int run = code > 128 ? code - 128 : code;
                size_t bytes = code > 128 ? 1 : run;
                if (!run || run > count - x || bytes > size - *offset) {
                    return 0;
                }
                for (unsigned int index = 0; index < run; index++) {
                    row[(x + index) * 4 + channel] = data[*offset + (code > 128 ? 0 : index)];
                }
                *offset += bytes;
                x += run;
            }
        }
    } else {
        uint32_t x = 0;
        unsigned int shift = 0;
        while (x < count) {
            if (size - *offset < 4) {
                return 0;
            }
            const unsigned char *pixel = data + *offset;
            *offset += 4;
            if (pixel[0] == 1 && pixel[1] == 1 && pixel[2] == 1) {
                if (!x || shift >= 32) {
                    return 0;
                }
                uint64_t run = (uint64_t)pixel[3] << shift;
                if (run > count - x) {
                    return 0;
                }
                for (uint64_t index = 0; index < run; index++, x++) {
                    memcpy(row + x * 4, row + (x - 1) * 4, 4);
                }
                shift += 8;
            } else {
                memcpy(row + x * 4, pixel, 4);
                x++;
                shift = 0;
            }
        }
    }
    return 1;
}

/** Maps a signed Radiance resolution axis onto top-down RGB coordinates. */
static uint32_t
rgbe_coordinate(char axis, char sign, uint32_t index, uint32_t length)
{
    return (axis == 'X' ? sign == '+' : sign == '-') ? index : length - 1 - index;
}

/** Decodes RGBE scanlines and both axis orders, keeping linear floating-point values. */
int
decode_radiance(const unsigned char *data, size_t size, Image *image)
{
    char line[1024];
    size_t offset = 0;
    if (!read_line(data, size, &offset, line, sizeof line) ||
        (strcmp(line, "#?RADIANCE") && strcmp(line, "#?RGBE"))) {
        return STATUS_INVALID;
    }
    int format = 0;
    double exposure = 1.0;
    double xy[8] = {0};
    for (;;) {
        if (!read_line(data, size, &offset, line, sizeof line)) {
            return STATUS_INVALID;
        }
        if (!line[0]) {
            break;
        }
        if (!strncmp(line, "FORMAT=", 7)) {
            if (strcmp(line, "FORMAT=32-bit_rle_rgbe")) {
                return STATUS_UNSUPPORTED;
            }
            format = 1;
        }
        if (!strncmp(line, "EXPOSURE=", 9)) {
            char *end = NULL;
            double value = strtod(line + 9, &end);
            if (end == line + 9 || *end || !isfinite(value) || value <= 0) {
                return STATUS_INVALID;
            }
            exposure *= value;
            if (!isfinite(exposure) || exposure < 1e-12 || exposure > 1e12) {
                return STATUS_INVALID;
            }
        }
        if (!strncmp(line, "PRIMARIES=", 10)) {
            if (sscanf(line + 10, "%lf %lf %lf %lf %lf %lf %lf %lf",
                    &xy[2], &xy[3], &xy[4], &xy[5], &xy[6], &xy[7], &xy[0], &xy[1]) != 8) {
                return STATUS_INVALID;
            }
        }
    }
    char sign1, axis1, sign2, axis2, extra;
    unsigned int major, minor;
    if (!format || !read_line(data, size, &offset, line, sizeof line) ||
        sscanf(line, "%c%c %u %c%c %u %c", &sign1, &axis1, &major,
               &sign2, &axis2, &minor, &extra) != 6 || axis1 == axis2 ||
        (axis1 != 'X' && axis1 != 'Y') || (axis2 != 'X' && axis2 != 'Y') ||
        (sign1 != '+' && sign1 != '-') || (sign2 != '+' && sign2 != '-')) {
        return STATUS_INVALID;
    }
    uint32_t width = axis1 == 'X' ? major : minor;
    uint32_t height = axis1 == 'Y' ? major : minor;
    int status = allocate_image(image, width, height, 8, 32, 0);
    if (status != 0) {
        return status;
    }
    image->hdr = 1;
    image->primaries = 1;
    image->transfer = 8;
    unsigned char *row = malloc((size_t)minor * 4);
    if (!row) {
        return STATUS_LIMIT;
    }
    for (uint32_t a = 0; a < major; a++) {
        if (!rgbe_scanline(data, size, &offset, row, minor)) {
            status = STATUS_INVALID;
            break;
        }
        for (uint32_t b = 0; b < minor; b++) {
            uint32_t first = rgbe_coordinate(axis1, sign1, a, major);
            uint32_t second = rgbe_coordinate(axis2, sign2, b, minor);
            uint32_t x = axis1 == 'X' ? first : second;
            uint32_t y = axis1 == 'Y' ? first : second;
            const unsigned char *rgbe = row + b * 4;
            float factor = rgbe[3] ? ldexpf(1.0f, (int)rgbe[3] - 136) : 0;
            float *pixel = (float *)image->pixels + ((size_t)y * width + x) * 4;
            for (unsigned int channel = 0; channel < 3; channel++) {
                pixel[channel] = (float)(rgbe[channel] * factor / exposure);
            }
            pixel[3] = 1;
        }
    }
    free(row);
    if (status == 0 && offset != size) {
        status = STATUS_INVALID;
    }
    if (status == 0 && xy[0]) {
        status = apply_chromaticities(image, xy, 1.0);
    }
    return status;
}
