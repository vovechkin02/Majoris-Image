#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <glib/gstdio.h>

#include "bridge.h"

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
#include <jxl/compressed_icc.h>
#include <jxl/encode.h>
#include <jxl/gain_map.h>
#include <lcms2.h>

#include "gain-map.h"
#include "binary-fields.h"
#include "hdr-icc-matrix.h"
#include "hdr-transfer.h"
#include "jxl-gain-box.h"
#endif

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
/** Encodes two fixed fixture pixels with libjxl, independently of the component. */
static GByteArray *encode_fixture(const uint16_t *samples, unsigned channels,
                                  JxlTransferFunction transfer, const uint8_t *bundle,
                                  size_t bundle_size)
{
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    g_assert_nonnull(encoder);
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = 2;
    info.ysize = 1;
    info.bits_per_sample = 16;
    info.num_color_channels = channels == 1 ? 1 : 3;
    info.num_extra_channels = channels == 4 ? 1 : 0;
    info.alpha_bits = channels == 4 ? 16 : 0;
    info.uses_original_profile = JXL_TRUE;
    JxlColorEncoding color;
    JxlColorEncodingSetToSRGB(&color, channels == 1);
    color.transfer_function = transfer;
    if (transfer == JXL_TRANSFER_FUNCTION_HLG) {
        color.primaries = JXL_PRIMARIES_2100;
        info.intensity_target = 1000;
    } else if (transfer == JXL_TRANSFER_FUNCTION_PQ) {
        info.intensity_target = 10000;
    }
    g_assert_cmpint(JxlEncoderSetBasicInfo(encoder, &info), ==, JXL_ENC_SUCCESS);
    g_assert_cmpint(JxlEncoderSetColorEncoding(encoder, &color), ==, JXL_ENC_SUCCESS);
    if (bundle) {
        g_assert_cmpint(JxlEncoderUseBoxes(encoder), ==, JXL_ENC_SUCCESS);
    }
    JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
    g_assert_nonnull(settings);
    g_assert_cmpint(JxlEncoderSetFrameLossless(settings, JXL_TRUE), ==, JXL_ENC_SUCCESS);
    JxlPixelFormat format = {channels, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    g_assert_cmpint(JxlEncoderAddImageFrame(settings, &format, samples,
        2 * channels * sizeof(uint16_t)), ==, JXL_ENC_SUCCESS);
    if (bundle) {
        g_assert_cmpint(JxlEncoderAddBox(encoder, "jhgm", bundle, bundle_size,
            JXL_FALSE), ==, JXL_ENC_SUCCESS);
    }
    JxlEncoderCloseInput(encoder);
    GByteArray *bytes = g_byte_array_new();
    JxlEncoderStatus status;
    do {
        uint8_t buffer[4096];
        uint8_t *next = buffer;
        size_t remaining = sizeof(buffer);
        status = JxlEncoderProcessOutput(encoder, &next, &remaining);
        g_assert_true(status == JXL_ENC_SUCCESS || status == JXL_ENC_NEED_MORE_OUTPUT);
        g_byte_array_append(bytes, buffer, sizeof(buffer) - remaining);
    } while (status == JXL_ENC_NEED_MORE_OUTPUT);
    JxlEncoderDestroy(encoder);
    return bytes;
}

/** Extracts the complete codestream when libjxl wraps the fixture in a container. */
static GByteArray *fixture_codestream(const GByteArray *encoded)
{
    GByteArray *stream = g_byte_array_new();
    if (encoded->len >= 2 && encoded->data[0] == 0xff && encoded->data[1] == 0x0a) {
        g_byte_array_append(stream, encoded->data, encoded->len);
        return stream;
    }
    unsigned part = 0;
    gboolean complete = FALSE;
    for (size_t offset = 0; encoded->len - offset >= 8;) {
        const uint8_t *box = encoded->data + offset;
        size_t size = image_read_be32(box);
        g_assert_cmpuint(size, >=, 8);
        g_assert_cmpuint(size, <=, encoded->len - offset);
        if (!memcmp(box + 4, "jxlc", 4)) {
            g_assert_cmpuint(stream->len, ==, 0);
            g_byte_array_append(stream, box + 8, size - 8);
            complete = TRUE;
        } else if (!memcmp(box + 4, "jxlp", 4)) {
            g_assert_false(complete);
            g_assert_cmpuint(size, >=, 12);
            uint32_t index = image_read_be32(box + 8);
            g_assert_cmpuint(index & 0x7fffffff, ==, part++);
            g_byte_array_append(stream, box + 12, size - 12);
            complete = (index >> 31) != 0;
        }
        offset += size;
    }
    g_assert_true(complete);
    return stream;
}

/** Builds a fixed two-pixel carrier from explicit ISO fractions and known samples. */
static void write_fixture(const char *path, JxlTransferFunction transfer, unsigned channels)
{
    const uint16_t base[] = {32768, 32768, 32768, 32768, 49151, 49151, 49151, 65535};
    const uint16_t map[] = {0, 0, 0, 65535, 65535, 65535};
    const uint16_t scalar[] = {0, 65535};
    g_autoptr(GByteArray) encoded = encode_fixture(channels == 1 ? scalar : map,
        channels, JXL_TRANSFER_FUNCTION_LINEAR, NULL, 0);
    g_autoptr(GByteArray) stream = fixture_codestream(encoded);
    g_assert_cmpuint(stream->len, >, 2);
    g_assert_cmpuint(stream->data[0], ==, 0xff);
    g_assert_cmpuint(stream->data[1], ==, 0x0a);
    // Denominator 1, base/alternate headrooms 0 and 2, min/max gain 0 and 2,
    // gamma 1 and zero offsets. Backward fixtures swap the two headrooms.
    uint8_t metadata[77] = {0, 0, 0, 0, 0x48, 0, 0, 0, 1,
        0, 0, 0, 0, 0, 0, 0, 2};
    if (transfer != JXL_TRANSFER_FUNCTION_SRGB) {
        metadata[12] = 2;
        metadata[16] = 0;
    }
    if (channels == 3) {
        metadata[4] |= 0x80;
    }
    for (unsigned c = 0; c < channels; c++) {
        metadata[17 + 20 * c + 7] = 2;
        metadata[17 + 20 * c + 11] = 1;
    }
    JxlGainMapBundle bundle = {0};
    bundle.gain_map_metadata = metadata;
    bundle.gain_map_metadata_size = 17 + 20 * channels;
    bundle.gain_map = stream->data;
    bundle.gain_map_size = stream->len;
    bundle.has_color_encoding = JXL_TRUE;
    JxlColorEncodingSetToSRGB(&bundle.color_encoding, JXL_FALSE);
    if (transfer == JXL_TRANSFER_FUNCTION_SRGB) {
        bundle.color_encoding.transfer_function = JXL_TRANSFER_FUNCTION_PQ;
    } else if (transfer == JXL_TRANSFER_FUNCTION_HLG) {
        bundle.color_encoding.primaries = JXL_PRIMARIES_2100;
    }
    size_t length = 0, written = 0;
    g_assert_true(JxlGainMapGetBundleSize(&bundle, &length));
    g_autofree uint8_t *bytes = g_malloc(length);
    g_assert_true(JxlGainMapWriteBundle(&bundle, bytes, length, &written));
    g_assert_cmpuint(written, ==, length);
    g_autoptr(GByteArray) container = encode_fixture(base, 4, transfer, bytes, length);
    g_autoptr(GError) error = NULL;
    g_assert_true(g_file_set_contents(path, (const char *)container->data, container->len,
        &error));
    g_assert_no_error(error);
}

/** Computes the expected neutral sample values without calling the gain-map decoder. */
static void expected_fixture(JxlTransferFunction transfer, float samples[8])
{
    const uint16_t codes[] = {32768, 49151};
    for (unsigned i = 0; i < 2; i++) {
        double code = codes[i] / 65535.0;
        double value;
        if (transfer == JXL_TRANSFER_FUNCTION_SRGB) {
            value = pow((code + .055) / 1.055, 2.4) * (i ? 4 : 1);
        } else if (transfer == JXL_TRANSFER_FUNCTION_PQ) {
            value = image_codec_pq_to_linear(code) / 203.0;
        } else {
            double scene = code <= .5 ? code * code / 3 :
                (exp((code - .55991073) / .17883277) + .28466892) / 12;
            value = pow(scene, 1.2) * 1000 / 203;
        }
        for (unsigned c = 0; c < 3; c++) {
            samples[i * 4 + c] = (float)value;
        }
        samples[i * 4 + 3] = i ? 1 : 32768 / 65535.0f;
    }
}

/** Checks existing SDR/PQ/HLG base carriers and scalar/RGB gain decoding. */
static void check_gain_map_fixtures(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-gain-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    const JxlTransferFunction transfers[] = {JXL_TRANSFER_FUNCTION_SRGB,
        JXL_TRANSFER_FUNCTION_PQ, JXL_TRANSFER_FUNCTION_HLG};
    for (unsigned i = 0; i < G_N_ELEMENTS(transfers); i++) {
        for (unsigned channels = 1; channels <= 3; channels += 2) {
            write_fixture(path, transfers[i], channels);
            float expected[8];
            expected_fixture(transfers[i], expected);
            g_autoptr(VipsImage) decoded = image_codec_jxl_gain_map_read(path, &error);
            g_assert_no_error(error);
            g_assert_nonnull(decoded);
            g_assert_cmpint(decoded->Xsize, ==, 2);
            g_assert_cmpint(decoded->Ysize, ==, 1);
            g_assert_cmpint(decoded->Bands, ==, 4);
            size_t length = 0;
            g_autofree float *actual = vips_image_write_to_memory(decoded, &length);
            g_assert_cmpuint(length, ==, sizeof(expected));
            for (unsigned c = 0; c < G_N_ELEMENTS(expected); c++) {
                g_assert_cmpfloat(fabs(actual[c] - expected[c]), <, .01);
            }
        }
    }
    g_assert_cmpint(g_unlink(path), ==, 0);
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
    float samples[8];
    expected_fixture(JXL_TRANSFER_FUNCTION_SRGB, samples);
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int descriptor = g_file_open_tmp("imagekit-jxl-icc-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(descriptor, >=, 0);
    close(descriptor);
    write_fixture(path, JXL_TRANSFER_FUNCTION_SRGB, 1);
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
    g_test_add_func("/jxl-gain-map/invalid-box", check_invalid_box);
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
    g_test_add_func("/jxl-gain-map/alternate-icc", check_alternate_icc);
    g_test_add_func("/jxl-gain-map/fixtures", check_gain_map_fixtures);
#endif
    int status = g_test_run();
    vips_shutdown();
    return status;
}
