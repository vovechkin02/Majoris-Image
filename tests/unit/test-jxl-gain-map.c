#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib/gstdio.h>

#include "bridge.h"

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
#include <jxl/compressed_icc.h>
#include <jxl/decode.h>
#include <jxl/gain_map.h>
#include <lcms2.h>

#include "gain-map.h"
#include "hdr-icc-matrix.h"
#include "hdr-transfer.h"
#include "jxl-gain-box.h"
#endif

/** Verifies source detection, HDR and straight alpha reconstruction through both codecs. */
static void check_gain_map_round_trip(void)
{
    if (!image_codec_jxl_gain_map_available()) {
        g_test_skip("Linked JPEG XL lacks the gain-map bundle API");
        return;
    }
    const float samples[] = {
        .1f, .2f, .3f, 0, 1, 2, 4, .5f,
        8, 3, .5f, 1, 0, 0, 0, 1,
    };
    g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples, sizeof(samples),
        2, 2, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-working-linear", 1);
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-gain-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    g_assert_true(image_codec_jxl_gain_map_write(source, path, &error));
    g_assert_no_error(error);
    g_autoptr(VipsImage) decoded = image_codec_jxl_gain_map_read(path, &error);
    g_assert_no_error(error);
    g_assert_nonnull(decoded);
    g_assert_cmpint(decoded->Bands, ==, 4);
    size_t length = 0;
    g_autofree float *actual = vips_image_write_to_memory(decoded, &length);
    g_assert_nonnull(actual);
    g_assert_cmpuint(length, ==, sizeof(samples));
    for (unsigned index = 0; index < G_N_ELEMENTS(samples); index++) {
        g_assert_cmpfloat(fabs(actual[index] - samples[index]), <, .005);
    }
    g_assert_cmpint(g_unlink(path), ==, 0);
}

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
/** Verifies the original color profile rather than relying on reconstructed pixel tags. */
static void check_base_transfer(const uint8_t *data, size_t size, JxlTransferFunction transfer)
{
    JxlDecoder *decoder = JxlDecoderCreate(NULL);
    g_assert_nonnull(decoder);
    g_assert_cmpint(JxlDecoderSubscribeEvents(decoder, JXL_DEC_COLOR_ENCODING), ==,
                    JXL_DEC_SUCCESS);
    g_assert_cmpint(JxlDecoderSetInput(decoder, data, size), ==, JXL_DEC_SUCCESS);
    JxlDecoderCloseInput(decoder);
    g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_COLOR_ENCODING);
    JxlColorEncoding color;
    g_assert_cmpint(JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                                                      &color), ==, JXL_DEC_SUCCESS);
    g_assert_cmpint(color.primaries, ==, transfer == JXL_TRANSFER_FUNCTION_HLG ?
                    JXL_PRIMARIES_2100 : JXL_PRIMARIES_SRGB);
    g_assert_cmpint(color.transfer_function, ==, transfer);
    if (transfer == JXL_TRANSFER_FUNCTION_HLG) {
        JxlBasicInfo info;
        g_assert_cmpint(JxlDecoderGetBasicInfo(decoder, &info), ==, JXL_DEC_SUCCESS);
        g_assert_cmpfloat(info.intensity_target, ==, 1000);
    }
    JxlDecoderDestroy(decoder);
}

