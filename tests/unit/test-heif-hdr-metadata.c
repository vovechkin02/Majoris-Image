#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <png.h>
#include <string.h>

#include "collection-writer.h"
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

/** Writes one bounded big-endian staging field. */
static void write_number(FILE *file, uint32_t value)
{
    uint8_t bytes[] = {value >> 24, value >> 16, value >> 8, value};
    assert(fwrite(bytes, 1, 4, file) == 4);
}

/** Stages an independent all-black or full-peak 16-bit normalized HDR item. */
static void stage_item(FILE *file, int transfer, bool bright, const uint8_t mastering[24],
    bool stale_light)
{
    char *data = NULL;
    size_t length = 0;
    FILE *stream = open_memstream(&data, &length);
    assert(stream);
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    assert(png);
    png_infop info = png_create_info_struct(png);
    assert(info && !setjmp(png_jmpbuf(png)));
    png_init_io(png, stream);
    png_set_IHDR(png, info, 64, 64, 16, PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    png_write_info(png, info);
    const uint8_t cicp[] = {9, (uint8_t)transfer, 0, 1};
    png_write_chunk(png, (const png_byte *)"cICP", cicp, sizeof(cicp));
    png_write_chunk(png, (const png_byte *)"mDCV", mastering, 24);
    if (stale_light) {
        uint8_t ignored[24], light[8];
        assert(image_codec_hdr_metadata_pack("none", 0, 0, 800, 200, ignored, light));
        png_write_chunk(png, (const png_byte *)"cLLI", light, 8);
    }
    uint8_t row[64 * 8];
    for (unsigned x = 0; x < 64; x++) {
        memset(row + 8 * x, bright ? 255 : 0, 6);
        row[8 * x + 6] = row[8 * x + 7] = 255;
    }
    for (unsigned y = 0; y < 64; y++) {
        png_write_row(png, row);
    }
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    assert(!fclose(stream));
    assert(length > 0 && length <= UINT32_MAX);
    write_number(file, 0);
    write_number(file, (uint32_t)length);
    assert(fwrite(data, 1, length, file) == length);
    free(data); /* POSIX open_memstream buffer. */
}

/** Checks actual measured item properties, including omission for black and stale rejection. */
static void test_measured_items(bool avif, int transfer)
{
    char stage[] = "/tmp/image-item-stage-XXXXXX";
    char target[] = "/tmp/image-item-output-XXXXXX";
    int fd = mkstemp(stage), output = mkstemp(target);
    assert(fd >= 0 && output >= 0 && !close(output));
    uint8_t mastering[2][24], ignored[8];
    assert(image_codec_hdr_metadata_pack("display-p3", .005, 1000, 0, 0,
        mastering[0], ignored));
    assert(image_codec_hdr_metadata_pack("rec2020", .005, 4000, 0, 0,
        mastering[1], ignored));
    FILE *file = fdopen(fd, "wb");
    assert(file);
    write_number(file, 0x49415331);
    write_number(file, 2);
    write_number(file, 0);
    stage_item(file, transfer, false, mastering[0], false);
    stage_item(file, transfer, true, mastering[1], false);
    assert(!fclose(file));
    ImageHdrPngMetadata policy = {0};
    CollectionInput input;
    assert(image_collection_open(&input, stage));
    assert(image_heif_collection_write(&input, target, avif, 10, transfer, 90,
        &policy, true, true));
    image_collection_close(&input);
    struct heif_context *context = heif_context_alloc();
    assert(context && heif_context_read_from_file(context, target, NULL).code == heif_error_Ok);
    for (int index = 0; index < 2; index++) {
        struct heif_image_handle *handle = image_codec_heif_item_at(context, index);
        uint8_t light[8];
        int peak = transfer == 16 ? 10000 : 1000;
        uint8_t expected[24];
        assert(image_codec_hdr_metadata_pack("none", 0, 0, peak, peak, expected, light));
        assert(image_codec_hdr_metadata_pack(index ? "rec2020" : "display-p3", .005,
            index ? 4000 : 1000, 0, 0, expected, ignored));
        assert(handle && image_codec_heif_verify_hdr_metadata(handle, expected,
            index ? light : NULL));
        heif_image_handle_release(handle);
    }
    heif_context_free(context);
    file = fopen(stage, "wb");
    assert(file);
    write_number(file, 0x49415331);
    write_number(file, 2);
    write_number(file, 0);
    stage_item(file, transfer, false, mastering[1], true);
    stage_item(file, transfer, true, mastering[1], false);
    assert(!fclose(file));
    assert(image_collection_open(&input, stage));
    assert(!image_heif_collection_write(&input, target, avif, 10, transfer, 90,
        &policy, true, true));
    image_collection_close(&input);
    assert(!unlink(stage) && !unlink(target));
}

/** Runs focused native metadata tests independently of GTK and libvips. */
int main(void)
{
    test_mastering_conversion();
    test_metadata_attachment();
    test_item_policy();
    test_invalid_item_index();
    for (int transfer = 16; transfer <= 18; transfer += 2) {
        test_measured_items(false, transfer);
        test_measured_items(true, transfer);
    }
    puts("HEIF HDR metadata conversion and attachment: passed");
    printf("HEVC encoder: %d; AV1 encoder: %d\n",
        heif_have_encoder_for_format(heif_compression_HEVC),
        heif_have_encoder_for_format(heif_compression_AV1));
    return 0;
}
