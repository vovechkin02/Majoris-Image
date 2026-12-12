#define _POSIX_C_SOURCE 200809L

#include "binary-fields.h"
#include "heif-sequence-metadata.h"

#include <string.h>
#include <sys/types.h>

#include <glib.h>

#define MAX_FILE_BYTES (256u * 1024u * 1024u)
#define MAX_MOOV_BYTES (16u * 1024u * 1024u)
#define MAX_FRAMES 128u
#define MAX_BOXES 4096u

/** Borrows one validated, ordinary-size ISO-BMFF box. */
typedef struct {
    const uint8_t *data;
    size_t size;
} Box;

/** Owns a bounded box construction buffer. */
typedef struct {
    uint8_t *data;
    size_t size;
    size_t capacity;
} Buffer;

/** Represents a generated file's media-data extent. */
typedef struct {
    uint64_t start;
    uint64_t end;
} Extent;

/** Appends bytes with a hard allocation bound, preserving the buffer on failure. */
static bool append(Buffer *buffer, const void *data, size_t size)
{
    if (size > MAX_MOOV_BYTES - buffer->size) {
        return false;
    }
    size_t needed = buffer->size + size;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 256;
        while (capacity < needed) {
            capacity *= 2;
        }
        uint8_t *bytes = g_try_realloc(buffer->data, capacity);
        if (!bytes) {
            return false;
        }
        buffer->data = bytes;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->size, data, size);
    buffer->size = needed;
    return true;
}

/** Appends an unsigned box field. */
static bool number(Buffer *buffer, uint32_t value)
{
    uint8_t bytes[4];
    image_write_be32(bytes, value);
    return append(buffer, bytes, sizeof(bytes));
}

/** Appends an ordinary box header and records its size field for finalization. */
static bool begin(Buffer *buffer, const char *type, size_t *position)
{
    *position = buffer->size;
    return number(buffer, 0) && append(buffer, type, 4);
}

/** Finalizes a previously opened box. */
static void end(Buffer *buffer, size_t position)
{
    image_write_be32(buffer->data + position, (uint32_t)(buffer->size - position));
}

/** Reads the next non-extended child from a bounded parent. */
static bool next(Box parent, size_t *offset, Box *child)
{
    if (*offset > parent.size || parent.size - *offset < 8) {
        return false;
    }
    const uint8_t *data = parent.data + *offset;
    size_t size = image_read_be32(data);
    if (size < 8 || size > parent.size - *offset) {
        return false;
    }
    *child = (Box){data, size};
    *offset += size;
    return true;
}

/** Compares a checked box type. */
static bool is_type(Box box, const char *type)
{
    return box.data && !memcmp(box.data + 4, type, 4);
}

/** Resolves a unique ordinary child and validates the entire sibling envelope. */
static Box find(Box parent, const char *type)
{
    Box result = {0}, child;
    if (!parent.data) {
        return result;
    }
    size_t offset = 8;
    unsigned count = 0;
    while (offset < parent.size) {
        if (++count > MAX_BOXES || !next(parent, &offset, &child)) {
            return (Box){0};
        }
        if (is_type(child, type)) {
            if (result.data) {
                return (Box){0};
            }
            result = child;
        }
    }
    return result;
}

/** Copies siblings and replaces one exact child, updating the enclosing size. */
static bool replace(Box parent, Box old, const Buffer *replacement, Buffer *output)
{
    if (!old.data || old.data < parent.data + 8 || old.data + old.size > parent.data + parent.size) {
        return false;
    }
    size_t prefix = (size_t)(old.data - parent.data);
    size_t position = output->size;
    if (!append(output, parent.data, prefix) ||
        !append(output, replacement->data, replacement->size) ||
        !append(output, old.data + old.size, parent.size - prefix - old.size)) {
        return false;
    }
    end(output, position);
    return true;
}

/** Checks whether the encoded sample lies inside one original media-data box. */
static bool inside_media(uint64_t offset, uint32_t size, const Extent *extents, unsigned count)
{
    for (unsigned i = 0; i < count; i++) {
        if (offset >= extents[i].start && offset <= extents[i].end &&
            size && size <= extents[i].end - offset) {
            return true;
        }
    }
    return false;
}