/** Verifies independent rendition authoring through the actual JPEG XL container. */
static void check_independent_renditions(void)
{
    const float low_samples[] = {.1f, .4f, .9f, .5f, 0, .7f, .4f, 1};
    const float high_samples[] = {1.5f, .2f, .5f, .5f, 2, .1f, 0, 1};
    g_autoptr(VipsImage) low = vips_image_new_from_memory_copy(low_samples,
        sizeof(low_samples), 2, 1, 4, VIPS_FORMAT_FLOAT);
    g_autoptr(VipsImage) high = vips_image_new_from_memory_copy(high_samples,
        sizeof(high_samples), 2, 1, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(low);
    g_assert_nonnull(high);
    low->Type = high->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(low, "majoris-image-working-linear", 1);
    vips_image_set_int(high, "majoris-image-working-linear", 1);
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-pair-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    const int transfers[] = {13, 16, 18};
    const JxlTransferFunction base_profiles[] = {JXL_TRANSFER_FUNCTION_SRGB,
        JXL_TRANSFER_FUNCTION_PQ, JXL_TRANSFER_FUNCTION_HLG};
    for (unsigned index = 0; index < G_N_ELEMENTS(transfers); index++) {
        g_assert_true(image_codec_jxl_gain_map_write_pair(low, high, path, transfers[index],
            &error));
        g_assert_no_error(error);
        g_autofree char *encoded = NULL;
        size_t encoded_size = 0;
        g_assert_true(g_file_get_contents(path, &encoded, &encoded_size, &error));
        g_assert_no_error(error);
        check_base_transfer((const uint8_t *)encoded, encoded_size, base_profiles[index]);
        g_autoptr(VipsImage) decoded = image_codec_jxl_gain_map_read(path, &error);
        g_assert_no_error(error);
        g_assert_nonnull(decoded);
        size_t length = 0;
        g_autofree float *actual = vips_image_write_to_memory(decoded, &length);
        g_assert_nonnull(actual);
        g_assert_cmpuint(length, ==, sizeof(high_samples));
        for (unsigned sample = 0; sample < G_N_ELEMENTS(high_samples); sample++) {
            g_assert_cmpfloat(fabs(actual[sample] - high_samples[sample]), <, .01);
        }
    }
    g_assert_false(image_codec_jxl_gain_map_write_pair(high, low, path, 13, &error));
    g_assert_nonnull(error);
    g_clear_error(&error);
    g_assert_cmpint(g_unlink(path), ==, 0);
}

/** Checks every additional native authoring profile, including the actual bundle fields. */
static void check_extended_profiles(void)
{
    const float pq_samples[] = {.1f, .2f, .3f, 0, 8, 3, .5f, .5f, 0, 0, 0, 1};
    const float hlg_samples[] = {.1f, .2f, .3f, 0, 2, 1, .5f, .5f, 0, 0, 0, 1};
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-profiles-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    const JxlTransferFunction transfers[] = {JXL_TRANSFER_FUNCTION_SRGB,
        JXL_TRANSFER_FUNCTION_PQ, JXL_TRANSFER_FUNCTION_HLG};
    for (unsigned direction = 0; direction < G_N_ELEMENTS(transfers); direction++) {
        JxlTransferFunction transfer = transfers[direction];
        gboolean hdr_base = transfer != JXL_TRANSFER_FUNCTION_SRGB;
        gboolean hlg = transfer == JXL_TRANSFER_FUNCTION_HLG;
        const float *samples = hlg ? hlg_samples : pq_samples;
        g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples,
            sizeof(pq_samples), 3, 1, 4, VIPS_FORMAT_FLOAT);
        g_assert_nonnull(source);
        source->Type = VIPS_INTERPRETATION_scRGB;
        vips_image_set_int(source, "majoris-image-working-linear", 1);
        for (unsigned profile = 0; profile < 2; profile++) {
            gboolean rgb = profile != 0;
            if (hlg) {
                g_assert_true(image_codec_jxl_gain_map_write_hlg(source, path, rgb, &error));
            } else {
                g_assert_true(image_codec_jxl_gain_map_write_profile(source, path, hdr_base, rgb,
                                                                    &error));
            }
            g_assert_no_error(error);
            g_autofree char *data = NULL;
            size_t size = 0;
            g_assert_true(g_file_get_contents(path, &data, &size, &error));
            g_assert_no_error(error);
            check_base_transfer((const uint8_t *)data, size, transfer);
            const uint8_t *payload = NULL;
            size_t payload_size = 0;
            uint8_t *owned = NULL;
            g_assert_cmpint(image_codec_jxl_gain_box((const uint8_t *)data, size, &payload,
                                                    &payload_size, &owned), ==, 1);
            JxlGainMapBundle bundle = {0};
            size_t consumed = 0;
            g_assert_true(JxlGainMapReadBundle(&bundle, payload, payload_size, &consumed));
            g_assert_cmpuint(consumed, ==, payload_size);
            ImageGainMapMetadata metadata;
            g_assert_true(image_codec_gain_map_parse(bundle.gain_map_metadata,
                bundle.gain_map_metadata_size, &metadata));
            g_assert_cmpuint(metadata.channels, ==, rgb ? 3 : 1);
            double peak = 8;
            if (hlg) {
                const double working[] = {2, 1, .5};
                double rec2020[3];
                g_assert_true(image_codec_hdr_convert_primaries(working, 1, 9, rec2020));
                peak = fmax(rec2020[0], fmax(rec2020[1], rec2020[2]));
            }
            double headroom = ceil(log2(peak) * 65536) / 65536;
            g_assert_cmpfloat(metadata.base_headroom, ==, hdr_base ? headroom : 0);
            g_assert_cmpfloat(metadata.alternate_headroom, ==, hdr_base ? 0 : headroom);
            g_assert_true(bundle.has_color_encoding);
            g_assert_cmpint(bundle.color_encoding.primaries, ==, hlg ? JXL_PRIMARIES_2100 :
                            JXL_PRIMARIES_SRGB);
            g_assert_cmpint(bundle.color_encoding.transfer_function, ==,
                            hdr_base ? JXL_TRANSFER_FUNCTION_SRGB : JXL_TRANSFER_FUNCTION_PQ);
            g_free(owned);
            g_autoptr(VipsImage) decoded = image_codec_jxl_gain_map_read(path, &error);
            g_assert_no_error(error);
            g_assert_nonnull(decoded);
            size_t actual_size = 0;
            g_autofree float *actual = vips_image_write_to_memory(decoded, &actual_size);
            g_assert_nonnull(actual);
            g_assert_cmpuint(actual_size, ==, sizeof(pq_samples));
            for (unsigned index = 0; index < G_N_ELEMENTS(pq_samples); index++) {
                g_assert_cmpfloat(fabs(actual[index] - samples[index]), <, .005);
            }
        }
    }
    g_assert_cmpint(g_unlink(path), ==, 0);
}

