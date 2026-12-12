#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib.h>

#include <png.h>
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
#include <avif/avif.h>
#endif

#include "bridge.h"
#include "hdr-metadata.h"
#include "heif-sequence-metadata.h"
#include "sequence-writer.h"
#include "sequence-codecs.h"

/** Writes a two-pixel normalized HDR PNG fixture without depending on the host codec. */
static void write_frame_samples(const char *path, int transfer, const char *display,
    unsigned width, unsigned height, bool content_light, uint8_t red)
{
    FILE *file = fopen(path, "wb");
    assert(file);
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    assert(png);
    png_infop info = png_create_info_struct(png);
    assert(info && !setjmp(png_jmpbuf(png)));
    png_init_io(png, file);
    png_set_IHDR(png, info, width, height, 16, PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    if (transfer == 14) {
        cmsHPROFILE profile = image_sequence_rec2020_profile();
        cmsUInt32Number size = 0;
        assert(profile && cmsSaveProfileToMem(profile, NULL, &size));
        unsigned char *bytes = g_try_malloc(size);
        assert(bytes && cmsSaveProfileToMem(profile, bytes, &size));
        assert(image_sequence_rec2020_profile_matches(bytes, size));
        png_set_iCCP(png, info, "Rec.2020 SDR", PNG_COMPRESSION_TYPE_BASE, bytes, size);
        g_free(bytes);
        cmsCloseProfile(profile);
    }
    png_write_info(png, info);
    const uint8_t color[] = {9, (uint8_t)transfer, 0, 1};
    if (transfer != 13 && transfer != 14) {
        png_write_chunk(png, (const png_byte *)"cICP", color, sizeof(color));
    }
    if (display) {
        uint8_t mastering[24], light[8];
        assert(image_codec_hdr_metadata_pack(display, .005, 1000, 900, 300,
                                             mastering, light));
        png_write_chunk(png, (const png_byte *)"mDCV", mastering, sizeof(mastering));
        if (content_light) {
            png_write_chunk(png, (const png_byte *)"cLLI", light, sizeof(light));
        }
    }
    uint8_t samples[64 * 8] = {0};
    assert(width <= 64);
    const uint8_t pixel[] = {red, 0xff, 0x5f, 0xff, 0x3f, 0xff, 0xff, 0xff};
    memcpy(samples, pixel, sizeof(pixel));
    for (unsigned y = 0; y < height; y++) {
        png_write_row(png, samples);
    }
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    assert(!fclose(file));
}

/** Writes the original normalized fixture with its fixed reference sample. */
static void write_frame_layout(const char *path, int transfer, const char *display,
    unsigned width, unsigned height, bool content_light)
{
    write_frame_samples(path, transfer, display, width, height, content_light, 0x7f);
}

/** Preserves the original two-pixel fixture used by APNG, AVIF and JPEG XL. */
static void write_frame(const char *path, int transfer, const char *display)
{
    write_frame_layout(path, transfer, display, 2, 1, true);
}

/** Writes one IAS1 integer in network order. */
static void put_number(FILE *file, uint32_t value)
{
    uint8_t bytes[] = {(uint8_t)(value >> 24), (uint8_t)(value >> 16),
                       (uint8_t)(value >> 8), (uint8_t)value};
    assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
}

/** Builds a two-frame staging stream from two independently supplied PNG records. */
static void write_stage(const char *first, const char *second, const char *stage)
{
    const char *sources[] = {first, second};
    FILE *file = fopen(stage, "wb");
    assert(file);
    put_number(file, 0x49415331);
    put_number(file, 2);
    put_number(file, 3);
    for (unsigned index = 0; index < 2; index++) {
        FILE *frame = fopen(sources[index], "rb");
        assert(frame);
        uint8_t bytes[4096];
        size_t length = fread(bytes, 1, sizeof(bytes), frame);
        assert(length && feof(frame) && !ferror(frame));
        assert(!fclose(frame));
        put_number(file, 50 + 25 * index);
        put_number(file, (uint32_t)length);
        assert(fwrite(bytes, 1, length, file) == length);
    }
    assert(!fclose(file));
}

/** Verifies metadata is present on each decoded range frame, not just on the container. */
static gboolean check_apng_frame_metadata(VipsImage *image, int index, int count, int loops,
                                         gboolean hdr, gint64 duration_us, gpointer context)
{
    unsigned *visited = context;
    double peak, cll, fall;
    assert(index == (int)*visited && count == 2 && loops == 3 && hdr);
    assert(duration_us == (index ? 75000 : 50000));
    assert(!vips_image_get_double(image, "hdr-mastering-max-nits", &peak) && peak == 1000);
    assert(!vips_image_get_double(image, "hdr-max-cll-nits", &cll) && cll == 900);
    assert(!vips_image_get_double(image, "hdr-max-fall-nits", &fall) && fall == 300);
    const void *payload = NULL;
    size_t size = 0;
    uint8_t expected[24], light[8];
    assert(image_codec_hdr_metadata_pack("display-p3", .005, 1000, 900, 300, expected, light));
    assert(!vips_image_get_blob(image, "majoris-image-mastering-payload", &payload, &size));
    assert(size == sizeof(expected) && !memcmp(payload, expected, size));
    (*visited)++;
    return TRUE;
}

/** Verifies static metadata, sample precision, timing, and legacy metadata omission. */
static void check_sequence(const char *source, const char *stage, const char *target,
                           int transfer)
{
    write_frame(source, transfer, NULL);
    write_stage(source, source, stage);
    assert(image_sequence_write_apng_hdr(stage, target, transfer, "deflate", "display-p3",
                                         .005, 1000, 900, 300));
    ImageHdrPngMetadata actual;
    assert(image_codec_hdr_png_metadata(target, &actual));
    uint8_t mastering[24], light[8];
    assert(image_codec_hdr_metadata_pack("display-p3", .005, 1000, 900, 300,
                                         mastering, light));
    assert(actual.has_cicp && actual.cicp[1] == transfer);
    assert(actual.has_mdcv && !memcmp(actual.mdcv, mastering, sizeof(mastering)));
    assert(actual.has_clli && !memcmp(actual.clli, light, sizeof(light)));
    ImageSequenceFrame frame;
    assert(image_sequence_read_apng(target, 1, &frame));
    assert(frame.depth == 16 && frame.transfer == (unsigned)transfer && frame.count == 2);
    assert(frame.loops == 3 && frame.duration_us == 75000 && frame.timestamp_us == 50000);
    assert(frame.pixels[0] == 0x7f && frame.pixels[1] == 0xff);
    g_free(frame.pixels);
    assert(image_sequence_read_apng_composited(target, 1, &frame));
    g_free(frame.pixels);
    unsigned visited = 0;
    assert(image_codec_visit_apng(target, 0, 2, check_apng_frame_metadata, &visited));
    assert(visited == 2);
    assert(image_sequence_write_apng_hdr(stage, target, transfer, "deflate", "none",
        0, 0, -1, -1));
    assert(image_codec_hdr_png_metadata(target, &actual));
    assert(actual.has_clli && image_codec_hdr_valid_content_light(actual.clli));
    assert(!actual.has_mdcv);
    assert(image_sequence_write(stage, target, "png", 16, transfer, 90, false, "deflate"));
    assert(image_codec_hdr_png_metadata(target, &actual));
    assert(!actual.has_mdcv && !actual.has_clli);
    assert(!image_sequence_write_apng_hdr(stage, target, 13, "deflate", "display-p3",
                                          .005, 1000, 900, 300));
    assert(!image_sequence_write_apng_hdr(stage, target, transfer, "deflate", "display-p3",
                                          .005, 1000, 300, 900));
}

/** Verifies exact common mastering retention and rejects incomplete or conflicting records. */
static void check_source_mastering(const char *first, const char *second, const char *stage,
                                   const char *target, int transfer)
{
    write_frame(first, transfer, "display-p3");
    write_frame(second, transfer, "display-p3");
    write_stage(first, second, stage);
    ImageHdrPngMetadata original, actual;
    assert(image_codec_hdr_png_metadata(first, &original));
    assert(original.has_mdcv && original.has_clli);
    assert(image_sequence_write_apng_retaining_mastering(stage, target, transfer, "deflate", 0, 0));
    assert(image_codec_hdr_png_metadata(target, &actual));
    assert(actual.has_mdcv && !memcmp(actual.mdcv, original.mdcv, sizeof(actual.mdcv)));
    assert(!actual.has_clli && actual.has_cicp && actual.cicp[1] == transfer);
    assert(image_sequence_write_apng_retaining_mastering(stage, target, transfer, "none", 700, 200));
    assert(image_codec_hdr_png_metadata(target, &actual));
    uint8_t mastering[24], light[8];
    assert(image_codec_hdr_metadata_pack("none", 0, 0, 700, 200, mastering, light));
    assert(actual.has_mdcv && !memcmp(actual.mdcv, original.mdcv, sizeof(actual.mdcv)));
    assert(actual.has_clli && !memcmp(actual.clli, light, sizeof(actual.clli)));
    write_frame(second, transfer, "rec2020");
    write_stage(first, second, stage);
    assert(!image_sequence_write_apng_retaining_mastering(stage, target, transfer, "deflate", 0, 0));
    assert(access(target, F_OK) != 0);
    write_frame(second, transfer, NULL);
    write_stage(first, second, stage);
    assert(!image_sequence_write_apng_retaining_mastering(stage, target, transfer, "deflate", 0, 0));
    assert(access(target, F_OK) != 0);
    // A prefix cannot borrow metadata from the following IAS1 record.
    FILE *record = fopen(first, "rb");
    assert(record);
    for (size_t length = 0; length < 70; length++) {
        assert(!image_codec_hdr_png_metadata_record(record, length, &actual));
        assert(ftello(record) == 0);
    }
    assert(!fclose(record));
}

/** Checks automatic APNG metadata without caller-supplied mastering or measurements. */
static void check_automatic_apng(const char *first, const char *second, const char *stage,
                                 const char *target, int transfer)
{
    write_frame(first, transfer, "display-p3");
    write_frame(second, transfer, "display-p3");
    write_stage(first, second, stage);
    ImageHdrPngMetadata original, actual;
    assert(image_codec_hdr_png_metadata(first, &original));
    assert(image_sequence_write_automatic_hdr(stage, target, "png", 16, transfer, 90,
                                              true, "deflate"));
    assert(image_codec_hdr_png_metadata(target, &actual));
    assert(actual.has_mdcv && !memcmp(actual.mdcv, original.mdcv, sizeof(actual.mdcv)));
    assert(actual.has_clli && memcmp(actual.clli, original.clli, sizeof(actual.clli)));
    write_frame(second, transfer, "rec2020");
    write_stage(first, second, stage);
    assert(image_sequence_write_automatic_hdr(stage, target, "png", 16, transfer, 90,
                                              true, "deflate"));
    assert(image_codec_hdr_png_metadata(target, &actual));
    assert(!actual.has_mdcv && actual.has_clli);
    write_frame(first, transfer, NULL);
    write_frame(second, transfer, NULL);
    write_stage(first, second, stage);
    assert(image_sequence_write_automatic_hdr(stage, target, "png", 16, transfer, 90,
                                              true, "deflate"));
    assert(image_codec_hdr_png_metadata(target, &actual));
    assert(actual.has_cicp && !actual.has_mdcv && !actual.has_clli);
    assert(!unlink(target));
}

#ifdef IMAGE_CODEC_AVIF_SEQUENCE
/** Verifies independent AVIF mastering descriptions and measured frame light. */
static void check_avif_frames(const char *first, const char *second, const char *stage,
    const char *target, int transfer)
{
    if (!image_sequence_avif_hdr_available()) {
        return;
    }
    write_frame_layout(first, transfer, "display-p3", 64, 64, false);
    write_frame_samples(second, transfer, "rec2020", 64, 64, false, 0xbf);
    write_stage(first, second, stage);
    assert(image_sequence_write_avif_frames_hdr(stage, target, 10, transfer, 90, "none",
        0, 0, -1, -1, true));
    const char *sources[] = {first, second};
    uint8_t first_light[8];
    for (unsigned i = 0; i < 2; i++) {
        ImageHdrPngMetadata expected, actual;
        assert(image_codec_hdr_png_metadata(sources[i], &expected));
        assert(image_heif_sequence_metadata_read(target, 2, i, &actual));
        assert(actual.has_mdcv && !memcmp(actual.mdcv, expected.mdcv, 24));
        assert(actual.has_clli && image_codec_hdr_valid_content_light(actual.clli));
        if (i == 0) {
            memcpy(first_light, actual.clli, sizeof(first_light));
        } else {
            assert(memcmp(first_light, actual.clli, sizeof(first_light)) < 0);
        }
        GError *error = NULL;
        VipsImage *frame = image_codec_sequence(target, i, TRUE, 2, &error);
        assert(frame && !error);
        const void *payload = NULL;
        size_t size = 0;
        assert(!vips_image_get_blob(frame, "majoris-image-mastering-payload", &payload, &size));
        assert(size == 24 && !memcmp(payload, expected.mdcv, size));
        assert(vips_image_get_typeof(frame, "hdr-max-cll-nits"));
        g_object_unref(frame);
    }
    assert(!unlink(target));
}

/** Verifies AVIF track metadata for both supported HDR transfers and legacy omission. */
static void check_avif_sequence(const char *source, const char *stage, const char *target,
                                int transfer)
{
    if (!image_sequence_writer_available("avif")) {
        puts("AVIF codec unavailable; content-light round trip skipped");
        return;
    }
    write_frame(source, transfer, "display-p3");
    write_stage(source, source, stage);
    bool qualified = image_sequence_avif_hdr_available();
    if (qualified) {
        assert(image_sequence_write_avif_hdr(stage, target, 10, transfer, 90, 800, 250));
    } else {
        assert(!image_sequence_write_avif_hdr(stage, target, 10, transfer, 90, 800, 250));
        assert(access(target, F_OK) != 0);
        assert(image_sequence_write(stage, target, "avif", 10, transfer, 90, false, "deflate"));
    }
    avifDecoder *decoder = avifDecoderCreate();
    assert(decoder);
    assert(avifDecoderSetSource(decoder, AVIF_DECODER_SOURCE_TRACKS) == AVIF_RESULT_OK);
    assert(avifDecoderSetIOFile(decoder, target) == AVIF_RESULT_OK);
    assert(avifDecoderParse(decoder) == AVIF_RESULT_OK);
    for (unsigned frame = 0; frame < 2; frame++) {
        assert(avifDecoderNextImage(decoder) == AVIF_RESULT_OK);
        assert(decoder->image->clli.maxCLL == (qualified ? 800 : 0));
        assert(decoder->image->clli.maxPALL == (qualified ? 250 : 0));
    }
    avifDecoderDestroy(decoder);
    if (qualified) {
        GError *error = NULL;
        VipsImage *frame = image_codec_sequence(target, 1, TRUE, 2, &error);
        assert(frame && !error);
        double cll, fall;
        assert(!vips_image_get_double(frame, "hdr-max-cll-nits", &cll) && cll == 800);
        assert(!vips_image_get_double(frame, "hdr-max-fall-nits", &fall) && fall == 250);
        g_object_unref(frame);
    }
    if (qualified) {
        assert(image_sequence_write_avif_hdr(stage, target, 12, transfer, 90, 800, 250));
        decoder = avifDecoderCreate();
        assert(decoder);
        assert(avifDecoderSetSource(decoder, AVIF_DECODER_SOURCE_TRACKS) == AVIF_RESULT_OK);
        assert(avifDecoderSetIOFile(decoder, target) == AVIF_RESULT_OK);
        assert(avifDecoderParse(decoder) == AVIF_RESULT_OK);
        for (unsigned frame = 0; frame < 2; frame++) {
            assert(avifDecoderNextImage(decoder) == AVIF_RESULT_OK);
            assert(decoder->image->depth == 12);
            assert(decoder->image->clli.maxCLL == 800 && decoder->image->clli.maxPALL == 250);
        }
        avifDecoderDestroy(decoder);
        assert(image_sequence_write_avif_hdr(stage, target, 12, transfer, 90, 0, 0));
    } else {
        assert(image_sequence_write(stage, target, "avif", 12, transfer, 90, false, "deflate"));
    }
    assert(!image_sequence_write_avif_hdr(stage, target, 10, transfer, 90, 200, 800));
    assert(!image_sequence_write_avif_hdr(stage, target, 10, 13, 90, 800, 250));
    assert(!unlink(target));
}
#endif

#ifdef IMAGE_CODEC_JXL_SEQUENCE
/** Exercises staged lossless SDR/PQ/HLG JPEG XL animations and strict timing read-back. */
static void check_jxl_sequence(const char *source, const char *stage, const char *target,
                               int transfer)
{
    write_frame(source, transfer, NULL);
    write_stage(source, source, stage);
    assert(image_sequence_write(stage, target, "jxl", 16, transfer, 100, true, "deflate"));
    ImageSequenceFrame frame;
    assert(image_sequence_read_jxl(target, 1, &frame) == 1);
    assert(frame.depth == 16 && frame.transfer == (unsigned)transfer && frame.count == 2);
    assert(frame.width == 2 && frame.height == 1 && frame.loops == 3);
    assert(frame.jxl_intensity_target == (transfer == 16 ? 10000 : transfer == 18 ? 1000 : 203));
    assert(frame.jxl_min_nits >= 0 && frame.jxl_min_nits <= frame.jxl_intensity_target);
    assert(frame.jxl_linear_below >= 0);
    assert(frame.duration_us == 75000 && frame.timestamp_us == 50000);
    assert(frame.pixels[0] == 0x7f && frame.pixels[1] == 0xff);
    g_free(frame.pixels);
    assert(!unlink(target));

}
#endif

#ifdef IMAGE_CODEC_HEIF_SEQUENCE
/** Exercises independently retained mastering through actual HEVC sample decoding. */
static void check_heif_sequence(const char *first, const char *second, const char *stage,
    const char *target, int transfer)
{
    assert(image_sequence_writer_available("heif"));
    write_frame_layout(first, transfer, "display-p3", 64, 64, false);
    write_frame_layout(second, transfer, "rec2020", 64, 64, false);
    write_stage(first, second, stage);
    assert(image_sequence_write_heif_hdr(stage, target, 10, transfer, 90, "none",
        0, 0, 0, 0, true));
    const char *sources[] = {first, second};
    for (unsigned i = 0; i < 2; i++) {
        ImageHdrPngMetadata expected;
        assert(image_codec_hdr_png_metadata(sources[i], &expected));
        GError *error = NULL;
        VipsImage *frame = image_codec_sequence(target, i, FALSE, 2, &error);
        assert(frame && !error);
        const void *payload = NULL;
        size_t size = 0;
        assert(!vips_image_get_blob(frame, "majoris-image-mastering-payload", &payload, &size));
        assert(size == 24 && !memcmp(payload, expected.mdcv, size));
        assert(!vips_image_get_typeof(frame, "hdr-max-cll-nits"));
        g_object_unref(frame);
    }
    assert(!unlink(target));
    // Retention cannot borrow a missing mastering property or reuse source CLLI.
    write_frame_layout(second, transfer, "rec2020", 64, 64, true);
    write_stage(first, second, stage);
    assert(!image_sequence_write_heif_hdr(stage, target, 10, transfer, 90, "none",
        0, 0, 0, 0, true));
    assert(access(target, F_OK) != 0);
    write_frame_layout(first, transfer, "display-p3", 64, 64, true);
    write_stage(first, first, stage);
    assert(image_sequence_write_heif_hdr(stage, target, 12, transfer, 90, "display-p3",
        .005, 1000, 900, 300, false));
    assert(!unlink(target));
    write_frame_samples(first, transfer, "display-p3", 64, 64, false, 0x7f);
    write_frame_samples(second, transfer, "rec2020", 64, 64, false, 0xbf);
    write_stage(first, second, stage);
    assert(image_sequence_write_heif_hdr(stage, target, 10, transfer, 90, "none",
        0, 0, -1, -1, true));
    double measured[2];
    for (unsigned i = 0; i < 2; i++) {
        GError *error = NULL;
        VipsImage *frame = image_codec_sequence(target, i, FALSE, 2, &error);
        assert(frame && !error);
        assert(!vips_image_get_double(frame, "hdr-max-cll-nits", &measured[i]));
        g_object_unref(frame);
    }
    assert(measured[1] > measured[0]);
    assert(!unlink(target));
}
#endif

/** Checks SDR color signaling, exact staged samples, and rejection of a wrong profile. */
static void check_wide_sdr_sequence(const char *source, const char *stage, const char *target)
{
    write_frame(source, 14, NULL);
    write_stage(source, source, stage);
    assert(image_sequence_write(stage, target, "png", 16, 14, 100, true, "deflate"));
    ImageHdrPngMetadata metadata = {0};
    assert(image_codec_hdr_png_metadata(target, &metadata));
    assert(metadata.has_cicp && metadata.cicp[0] == 9 && metadata.cicp[1] == 14);
    assert(!metadata.has_mdcv && !metadata.has_clli);
    ImageSequenceFrame frame;
    assert(image_sequence_read_apng(target, 1, &frame));
    assert(frame.transfer == 14 && frame.depth == 16 && frame.duration_us == 75000);
    assert(frame.pixels[0] == 0x7f && frame.pixels[1] == 0xff);
    g_free(frame.pixels);
    assert(!unlink(target));
    write_frame(source, 13, NULL);
    write_stage(source, source, stage);
    assert(!image_sequence_write(stage, target, "png", 16, 14, 100, true, "deflate"));
    assert(access(target, F_OK) != 0);
}

/** Runs the APNG HDR metadata transaction checks with isolated temporary files. */
int main(void)
{
    assert(!vips_init("test-hdr-sequence-metadata"));
    char directory[] = "/tmp/imagekit-hdr-sequence-XXXXXX";
    assert(mkdtemp(directory));
    char source[128], second[128], stage[128], target[128];
    snprintf(source, sizeof(source), "%s/frame.png", directory);
    snprintf(second, sizeof(second), "%s/second.png", directory);
    snprintf(stage, sizeof(stage), "%s/stage", directory);
    snprintf(target, sizeof(target), "%s/output.png", directory);
    check_wide_sdr_sequence(source, stage, target);
    check_sequence(source, stage, target, 16);
    check_sequence(source, stage, target, 18);
    check_source_mastering(source, second, stage, target, 16);
    check_source_mastering(source, second, stage, target, 18);
    check_automatic_apng(source, second, stage, target, 16);
    check_automatic_apng(source, second, stage, target, 18);
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    check_avif_sequence(source, stage, target, 16);
    check_avif_sequence(source, stage, target, 18);
    check_avif_frames(source, second, stage, target, 16);
    check_avif_frames(source, second, stage, target, 18);
#endif
#ifdef IMAGE_CODEC_JXL_SEQUENCE
    check_jxl_sequence(source, stage, target, 13);
    check_jxl_sequence(source, stage, target, 14);
    check_jxl_sequence(source, stage, target, 16);
    check_jxl_sequence(source, stage, target, 18);
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    check_heif_sequence(source, second, stage, target, 16);
    check_heif_sequence(source, second, stage, target, 18);
#endif
    assert(!unlink(source) && !unlink(second) && !unlink(stage) && !rmdir(directory));
    vips_shutdown();
    puts("Sequence metadata and timing round trips: passed");
    return 0;
}
