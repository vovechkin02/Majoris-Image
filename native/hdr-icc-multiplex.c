#include "binary-fields.h"
#include "hdr-icc-device.h"
#include "hdr-icc-multiplex.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "hdr-icc-mpe.h"
#include "hdr-icc-pcs.h"

#define MAX_PROFILE_BYTES (16u * 1024u * 1024u)
#define MAX_VISUALIZATION_BYTES (1024u * 1024u)
#define MAX_MCS_CHANNELS 32u
#define MAX_MPE_ELEMENTS 32u
#define MAX_NAME_BYTES 256u

/** Borrows one validated ICC tag or element. */
typedef struct {
    const uint8_t *data;
    size_t size;
} Tag;

/** Borrows one complete ICC.2 profile and its bounded directory. */
typedef struct {
    const uint8_t *data;
    size_t size;
    unsigned count;
    unsigned channels;
} Profile;

/** Owns the one-request visualization profile bytes. */
typedef struct {
    size_t size;
    uint8_t data[];
} Visualization;

static _Atomic(Visualization *) request_visualization;

/** Writes one IEEE binary32 matrix value. */
static void put_float(uint8_t *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    image_write_be32(data, bits);
}

/** Reads one bounded complete profile directory, rejecting duplicate or overlapping tags. */
static bool inspect(const void *data, size_t size, Profile *profile)
{
    const uint8_t *bytes = data;
    if (!bytes || size < 132 || size > MAX_PROFILE_BYTES || image_read_be32(bytes) != size ||
        bytes[8] != 5 || memcmp(bytes + 36, "acsp", 4) ||
        memcmp(bytes + 116, "mc", 2) || image_read_be32(bytes + 124)) {
        return false;
    }
    unsigned channels = image_read_be16(bytes + 118), count = image_read_be32(bytes + 128);
    if (!channels || channels > MAX_MCS_CHANNELS || !count || count > 1024 ||
        count > (size - 132) / 12) {
        return false;
    }
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = bytes + 132 + 12 * i;
        size_t offset = image_read_be32(entry + 4), length = image_read_be32(entry + 8);
        if (offset % 4 || offset < 132 + 12 * count || offset > size ||
            length < 8 || length > size - offset) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            const uint8_t *previous = bytes + 132 + 12 * j;
            size_t start = image_read_be32(previous + 4), end = start + image_read_be32(previous + 8);
            if (!memcmp(entry, previous, 4) ||
                (offset < end && start < offset + length &&
                 (offset != start || offset + length != end))) {
                return false;
            }
        }
    }
    *profile = (Profile){bytes, size, count, channels};
    return true;
}

/** Finds a unique tag after the complete profile envelope has been validated. */
static Tag find_tag(Profile profile, const char *name)
{
    for (unsigned i = 0; i < profile.count; i++) {
        const uint8_t *entry = profile.data + 132 + 12 * i;
        if (!memcmp(entry, name, 4)) {
            return (Tag){profile.data + image_read_be32(entry + 4), image_read_be32(entry + 8)};
        }
    }
    return (Tag){0};
}

/** Identifies only material devices whose original samples can be transported safely. */
unsigned image_hdr_icc_material_channels(const void *data, size_t size)
{
    const uint8_t *bytes = data;
    if (!bytes || size < 132 || size > MAX_PROFILE_BYTES || image_read_be32(bytes) != size ||
        bytes[8] != 5 || memcmp(bytes + 36, "acsp", 4) ||
        !image_read_be16(bytes + 118) || image_read_be16(bytes + 118) > MAX_MCS_CHANNELS ||
        (memcmp(bytes + 12, "mid ", 4) && memcmp(bytes + 12, "scnr", 4)) ||
        memcmp(bytes + 116, "mc", 2)) {
        return 0;
    }
    return image_hdr_icc_device_channels(bytes + 16);
}

/** Identifies the original RGB material input contract used by the HDR CICP path. */
bool image_hdr_icc_multiplex_source(const void *data, size_t size)
{
    return image_hdr_icc_material_channels(data, size) == 3 &&
        image_hdr_icc_device_is_rgb((const uint8_t *)data + 16);
}