/** Checks actual custom ICC carrier encoding, retained base profile and HDR reconstruction. */
static void check_custom_renditions(void)
{
    const char *directory = g_getenv("IMAGE_TEST_FIXTURE_DIR");
    g_assert_nonnull(directory);
    const char *names[] = {"custom-rgb-gamma.icc", "custom-rgb-pq.icc", "custom-rgb-hlg.icc"};
    const int transfers[] = {13, 16, 18};
    for (unsigned mode = 0; mode < G_N_ELEMENTS(transfers); mode++) {
        g_autofree char *profile_path = g_build_filename(directory, names[mode], NULL);
        g_autofree char *profile = NULL;
        gsize profile_size = 0;
        g_autoptr(GError) error = NULL;
        g_assert_true(g_file_get_contents(profile_path, &profile, &profile_size, &error));
        g_assert_no_error(error);
        ImageHdrIccMatrix matrix;
        g_assert_true(image_codec_icc_linear_matrix((const uint8_t *)profile, profile_size,
            transfers[mode] == 18, &matrix));
        const double low[] = {.65, .03, .02}, high[] = {2.6, .12, .08};
        double work_low[3], work_high[3];
        g_assert_true(image_codec_hdr_apply_matrix(matrix.rgb, low, work_low));
        g_assert_true(image_codec_hdr_apply_matrix(matrix.rgb, high, work_high));
        float sdr[] = {work_low[0], work_low[1], work_low[2], .5f};
        float hdr[] = {work_high[0], work_high[1], work_high[2], .5f};
        g_autoptr(VipsImage) low_image = vips_image_new_from_memory_copy(sdr, sizeof(sdr),
            1, 1, 4, VIPS_FORMAT_FLOAT);
        g_autoptr(VipsImage) high_image = vips_image_new_from_memory_copy(hdr, sizeof(hdr),
            1, 1, 4, VIPS_FORMAT_FLOAT);
        g_assert_nonnull(low_image);
        g_assert_nonnull(high_image);
        low_image->Type = high_image->Type = VIPS_INTERPRETATION_scRGB;
        vips_image_set_int(low_image, "majoris-image-working-linear", 1);
        vips_image_set_int(high_image, "majoris-image-working-linear", 1);
        g_autofree char *path = NULL;
        int descriptor = g_file_open_tmp("imagekit-jxl-custom-XXXXXX", &path, &error);
        g_assert_no_error(error);
        g_assert_cmpint(descriptor, >=, 0);
        close(descriptor);
        g_assert_true(image_codec_jxl_gain_map_write_pair_icc(low_image, high_image, path,
            transfers[mode], (const uint8_t *)profile, profile_size, &error));
        g_assert_no_error(error);
        g_autoptr(VipsImage) decoded = image_codec_jxl_gain_map_read(path, &error);
        g_assert_no_error(error);
        g_assert_nonnull(decoded);
        size_t size;
        g_autofree float *actual = vips_image_write_to_memory(decoded, &size);
        g_assert_cmpuint(size, ==, sizeof(hdr));
        for (unsigned c = 0; c < 4; c++) {
            g_assert_cmpfloat(fabs(actual[c] - hdr[c]), <, .01);
        }
        g_autofree char *data = NULL;
        gsize data_size = 0;
        g_assert_true(g_file_get_contents(path, &data, &data_size, &error));
        g_assert_no_error(error);
        const uint8_t *payload = NULL;
        size_t payload_size = 0, consumed = 0;
        uint8_t *owned = NULL;
        g_assert_cmpint(image_codec_jxl_gain_box((const uint8_t *)data, data_size, &payload,
            &payload_size, &owned), ==, 1);
        JxlGainMapBundle bundle = {0};
        g_assert_true(JxlGainMapReadBundle(&bundle, payload, payload_size, &consumed));
        g_assert_cmpuint(consumed, ==, payload_size);
        g_assert_false(bundle.has_color_encoding);
        g_assert_cmpuint(bundle.alt_icc_size, >, 0);
        uint8_t *alternate = NULL;
        size_t alternate_size = 0;
        g_assert_true(JxlICCProfileDecode(NULL, bundle.alt_icc, bundle.alt_icc_size,
            &alternate, &alternate_size));
        ImageHdrIccMatrix other;
        g_assert_true(image_codec_icc_linear_matrix(alternate, alternate_size, false, &other));
        for (unsigned row = 0; row < 3; row++) {
            for (unsigned c = 0; c < 3; c++) {
                g_assert_cmpfloat(fabs(other.rgb[row][c] - matrix.rgb[row][c]), <, .0001);
            }
        }
        free(alternate); /* libjxl default memory manager. */
        g_free(owned);
        JxlDecoder *decoder = JxlDecoderCreate(NULL);
        g_assert_nonnull(decoder);
        g_assert_cmpint(JxlDecoderSubscribeEvents(decoder, JXL_DEC_COLOR_ENCODING), ==,
            JXL_DEC_SUCCESS);
        g_assert_cmpint(JxlDecoderSetInput(decoder, (const uint8_t *)data, data_size), ==,
            JXL_DEC_SUCCESS);
        JxlDecoderCloseInput(decoder);
        g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_COLOR_ENCODING);
        size_t retained_size;
        g_assert_cmpint(JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_ORIGINAL,
            &retained_size), ==, JXL_DEC_SUCCESS);
        g_assert_cmpuint(retained_size, ==, profile_size);
        g_autofree uint8_t *retained = g_malloc(retained_size);
        g_assert_cmpint(JxlDecoderGetColorAsICCProfile(decoder, JXL_COLOR_PROFILE_TARGET_ORIGINAL,
            retained, retained_size), ==, JXL_DEC_SUCCESS);
        g_assert_true(!memcmp(retained, profile, retained_size));
        JxlDecoderDestroy(decoder);
        g_assert_cmpint(g_unlink(path), ==, 0);
    }
}

