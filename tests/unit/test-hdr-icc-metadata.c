#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include <tiffio.h>

#include "../support/hdr-metadata-fixture.h"
#include "hdr-icc-metadata.h"
#include "sequence-writer.h"

/** Reads one bounded network-order fixture field. */
static uint32_t read32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Updates a fixture's tag directory or private staging record. */
static void put32(uint8_t *data, uint32_t value)
{
    data[0] = value >> 24;
    data[1] = value >> 16;
    data[2] = value >> 8;
    data[3] = value;
}

/** Loads the independent LittleCMS profile fixture or an encoded TIFF record. */
static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length > 0 && length <= 4 * 1024 * 1024 && !fseek(file, 0, SEEK_SET));
    uint8_t *data = g_try_malloc((size_t)length);
    assert(data && fread(data, 1, (size_t)length, file) == (size_t)length && !fclose(file));
    *size = (size_t)length;
    return data;
}

/** Locates the metadata tag in a known valid fixture. */
static uint8_t *meta_entry(uint8_t *data, size_t size)
{
    assert(size >= 132 && read32(data + 128) <= (size - 132) / 12);
    for (unsigned i = 0; i < read32(data + 128); i++) {
        uint8_t *record = data + 132 + 12 * i;
        if (!memcmp(record, "meta", 4)) {
            return record;
        }
    }
    assert(false);
    return NULL;
}

/** Replaces a fixture dictionary using the production authoring routine. */
static uint8_t *authored_profile(const uint8_t *source, size_t source_size,
    const uint8_t *mdcv, const uint8_t *clli, size_t *size)
{
    uint8_t dictionary[256];
    size_t length;
    assert(image_hdr_icc_metadata_encode(mdcv, clli, dictionary, sizeof(dictionary), &length));
    size_t offset = (source_size + 3) & ~(size_t)3;
    *size = (offset + length + 3) & ~(size_t)3;
    uint8_t *profile = g_try_malloc0_n(1, *size);
    assert(profile);
    memcpy(profile, source, source_size);
    uint8_t *record = meta_entry(profile, *size);
    put32(record + 4, (uint32_t)offset);
    put32(record + 8, (uint32_t)length);
    put32(profile, (uint32_t)*size);
    memset(profile + 84, 0, 16);
    memcpy(profile + offset, dictionary, length);
    return profile;
}

/** Verifies exact registered values, optional omission, and malformed profile rejection. */
static void check_dictionary(const uint8_t *source, size_t size)
{
    uint8_t mdcv[24], clli[8];
    assert(fixture_hdr_metadata_pack("display-p3", .0005, 1000, 800, 200, mdcv, clli));
    ImageHdrPngMetadata parsed;
    assert(image_hdr_icc_metadata_read(source, size, &parsed));
    assert(parsed.has_mdcv && parsed.has_clli && !memcmp(parsed.mdcv, mdcv, 24) &&
        !memcmp(parsed.clli, clli, 8));
    size_t authored_size;
    uint8_t *profile = authored_profile(source, size, mdcv, NULL, &authored_size);
    assert(image_hdr_icc_metadata_read(profile, authored_size, &parsed));
    assert(parsed.has_mdcv && !parsed.has_clli && !memcmp(parsed.mdcv, mdcv, 24));
    g_free(profile);
    profile = authored_profile(source, size, NULL, clli, &authored_size);
    assert(image_hdr_icc_metadata_read(profile, authored_size, &parsed));
    assert(!parsed.has_mdcv && parsed.has_clli && !memcmp(parsed.clli, clli, 8));
    g_free(profile);
    profile = authored_profile(source, size, mdcv, clli, &authored_size);
    assert(image_hdr_icc_metadata_read(profile, authored_size, &parsed));
    assert(parsed.has_mdcv && parsed.has_clli && !memcmp(parsed.mdcv, mdcv, 24) &&
        !memcmp(parsed.clli, clli, 8));
    assert(!image_hdr_icc_metadata_read(profile, authored_size - 1, &parsed));
    uint8_t *entry = meta_entry(profile, authored_size);
    uint8_t *tag = profile + read32(entry + 4);
    uint8_t *value = tag + read32(tag + 24);
    uint8_t original = value[1];
    value[1] = 'n';
    assert(!image_hdr_icc_metadata_read(profile, authored_size, &parsed));
    value[1] = original;
    // The second record must not alias a recognized registry name.
    uint8_t saved[8];
    memcpy(saved, tag + 32, 8);
    memcpy(tag + 32, tag + 16, 8);
    assert(!image_hdr_icc_metadata_read(profile, authored_size, &parsed));
    memcpy(tag + 32, saved, 8);
    put32(tag + 24, UINT32_MAX);
    assert(!image_hdr_icc_metadata_read(profile, authored_size, &parsed));
    g_free(profile);
    uint8_t dictionary[256];
    size_t written;
    assert(!image_hdr_icc_metadata_encode(mdcv, clli, dictionary, 48, &written));
    // Unknown mastering chromaticities cannot be relabeled as a known display.
    mdcv[1] ^= 1;
    assert(!image_hdr_icc_metadata_encode(mdcv, clli, dictionary, sizeof(dictionary), &written));
}

