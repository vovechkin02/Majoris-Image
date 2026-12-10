#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "collection-writer.h"

#define ICON_COLLECTION_LIMIT (64U * 1024 * 1024)
#define ICON_COLLECTION_COUNT 128U

/** Reads an integer from a validated staged header. */
static uint32_t number(const uint8_t *data, unsigned bytes, bool big)
{
    uint32_t value = 0;
    for (unsigned index = 0; index < bytes; index++) {
        value = (value << 8) | data[big ? index : bytes - 1 - index];
    }
    return value;
}

/** Writes a container directory field in its required byte order. */
static void put_number(uint8_t *data, uint32_t value, unsigned bytes, bool big)
{
    for (unsigned index = 0; index < bytes; index++) {
        data[big ? bytes - 1 - index : index] = (uint8_t)(value >> (index * 8));
    }
}

/** Recognizes the exact native icon still selectors supported in collections. */
bool image_icon_collection_available(const char *format)
{
    return !strcmp(format, "ico-dib") || !strcmp(format, "ico-indexed1") ||
        !strcmp(format, "ico-indexed4") || !strcmp(format, "ico-indexed8") ||
        !strcmp(format, "icns-mono") || !strcmp(format, "icns-indexed4") ||
        !strcmp(format, "icns-indexed8") || !strcmp(format, "icns-jp2");
}

/** Checks the canonical DIB geometry, palette and AND-mask length of one staged ICO. */
static bool validate_ico(const uint8_t *data, size_t length, unsigned depth)
{
    if (length < 62 || memcmp(data, "\0\0\1\0\1\0", 6) ||
        number(data + 18, 4, false) != 22 || number(data + 14, 4, false) != length - 22 ||
        number(data + 10, 2, false) != 1 || number(data + 12, 2, false) != depth ||
        number(data + 22, 4, false) != 40 || number(data + 34, 2, false) != 1 ||
        number(data + 36, 2, false) != depth || number(data + 38, 4, false) != 0) {
        return false;
    }
    unsigned width = data[6] ? data[6] : 256, height = data[7] ? data[7] : 256;
    unsigned colors = depth == 32 ? 0 : 1U << depth;
    size_t stride = ((width * depth + 31) / 32) * 4;
    size_t mask = ((width + 31) / 32) * 4;
    return number(data + 26, 4, false) == width && number(data + 30, 4, false) == height * 2 &&
        data[8] == (uint8_t)colors && length == 62 + colors * 4 + (stride + mask) * height;
}

/** Resolves the exact size and mask pairing of a classic ICNS color or monochrome element. */
static bool validate_icns(const uint8_t *data, size_t length, const char *format)
{
    if (length < 16 || memcmp(data, "icns", 4) || number(data + 4, 4, true) != length) {
        return false;
    }
    const uint8_t *type = data + 8;
    uint32_t chunk = number(data + 12, 4, true);
    if (chunk < 8 || chunk > length - 8) {
        return false;
    }
    if (!strcmp(format, "icns-jp2")) {
        const char *types[] = {"icp4", "icp5", "icp6", "ic07", "ic08", "ic09", "ic10"};
        bool known = false;
        for (unsigned index = 0; index < sizeof(types) / sizeof(types[0]); index++) {
            known = known || !memcmp(type, types[index], 4);
        }
        const uint8_t signature[] = {0, 0, 0, 12, 'j', 'P', ' ', ' ', 13, 10, 135, 10};
        return known && chunk == length - 8 && chunk >= 20 &&
            !memcmp(data + 16, signature, sizeof(signature));
    }
    if (!strcmp(format, "icns-mono")) {
        unsigned edge = !memcmp(type, "ics#", 4) ? 16 : !memcmp(type, "ICN#", 4) ? 32 :
            !memcmp(type, "ich#", 4) ? 48 : 0;
        return edge && chunk == 8 + edge * edge / 4 && length == 8 + chunk;
    }
    unsigned depth = !strcmp(format, "icns-indexed4") ? 4 : 8;
    unsigned width = type[2] == 's' || type[2] == 'm' ? 16 : type[2] == 'l' ? 32 :
        type[2] == 'h' ? 48 : 0;
    unsigned height = type[2] == 'm' ? 12 : width;
    unsigned pixels = width * height;
    if (type[0] != 'i' || type[1] != 'c' || !width || type[3] != '0' + depth ||
        chunk != 8 + pixels * depth / 8 || length - 8 - chunk < 8) {
        return false;
    }
    const uint8_t *mask = data + 8 + chunk;
    const char *mask_type = height == 12 ? "icm#" : width == 16 ? "s8mk" :
        width == 32 ? "l8mk" : "h8mk";
    uint32_t mask_size = 8 + (height == 12 ? pixels / 4 : pixels);
    return !memcmp(mask, mask_type, 4) && number(mask + 4, 4, true) == mask_size &&
        length == 8 + chunk + mask_size;
}

/** Combines validated single-icon records without re-encoding pixels or masks. */
bool image_icon_collection_write(CollectionInput *input, const char *target, const char *format)
{
    bool icns = !strncmp(format, "icns-", 5);
    if (!image_icon_collection_available(format) || !input || input->count < 2 ||
        input->count > (icns ? 7 : ICON_COLLECTION_COUNT)) {
        return false;
    }
    FILE *file = fopen(target, "wb");
    if (!file) {
        return false;
    }
    uint8_t directory[ICON_COLLECTION_COUNT][16] = {{0}}, header[8] = {0};
    uint32_t position = icns ? 8 : 6 + 16 * input->count;
    unsigned depth = !strcmp(format, "ico-dib") ? 32 : !strcmp(format, "ico-indexed1") ? 1 :
        !strcmp(format, "ico-indexed4") ? 4 : 8;
    bool valid = !fseek(file, position, SEEK_SET);
    for (unsigned index = 0; valid && index < input->count; index++) {
        uint32_t length = 0;
        uint8_t *data = image_collection_next(input, &length);
        valid = data && (icns ? validate_icns(data, length, format) :
            validate_ico(data, length, depth));
        unsigned offset = icns ? 8 : 22;
        valid = valid && (uint64_t)position + length - offset <= ICON_COLLECTION_LIMIT;
        if (valid) {
            memcpy(directory[index], data + (icns ? 8 : 6), icns ? 4 : 16);
            for (unsigned old = 0; valid && old < index; old++) {
                valid = memcmp(directory[old], directory[index], icns ? 4 : 2) != 0;
            }
        }
        if (valid) {
            if (!icns) {
                put_number(directory[index] + 12, position, 4, false);
            }
            valid = fwrite(data + offset, 1, length - offset, file) == length - offset;
            position += length - offset;
        }
        g_free(data);
    }
    valid = valid && image_collection_complete(input) && !fseek(file, 0, SEEK_SET);
    if (valid && icns) {
        memcpy(header, "icns", 4);
        put_number(header + 4, position, 4, true);
        valid = fwrite(header, 1, 8, file) == 8;
    } else if (valid) {
        header[2] = 1;
        put_number(header + 4, input->count, 2, false);
        valid = fwrite(header, 1, 6, file) == 6 &&
            fwrite(directory, 16, input->count, file) == input->count;
    }
    valid = valid && !fflush(file) && !fseek(file, 0, SEEK_END) && ftell(file) == (long)position;
    valid = fclose(file) == 0 && valid;
    if (!valid) {
        remove(target);
    }
    return valid;
}