/** Builds a custom RGB matrix profile, optionally with explicit PQ CICP. */
static uint8_t *make_alternate_icc(size_t *compressed_size, gboolean hdr)
{
    cmsCIExyY white = {.3127, .3290, 1};
    cmsCIExyYTRIPLE primaries = {{.68, .32, 1}, {.265, .69, 1}, {.15, .06, 1}};
    float samples[1024];
    for (unsigned index = 0; index < G_N_ELEMENTS(samples); index++) {
        double code = index / 1023.0;
        samples[index] = hdr ? image_codec_pq_to_linear(code) / 10000.0 :
            pow(code, 2.2);
    }
    cmsToneCurve *curve = cmsBuildTabulatedToneCurveFloat(NULL, G_N_ELEMENTS(samples), samples);
    g_assert_nonnull(curve);
    cmsToneCurve *curves[] = {curve, curve, curve};
    cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    g_assert_nonnull(profile);
    cmsSetProfileVersion(profile, 4.4);
    const uint8_t cicp[] = {'c', 'i', 'c', 'p', 0, 0, 0, 0, 2, 16, 0, 1};
    if (hdr) {
        g_assert_true(cmsWriteRawTag(profile, (cmsTagSignature)0x63696370, cicp,
                                    sizeof(cicp)));
    }
    cmsUInt32Number size = 0;
    g_assert_true(cmsSaveProfileToMem(profile, NULL, &size));
    g_autofree uint8_t *bytes = g_malloc(size);
    g_assert_true(cmsSaveProfileToMem(profile, bytes, &size));
    cmsCloseProfile(profile);
    uint8_t *compressed = NULL;
    g_assert_true(JxlICCProfileEncode(NULL, bytes, size, &compressed, compressed_size));
    g_assert_nonnull(compressed);
    return compressed;
}

