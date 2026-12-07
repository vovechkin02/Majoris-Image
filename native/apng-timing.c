#include "apng-timing.h"

#include <stdio.h>
#include <string.h>
#include <zlib.h>

#define TIMING_MAX_BYTES (256u * 1024u * 1024u)
#define TIMING_MAX_CHUNK (32u * 1024u * 1024u)
#define TIMING_MAX_FRAMES 65536u

/** Reads a PNG network-order integer. */
static uint32_t read_be32(const unsigned char *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
}

/** Validates a complete chunk using a fixed-size scratch buffer and retains its prefix. */
static bool read_chunk(FILE *file, const unsigned char *type, uint32_t length,
                       unsigned char prefix[26])
{
    unsigned char buffer[16384], checksum[4];
    uLong crc = crc32(0, type, 4);
    uint32_t remaining = length;
    while (remaining) {
        size_t size = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        if (fread(buffer, 1, size, file) != size) {
            return false;
        }
        if (remaining == length) {
            memcpy(prefix, buffer, size < 26 ? size : 26);
        }
        crc = crc32(crc, buffer, (uInt)size);
        remaining -= (uint32_t)size;
    }
    return fread(checksum, 1, 4, file) == 4 && crc == read_be32(checksum);
}

/** Validates frame geometry and reads the exact rounded microsecond duration. */
static bool read_control(const unsigned char *data, uint32_t width, uint32_t height,
                         bool default_frame, uint64_t *duration)
{
    uint32_t w = read_be32(data + 4), h = read_be32(data + 8);
    uint32_t x = read_be32(data + 12), y = read_be32(data + 16);
    unsigned numerator = (unsigned)data[20] * 256 + data[21];
    unsigned denominator = (unsigned)data[22] * 256 + data[23];
    denominator = denominator ? denominator : 100;
    *duration = ((uint64_t)numerator * 1000000 + denominator / 2) / denominator;
    return w && h && x < width && y < height && w <= width - x && h <= height - y &&
           data[24] <= 2 && data[25] <= 1 &&
           (!default_frame || (!x && !y && w == width && h == height)) && *duration > 0;
}

/** Scans only container framing and timing; pixel validity remains the decoder's responsibility. */
bool image_apng_read_timing(const char *path, unsigned expected, uint64_t *durations)
{
    static const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (!path || !durations || expected < 2 || expected > TIMING_MAX_FRAMES) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    unsigned char header[8], data[26];
    uint32_t width = 0, height = 0, current = 0, sequence = 0;
    uint64_t scanned = 8;
    bool animation = false, idat = false, idat_closed = false, payload = false;
    bool default_frame = false, idat_payload = false, ok = false;
    if (fread(header, 1, 8, file) != 8 || memcmp(header, signature, 8)) {
        goto done;
    }
    while (fread(header, 1, 8, file) == 8) {
        uint32_t size = read_be32(header);
        const unsigned char *type = header + 4;
        scanned += 12 + (uint64_t)size;
        if (size > TIMING_MAX_CHUNK || scanned > TIMING_MAX_BYTES ||
            !read_chunk(file, type, size, data)) {
            break;
        }
        if (idat && memcmp(type, "IDAT", 4)) {
            idat_closed = true;
        }
        if (!memcmp(type, "IHDR", 4)) {
            if (width || size != 13 || scanned != 33 || data[10] || data[11] || data[12] > 1) {
                break;
            }
            width = read_be32(data);
            height = read_be32(data + 4);
            if (!width || !height || width > 0x7fffffffu || height > 0x7fffffffu) {
                break;
            }
        } else if (!width) {
            break;
        } else if (!memcmp(type, "acTL", 4)) {
            if (animation || idat || size != 8 || read_be32(data) != expected) {
                break;
            }
            animation = true;
        } else if (!memcmp(type, "fcTL", 4)) {
            if (!animation || size != 26 || current >= expected || (current && !payload) ||
                read_be32(data) != sequence++) {
                break;
            }
            if (!current) {
                if (idat && !idat_payload) {
                    break;
                }
                default_frame = !idat;
            }
            if (!read_control(data, width, height, !current && default_frame,
                              &durations[current])) {
                break;
            }
            current++;
            payload = false;
        } else if (!memcmp(type, "IDAT", 4)) {
            if (!animation || idat_closed || current > 1 || (current && !default_frame)) {
                break;
            }
            idat = true;
            idat_payload = idat_payload || size > 0;
            payload = current && (payload || size > 0);
        } else if (!memcmp(type, "fdAT", 4)) {
            if (!idat || !current || (default_frame && current == 1) || size < 4 ||
                read_be32(data) != sequence++) {
                break;
            }
            payload = payload || size > 4;
        } else if (!memcmp(type, "IEND", 4)) {
            ok = !size && animation && idat_payload && current == expected && payload &&
                 fgetc(file) == EOF && !ferror(file);
            break;
        } else if (!(type[0] & 0x20) && memcmp(type, "PLTE", 4)) {
            break;
        }
    }
done:
    fclose(file);
    return ok;
}
