#include <stdint.h>
#include <string.h>

#include "decode-private.h"

/** A borrowed ISO BMFF box payload used only to locate the tone-map color property. */
typedef struct ColorBox {
    /** Four-character box type. */
    uint32_t type;
    /** Borrowed payload, excluding the box header. */
    const uint8_t *data;
    /** Bounded payload length. */
    size_t size;
} ColorBox;

/** Reads one big-endian unsigned integer of at most four bytes. */
static uint32_t
color_word(const uint8_t *data, size_t length)
{
    uint32_t value = 0;
    for (size_t index = 0; index < length; index++) {
        value = (value << 8) | data[index];
    }
    return value;
}

/** Advances within a bounded sibling-box range, including extended sizes. */
static int
next_color_box(const uint8_t **data, size_t *size, ColorBox *box)
{
    if (*size < 8) {
        return STATUS_INVALID;
    }
    uint64_t length = color_word(*data, 4);
    size_t header = 8;
    if (length == 1) {
        if (*size < 16) {
            return STATUS_INVALID;
        }
        length = ((uint64_t)color_word(*data + 8, 4) << 32) | color_word(*data + 12, 4);
        header = 16;
    } else if (!length) {
        length = *size;
    }
    if (length < header || length > *size) {
        return STATUS_INVALID;
    }
    box->type = color_word(*data + 4, 4);
    box->data = *data + header;
    box->size = (size_t)length - header;
    *data += (size_t)length;
    *size -= (size_t)length;
    return 0;
}

/** Finds a unique child of the specified type in a bounded box range. */
static int
find_color_box(const uint8_t *data, size_t size, const char type[4], ColorBox *result)
{
    int found = 0;
    while (size) {
        ColorBox box;
        int status = next_color_box(&data, &size, &box);
        if (status != 0) {
            return status;
        }
        if (box.type == color_word((const uint8_t *)type, 4)) {
            if (found) {
                return STATUS_INVALID;
            }
            *result = box;
            found = 1;
        }
    }
    return found ? 0 : STATUS_UNSUPPORTED;
}

/** Collects only the property indices associated with the requested tone-map item. */
static int
color_associations(const ColorBox *association, uint32_t item, uint8_t indices[32768])
{
    const uint8_t *data = association->data;
    size_t size = association->size;
    if (size < 8 || data[0] > 1 || (color_word(data + 1, 3) & ~1U)) {
        return STATUS_INVALID;
    }
    size_t id_size = data[0] ? 4 : 2;
    size_t index_size = data[3] & 1 ? 2 : 1;
    uint32_t entries = color_word(data + 4, 4);
    data += 8;
    size -= 8;
    if (entries > 65536) {
        return STATUS_LIMIT;
    }
    for (uint32_t entry = 0; entry < entries; entry++) {
        if (size < id_size + 1) {
            return STATUS_INVALID;
        }
        uint32_t id = color_word(data, id_size);
        unsigned int count = data[id_size];
        data += id_size + 1;
        size -= id_size + 1;
        if (size < count * index_size) {
            return STATUS_INVALID;
        }
        for (unsigned int index = 0; index < count; index++) {
            uint32_t property = color_word(data, index_size) & (index_size == 2 ? 0x7fff : 0x7f);
            if (id == item && property) {
                indices[property] = 1;
            }
            data += index_size;
            size -= index_size;
        }
    }
    return size ? STATUS_INVALID : 0;
}

/** Resolves alternate-space RGB axes from the tone-map item's associated colr properties. */
int
heif_gain_color(const uint8_t *data, size_t size, uint32_t item, unsigned int *primaries,
                const uint8_t **profile, size_t *profile_size)
{
    // libheif owns item decoding and references. Its 1.19 raw-property API does not
    // expose known colr boxes on derived tone-map items, so inspect only iprp here.
    ColorBox meta, properties, container;
    int status = find_color_box(data, size, "meta", &meta);
    if (status != 0) {
        return status;
    }
    if (meta.size < 4 || color_word(meta.data, 4)) {
        return STATUS_INVALID;
    }
    status = find_color_box(meta.data + 4, meta.size - 4, "iprp", &properties);
    if (status != 0) {
        return status;
    }
    status = find_color_box(properties.data, properties.size, "ipco", &container);
    if (status != 0) {
        return status;
    }
    uint8_t indices[32768] = {0};
    data = properties.data;
    size = properties.size;
    while (size) {
        ColorBox box;
        status = next_color_box(&data, &size, &box);
        if (status != 0) {
            return status;
        }
        if (box.type == color_word((const uint8_t *)"ipma", 4)) {
            status = color_associations(&box, item, indices);
            if (status != 0) {
                return status;
            }
        }
    }
    const uint8_t *icc = NULL;
    size_t icc_size = 0;
    unsigned int nclx = 0;
    int has_nclx = 0;
    unsigned int index = 0;
    data = container.data;
    size = container.size;
    while (size) {
        ColorBox box;
        status = next_color_box(&data, &size, &box);
        if (status != 0 || ++index >= sizeof indices) {
            return STATUS_INVALID;
        }
        if (!indices[index] || box.type != color_word((const uint8_t *)"colr", 4)) {
            continue;
        }
        if (box.size < 4) {
            return STATUS_INVALID;
        }
        if (!memcmp(box.data, "nclx", 4)) {
            if (has_nclx || box.size != 11) {
                return STATUS_INVALID;
            }
            has_nclx = 1;
            nclx = color_word(box.data + 4, 2);
        } else if (!memcmp(box.data, "prof", 4) || !memcmp(box.data, "rICC", 4)) {
            if (icc || box.size - 4 > MAX_ICC_BYTES) {
                return STATUS_INVALID;
            }
            icc = box.data + 4;
            icc_size = box.size - 4;
        } else {
            return STATUS_UNSUPPORTED;
        }
    }
    for (unsigned int remaining = index + 1; remaining < sizeof indices; remaining++) {
        if (indices[remaining]) {
            return STATUS_INVALID;
        }
    }
    if (icc) {
        *profile = icc;
        *profile_size = icc_size;
        return icc_gain_primaries(icc, icc_size, primaries);
    }
    if (!has_nclx || (nclx != 1 && nclx != 9 && nclx != 12)) {
        return STATUS_UNSUPPORTED;
    }
    *primaries = nclx;
    return 0;
}