/** Resolves sample offsets from the encoder's original chunk and sample tables. */
static bool sample_offsets(Box stsc, Box stco, Box stsz, unsigned count,
    const Extent *extents, unsigned extent_count, uint32_t offsets[MAX_FRAMES])
{
    if (stsc.size < 28 || stco.size < 20 || stsz.size < 20 ||
        image_read_be32(stsc.data + 8) || image_read_be32(stco.data + 8) || image_read_be32(stsz.data + 8)) {
        return false;
    }
    unsigned runs = image_read_be32(stsc.data + 12), chunks = image_read_be32(stco.data + 12);
    unsigned stride = is_type(stco, "co64") ? 8 : 4;
    uint32_t fixed_size = image_read_be32(stsz.data + 12);
    if (!runs || runs > count || !chunks || chunks > count ||
        stsc.size != 16 + 12 * runs || stco.size != 16 + stride * chunks ||
        image_read_be32(stsz.data + 16) != count || stsz.size != 20 + (fixed_size ? 0 : 4 * count)) {
        return false;
    }
    for (unsigned i = 0; i < runs; i++) {
        const uint8_t *run = stsc.data + 16 + 12 * i;
        unsigned first = image_read_be32(run), samples = image_read_be32(run + 4);
        if ((!i && first != 1) || (i && first <= image_read_be32(run - 12)) || first > chunks ||
            !samples || samples > count || image_read_be32(run + 8) != 1) {
            return false;
        }
    }
    unsigned sample = 0, run = 0;
    for (unsigned chunk = 1; chunk <= chunks; chunk++) {
        if (run + 1 < runs && image_read_be32(stsc.data + 16 + 12 * (run + 1)) == chunk) {
            run++;
        }
        unsigned samples = image_read_be32(stsc.data + 20 + 12 * run);
        const uint8_t *entry = stco.data + 16 + stride * (chunk - 1);
        uint64_t offset = stride == 8 ? image_read_be64(entry) : image_read_be32(entry);
        if (samples > count - sample) {
            return false;
        }
        for (unsigned i = 0; i < samples; i++, sample++) {
            uint32_t size = fixed_size ? fixed_size : image_read_be32(stsz.data + 20 + 4 * sample);
            if (offset > UINT32_MAX || !inside_media(offset, size, extents, extent_count)) {
                return false;
            }
            offsets[sample] = (uint32_t)offset;
            offset += size;
        }
    }
    return sample == count;
}

/** Writes standard ISO-BMFF mastering and light-level sample-entry properties. */
static bool append_hdr(Buffer *output, const ImageHdrPngMetadata *metadata)
{
    if (metadata->has_mdcv) {
        if (!image_codec_hdr_valid_mastering(metadata->mdcv) || !number(output, 32) ||
            !append(output, "mdcv", 4) || !append(output, metadata->mdcv + 4, 8) ||
            !append(output, metadata->mdcv, 4) || !append(output, metadata->mdcv + 12, 12)) {
            return false;
        }
    }
    if (metadata->has_clli) {
        uint32_t cll = image_read_be32(metadata->clli), fall = image_read_be32(metadata->clli + 4);
        if (!cll || !fall || cll > 100000000 || fall > cll || cll % 10000 || fall % 10000 ||
            !number(output, 12) || !append(output, "clli", 4) ||
            !number(output, ((cll / 10000) << 16) | (fall / 10000))) {
            return false;
        }
    }
    return true;
}

/** Builds one visual sample description per frame, retaining codec configuration verbatim. */
static bool descriptions(Box stsd, const ImageHdrPngMetadata *frames, unsigned count,
    const uint8_t *nclx, Buffer *output)
{
    if (stsd.size < 16 + 86 || image_read_be32(stsd.data + 8) || image_read_be32(stsd.data + 12) != 1) {
        return false;
    }
    size_t cursor = 16;
    Box entry;
    if (!next(stsd, &cursor, &entry) || cursor != stsd.size || entry.size < 86 ||
        (!is_type(entry, "hvc1") && !is_type(entry, "hev1") && !is_type(entry, "av01"))) {
        return false;
    }
    size_t position;
    if (!begin(output, "stsd", &position) || !number(output, 0) || !number(output, count)) {
        return false;
    }
    for (unsigned i = 0; i < count; i++) {
        size_t start = output->size;
        if (!append(output, entry.data, 86)) {
            return false;
        }
        cursor = 86;
        Box child;
        bool has_nclx = false;
        while (cursor < entry.size) {
            if (!next(entry, &cursor, &child) ||
                (!is_type(child, "mdcv") && !is_type(child, "clli") &&
                    !append(output, child.data, child.size))) {
                return false;
            }
            if (nclx && is_type(child, "colr") && child.size >= 12 &&
                !memcmp(child.data + 8, "nclx", 4)) {
                if (has_nclx || child.size != 19 || memcmp(child.data + 12, nclx, 7)) {
                    return false;
                }
                has_nclx = true;
            }
        }
        if (nclx && !has_nclx && (!number(output, 19) ||
            !append(output, "colrnclx", 8) || !append(output, nclx, 7))) {
            return false;
        }
        if (!append_hdr(output, &frames[i])) {
            return false;
        }
        end(output, start);
    }
    end(output, position);
    return true;
}

