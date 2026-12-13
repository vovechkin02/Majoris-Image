#undef NDEBUG
#include <assert.h>
#include <string.h>

#include "../support/hdr-metadata-fixture.h"
#include "hdr-icc-metadata.h"

/** Verifies measured light serialization, omission, and invalid measurement rejection. */
static void check_measurements(void)
{
    uint8_t payload[8];
    assert(image_codec_hdr_pack_measured_light(800, 200, payload));
    assert(image_read_be32(payload) == 8000000);
    assert(image_read_be32(payload + 4) == 2000000);
    assert(image_codec_hdr_pack_measured_light(0, 0, payload));
    assert(image_read_be64(payload) == 0);
    assert(!image_codec_hdr_pack_measured_light(10001, 10, payload));
    assert(!image_codec_hdr_pack_measured_light(-1, -1, payload));
    assert(!image_codec_hdr_pack_measured_light(200, 800, payload));
    assert(!image_codec_hdr_pack_measured_light(800, 0, payload));
    assert(!image_codec_hdr_pack_measured_light(800, 200, NULL));
}

/** Checks retained source ICC metadata against independently generated fixture bytes. */
static void check_source(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long length = ftell(file);
    uint8_t profile[16384];
    assert(length > 0 && (size_t)length <= sizeof(profile) && !fseek(file, 0, SEEK_SET));
    assert(fread(profile, 1, (size_t)length, file) == (size_t)length);
    assert(!fclose(file));
    ImageHdrPngMetadata metadata;
    assert(image_hdr_icc_metadata_read(profile, (size_t)length, &metadata));
    uint8_t mastering[24], light[8];
    assert(fixture_hdr_metadata_pack("display-p3", .0005, 1000, 800, 200, mastering, light));
    assert(metadata.has_mdcv && metadata.has_clli);
    assert(!memcmp(metadata.mdcv, mastering, sizeof(mastering)));
    assert(!memcmp(metadata.clli, light, sizeof(light)));
}

/** Checks staged HDR records cannot supply caller-authored content-light values. */
static void check_staged_item(void)
{
    ImageHdrPngMetadata metadata = {.has_cicp = true, .has_mdcv = true,
        .cicp = {9, 16, 0, 1}};
    assert(fixture_hdr_metadata_pack("rec2020", .0005, 1000, 0, 0,
        metadata.mdcv, metadata.clli));
    assert(image_codec_hdr_validate_staged_item(&metadata, 16, true));
    assert(!image_codec_hdr_validate_staged_item(&metadata, 16, false));
    metadata.has_clli = true;
    assert(!image_codec_hdr_validate_staged_item(&metadata, 16, true));
    metadata.has_clli = false;
    metadata.has_mdcv = false;
    assert(image_codec_hdr_validate_staged_item(&metadata, 16, false));
    assert(!image_codec_hdr_validate_staged_item(&metadata, 16, true));
    assert(!image_codec_hdr_validate_staged_item(&metadata, 18, false));
}

/** Runs isolated source and measurement policy checks without codec dependencies. */
int main(int argc, char **argv)
{
    assert(argc == 2);
    check_measurements();
    check_source(argv[1]);
    check_staged_item();
    return 0;
}
