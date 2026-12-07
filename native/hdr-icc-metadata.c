#include "hdr-icc-metadata.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_PROFILE_BYTES (4u * 1024u * 1024u)
#define MAX_PROFILE_TAGS 256u
#define MAX_DICTIONARY_RECORDS 256u
#define MAX_NUMBER_TEXT 96u

/** Reads an unsigned network-order integer from a validated span. */
static uint32_t read32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Stores a network-order integer. */
static void put32(uint8_t *data, uint32_t value)
{
    data[0] = value >> 24;
    data[1] = value >> 16;
    data[2] = value >> 8;
    data[3] = value;
}

/** Identifies an exactly representable D65 mastering display without approximation. */
static unsigned mastering_primaries(const uint8_t data[24])
{
    const char *names[] = {"srgb", "rec2020", "display-p3"};
    const unsigned codes[] = {1, 9, 12};
    for (unsigned i = 0; i < sizeof(codes) / sizeof(codes[0]); i++) {
        uint8_t reference[24], ignored[8];
        if (image_codec_hdr_metadata_pack(names[i], 0, 1000, 0, 0, reference, ignored) &&
            !memcmp(reference, data, 16)) {
            return codes[i];
        }
    }
    return 0;
}

/** Writes an ASCII string as a length-delimited UTF-16BE dictionary field. */
static bool append_string(uint8_t *tag, size_t capacity, size_t *cursor,
    uint8_t *record, const char *value)
{
    size_t length = strlen(value) * 2;
    if (*cursor > capacity || length > capacity - *cursor) {
        return false;
    }
    put32(record, (uint32_t)*cursor);
    put32(record + 4, (uint32_t)length);
    for (const char *p = value; *p; p++) {
        tag[(*cursor)++] = 0;
        tag[(*cursor)++] = (uint8_t)*p;
    }
    return true;
}

/** Appends a registry name/value record using locale-independent fixed decimal units. */
static bool append_levels(uint8_t *tag, size_t capacity, size_t *cursor, uint8_t *record,
    const char *name, const uint8_t *levels, unsigned primaries)
{
    uint32_t first = read32(levels), second = read32(levels + 4);
    char value[64];
    int written = snprintf(value, sizeof(value), "%u.%04u,%u.%04u,%u",
        first / 10000, first % 10000, second / 10000, second % 10000, primaries);
    return written > 0 && (size_t)written < sizeof(value) &&
        append_string(tag, capacity, cursor, record, name) &&
        append_string(tag, capacity, cursor, record + 8, value);
}

/** Encodes only registered metadata names, without adding private TIFF tags. */
bool image_hdr_icc_metadata_encode(const uint8_t *mdcv, const uint8_t *clli,
    uint8_t *tag, size_t capacity, size_t *size)
{
    unsigned count = (mdcv != NULL) + (clli != NULL);
    unsigned primaries = mdcv ? mastering_primaries(mdcv) : 0;
    if (!tag || !size || !count || capacity < 16 + 16 * count ||
        capacity > MAX_PROFILE_BYTES ||
        (mdcv && (!primaries || !image_codec_hdr_valid_mastering(mdcv))) ||
        (clli && !image_codec_hdr_valid_content_light(clli))) {
        return false;
    }
    size_t cursor = 16 + 16 * count;
    memset(tag, 0, cursor);
    memcpy(tag, "dict", 4);
    put32(tag + 8, count);
    put32(tag + 12, 16);
    unsigned index = 0;
    if (mdcv && !append_levels(tag, capacity, &cursor, tag + 16 + 16 * index++,
        "MDCV", mdcv + 16, primaries)) {
        return false;
    }
    if (clli && !append_levels(tag, capacity, &cursor, tag + 16 + 16 * index,
        "CLL", clli, 9)) {
        return false;
    }
    *size = cursor;
    return true;
}

/** Validates an offset/length pair without allowing access to the directory itself. */
static bool valid_span(const uint8_t *pair, size_t start, size_t size, bool optional)
{
    uint32_t offset = read32(pair), length = read32(pair + 4);
    if (!offset) {
        return optional && !length;
    }
    return offset >= start && offset <= size && length <= size - offset;
}

/** Compares a length-delimited UTF-16BE name to a registry signature. */
static bool name_matches(const uint8_t *name, size_t length, const char *expected)
{
    if (length != strlen(expected) * 2) {
        return false;
    }
    for (size_t i = 0; i < length / 2; i++) {
        if (name[2 * i] || name[2 * i + 1] != (uint8_t)expected[i]) {
            return false;
        }
    }
    return true;
}

/** Parses the ICC decimal grammar independently of the process locale. */
static bool parse_number(const char **cursor, double *value)
{
    const char *p = *cursor;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    bool negative = *p == '-';
    if (*p == '+' || *p == '-') {
        p++;
    }
    double mantissa = 0, divisor = 1;
    bool decimal = false, digit = false;
    while ((*p >= '0' && *p <= '9') || (*p == '.' && !decimal)) {
        if (*p == '.') {
            decimal = true;
        } else {
            digit = true;
            mantissa = mantissa * 10 + (*p - '0');
            if (decimal) {
                divisor *= 10;
            }
        }
        p++;
    }
    if (!digit) {
        return false;
    }
    int exponent = 0;
    if (*p == 'e' || *p == 'E') {
        p++;
        bool inverse = *p == '-';
        if (*p == '+' || *p == '-') {
            p++;
        }
        unsigned digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 2) {
            exponent = exponent * 10 + (*p++ - '0');
            digits++;
        }
        if (!digits) {
            return false;
        }
        exponent = inverse ? -exponent : exponent;
    }
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    *value = (negative ? -1 : 1) * mantissa / divisor * pow(10, exponent);
    *cursor = p;
    return isfinite(*value);
}