/** Rebuilds only the description and chunk tables; media bytes and timing remain unchanged. */
static bool sample_table(Box stbl, const ImageHdrPngMetadata *frames, unsigned count,
    const uint8_t *nclx, const Extent *extents, unsigned extent_count, Buffer *output)
{
    Box stsd = find(stbl, "stsd"), stsc = find(stbl, "stsc"), stco = find(stbl, "stco");
    Box co64 = find(stbl, "co64"), stsz = find(stbl, "stsz");
    if (stco.data && co64.data) {
        return false;
    }
    if (!stco.data) {
        stco = co64;
    }
    uint32_t offsets[MAX_FRAMES];
    if (!sample_offsets(stsc, stco, stsz, count, extents, extent_count, offsets)) {
        return false;
    }
    size_t position;
    if (!begin(output, "stbl", &position)) {
        return false;
    }
    size_t cursor = 8;
    Box child;
    unsigned replaced = 0;
    while (cursor < stbl.size) {
        if (!next(stbl, &cursor, &child)) {
            return false;
        }
        if (is_type(child, "saio") || is_type(child, "saiz") || is_type(child, "senc")) {
            return false;
        }
        if (child.data == stsd.data) {
            if (!descriptions(stsd, frames, count, nclx, output)) {
                return false;
            }
            replaced++;
        } else if (child.data == stsc.data || child.data == stco.data) {
            bool mapping = child.data == stsc.data;
            size_t start;
            if (!begin(output, mapping ? "stsc" : "stco", &start) || !number(output, 0) ||
                !number(output, count)) {
                return false;
            }
            for (unsigned i = 0; i < count; i++) {
                if (mapping ? (!number(output, i + 1) || !number(output, 1) ||
                    !number(output, i + 1)) : !number(output, offsets[i])) {
                    return false;
                }
            }
            end(output, start);
            replaced++;
        } else if (!append(output, child.data, child.size)) {
            return false;
        }
    }
    end(output, position);
    return replaced == 3;
}

/** Resolves the sole image sequence track, excluding alpha and video tracks. */
static Box picture_track(Box moov)
{
    Box track = {0}, child;
    size_t cursor = 8;
    while (cursor < moov.size) {
        if (!next(moov, &cursor, &child)) {
            return (Box){0};
        }
        if (is_type(child, "trak")) {
            Box handler = find(find(child, "mdia"), "hdlr");
            if (!handler.data || handler.size < 20) {
                return (Box){0};
            }
            if (!memcmp(handler.data + 16, "pict", 4)) {
                if (track.data) {
                    return (Box){0};
                }
                track = child;
            }
        }
    }
    return track;
}

/** Rebuilds the ancestor chain while preserving every unrelated box. */
static bool rewrite_moov(Box moov, const ImageHdrPngMetadata *frames, unsigned count,
    const uint8_t *nclx, const Extent *extents, unsigned extent_count, Buffer *output)
{
    Box track = picture_track(moov), mdia = find(track, "mdia");
    Box minf = find(mdia, "minf"), stbl = find(minf, "stbl");
    if (!stbl.data) {
        return false;
    }
    Buffer table = {0}, media_info = {0}, media = {0}, picture = {0};
    bool ok = sample_table(stbl, frames, count, nclx, extents, extent_count, &table) &&
        replace(minf, stbl, &table, &media_info) && replace(mdia, minf, &media_info, &media) &&
        replace(track, mdia, &media, &picture) && replace(moov, track, &picture, output);
    g_free(table.data);
    g_free(media_info.data);
    g_free(media.data);
    g_free(picture.data);
    return ok;
}