/** Validates UTF-8 channel names, retaining case-sensitive byte identity. */
static bool valid_name(Tag name)
{
    if (!name.size || name.size > MAX_NAME_BYTES) {
        return false;
    }
    for (size_t i = 0; i < name.size;) {
        unsigned first = name.data[i++], extra, code, minimum;
        if (first < 0x80) {
            if (first < 0x20 || first == 0x7f) {
                return false;
            }
            continue;
        } else if (first >= 0xc2 && first <= 0xdf) {
            extra = 1;
            code = first & 31;
            minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            extra = 2;
            code = first & 15;
            minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            extra = 3;
            code = first & 7;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (extra > name.size - i) {
            return false;
        }
        while (extra--) {
            unsigned next = name.data[i++];
            if ((next & 0xc0) != 0x80) {
                return false;
            }
            code = (code << 6) | (next & 63);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
            return false;
        }
    }
    return true;
}

/** Resolves channel identifiers from the standard mcta tag array. */
static bool read_names(Profile profile, Tag names[MAX_MCS_CHANNELS])
{
    Tag tag = find_tag(profile, "mcta");
    size_t directory = 16 + 8 * profile.channels;
    if (!tag.data || tag.size < directory || memcmp(tag.data, "tary\0\0\0\0mcta", 12) ||
        image_read_be32(tag.data + 12) != profile.channels) {
        return false;
    }
    for (unsigned i = 0; i < profile.channels; i++) {
        size_t offset = image_read_be32(tag.data + 16 + 8 * i), size = image_read_be32(tag.data + 20 + 8 * i);
        if (offset % 4 || offset < directory || offset > tag.size || size < 9 ||
            size > tag.size - offset || memcmp(tag.data + offset, "utf8\0\0\0\0", 8)) {
            return false;
        }
        Tag name = {tag.data + offset + 8, size - 8};
        // Some producers include a terminating NUL; it is not part of the identifier.
        if (name.data[name.size - 1] == 0) {
            name.size--;
        }
        if (!valid_name(name)) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            size_t previous = image_read_be32(tag.data + 16 + 8 * j);
            size_t previous_size = image_read_be32(tag.data + 20 + 8 * j);
            if ((offset < previous + previous_size && previous < offset + size) ||
                (name.size == names[j].size && !memcmp(name.data, names[j].data, name.size))) {
                return false;
            }
        }
        names[i] = name;
    }
    return true;
}

/** Reads the standardized default values for unmatched destination channels. */
static bool read_defaults(Profile profile, float defaults[MAX_MCS_CHANNELS])
{
    Tag tag = find_tag(profile, "mdv ");
    if (!tag.data) {
        return true;
    }
    unsigned width;
    bool half = !memcmp(tag.data, "fl16", 4), single = !memcmp(tag.data, "fl32", 4);
    if (!memcmp(tag.data, "ui08", 4)) {
        width = 1;
    } else if (half || !memcmp(tag.data, "ui16", 4)) {
        width = 2;
    } else if (single) {
        width = 4;
    } else {
        return false;
    }
    if (image_read_be32(tag.data + 4) || tag.size != 8 + width * profile.channels) {
        return false;
    }
    for (unsigned i = 0; i < profile.channels; i++) {
        const uint8_t *value = tag.data + 8 + width * i;
        double sample;
        if (single) {
            uint32_t bits = image_read_be32(value);
            float number;
            memcpy(&number, &bits, sizeof(number));
            sample = number;
        } else if (half) {
            unsigned bits = image_read_be16(value), exponent = (bits >> 10) & 31;
            if (exponent == 31) {
                return false;
            }
            sample = exponent ? ldexp(1 + (bits & 1023) / 1024.0, (int)exponent - 15) :
                ldexp((double)(bits & 1023), -24);
            if (bits & 0x8000) {
                sample = -sample;
            }
        } else {
            sample = width == 1 ? value[0] / 255.0 : image_read_be16(value) / 65535.0;
        }
        if (!isfinite(sample) || fabs(sample) > 128) {
            return false;
        }
        defaults[i] = (float)sample;
    }
    return true;
}

