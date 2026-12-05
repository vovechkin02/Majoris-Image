#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "jp2-codestream.h"

#define JP2_BYTE_LIMIT (256UL * 1024 * 1024)
#define JP2_BOX_LIMIT 4096

/** Reads a big-endian JP2 length without unaligned access. */
static uint64_t read_length(const unsigned char *bytes, unsigned count)
{
    uint64_t length = 0;
    for (unsigned index = 0; index < count; index++) {
        length = (length << 8) | bytes[index];
    }
    return length;
}

/** Locates exactly one complete top-level codestream, including extended-length boxes. */
static bool locate_codestream(FILE *file, long size, long *offset, long *length)
{
    static const unsigned char signature[] = {0, 0, 0, 12, 'j', 'P', ' ', ' ',
                                               13, 10, 135, 10};
    unsigned char header[12];
    if (size < (long)sizeof(signature) || fseek(file, 0, SEEK_SET) ||
        fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, signature, sizeof(header))) {
        return false;
    }
    long position = sizeof(signature);
    unsigned boxes = 0;
    while (position < size) {
        if (++boxes > JP2_BOX_LIMIT || size - position < 8 ||
            fseek(file, position, SEEK_SET) || fread(header, 1, 8, file) != 8) {
            return false;
        }
        uint64_t box_length = read_length(header, 4);
        bool codestream = !memcmp(header + 4, "jp2c", 4);
        unsigned header_size = 8;
        if (box_length == 1) {
            if (size - position < 16 || fread(header, 1, 8, file) != 8) {
                return false;
            }
            box_length = read_length(header, 8);
            header_size = 16;
        } else if (box_length == 0) {
            box_length = (uint64_t)(size - position);
        }
        if (box_length < header_size || box_length > (uint64_t)(size - position)) {
            return false;
        }
        if (codestream) {
            if (*length || box_length < header_size + 6) {
                return false;
            }
            *offset = position + header_size;
            *length = (long)(box_length - header_size);
        }
        position += (long)box_length;
    }
    return *length > 0;
}

/** Checks the SOC/SIZ prefix and EOC suffix before copying any encoded data. */
static bool check_markers(FILE *file, long offset, long length)
{
    unsigned char markers[4];
    return !fseek(file, offset, SEEK_SET) && fread(markers, 1, 4, file) == 4 &&
        !memcmp(markers, "\xff\x4f\xff\x51", 4) &&
        !fseek(file, offset + length - 2, SEEK_SET) && fread(markers, 1, 2, file) == 2 &&
        !memcmp(markers, "\xff\xd9", 2);
}

/** Extracts the verified codestream using bounded streaming I/O and removes failed output. */
bool image_jp2_extract_codestream(const char *source, const char *target)
{
    if (!source || !target || !strcmp(source, target)) {
        return false;
    }
    FILE *input = fopen(source, "rb");
    if (!input) {
        return false;
    }
    long offset = 0, length = 0;
    long size = fseek(input, 0, SEEK_END) ? -1 : ftell(input);
    bool success = size > 0 && (unsigned long)size <= JP2_BYTE_LIMIT &&
        locate_codestream(input, size, &offset, &length) &&
        check_markers(input, offset, length) && !fseek(input, offset, SEEK_SET);
    FILE *output = success ? fopen(target, "wb") : NULL;
    if (!output) {
        fclose(input);
        return false;
    }
    unsigned char buffer[65536];
    while (success && length > 0) {
        size_t count = length < (long)sizeof(buffer) ? (size_t)length : sizeof(buffer);
        success = fread(buffer, 1, count, input) == count &&
            fwrite(buffer, 1, count, output) == count;
        length -= (long)count;
    }
    if (fclose(output)) {
        success = false;
    }
    fclose(input);
    if (!success) {
        remove(target);
    }
    return success;
}

/** Reads the maximum component precision from a bounded JPEG 2000 SIZ segment. */
unsigned image_jp2_sample_depth(const char *path)
{
    FILE *file = path ? fopen(path, "rb") : NULL;
    if (!file) {
        return 0;
    }
    long offset = 0, length = 0;
    long size = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    unsigned char header[42];
    bool valid = size >= (long)sizeof(header) && (unsigned long)size <= JP2_BYTE_LIMIT &&
        !fseek(file, 0, SEEK_SET) && fread(header, 1, 4, file) == 4;
    if (valid && !memcmp(header, "\xff\x4f\xff\x51", 4)) {
        length = size;
    } else if (valid) {
        valid = locate_codestream(file, size, &offset, &length);
    }
    valid = valid && length >= (long)sizeof(header) && !fseek(file, offset, SEEK_SET) &&
        fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header, "\xff\x4f\xff\x51", 4);
    unsigned depth = 0;
    if (valid) {
        unsigned components = (unsigned)read_length(header + 40, 2);
        unsigned segment = (unsigned)read_length(header + 4, 2);
        valid = components && components <= 16384 && segment == 38 + 3 * components &&
            (long)segment + 4 <= length;
        for (unsigned index = 0; valid && index < components; index++) {
            unsigned char component[3];
            valid = fread(component, 1, sizeof(component), file) == sizeof(component) &&
                component[1] && component[2];
            if (valid) {
                unsigned precision = (component[0] & 127U) + 1;
                valid = precision <= 38;
                if (precision > depth) {
                    depth = precision;
                }
            }
        }
    }
    fclose(file);
    return valid ? depth : 0;
}