/** Replaces a private encoder-generated moov without relocating any media-data offset. */
bool image_heif_sequence_metadata_write(const char *path, unsigned count,
    const ImageHdrPngMetadata *frames, const uint8_t *nclx)
{
    if (!path || !frames || count < 2 || count > MAX_FRAMES) {
        return false;
    }
    FILE *file = fopen(path, "r+b");
    if (!file) {
        return false;
    }
    bool ok = !fseeko(file, 0, SEEK_END);
    off_t length = ok ? ftello(file) : -1;
    ok = length > 0 && length <= MAX_FILE_BYTES;
    uint64_t cursor = 0, moov_offset = 0;
    uint8_t *data = NULL;
    Box moov = {0};
    Extent extents[MAX_FRAMES];
    unsigned extent_count = 0, boxes = 0;
    while (ok && cursor < (uint64_t)length) {
        uint8_t header[16];
        ok = ++boxes <= MAX_BOXES && (uint64_t)length - cursor >= 8 &&
            !fseeko(file, (off_t)cursor, SEEK_SET) && fread(header, 1, 8, file) == 8;
        if (!ok) {
            break;
        }
        uint64_t size = image_read_be32(header), head = 8;
        if (size == 1) {
            ok = (uint64_t)length - cursor >= 16 && fread(header + 8, 1, 8, file) == 8;
            if (!ok) {
                break;
            }
            size = image_read_be64(header + 8);
            head = 16;
        }
        if (size < head || size > (uint64_t)length - cursor || !memcmp(header + 4, "moof", 4)) {
            ok = false;
            break;
        }
        if (!memcmp(header + 4, "mdat", 4)) {
            if (extent_count == MAX_FRAMES) {
                ok = false;
                break;
            }
            extents[extent_count++] = (Extent){cursor + head, cursor + size};
        } else if (!memcmp(header + 4, "moov", 4)) {
            ok = !data && head == 8 && size <= MAX_MOOV_BYTES;
            if (!ok) {
                break;
            }
            data = g_try_malloc((size_t)size);
            ok = data && !fseeko(file, (off_t)cursor, SEEK_SET) &&
                fread(data, 1, (size_t)size, file) == size;
            moov = (Box){data, (size_t)size};
            moov_offset = cursor;
        }
        cursor += size;
    }
    Buffer replacement = {0};
    ok = ok && cursor == (uint64_t)length && data && extent_count &&
        rewrite_moov(moov, frames, count, nclx, extents, extent_count, &replacement) &&
        replacement.size <= MAX_FILE_BYTES - (uint64_t)length;
    if (ok) {
        // Keep the original moov's extent as a free box so all absolute offsets survive.
        // The caller discards this private output if either write or reopening fails.
        ok = !fseeko(file, length, SEEK_SET) &&
            fwrite(replacement.data, 1, replacement.size, file) == replacement.size &&
            !fflush(file) && !fseeko(file, (off_t)(moov_offset + 4), SEEK_SET) &&
            fwrite("free", 1, 4, file) == 4 && !fflush(file);
    }
    g_free(data);
    g_free(replacement.data);
    return fclose(file) == 0 && ok;
}

/** Parses an explicitly selected visual sample entry without trusting global metadata. */
static bool read_description(Box entry, ImageHdrPngMetadata *metadata)
{
    if (entry.size < 86 || (!is_type(entry, "av01") && !is_type(entry, "hvc1") &&
        !is_type(entry, "hev1"))) {
        return false;
    }
    size_t cursor = 86;
    Box child;
    while (cursor < entry.size) {
        if (!next(entry, &cursor, &child)) {
            return false;
        }
        if (is_type(child, "colr") && child.size >= 12 &&
            !memcmp(child.data + 8, "nclx", 4)) {
            // ISO-BMFF nclx stores 16-bit code points and a single full-range flag.
            if (metadata->has_cicp || child.size != 19 || child.data[12] ||
                child.data[14] || child.data[16] || (child.data[18] & 127)) {
                return false;
            }
            metadata->has_cicp = true;
            metadata->cicp[0] = child.data[13];
            metadata->cicp[1] = child.data[15];
            metadata->cicp[2] = child.data[17];
            metadata->cicp[3] = child.data[18] >> 7;
        } else if (is_type(child, "mdcv")) {
            if (metadata->has_mdcv || child.size != 32) {
                return false;
            }
            memcpy(metadata->mdcv, child.data + 16, 4);
            memcpy(metadata->mdcv + 4, child.data + 8, 8);
            memcpy(metadata->mdcv + 12, child.data + 20, 12);
            metadata->has_mdcv = image_codec_hdr_valid_mastering(metadata->mdcv);
            if (!metadata->has_mdcv) {
                return false;
            }
        } else if (is_type(child, "clli")) {
            if (metadata->has_clli || child.size != 12) {
                return false;
            }
            uint32_t levels = image_read_be32(child.data + 8);
            image_write_be32(metadata->clli, (levels >> 16) * 10000u);
            image_write_be32(metadata->clli + 4, (levels & 65535u) * 10000u);
            metadata->has_clli = image_codec_hdr_valid_content_light(metadata->clli);
            if (!metadata->has_clli) {
                return false;
            }
        }
    }
    return true;
}