/** Builds an affine channel routing matrix using names, defaults and both subset flags. */
static uint8_t *routing_matrix(Profile source, Profile target, size_t *length)
{
    Tag input[MAX_MCS_CHANNELS], output[MAX_MCS_CHANNELS];
    float defaults[MAX_MCS_CHANNELS] = {0};
    if (!read_names(source, input) || !read_names(target, output) ||
        !read_defaults(target, defaults)) {
        return NULL;
    }
    int routes[MAX_MCS_CHANNELS];
    uint32_t matched = 0;
    for (unsigned row = 0; row < target.channels; row++) {
        routes[row] = -1;
        for (unsigned column = 0; column < source.channels; column++) {
            if (output[row].size == input[column].size &&
                !memcmp(output[row].data, input[column].data, output[row].size)) {
                routes[row] = (int)column;
                matched |= UINT32_C(1) << column;
                break;
            }
        }
        if (routes[row] < 0 && (image_read_be32(target.data + 44) & 4)) {
            return NULL;
        }
    }
    uint32_t all = UINT32_MAX >> (32 - source.channels);
    if (!matched || ((image_read_be32(source.data + 44) & 4) && matched != all)) {
        return NULL;
    }
    *length = 12 + 4 * target.channels * (source.channels + 1);
    uint8_t *matrix = g_try_malloc0_n(1, *length);
    if (!matrix) {
        return NULL;
    }
    memcpy(matrix, "matf", 4);
    image_write_be32(matrix + 8, (source.channels << 16) | target.channels);
    for (unsigned row = 0; row < target.channels; row++) {
        if (routes[row] >= 0) {
            put_float(matrix + 12 + 4 * (row * source.channels + (unsigned)routes[row]), 1);
        } else {
            put_float(matrix + 12 + 4 * (source.channels * target.channels + row), defaults[row]);
        }
    }
    return matrix;
}

/** Collects contiguous MPE elements without trusting channel counts or offsets. */
static bool collect(Tag tag, unsigned inputs, unsigned outputs, Tag records[MAX_MPE_ELEMENTS],
    unsigned *count)
{
    if (!tag.data || tag.size < 24 || memcmp(tag.data, "mpet\0\0\0\0", 8) ||
        image_read_be16(tag.data + 8) != inputs || image_read_be16(tag.data + 10) != outputs) {
        return false;
    }
    unsigned elements = image_read_be32(tag.data + 12);
    if (!elements || elements > MAX_MPE_ELEMENTS - *count || elements > (tag.size - 16) / 8) {
        return false;
    }
    for (unsigned i = 0; i < elements; i++) {
        size_t offset = image_read_be32(tag.data + 16 + 8 * i), size = image_read_be32(tag.data + 20 + 8 * i);
        if (offset % 4 || offset < 16 + 8 * elements || offset > tag.size ||
            size < 12 || size > tag.size - offset) {
            return false;
        }
        const uint8_t *element = tag.data + offset;
        if (image_read_be16(element + 8) != inputs) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            size_t previous = image_read_be32(tag.data + 16 + 8 * j);
            size_t previous_size = image_read_be32(tag.data + 20 + 8 * j);
            if (offset < previous + previous_size && previous < offset + size &&
                (offset != previous || size != previous_size)) {
                return false;
            }
        }
        inputs = image_read_be16(element + 10);
        records[(*count)++] = (Tag){element, size};
    }
    return inputs == outputs;
}

/** Serializes the composed elements into a bounded private MPE. */
static uint8_t *build_mpe(const Tag records[MAX_MPE_ELEMENTS], unsigned count,
    unsigned inputs, unsigned outputs, size_t *length)
{
    size_t bytes = 16 + 8 * count;
    for (unsigned i = 0; i < count; i++) {
        size_t padded = (records[i].size + 3) & ~(size_t)3;
        if (padded > MAX_PROFILE_BYTES - bytes) {
            return NULL;
        }
        bytes += padded;
    }
    uint8_t *result = g_try_malloc0_n(1, bytes);
    if (!result) {
        return NULL;
    }
    memcpy(result, "mpet", 4);
    image_write_be32(result + 8, (inputs << 16) | outputs);
    image_write_be32(result + 12, count);
    size_t cursor = 16 + 8 * count;
    for (unsigned i = 0; i < count; i++) {
        image_write_be32(result + 16 + 8 * i, (uint32_t)cursor);
        image_write_be32(result + 20 + 8 * i, (uint32_t)records[i].size);
        memcpy(result + cursor, records[i].data, records[i].size);
        cursor += (records[i].size + 3) & ~(size_t)3;
    }
    *length = bytes;
    return result;
}

