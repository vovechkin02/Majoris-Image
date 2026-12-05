#include "live-photo.h"

#include <stdint.h>
#include <string.h>

/** Describes a bounded TIFF-style directory and its independent byte order. */
typedef struct {
    const unsigned char *data;
    size_t size;
    int little;
} Directory;

/** Reads an endian-aware TIFF short. */
static uint16_t read16(const Directory *directory, size_t offset)
{
    const unsigned char *p = directory->data + offset;
    return directory->little ? (uint16_t)(p[0] | p[1] << 8) : (uint16_t)(p[0] << 8 | p[1]);
}

/** Reads an endian-aware TIFF long. */
static uint32_t read32(const Directory *directory, size_t offset)
{
    return directory->little ? (uint32_t)read16(directory, offset) |
        (uint32_t)read16(directory, offset + 2) << 16 :
        (uint32_t)read16(directory, offset) << 16 | read16(directory, offset + 2);
}

/** Finds exactly one tag in an IFD without following unrelated directory pointers. */
static int find_entry(const Directory *directory, size_t offset, uint16_t tag, size_t *entry)
{
    if (offset > directory->size || directory->size - offset < 2) {
        return -1;
    }
    unsigned count = read16(directory, offset);
    if (count > 4096 || directory->size - offset - 2 < (size_t)count * 12 + 4) {
        return -1;
    }
    int found = 0;
    for (unsigned index = 0; index < count; index++) {
        size_t position = offset + 2 + index * 12;
        if (read16(directory, position) == tag) {
            if (found) {
                return -1;
            }
            *entry = position;
            found = 1;
        }
    }
    return found;
}

/** Returns a validated inline or offset byte array from a directory entry. */
static const unsigned char *entry_bytes(const Directory *directory, size_t entry,
                                       uint16_t type, size_t *length)
{
    if (read16(directory, entry + 2) != type) {
        return NULL;
    }
    *length = read32(directory, entry + 4);
    size_t offset = *length <= 4 ? entry + 8 : read32(directory, entry + 8);
    if (offset > directory->size || *length > directory->size - offset) {
        return NULL;
    }
    return directory->data + offset;
}

/** Interprets the Apple iOS MakerNote's own byte order and relative offsets. */
static int apple_identifier(const unsigned char *data, size_t size, char *identifier)
{
    if (size < 10 || memcmp(data, "Apple iOS\0", 10)) {
        return 0;
    }
    if (size < 16 || (memcmp(data + 12, "II", 2) && memcmp(data + 12, "MM", 2))) {
        return -1;
    }
    Directory note = {data, size, data[12] == 'I'};
    size_t entry;
    int found = find_entry(&note, 14, 0x0011, &entry);
    if (found != 1) {
        return found;
    }
    size_t length;
    const unsigned char *value = entry_bytes(&note, entry, 2, &length);
    if (!value || length < 2 || length > IMAGE_LIVE_IDENTIFIER_SIZE || value[length - 1]) {
        return -1;
    }
    // Apple identifiers are opaque printable ASCII, not filenames or executable input.
    for (size_t index = 0; index + 1 < length; index++) {
        if (value[index] < 0x21 || value[index] > 0x7e) {
            return -1;
        }
    }
    memcpy(identifier, value, length);
    return 1;
}

/** Reads only IFD0, its ExifIFD, and Apple's ContentIdentifier; never scans arbitrary bytes. */
int image_live_identifier_exif(const unsigned char *data, size_t size,
                               char identifier[IMAGE_LIVE_IDENTIFIER_SIZE])
{
    identifier[0] = '\0';
    if (size < 8 || (memcmp(data, "II", 2) && memcmp(data, "MM", 2))) {
        return -1;
    }
    Directory tiff = {data, size, data[0] == 'I'};
    if (read16(&tiff, 2) != 42) {
        return -1;
    }
    size_t entry;
    int found = find_entry(&tiff, read32(&tiff, 4), 0x8769, &entry);
    if (found != 1) {
        return found;
    }
    if (read16(&tiff, entry + 2) != 4 || read32(&tiff, entry + 4) != 1) {
        return -1;
    }
    found = find_entry(&tiff, read32(&tiff, entry + 8), 0x927c, &entry);
    if (found != 1) {
        return found;
    }
    size_t length;
    const unsigned char *note = entry_bytes(&tiff, entry, 7, &length);
    return note ? apple_identifier(note, length, identifier) : -1;
}
