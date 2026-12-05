#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "icon-container.h"

#define ICON_ENTRY_LIMIT 256
#define ICON_BYTE_LIMIT (64U * 1024 * 1024)
#define ICON_PIXEL_LIMIT (32ULL * 1024 * 1024)

/** Reads a four-byte big-endian ICNS length or image dimension. */
static uint32_t read_be32(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
           (uint32_t)bytes[2] << 8 | bytes[3];
}

/** Writes a four-byte big-endian ICNS length. */
static void write_be32(unsigned char *bytes, uint32_t value)
{
    for (unsigned index = 0; index < 4; index++) {
        bytes[index] = (unsigned char)(value >> (24 - 8 * index));
    }
}

/** Resolves the physical square dimensions of supported modern ICNS element types. */
static unsigned icon_size(const unsigned char *type)
{
    static const struct {
        const char *type;
        unsigned size;
    } entries[] = {
        {"icp4", 16}, {"icp5", 32}, {"icp6", 64}, {"ic07", 128}, {"ic08", 256},
        {"ic09", 512}, {"ic10", 1024}, {"ic11", 32}, {"ic12", 64}, {"ic13", 256},
        {"ic14", 512},
    };
    for (unsigned index = 0; index < sizeof(entries) / sizeof(entries[0]); index++) {
        if (!memcmp(type, entries[index].type, 4)) {
            return entries[index].size;
        }
    }
    return 0;
}

/** Reads and checks the ICNS directory before loading the selected bounded PNG blob. */
bool image_icon_read(MagickWand *wand, const char *path, int page, size_t *pages)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    unsigned char header[8], png[24];
    bool success = false;
    uint32_t length, offset = 8, selected_offset = 0, selected_length = 0;
    unsigned selected_size = 0;
    unsigned entries = 0;
    uint64_t pixels = 0;
    *pages = 0;
    if (page < 0 || fread(header, 1, 8, file) != 8 || memcmp(header, "icns", 4)) {
        goto done;
    }
    length = read_be32(header + 4);
    if (length < 8 || length > ICON_BYTE_LIMIT || fseek(file, 0, SEEK_END) ||
        ftell(file) != (long)length) {
        goto done;
    }
    while (offset < length) {
        if (++entries > ICON_ENTRY_LIMIT || length - offset < 8 ||
            fseek(file, offset, SEEK_SET) || fread(header, 1, 8, file) != 8) {
            goto done;
        }
        uint32_t chunk = read_be32(header + 4);
        unsigned size = icon_size(header);
        if (chunk < 8 || chunk > length - offset) {
            goto done;
        }
        if (size) {
            // The modern profile accepts PNG payloads; legacy and JPEG 2000 entries
            // are not counted as decoded pages.
            if (chunk >= 32 && fread(png, 1, sizeof(png), file) == sizeof(png) &&
                !memcmp(png, "\x89PNG\r\n\x1a\n", 8)) {
                if (read_be32(png + 8) != 13 || memcmp(png + 12, "IHDR", 4) ||
                    read_be32(png + 16) != size || read_be32(png + 20) != size ||
                    (pixels += (uint64_t)size * size) > ICON_PIXEL_LIMIT) {
                    goto done;
                }
                if (*pages == (size_t)page) {
                    selected_offset = offset + 8;
                    selected_length = chunk - 8;
                    selected_size = size;
                }
                (*pages)++;
            }
        }
        offset += chunk;
    }
    if (!selected_length || fseek(file, selected_offset, SEEK_SET)) {
        goto done;
    }
    unsigned char *blob = malloc(selected_length);
    if (!blob) {
        goto done;
    }
    if (fread(blob, 1, selected_length, file) == selected_length &&
        MagickSetFormat(wand, "PNG") != MagickFalse &&
        MagickReadImageBlob(wand, blob, selected_length) != MagickFalse &&
        MagickGetNumberImages(wand) == 1 && MagickGetImageWidth(wand) == selected_size &&
        MagickGetImageHeight(wand) == selected_size) {
        success = true;
    }
    free(blob);
done:
    fclose(file);
    return success;
}

/** Encodes a single standard-size icon as a length-delimited PNG element. */
bool image_icon_write(MagickWand *wand, const char *path)
{
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    const char *type = NULL;
    if (width != height) {
        return false;
    }
    switch (width) {
        case 16: type = "icp4"; break;
        case 32: type = "icp5"; break;
        case 64: type = "icp6"; break;
        case 128: type = "ic07"; break;
        case 256: type = "ic08"; break;
        case 512: type = "ic09"; break;
        case 1024: type = "ic10"; break;
        default: return false;
    }
    if (MagickSetImageFormat(wand, "PNG32") == MagickFalse) {
        return false;
    }
    size_t size = 0;
    unsigned char *blob = MagickGetImageBlob(wand, &size);
    bool success = false;
    if (blob && size >= 24 && size <= ICON_BYTE_LIMIT - 16) {
        unsigned char header[16] = {'i', 'c', 'n', 's'};
        write_be32(header + 4, (uint32_t)size + 16);
        memcpy(header + 8, type, 4);
        write_be32(header + 12, (uint32_t)size + 8);
        FILE *file = fopen(path, "wb");
        if (file) {
            success = fwrite(header, 1, sizeof(header), file) == sizeof(header) &&
                      fwrite(blob, 1, size, file) == size;
            if (fclose(file)) {
                success = false;
            }
            if (!success) {
                remove(path);
            }
        }
    }
    if (blob) {
        MagickRelinquishMemory(blob);
    }
    return success;
}