/** Preserves explicit visualization colorimetry in a private device input profile. */
static uint8_t *build_profile(Profile source, Profile target, Tag mpe, bool spectral,
    size_t *length)
{
    const char *names[] = {"cicp", "wtpt", "lumi", "D2B1", "svcn", "swpt", "c2sp", "s2cp"};
    Tag tags[8] = {find_tag(source, "cicp"), find_tag(target, "wtpt"),
        find_tag(target, "lumi"), mpe};
    bool rgb = image_hdr_icc_device_is_rgb(source.data + 16);
    if ((rgb && (tags[0].size != 12 || memcmp(tags[0].data, "cicp\0\0\0\0", 8) ||
        tags[0].data[8] != 2 || (tags[0].data[9] != 16 && tags[0].data[9] != 18) ||
        tags[0].data[10] || tags[0].data[11] != 1)) ||
        (!rgb && tags[0].data) || tags[1].size != 20 ||
        tags[2].size != 20 || memcmp(tags[1].data, "XYZ \0\0\0\0", 8) ||
        memcmp(tags[2].data, "XYZ \0\0\0\0", 8)) {
        return NULL;
    }
    // The visualization's PCS white and reference illuminant must agree for
    // the direct D50 contract; custom connections go through PCS projection.
    if (!spectral && !find_tag(target, "svcn").data && !find_tag(target, "c2sp").data &&
        !find_tag(target, "s2cp").data) {
        const uint32_t d50[] = {0xf6d6, 0x10000, 0xd32d};
        for (unsigned c = 0; c < 3; c++) {
            if (fabs((double)image_read_be32(tags[1].data + 8 + 4 * c) - d50[c]) > 327 ||
                fabs((double)image_read_be32(target.data + 68 + 4 * c) - d50[c]) > 327) {
                return NULL;
            }
        }
    }
    // The existing HDR adapter consumes explicit absolute reference luminance.
    uint32_t white = image_read_be32(tags[2].data + 12);
    if (white < 100u * 65536 || white > 10000u * 65536) {
        return NULL;
    }
    unsigned count = rgb ? 4 : 3;
    for (unsigned i = 4; i < 8; i++) {
        tags[i] = find_tag(target, names[i]);
        count += tags[i].data != NULL;
    }
    size_t bytes = 132 + 12 * count;
    for (unsigned i = 0; i < 8; i++) {
        size_t padded = (tags[i].size + 3) & ~(size_t)3;
        if (padded > MAX_PROFILE_BYTES - bytes) {
            return NULL;
        }
        bytes += padded;
    }
    uint8_t *result = g_try_malloc0_n(1, bytes);
    if (!result) {
        return NULL;
    }
    memcpy(result, target.data, 128);
    memcpy(result + 12, rgb ? "mntr" : "scnr", 4);
    memcpy(result + 16, source.data + 16, 4);
    memcpy(result + 20, "XYZ ", 4);
    image_write_be32(result, (uint32_t)bytes);
    image_write_be32(result + 44, image_read_be32(target.data + 44) & 8);
    image_write_be32(result + 64, 1);
    memset(result + 84, 0, 16);
    memset(result + 116, 0, 12);
    if (!spectral) {
        memset(result + 100, 0, 16);
    }
    image_write_be32(result + 128, count);
    size_t cursor = 132 + 12 * count;
    unsigned entry = 0;
    for (unsigned i = 0; i < 8; i++) {
        if (!tags[i].data) {
            continue;
        }
        uint8_t *record = result + 132 + 12 * entry++;
        memcpy(record, names[i], 4);
        image_write_be32(record + 4, (uint32_t)cursor);
        image_write_be32(record + 8, (uint32_t)tags[i].size);
        memcpy(result + cursor, tags[i].data, tags[i].size);
        cursor += (tags[i].size + 3) & ~(size_t)3;
    }
    *length = bytes;
    return result;
}