/** Replaces a plain gain-map box with a new alternate-color bundle. */
static void rewrite_gain_map(const char *path, const uint8_t *original, size_t length,
                             const uint8_t *icc, size_t icc_size)
{
    const uint8_t *payload = NULL;
    size_t payload_size = 0;
    uint8_t *owned = NULL;
    g_assert_cmpint(image_codec_jxl_gain_box(original, length, &payload, &payload_size,
                                            &owned), ==, 1);
    g_assert_null(owned);
    g_assert_cmpuint(payload - original, >=, 8);
    const uint8_t *box = payload - 8;
    g_assert_cmpmem(box + 4, 4, "jhgm", 4);
    uint32_t box_size = ((uint32_t)box[0] << 24) | ((uint32_t)box[1] << 16) |
        ((uint32_t)box[2] << 8) | box[3];
    g_assert_cmpuint(box_size, ==, payload_size + 8);
    JxlGainMapBundle bundle = {0};
    size_t consumed = 0;
    g_assert_true(JxlGainMapReadBundle(&bundle, payload, payload_size, &consumed));
    g_assert_cmpuint(consumed, ==, payload_size);
    g_assert_cmpuint(bundle.gain_map_metadata_size, ==, 37);
    uint8_t metadata[37];
    memcpy(metadata, bundle.gain_map_metadata, sizeof(metadata));
    metadata[4] &= (uint8_t)~0x40u; // Use the alternate RGB math space.
    bundle.gain_map_metadata = metadata;
    bundle.has_color_encoding = JXL_FALSE;
    bundle.alt_icc = icc;
    bundle.alt_icc_size = icc_size;
    size_t size = 0;
    g_assert_true(JxlGainMapGetBundleSize(&bundle, &size));
    g_assert_cmpuint(size, <, UINT32_MAX - 8);
    g_autofree uint8_t *encoded = g_malloc(size);
    size_t written = 0;
    g_assert_true(JxlGainMapWriteBundle(&bundle, encoded, size, &written));
    g_assert_cmpuint(written, ==, size);
    uint32_t total = (uint32_t)size + 8;
    const uint8_t header[] = {total >> 24, total >> 16, total >> 8, total,
                              'j', 'h', 'g', 'm'};
    g_autoptr(GByteArray) file = g_byte_array_new();
    g_byte_array_append(file, original, box - original);
    g_byte_array_append(file, header, sizeof(header));
    g_byte_array_append(file, encoded, size);
    g_byte_array_append(file, box + box_size, length - (box - original) - box_size);
    g_autoptr(GError) error = NULL;
    g_assert_true(g_file_set_contents(path, (const char *)file->data, file->len, &error));
    g_assert_no_error(error);
}

