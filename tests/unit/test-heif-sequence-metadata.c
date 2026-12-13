#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../support/hdr-metadata-fixture.h"
#include "heif-sequence-metadata.h"

/** Writes an independent network-order field. */
static void put32(uint8_t *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        data[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

/** Reads an independent network-order field. */
static uint32_t get32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Writes a synthetic box header and returns its byte offset. */
static size_t box(uint8_t *data, size_t *cursor, const char *type, size_t size)
{
    size_t offset = *cursor;
    put32(data + offset, (uint32_t)size);
    memcpy(data + offset + 4, type, 4);
    *cursor += size;
    return offset;
}

/** Builds two samples in one original chunk, plus an unrelated movie child. */
static size_t fixture(uint8_t *data, bool extended_offsets, bool avif)
{
    size_t cursor = 0;
    box(data, &cursor, "ftyp", 16);
    size_t media = box(data, &cursor, "mdat", 16);
    memcpy(data + media + 8, "12345678", 8);
    size_t moov = box(data, &cursor, "moov", 8);
    box(data, &cursor, "mvhd", 12);
    size_t track = box(data, &cursor, "trak", 8);
    size_t mdia = box(data, &cursor, "mdia", 8);
    size_t hdlr = box(data, &cursor, "hdlr", 20);
    memcpy(data + hdlr + 16, "pict", 4);
    size_t minf = box(data, &cursor, "minf", 8);
    size_t stbl = box(data, &cursor, "stbl", 8);
    size_t stsd = box(data, &cursor, "stsd", 16);
    put32(data + stsd + 12, 1);
    size_t entry = box(data, &cursor, avif ? "av01" : "hvc1", 86);
    box(data, &cursor, avif ? "av1C" : "hvcC", 12);
    size_t color = box(data, &cursor, "colr", 19);
    memcpy(data + color + 8, "nclx", 4);
    data[color + 13] = 9;
    data[color + 15] = 16;
    data[color + 17] = 9;
    data[color + 18] = 128;
    put32(data + entry, (uint32_t)(cursor - entry));
    put32(data + stsd, (uint32_t)(cursor - stsd));
    size_t stsc = box(data, &cursor, "stsc", 28);
    put32(data + stsc + 12, 1);
    put32(data + stsc + 16, 1);
    put32(data + stsc + 20, 2);
    put32(data + stsc + 24, 1);
    size_t stco = box(data, &cursor, extended_offsets ? "co64" : "stco",
        extended_offsets ? 24 : 20);
    put32(data + stco + 12, 1);
    put32(data + stco + (extended_offsets ? 20 : 16), (uint32_t)(media + 8));
    size_t stsz = box(data, &cursor, "stsz", 28);
    put32(data + stsz + 16, 2);
    put32(data + stsz + 20, 3);
    put32(data + stsz + 24, 5);
    box(data, &cursor, "stts", 24);
    size_t parents[] = {stbl, minf, mdia, track, moov};
    for (unsigned i = 0; i < sizeof(parents) / sizeof(parents[0]); i++) {
        put32(data + parents[i], (uint32_t)(cursor - parents[i]));
    }
    return cursor;
}

/** Finds a single box of the requested type inside a synthetic checked output. */
static const uint8_t *find(const uint8_t *data, size_t size, const char *type)
{
    for (size_t offset = 0; offset + 8 <= size;) {
        unsigned length = get32(data + offset);
        assert(length >= 8 && length <= size - offset);
        if (!memcmp(data + offset + 4, type, 4)) {
            return data + offset;
        }
        offset += length;
    }
    return NULL;
}

/** Checks ordinary shared descriptions and rejects an invalid sample-to-description mapping. */
static void check_source_metadata(bool extended_offsets, bool avif)
{
    uint8_t source[1024] = {0};
    size_t size = fixture(source, extended_offsets, avif);
    char path[] = "/tmp/imagekit-heif-source-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *file = fdopen(fd, "wb");
    assert(file && fwrite(source, 1, size, file) == size && !fclose(file));
    for (unsigned index = 0; index < 2; index++) {
        ImageHdrPngMetadata metadata = {0};
        assert(image_heif_sequence_source_metadata_read(path, 2, index, &metadata));
        assert(metadata.has_cicp && metadata.cicp[0] == 9 && metadata.cicp[1] == 16);
        assert(!metadata.has_mdcv && !metadata.has_clli);
        assert(!image_heif_sequence_metadata_read(path, 2, index, &metadata));
    }
    const uint8_t *moov = find(source, size, "moov");
    const uint8_t *track = find(moov + 8, get32(moov) - 8, "trak");
    const uint8_t *mdia = find(track + 8, get32(track) - 8, "mdia");
    const uint8_t *minf = find(mdia + 8, get32(mdia) - 8, "minf");
    const uint8_t *stbl = find(minf + 8, get32(minf) - 8, "stbl");
    const uint8_t *stsc = find(stbl + 8, get32(stbl) - 8, "stsc");
    put32(source + (stsc - source) + 24, 2);
    file = fopen(path, "wb");
    assert(file && fwrite(source, 1, size, file) == size && !fclose(file));
    ImageHdrPngMetadata invalid = {0};
    assert(!image_heif_sequence_source_metadata_read(path, 2, 0, &invalid));
    put32(source + (stsc - source) + 24, 1);
    put32(source + (stsc - source) + 20, 3);
    file = fopen(path, "wb");
    assert(file && fwrite(source, 1, size, file) == size && !fclose(file));
    assert(!image_heif_sequence_source_metadata_read(path, 2, 1, &invalid));
    unlink(path);
}

/** Verifies independent sample descriptions, preserved bytes and malformed-table rejection. */
static void check_metadata(bool extended_offsets, bool avif)
{
    uint8_t original[1024] = {0}, output[4096];
    size_t size = fixture(original, extended_offsets, avif);
    char path[] = "/tmp/imagekit-heif-metadata-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    FILE *file = fdopen(fd, "wb");
    assert(file && fwrite(original, 1, size, file) == size && !fclose(file));
    ImageHdrPngMetadata frames[2] = {0};
    assert(fixture_hdr_metadata_pack("display-p3", .005, 1000, 800, 200,
        frames[0].mdcv, frames[0].clli));
    assert(fixture_hdr_metadata_pack("rec2020", .001, 2000, 0, 0,
        frames[1].mdcv, frames[1].clli));
    frames[0].has_mdcv = frames[0].has_clli = frames[1].has_mdcv = true;
    const uint8_t nclx[] = {0, 9, 0, 16, 0, 9, 128};
    assert(image_heif_sequence_metadata_write(path, 2, frames, avif ? NULL : nclx));
    for (unsigned i = 0; i < 2; i++) {
        ImageHdrPngMetadata metadata = {0};
        assert(image_heif_sequence_metadata_read(path, 2, i, &metadata));
        ImageHdrPngMetadata source_metadata = {0};
        assert(image_heif_sequence_source_metadata_read(path, 2, i, &source_metadata));
        assert(source_metadata.has_mdcv && !memcmp(source_metadata.mdcv, metadata.mdcv, 24));
        assert(source_metadata.has_clli == metadata.has_clli);
        assert(metadata.has_cicp && metadata.cicp[0] == 9 && metadata.cicp[1] == 16 &&
            metadata.cicp[2] == 9 && metadata.cicp[3] == 1);
        assert(metadata.has_mdcv && !memcmp(metadata.mdcv, frames[i].mdcv, 24));
        assert(metadata.has_clli == frames[i].has_clli);
        assert(!metadata.has_clli || !memcmp(metadata.clli, frames[i].clli, 8));
    }
    ImageHdrPngMetadata invalid = {0};
    assert(!image_heif_sequence_metadata_read(path, 2, 2, &invalid));
    assert(!image_heif_sequence_metadata_read(path, 3, 0, &invalid));
    file = fopen(path, "rb");
    assert(file);
    size_t length = fread(output, 1, sizeof(output), file);
    assert(feof(file) && !fclose(file) && length > size);
    assert(!memcmp(output, original, 32));
    assert(!memcmp(output + 36, "free", 4));
    assert(!memcmp(output + 40, original + 40, size - 40));
    const uint8_t *moov = output + size;
    assert(!memcmp(moov + 4, "moov", 4) && get32(moov) == length - size);
    const uint8_t *track = find(moov + 8, get32(moov) - 8, "trak");
    const uint8_t *mdia = find(track + 8, get32(track) - 8, "mdia");
    const uint8_t *minf = find(mdia + 8, get32(mdia) - 8, "minf");
    const uint8_t *stbl = find(minf + 8, get32(minf) - 8, "stbl");
    const uint8_t *stsd = find(stbl + 8, get32(stbl) - 8, "stsd");
    const uint8_t *stsc = find(stbl + 8, get32(stbl) - 8, "stsc");
    const uint8_t *stco = find(stbl + 8, get32(stbl) - 8, "stco");
    assert(get32(stsd + 12) == 2 && get32(stsc + 12) == 2 && get32(stco + 12) == 2);
    assert(get32(stco + 16) == 24 && get32(stco + 20) == 27);
    assert(get32(stsc + 16) == 1 && get32(stsc + 20) == 1 && get32(stsc + 24) == 1);
    assert(get32(stsc + 28) == 2 && get32(stsc + 32) == 1 && get32(stsc + 36) == 2);
    const uint8_t *entry = stsd + 16;
    for (unsigned i = 0; i < 2; i++) {
        const uint8_t *mastering = find(entry + 86, get32(entry) - 86, "mdcv");
        const uint8_t *light = find(entry + 86, get32(entry) - 86, "clli");
        assert(mastering && get32(mastering) == 32);
        assert(!memcmp(mastering + 8, frames[i].mdcv + 4, 8));
        assert(!memcmp(mastering + 16, frames[i].mdcv, 4));
        assert(!memcmp(mastering + 20, frames[i].mdcv + 12, 12));
        assert(i ? !light : light && get32(light + 8) == (800u << 16 | 200u));
        entry += get32(entry);
    }
    assert(entry == stsd + get32(stsd));
    // Reject an invalid reserved range bit without trusting any earlier sample.
    const uint8_t *first_entry = stsd + 16;
    const uint8_t *color = find(first_entry + 86, get32(first_entry) - 86, "colr");
    assert(color && get32(color) == 19);
    output[color - output + 18] |= 1;
    file = fopen(path, "wb");
    assert(file && fwrite(output, 1, length, file) == length && !fclose(file));
    assert(!image_heif_sequence_metadata_read(path, 2, 1, &invalid));
    // A mismatched count is rejected without modifying the private source.
    file = fopen(path, "wb");
    assert(file && fwrite(original, 1, size, file) == size && !fclose(file));
    assert(!image_heif_sequence_metadata_write(path, 3, frames, NULL));
    const uint8_t conflicting_nclx[] = {0, 9, 0, 18, 0, 9, 128};
    assert(!image_heif_sequence_metadata_write(path, 2, frames, conflicting_nclx));
    file = fopen(path, "rb");
    assert(file && fread(output, 1, sizeof(output), file) == size && !fclose(file));
    assert(!memcmp(output, original, size));
    unlink(path);
}

/** Exercises both ordinary and extended chunk-offset tables. */
int main(void)
{
    for (unsigned codec = 0; codec < 2; codec++) {
        check_source_metadata(false, codec != 0);
        check_source_metadata(true, codec != 0);
        check_metadata(false, codec != 0);
        check_metadata(true, codec != 0);
    }
    return 0;
}
