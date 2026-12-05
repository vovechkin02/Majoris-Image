#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "hdr-metadata.h"
#include "heif-hdr-metadata.h"

/** Checks exact coordinate order, luminance units, and invalid-value rejection. */
static void test_mastering_conversion(void)
{
    uint8_t mdcv[24], clli[8], actual[24];
    struct heif_mastering_display_colour_volume volume;
    assert(image_codec_hdr_metadata_pack("display-p3", .0005, 1000, 800, 200,
                                         mdcv, clli));
    assert(image_codec_heif_pack_mastering(mdcv, &volume));
    assert(volume.display_primaries_x[0] == 13250);
    assert(volume.display_primaries_x[1] == 7500);
    assert(volume.display_primaries_x[2] == 34000);
    assert(volume.max_display_mastering_luminance == 10000000);
    assert(volume.min_display_mastering_luminance == 5);
    assert(image_codec_heif_unpack_mastering(&volume, actual));
    assert(!memcmp(mdcv, actual, sizeof(actual)));
    volume.white_point_y = 0;
    assert(!image_codec_heif_unpack_mastering(&volume, actual));
    assert(!image_codec_heif_pack_mastering(actual, &volume));
}

/** Checks the library accepts exact integer light levels and rejects fractional ones. */
static void test_metadata_attachment(void)
{
    struct heif_image *image = NULL;
    struct heif_content_light_level light;
    struct heif_mastering_display_colour_volume volume;
    uint8_t mdcv[24], clli[8], actual[24];
    assert(heif_image_create(2, 2, heif_colorspace_RGB,
                             heif_chroma_interleaved_RGB, &image).code == heif_error_Ok);
    assert(image_codec_hdr_metadata_pack("rec2020", .0005, 1000, 800, 200, mdcv, clli));
    assert(image_codec_heif_set_hdr_metadata(image, mdcv, clli));
    assert(heif_image_has_content_light_level(image));
    heif_image_get_content_light_level(image, &light);
    assert(light.max_content_light_level == 800);
    assert(light.max_pic_average_light_level == 200);
    assert(heif_image_has_mastering_display_colour_volume(image));
    heif_image_get_mastering_display_colour_volume(image, &volume);
    assert(image_codec_heif_unpack_mastering(&volume, actual));
    assert(!memcmp(mdcv, actual, sizeof(actual)));
    clli[3]++;
    assert(!image_codec_heif_set_hdr_metadata(image, NULL, clli));
    heif_image_release(image);
}

/** Verifies per-item mastering and content-light policy matching without encoder plugins. */
static void test_item_policy(void)
{
    ImageHdrPngMetadata expected = {.has_mdcv = true, .has_clli = true};
    assert(image_codec_hdr_metadata_pack("display-p3", .005, 1000, 800, 200,
                                         expected.mdcv, expected.clli));
    for (int transfer = 16; transfer <= 18; transfer += 2) {
        ImageHdrPngMetadata actual = expected;
        actual.has_cicp = true;
        actual.cicp[0] = 9;
        actual.cicp[1] = transfer;
        actual.cicp[3] = 1;
        assert(image_codec_hdr_match_item_metadata(&actual, &expected, transfer, false));
        actual.cicp[2] = 1;
        assert(!image_codec_hdr_match_item_metadata(&actual, &expected, transfer, false));
        actual.cicp[2] = 0;
        actual.has_mdcv = false;
        assert(!image_codec_hdr_match_item_metadata(&actual, &expected, transfer, false));
        actual.has_mdcv = true;
        actual.clli[3]++;
        assert(!image_codec_hdr_match_item_metadata(&actual, &expected, transfer, false));
        actual = expected;
        actual.has_cicp = true;
        actual.cicp[0] = 9;
        actual.cicp[1] = transfer;
        actual.cicp[3] = 1;
        ImageHdrPngMetadata retained = {0};
        assert(!image_codec_hdr_match_item_metadata(&actual, &retained, transfer, true));
        actual.has_clli = false;
        assert(image_codec_hdr_match_item_metadata(&actual, &retained, transfer, true));
        actual.has_mdcv = false;
        assert(!image_codec_hdr_match_item_metadata(&actual, &retained, transfer, true));
        actual.has_mdcv = true;
        memset(actual.mdcv, 0, sizeof(actual.mdcv));
        assert(!image_codec_hdr_match_item_metadata(&actual, &retained, transfer, true));
        assert(!image_codec_hdr_match_item_metadata(&actual, &retained, 13, true));
        assert(!image_codec_hdr_match_item_metadata(NULL, &retained, transfer, true));
    }
}

/** Rejects out-of-range item requests before any metadata can be attributed to them. */
static void test_invalid_item_index(void)
{
    struct heif_context *context = heif_context_alloc();
    assert(context);
    assert(!image_codec_heif_item_at(NULL, 0));
    assert(!image_codec_heif_item_at(context, -1));
    assert(!image_codec_heif_item_at(context, 0));
    heif_context_free(context);
    uint8_t payload[24];
    assert(!image_codec_heif_read_item_mastering(NULL, -1, payload));
    assert(!image_codec_heif_read_item_mastering(NULL, 0, payload));
}

/** Runs focused native metadata tests independently of GTK and libvips. */
int main(void)
{
    test_mastering_conversion();
    test_metadata_attachment();
    test_item_policy();
    test_invalid_item_index();
    puts("HEIF HDR metadata conversion and attachment: passed");
    printf("HEVC encoder: %d; AV1 encoder: %d\n",
        heif_have_encoder_for_format(heif_compression_HEVC),
        heif_have_encoder_for_format(heif_compression_AV1));
    return 0;
}