/** Checks the compressed custom ICC path and explicit rejection of corrupt profiles. */
static void check_alternate_icc(void)
{
    const float samples[] = {.2f, .2f, .2f, .5f, 4, 4, 4, 1};
    g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples, sizeof(samples),
        2, 1, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-working-linear", 1);
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-icc-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    g_assert_true(image_codec_jxl_gain_map_write(source, path, &error));
    g_assert_no_error(error);
    g_autofree char *original = NULL;
    size_t length = 0;
    g_assert_true(g_file_get_contents(path, &original, &length, &error));
    g_assert_no_error(error);
    size_t compressed_size = 0;
    uint8_t *compressed = make_alternate_icc(&compressed_size, TRUE);
    rewrite_gain_map(path, (const uint8_t *)original, length, compressed, compressed_size);
    free(compressed); /* libjxl default memory manager. */
    g_autoptr(VipsImage) decoded = image_codec_jxl_gain_map_read(path, &error);
    g_assert_no_error(error);
    g_assert_nonnull(decoded);
    size_t actual_size = 0;
    g_autofree float *actual = vips_image_write_to_memory(decoded, &actual_size);
    g_assert_nonnull(actual);
    g_assert_cmpuint(actual_size, ==, sizeof(samples));
    for (unsigned index = 0; index < G_N_ELEMENTS(samples); index++) {
        g_assert_cmpfloat(fabs(actual[index] - samples[index]), <, .01);
    }
    compressed = make_alternate_icc(&compressed_size, FALSE);
    rewrite_gain_map(path, (const uint8_t *)original, length, compressed, compressed_size);
    free(compressed); /* libjxl default memory manager. */
    g_autoptr(VipsImage) matrix_decoded = image_codec_jxl_gain_map_read(path, &error);
    g_assert_no_error(error);
    g_assert_nonnull(matrix_decoded);
    g_clear_pointer(&actual, g_free);
    actual = vips_image_write_to_memory(matrix_decoded, &actual_size);
    g_assert_nonnull(actual);
    g_assert_cmpuint(actual_size, ==, sizeof(samples));
    for (unsigned index = 0; index < G_N_ELEMENTS(samples); index++) {
        g_assert_cmpfloat(fabs(actual[index] - samples[index]), <, .01);
    }
    const uint8_t invalid[] = {0xff, 0xff, 0xff, 0xff};
    rewrite_gain_map(path, (const uint8_t *)original, length, invalid, sizeof(invalid));
    g_autoptr(VipsImage) rejected = image_codec_jxl_gain_map_read(path, &error);
    g_assert_null(rejected);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_cmpint(g_unlink(path), ==, 0);
}
#endif

/** Rejects a malformed gain-map box even when the optional bundle API is unavailable. */
static void check_invalid_box(void)
{
    const uint8_t file[] = {
        0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10,
        0, 0, 0, 8, 'j', 'h', 'g', 'm',
    };
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-invalid-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    g_assert_true(g_file_set_contents(path, (const char *)file, sizeof(file), &error));
    g_assert_no_error(error);
    g_autoptr(VipsImage) image = image_codec_jxl_gain_map_read(path, &error);
    g_assert_null(image);
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_cmpint(g_unlink(path), ==, 0);
}

/** Initializes native imaging and registers the gain-map integration checks. */
int main(int argc, char **argv)
{
    if (VIPS_INIT(argv[0])) {
        return 1;
    }
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/jxl-gain-map/round-trip", check_gain_map_round_trip);
    g_test_add_func("/jxl-gain-map/invalid-box", check_invalid_box);
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
    g_test_add_func("/jxl-gain-map/alternate-icc", check_alternate_icc);
    g_test_add_func("/jxl-gain-map/extended-profiles", check_extended_profiles);
    g_test_add_func("/jxl-gain-map/independent-renditions", check_independent_renditions);
    g_test_add_func("/jxl-gain-map/custom-renditions", check_custom_renditions);
#endif
    int status = g_test_run();
    vips_shutdown();
    return status;
}