/** Reads the canonical independent sample descriptions emitted by this writer. */
static bool read_sample_descriptions(Box moov, unsigned count, unsigned index,
    ImageHdrPngMetadata *metadata)
{
    Box track = picture_track(moov);
    Box stbl = find(find(find(track, "mdia"), "minf"), "stbl");
    Box stsd = find(stbl, "stsd"), stsc = find(stbl, "stsc"), stsz = find(stbl, "stsz");
    Box stco = find(stbl, "stco");
    if (stsd.size < 16 || stsc.size != 16 + 12 * count || stsz.size < 20 ||
        stco.size != 16 + 4 * count || image_read_be32(stsd.data + 8) || image_read_be32(stsc.data + 8) ||
        image_read_be32(stsz.data + 8) || image_read_be32(stco.data + 8) || image_read_be32(stsd.data + 12) != count ||
        image_read_be32(stsc.data + 12) != count || image_read_be32(stsz.data + 16) != count ||
        image_read_be32(stco.data + 12) != count || find(stbl, "ctts").data || find(stbl, "co64").data) {
        return false;
    }
    size_t cursor = 16;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *mapping = stsc.data + 16 + 12 * i;
        Box entry;
        ImageHdrPngMetadata current = {0};
        if (image_read_be32(mapping) != i + 1 || image_read_be32(mapping + 4) != 1 ||
            image_read_be32(mapping + 8) != i + 1 || !next(stsd, &cursor, &entry) ||
            !read_description(entry, &current)) {
            return false;
        }
        if (i == index) {
            *metadata = current;
        }
    }
    return cursor == stsd.size;
}

/** Detects an optional child even when duplicated, rejecting malformed sibling framing. */
static bool contains_child(Box parent, const char *type)
{
    if (!parent.data) {
        return false;
    }
    size_t cursor = 8;
    Box child;
    unsigned count = 0;
    while (cursor < parent.size) {
        if (++count > MAX_BOXES || !next(parent, &cursor, &child) || is_type(child, type)) {
            return true;
        }
    }
    return false;
}