/** Writes one checked IAS1 record with zero duration for a still page. */
static void stage_page(FILE *file, const char *path)
{
    size_t size;
    uint8_t *data = read_file(path, &size);
    uint8_t fields[8] = {0};
    put32(fields + 4, (uint32_t)size);
    assert(fwrite(fields, 1, 8, file) == 8 && fwrite(data, 1, size, file) == size);
    g_free(data);
}

/** Exercises actual TIFF layouts and assembly with distinct page-local ICC metadata. */
static void check_collection(const uint8_t *source, size_t size)
{
    char first[] = "/tmp/image-tiff-hdr-first-XXXXXX";
    char second[] = "/tmp/image-tiff-hdr-second-XXXXXX";
    char stage[] = "/tmp/image-tiff-hdr-stage-XXXXXX";
    char output[] = "/tmp/image-tiff-hdr-output-XXXXXX";
    int descriptor = mkstemp(first);
    assert(descriptor >= 0 && !close(descriptor));
    descriptor = mkstemp(second);
    assert(descriptor >= 0 && !close(descriptor));
    descriptor = mkstemp(output);
    assert(descriptor >= 0 && !close(descriptor));
    descriptor = mkstemp(stage);
    assert(descriptor >= 0);
    FILE *stream = fdopen(descriptor, "wb");
    assert(stream);
    uint8_t header[12] = {0};
    memcpy(header, "IAS1", 4);
    put32(header + 4, 2);
    assert(fwrite(header, 1, sizeof(header), stream) == sizeof(header));
    const char *paths[] = {first, second};
    uint8_t expected_mdcv[2][24], expected_clli[2][8];
    for (unsigned page = 0; page < 2; page++) {
        assert(fixture_hdr_metadata_pack(page ? "rec2020" : "display-p3", .0005,
            page ? 4000 : 1000, page ? 1200 : 800, page ? 400 : 200,
            expected_mdcv[page], expected_clli[page]));
        size_t profile_size;
        uint8_t *profile = authored_profile(source, size, expected_mdcv[page],
            expected_clli[page], &profile_size);
        uint16_t pixels[4 * 4 * 3];
        for (unsigned i = 0; i < sizeof(pixels) / sizeof(pixels[0]); i++) {
            pixels[i] = (uint16_t)(16000 + page * 16000);
        }
        TIFF *fixture = TIFFOpen(paths[page], "w");
        assert(fixture && TIFFSetField(fixture, TIFFTAG_IMAGEWIDTH, 4) &&
            TIFFSetField(fixture, TIFFTAG_IMAGELENGTH, 4) &&
            TIFFSetField(fixture, TIFFTAG_SAMPLESPERPIXEL, 3) &&
            TIFFSetField(fixture, TIFFTAG_BITSPERSAMPLE, 16) &&
            TIFFSetField(fixture, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB) &&
            TIFFSetField(fixture, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG) &&
            TIFFSetField(fixture, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) &&
            TIFFSetField(fixture, TIFFTAG_ROWSPERSTRIP, 4) &&
            TIFFSetField(fixture, TIFFTAG_ICCPROFILE, (uint32_t)profile_size, profile));
        for (unsigned row = 0; row < 4; row++) {
            assert(TIFFWriteScanline(fixture, pixels + row * 12, row, 0) == 1);
        }
        TIFFClose(fixture);
        g_free(profile);
        stage_page(stream, paths[page]);
    }
    assert(!fclose(stream));
    assert(image_sequence_write(stage, output, "tiff", 16, 16, 90, true, "deflate"));
    TIFF *file = TIFFOpen(output, "r");
    assert(file);
    for (unsigned page = 0; page < 2; page++) {
        void *profile = NULL;
        uint32_t profile_size;
        assert(TIFFGetField(file, TIFFTAG_ICCPROFILE, &profile_size, &profile));
        ImageHdrPngMetadata parsed;
        assert(image_hdr_icc_metadata_read(profile, profile_size, &parsed));
        assert(parsed.has_mdcv && parsed.has_clli &&
            !memcmp(parsed.mdcv, expected_mdcv[page], 24) &&
            !memcmp(parsed.clli, expected_clli[page], 8));
        assert((TIFFReadDirectory(file) != 0) == (page == 0));
    }
    TIFFClose(file);
    assert(!unlink(first) && !unlink(second) && !unlink(stage) && !unlink(output));
}

/** Runs independent ICC decoding and the native TIFF collection regressions. */
int main(int argc, char **argv)
{
    assert(argc == 2);
    size_t size;
    uint8_t *source = read_file(argv[1], &size);
    check_dictionary(source, size);
    check_collection(source, size);
    g_free(source);
    puts("Registered ICC HDR dictionary and independent TIFF pages: passed");
    return 0;
}