/** Decodes three registry numeric fields with strict ASCII, range, and arity checks. */
static bool read_levels(const uint8_t *data, size_t length, double values[3])
{
    if (!length || length % 2 || length / 2 >= MAX_NUMBER_TEXT) {
        return false;
    }
    char text[MAX_NUMBER_TEXT];
    for (size_t i = 0; i < length / 2; i++) {
        if (data[i * 2] || !data[i * 2 + 1] || data[i * 2 + 1] > 127) {
            return false;
        }
        text[i] = (char)data[i * 2 + 1];
    }
    text[length / 2] = 0;
    const char *cursor = text;
    for (unsigned i = 0; i < 3; i++) {
        if (!parse_number(&cursor, &values[i]) || values[i] < 0 ||
            (i < 2 ? values[i] > 10000 || *cursor++ != ',' :
                values[i] > 255 || floor(values[i]) != values[i] || *cursor)) {
            return false;
        }
    }
    return true;
}

/** Maps registered fields to normalized metadata only when their basis is representable. */
static bool read_dictionary(const uint8_t *tag, size_t size, ImageHdrPngMetadata *metadata)
{
    if (size < 16 || memcmp(tag, "dict\0\0\0\0", 8)) {
        return false;
    }
    unsigned count = read32(tag + 8), width = read32(tag + 12);
    if ((width != 16 && width != 24 && width != 32) || count > MAX_DICTIONARY_RECORDS ||
        count > (size - 16) / width) {
        return false;
    }
    size_t start = 16 + (size_t)count * width;
    bool seen_mastering = false, seen_light = false;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *record = tag + 16 + (size_t)i * width;
        if (!valid_span(record, start, size, false) || !read32(record + 4) ||
            read32(record + 4) % 2 || !valid_span(record + 8, start, size, true) ||
            read32(record + 12) % 2) {
            return false;
        }
        for (unsigned j = 16; j < width; j += 8) {
            if (!valid_span(record + j, start, size, true)) {
                return false;
            }
        }
        const uint8_t *name = tag + read32(record);
        bool mastering = name_matches(name, read32(record + 4), "MDCV");
        bool light = name_matches(name, read32(record + 4), "CLL");
        if (!mastering && !light) {
            continue;
        }
        double values[3];
        if ((mastering && seen_mastering) || (light && seen_light) ||
            !read_levels(tag + read32(record + 8), read32(record + 12), values)) {
            return false;
        }
        if (mastering) {
            seen_mastering = true;
            const char *display = values[2] == 1 ? "srgb" : values[2] == 9 ? "rec2020" :
                values[2] == 12 ? "display-p3" : NULL;
            // Unrepresentable or unknown primaries are not guessed from the image ICC.
            if (display && values[0] > 0) {
                uint8_t unused[8];
                if (!image_codec_hdr_metadata_pack(display, values[1], values[0], 0, 0,
                    metadata->mdcv, unused) || !image_codec_hdr_valid_mastering(metadata->mdcv)) {
                    return false;
                }
                metadata->has_mdcv = true;
            }
        } else {
            seen_light = true;
            // The current normalized content-light contract measures Rec.2020 maxRGB.
            if (values[2] == 9 && (values[0] || values[1])) {
                put32(metadata->clli, (uint32_t)lround(values[0] * 10000));
                put32(metadata->clli + 4, (uint32_t)lround(values[1] * 10000));
                if (!image_codec_hdr_valid_content_light(metadata->clli)) {
                    return false;
                }
                metadata->has_clli = true;
            }
        }
    }
    return true;
}

/** Reads the ICC meta tag after validating the directory, bounds, and duplicate identity. */
bool image_hdr_icc_metadata_read(const void *profile, size_t size, ImageHdrPngMetadata *metadata)
{
    const uint8_t *data = profile;
    if (!data || !metadata || size < 132 || size > MAX_PROFILE_BYTES ||
        read32(data) != size || memcmp(data + 36, "acsp", 4)) {
        return false;
    }
    unsigned count = read32(data + 128);
    if (count > MAX_PROFILE_TAGS || count > (size - 132) / 12) {
        return false;
    }
    size_t start = 132 + (size_t)count * 12;
    const uint8_t *tag = NULL;
    size_t length = 0;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *record = data + 132 + (size_t)i * 12;
        if (!valid_span(record + 4, start, size, false) || read32(record + 4) % 4 ||
            read32(record + 8) < 8) {
            return false;
        }
        uint32_t offset = read32(record + 4), extent = read32(record + 8);
        for (unsigned previous = 0; previous < i; previous++) {
            const uint8_t *other = data + 132 + (size_t)previous * 12;
            uint32_t prior_offset = read32(other + 4), prior_size = read32(other + 8);
            bool overlap = offset < prior_offset + prior_size && prior_offset < offset + extent;
            if (!memcmp(record, other, 4) || (overlap &&
                (offset != prior_offset || extent != prior_size))) {
                return false;
            }
        }
        if (!memcmp(record, "meta", 4)) {
            if (tag) {
                return false;
            }
            tag = data + read32(record + 4);
            length = read32(record + 8);
        }
    }
    ImageHdrPngMetadata parsed = {0};
    if (tag && !read_dictionary(tag, length, &parsed)) {
        return false;
    }
    *metadata = parsed;
    return true;
}