/** Resolves a source sample description through ordinary chunk runs, not primary items. */
static bool read_source_description(Box moov, unsigned count, unsigned index,
    ImageHdrPngMetadata *metadata)
{
    Box track = picture_track(moov);
    Box stbl = find(find(find(track, "mdia"), "minf"), "stbl");
    Box stsd = find(stbl, "stsd"), stsc = find(stbl, "stsc"), stsz = find(stbl, "stsz");
    Box stco = find(stbl, "stco"), co64 = find(stbl, "co64");
    // Presentation-order remapping requires codec evidence; never guess its sample index.
    if (!track.data || contains_child(track, "edts") || contains_child(stbl, "ctts") ||
        (contains_child(stbl, "stco") && contains_child(stbl, "co64"))) {
        return false;
    }
    if (!stco.data) {
        stco = co64;
    }
    if (stsd.size < 16 || stsc.size < 28 || stsz.size < 20 || stco.size < 16 ||
        image_read_be32(stsd.data + 8) || image_read_be32(stsc.data + 8) ||
        image_read_be32(stsz.data + 8) || image_read_be32(stco.data + 8)) {
        return false;
    }
    unsigned descriptions = image_read_be32(stsd.data + 12);
    unsigned runs = image_read_be32(stsc.data + 12);
    unsigned chunks = image_read_be32(stco.data + 12);
    unsigned stride = is_type(stco, "co64") ? 8 : 4;
    uint32_t fixed_size = image_read_be32(stsz.data + 12);
    if (!descriptions || descriptions > count || !runs || runs > count ||
        !chunks || chunks > count || stsc.size != 16 + 12 * runs ||
        stco.size != 16 + stride * chunks || image_read_be32(stsz.data + 16) != count ||
        stsz.size != 20 + (fixed_size ? 0 : 4 * count)) {
        return false;
    }
    if (!fixed_size) {
        for (unsigned i = 0; i < count; i++) {
            if (!image_read_be32(stsz.data + 20 + 4 * i)) {
                return false;
            }
        }
    }
    unsigned sample = 0, selected = 0;
    for (unsigned run = 0; run < runs; run++) {
        const uint8_t *mapping = stsc.data + 16 + 12 * run;
        unsigned first = image_read_be32(mapping);
        unsigned per_chunk = image_read_be32(mapping + 4);
        unsigned description = image_read_be32(mapping + 8);
        unsigned end_chunk = run + 1 < runs ? image_read_be32(mapping + 12) : chunks + 1;
        if ((!run && first != 1) || !first || first > chunks || end_chunk <= first ||
            end_chunk > chunks + 1 || !per_chunk || !description || description > descriptions ||
            per_chunk > (count - sample) / (end_chunk - first)) {
            return false;
        }
        unsigned run_samples = per_chunk * (end_chunk - first);
        if (index >= sample && index - sample < run_samples) {
            selected = description;
        }
        sample += run_samples;
    }
    if (sample != count || !selected) {
        return false;
    }
    size_t cursor = 16;
    for (unsigned i = 1; i <= descriptions; i++) {
        Box entry;
        ImageHdrPngMetadata current = {0};
        if (!next(stsd, &cursor, &entry) || !read_description(entry, &current)) {
            return false;
        }
        if (i == selected) {
            *metadata = current;
        }
    }
    return cursor == stsd.size;
}

/** Reads a bounded movie header using the requested sample-description contract. */
static bool read_metadata(const char *path, unsigned count, unsigned index,
    ImageHdrPngMetadata *metadata, bool independent)
{
    if (!path || !metadata || count < 2 || count > MAX_FRAMES || index >= count) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    off_t length = fseeko(file, 0, SEEK_END) ? -1 : ftello(file);
    bool ok = length > 0 && length <= MAX_FILE_BYTES;
    uint64_t cursor = 0;
    unsigned boxes = 0;
    uint8_t *data = NULL;
    ImageHdrPngMetadata selected = {0};
    while (ok && cursor < (uint64_t)length) {
        uint8_t header[16];
        ok = ++boxes <= MAX_BOXES && (uint64_t)length - cursor >= 8 &&
            !fseeko(file, (off_t)cursor, SEEK_SET) && fread(header, 1, 8, file) == 8;
        if (!ok) {
            break;
        }
        uint64_t size = image_read_be32(header), head = 8;
        if (size == 1) {
            ok = (uint64_t)length - cursor >= 16 && fread(header + 8, 1, 8, file) == 8;
            if (!ok) {
                break;
            }
            size = image_read_be64(header + 8);
            head = 16;
        }
        if (size < head || size > (uint64_t)length - cursor || !memcmp(header + 4, "moof", 4)) {
            ok = false;
            break;
        }
        if (!memcmp(header + 4, "moov", 4)) {
            ok = !data && head == 8 && size <= MAX_MOOV_BYTES;
            if (!ok) {
                break;
            }
            data = g_try_malloc((size_t)size);
            ok = data && !fseeko(file, (off_t)cursor, SEEK_SET) &&
                fread(data, 1, (size_t)size, file) == size &&
                (independent ? read_sample_descriptions((Box){data, (size_t)size}, count, index, &selected) :
                    read_source_description((Box){data, (size_t)size}, count, index, &selected));
        }
        cursor += size;
    }
    ok = ok && data && cursor == (uint64_t)length;
    g_free(data);
    ok = fclose(file) == 0 && ok;
    if (ok) {
        *metadata = selected;
    }
    return ok;
}

/** Verifies the exact independent sample mapping emitted by the encoder. */
bool image_heif_sequence_metadata_read(const char *path, unsigned count, unsigned index,
    ImageHdrPngMetadata *metadata)
{
    return read_metadata(path, count, index, metadata, true);
}

/** Reads source sample metadata without requiring one sample per chunk or description. */
bool image_heif_sequence_source_metadata_read(const char *path, unsigned count, unsigned index,
    ImageHdrPngMetadata *metadata)
{
    return read_metadata(path, count, index, metadata, false);
}