/** Composes a source device-to-material chain with the supplied material-to-PCS visualization. */
uint8_t *image_hdr_icc_multiplex_compose(const void *source, size_t source_size,
    const void *visualization, size_t visualization_size, size_t *result_size)
{
    Profile input, output;
    unsigned inputs = image_hdr_icc_material_channels(source, source_size);
    if (!result_size || !inputs ||
        !inspect(source, source_size, &input) || !inspect(visualization, visualization_size, &output) ||
        memcmp(output.data + 12, "mvis", 4)) {
        return NULL;
    }
    Tag from = find_tag(input, "A2M0"), to = find_tag(output, "M2B1");
    bool spectral = !to.data;
    if (spectral) {
        to = find_tag(output, "M2S1");
    }
    unsigned channels = spectral ? image_read_be16(output.data + 102) : 3;
    if ((!spectral && memcmp(output.data + 20, "XYZ ", 4)) ||
        !channels || channels > 128 || !from.data || !to.data) {
        return NULL;
    }
    size_t matrix_size;
    uint8_t *matrix = routing_matrix(input, output, &matrix_size);
    if (!matrix) {
        return NULL;
    }
    Tag records[MAX_MPE_ELEMENTS];
    unsigned count = 0;
    bool ok = collect(from, inputs, input.channels, records, &count) && count < MAX_MPE_ELEMENTS;
    if (ok) {
        records[count++] = (Tag){matrix, matrix_size};
        ok = collect(to, output.channels, channels, records, &count);
    }
    size_t mpe_size = 0;
    uint8_t *mpe = ok ? build_mpe(records, count, inputs, channels, &mpe_size) : NULL;
    g_free(matrix);
    if (!mpe) {
        return NULL;
    }
    // Validate direct colorimetric programs here; spectral-only terminal elements
    // are validated after conversion to the existing bounded XYZ contract.
    if (!spectral && !image_hdr_icc_mpe_supported_device(mpe, mpe_size, inputs)) {
        g_free(mpe);
        return NULL;
    }
    size_t size;
    uint8_t *profile = build_profile(input, output, (Tag){mpe, mpe_size}, spectral, &size);
    g_free(mpe);
    if (!profile) {
        return NULL;
    }
    if (image_hdr_icc_pcs_requires_projection(profile, size)) {
        uint8_t *projected = image_hdr_icc_pcs_project(profile, size, &size);
        g_free(profile);
        profile = projected;
    } else if (spectral) {
        g_free(profile);
        profile = NULL;
    }
    if (profile) {
        *result_size = size;
    }
    return profile;
}

/** Installs an immutable validated visualization profile once for this isolated worker. */
bool image_hdr_icc_multiplex_configure(const uint8_t *profile, size_t size)
{
    Profile inspected;
    Tag names[MAX_MCS_CHANNELS];
    float defaults[MAX_MCS_CHANNELS] = {0};
    if (size > MAX_VISUALIZATION_BYTES || !inspect(profile, size, &inspected) ||
        memcmp(profile + 12, "mvis", 4) || !read_names(inspected, names) ||
        !read_defaults(inspected, defaults) ||
        (!find_tag(inspected, "M2B1").data && !find_tag(inspected, "M2S1").data)) {
        return false;
    }
    Visualization *config = g_try_malloc(sizeof(*config) + size);
    if (!config) {
        return false;
    }
    config->size = size;
    memcpy(config->data, profile, size);
    Visualization *expected = NULL;
    if (!atomic_compare_exchange_strong(&request_visualization, &expected, config)) {
        g_free(config);
        return false;
    }
    return true;
}

/** Resolves a material profile using only the caller's immutable visualization profile. */
uint8_t *image_hdr_icc_multiplex_resolve(const void *source, size_t size, size_t *result_size)
{
    Visualization *config = atomic_load(&request_visualization);
    return config ? image_hdr_icc_multiplex_compose(source, size, config->data, config->size,
        result_size) : NULL;
}
