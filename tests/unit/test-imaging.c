#include <fcntl.h>
#include <math.h>
#include <string.h>
#include <unistd.h>

#include <glib/gstdio.h>

#include <jxl/decode.h>
#include <libheif/heif.h>

#include "bridge.h"
#include "hdr-transfer.h"
#include "hdr-metadata.h"
#include "motion-photo.h"
#include "sequence-writer.h"

static VipsImage *constant_image(float value, gboolean alpha)
{
    int bands = alpha ? 4 : 3;
    float *data = g_new(float, 64 * 32 * bands);
    for (int p = 0; p < 64 * 32; p++) {
        data[p * bands] = data[p * bands + 1] = data[p * bands + 2] = value;
        if (alpha) {
            data[p * bands + 3] = .375;
        }
    }
    VipsImage *image = vips_image_new_from_memory_copy(data, 64 * 32 * bands * sizeof(float), 64,
                                                       32, bands, VIPS_FORMAT_FLOAT);
    g_free(data);
    image->Type = VIPS_INTERPRETATION_scRGB;
    return image;
}

static double sample(VipsImage *image, int band)
{
    double *pixel = NULL;
    int count = 0;
    g_assert_cmpint(vips_getpoint(image, &pixel, &count, 16, 16, NULL), ==, 0);
    g_assert_cmpint(count, >, band);
    double value = pixel[band];
    g_free(pixel);
    return value;
}

static void linear_reference(void)
{
    GError *error = NULL;
    VipsImage *input = constant_image(.5, TRUE);
    VipsImage *linear = image_codec_to_linear(input, &error);
    g_assert_no_error(error);
    g_assert_cmpfloat_with_epsilon(sample(linear, 0), .5, 1e-6);
    g_assert_cmpfloat_with_epsilon(sample(linear, 3), .375, 1e-6);
    VipsImage *encoded = NULL;
    g_assert_cmpint(vips_colourspace(linear, &encoded, VIPS_INTERPRETATION_sRGB, NULL), ==, 0);
    g_assert_cmpfloat_with_epsilon(sample(encoded, 3), .375 * 255, 1);
    g_object_unref(encoded);
    g_object_unref(linear);
    g_object_unref(input);
}

static void pq_reference(void)
{
    GError *error = NULL;
    VipsImage *input = constant_image(.5080784215, FALSE);
    vips_image_set_int(input, "majoris-image-transfer", 16);
    vips_image_set_int(input, "majoris-image-primaries", 9);
    VipsImage *linear = image_codec_to_linear(input, &error);
    g_assert_no_error(error);
    g_assert_cmpfloat_with_epsilon(sample(linear, 0), 100.0 / 203.0, .0001);
    g_object_unref(linear);
    g_object_unref(input);
}

static void rec2020_primary_reference(void)
{
    const float red[] = {1, 0, 0, .5f};
    g_autoptr(VipsImage) source =
        vips_image_new_from_memory_copy(red, sizeof red, 1, 1, 4, VIPS_FORMAT_FLOAT);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-transfer", 8);
    vips_image_set_int(source, "majoris-image-primaries", 9);
    g_autoptr(GError) error = NULL;
    g_autoptr(VipsImage) converted = image_codec_to_linear(source, &error);
    g_assert_no_error(error);
    g_assert_nonnull(converted);
    size_t length;
    g_autofree float *pixel = vips_image_write_to_memory(converted, &length);
    g_assert_cmpuint(length, ==, sizeof red);
    // Linear BT.2020 red expressed in linear sRGB, including negative values.
    g_assert_cmpfloat_with_epsilon(pixel[0], 1.66049, .0001);
    g_assert_cmpfloat_with_epsilon(pixel[1], -.12455, .0001);
    g_assert_cmpfloat_with_epsilon(pixel[2], -.01815, .0001);
    g_assert_cmpfloat_with_epsilon(pixel[3], .5, 1e-6);
}

static void assert_mif1(const char *path, int width, int height, const float *expected)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *bytes = NULL;
    gsize length;
    guint8 header[] = {
        'M', 'I', 'F', '1', 0, 0, width >> 8, width & 255, 0, 0, height >> 8, height & 255,
    };
    gsize pixel_bytes = (gsize)width * height * 4 * sizeof(float);

    g_assert_true(g_file_get_contents(path, &bytes, &length, &error));
    g_assert_no_error(error);
    g_assert_cmpuint(length, ==, sizeof header + pixel_bytes);
    g_assert_cmpmem(bytes, sizeof header, header, sizeof header);
    g_assert_cmpmem(bytes + sizeof header, pixel_bytes, expected, pixel_bytes);
}

static void float_buffer_boundaries(void)
{
    const float values[] = {
        NAN,   INFINITY, -INFINITY, NAN, -2, 4, .25f, -1, 4,    -2,   .5f, 2,
        -0.0f, 3,        -1,        0,   2,  3, 4,    1,  .25f, -.5f, 2,   .625f,
    };
    const float expected[] = {
        0,     0, 0,  1, -2, 4, .25f, 0, 4,    -2,   .5f, 1,
        -0.0f, 3, -1, 0, 2,  3, 4,    1, .25f, -.5f, 2,   .625f,
    };
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("imagekit-float-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "float.buffer", NULL);
    g_autoptr(VipsImage) source =
        vips_image_new_from_memory_copy(values, sizeof values, 3, 2, 4, VIPS_FORMAT_FLOAT);
    g_assert_true(image_codec_write_pixels(source, path, &error));
    g_assert_no_error(error);
    assert_mif1(path, 3, 2, expected);
    g_autoptr(VipsImage) decoded = image_codec_read_pixels(path, &error);
    g_assert_no_error(error);
    g_assert_nonnull(decoded);
    size_t length;
    g_autofree float *pixels = vips_image_write_to_memory(decoded, &length);
    g_assert_cmpmem(pixels, length, expected, sizeof expected);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(dir), ==, 0);
}

/** Validates the export-only transport independently of the Glycin loader. */
static void staged_pixel_transport(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *path = NULL;
    int fd = g_file_open_tmp("imagekit-staged-XXXXXX", &path, &error);
    g_assert_no_error(error);
    g_assert_cmpint(fd, >=, 0);
    // A sparse 16 Mi-pixel-plus-one-row input avoids allocating a second image.
    const guint32 width = 4097, height = 4096;
    const guint32 dimensions[] = {GUINT32_TO_BE(width), GUINT32_TO_BE(height)};
    const float pixel[] = {.25f, .5f, .75f, 1};
    g_assert_cmpint(write(fd, "MIF2", 4), ==, 4);
    g_assert_cmpint(write(fd, dimensions, sizeof dimensions), ==, sizeof dimensions);
    off_t length = 12 + (guint64)width * height * 16;
    g_assert_cmpint(ftruncate(fd, length), ==, 0);
    g_assert_cmpint(pwrite(fd, pixel, sizeof pixel, length - sizeof pixel), ==, sizeof pixel);
    g_assert_cmpint(close(fd), ==, 0);
    g_autoptr(VipsImage) image = image_codec_read_staged_pixels(path, &error);
    g_assert_no_error(error);
    g_assert_nonnull(image);
    g_assert_cmpint(image->Xsize, ==, width);
    g_assert_cmpint(image->Ysize, ==, height);
    double *actual = NULL;
    int bands = 0;
    g_assert_cmpint(vips_getpoint(image, &actual, &bands, width - 1, height - 1, NULL), ==, 0);
    g_assert_cmpint(bands, ==, 4);
    for (int channel = 0; channel < bands; channel++) {
        g_assert_cmpfloat(actual[channel], ==, pixel[channel]);
    }
    g_free(actual);
    g_clear_object(&image);
    g_assert_null(image_codec_read_pixels(path, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_clear_error(&error);
    g_assert_cmpint(truncate(path, 12), ==, 0);
    g_assert_null(image_codec_read_staged_pixels(path, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_cmpint(g_unlink(path), ==, 0);
}

static void float_buffer_sequential(gconstpointer data)
{
    int width = GPOINTER_TO_INT(data);
    int height = 35;
    g_autofree guint8 *rgb = g_new(guint8, width * height * 3);
    g_autofree float *expected = g_new(float, width *height * 4);
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("imagekit-sequential-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *png = g_build_filename(dir, "source.png", NULL);
    g_autofree char *path = g_build_filename(dir, "pixels.mif", NULL);

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            int pixel = y * width + x;
            rgb[3 * pixel] = (x + 5 * y) % 251;
            rgb[3 * pixel + 1] = (2 * x + y) % 253;
            rgb[3 * pixel + 2] = (7 * x + 3 * y) % 255;
            for (int c = 0; c < 3; c++) {
                expected[4 * pixel + c] = rgb[3 * pixel + c] - 32;
            }
            expected[4 * pixel + 3] = 1;
        }
    }
    g_autoptr(VipsImage) input =
        vips_image_new_from_memory(rgb, width * height * 3, width, height, 3, VIPS_FORMAT_UCHAR);
    g_assert_nonnull(input);
    g_assert_cmpint(vips_pngsave(input, png, NULL), ==, 0);
    for (int run = 0; run < 2; run++) {
        g_autoptr(VipsImage) sequential = NULL;
        g_autoptr(VipsImage) linear = NULL;
        g_assert_cmpint(vips_pngload(png, &sequential, "access", VIPS_ACCESS_SEQUENTIAL, NULL), ==,
                        0);
        g_assert_cmpint(vips_linear1(sequential, &linear, 1, -32, NULL), ==, 0);
        g_assert_true(image_codec_write_pixels(linear, path, &error));
        g_assert_no_error(error);
        assert_mif1(path, width, height, expected);
        g_assert_cmpint(g_unlink(path), ==, 0);
    }
    g_assert_cmpint(g_unlink(png), ==, 0);
    g_assert_cmpint(g_rmdir(dir), ==, 0);
}

static int fail_pixel_generation(VipsRegion *region, void *seq, void *a, void *b, gboolean *stop)
{
    (void)region;
    (void)seq;
    (void)a;
    (void)b;
    (void)stop;
    vips_error("test", "%s", "injected pixel generation failure");
    return -1;
}

static void float_buffer_failures(void)
{
    const float values[] = {1, 2, 3};
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("imagekit-pixel-failures-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "pixels.mif", NULL);
    g_autoptr(VipsImage) valid =
        vips_image_new_from_memory(values, sizeof values, 1, 1, 3, VIPS_FORMAT_FLOAT);

    const struct {
        int width;
        int height;
        int bands;
        VipsBandFormat format;
    } invalid[] = {
        {1, 1, 3, VIPS_FORMAT_UCHAR},       {1, 1, 2, VIPS_FORMAT_FLOAT},
        {0, 1, 3, VIPS_FORMAT_FLOAT},       {16385, 1, 3, VIPS_FORMAT_FLOAT},
        {4097, 4096, 3, VIPS_FORMAT_FLOAT},
    };
    for (gsize i = 0; i < G_N_ELEMENTS(invalid); i++) {
        g_autoptr(VipsImage) image = vips_image_new();
        vips_image_init_fields(image, MAX(1, invalid[i].width), invalid[i].height, invalid[i].bands,
                               invalid[i].format, VIPS_CODING_NONE, VIPS_INTERPRETATION_scRGB, 1,
                               1);
        image->Xsize = invalid[i].width;
        g_assert_false(image_codec_write_pixels(image, path, &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
        g_clear_error(&error);
        g_assert_false(g_file_test(path, G_FILE_TEST_EXISTS));
    }

    vips_error("test", "%s", "unrelated vips error");
    g_assert_false(image_codec_write_pixels(valid, dir, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_null(strstr(error->message, "unrelated vips error"));
    g_clear_error(&error);
    vips_error_clear();
    g_assert_cmpint(g_chmod(dir, 0500), ==, 0);
    if (g_access(dir, W_OK) != 0) {
        g_assert_false(image_codec_write_pixels(valid, path, &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
        g_assert_nonnull(strstr(error->message, "open output"));
        g_clear_error(&error);
    }
    g_assert_cmpint(g_chmod(dir, 0700), ==, 0);
    if (g_file_test("/dev/full", G_FILE_TEST_EXISTS)) {
        g_assert_false(image_codec_write_pixels(valid, "/dev/full", &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
        g_assert_nonnull(strstr(error->message, "close output"));
        g_clear_error(&error);
        g_autoptr(VipsImage) wide = NULL;
        g_assert_cmpint(vips_embed(valid, &wide, 0, 0, 1024, 1, NULL), ==, 0);
        g_assert_false(image_codec_write_pixels(wide, "/dev/full", &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
        g_assert_nonnull(strstr(error->message, "Cannot write"));
        g_clear_error(&error);
    }

    g_autoptr(VipsImage) failing = vips_image_new();
    vips_image_init_fields(failing, 1, 1, 3, VIPS_FORMAT_FLOAT, VIPS_CODING_NONE,
                           VIPS_INTERPRETATION_scRGB, 1, 1);
    g_assert_cmpint(vips_image_pipelinev(failing, VIPS_DEMAND_STYLE_THINSTRIP, NULL), ==, 0);
    g_assert_cmpint(vips_image_generate(failing, NULL, fail_pixel_generation, NULL, NULL, NULL), ==,
                    0);
    g_assert_false(image_codec_write_pixels(failing, path, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_nonnull(strstr(error->message, "injected pixel generation failure"));
    g_clear_error(&error);
    g_assert_true(image_codec_write_pixels(valid, path, &error));
    g_assert_no_error(error);
    const float expected[] = {1, 2, 3, 1};
    assert_mif1(path, 1, 1, expected);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(dir), ==, 0);
}

static void profile_reference(void)
{
    GError *error = NULL;
    VipsImage *input = constant_image(.18, FALSE);
    const char *profiles[] = {"srgb", "display-p3", "adobe-rgb", "prophoto", "rec2020-sdr"};
    for (size_t p = 0; p < G_N_ELEMENTS(profiles); p++) {
        VipsImage *encoded = image_codec_convert_profile(input, profiles[p], 16, &error);
        g_assert_no_error(error);
        g_assert_nonnull(encoded);
        VipsImage *restored = image_codec_to_linear(encoded, &error);
        g_assert_no_error(error);
        g_assert_cmpfloat_with_epsilon(sample(restored, 0), .18, .002);
        // The exact source ICC bytes survive re-encoding, not a reserialized approximation.
        g_autoptr(VipsImage) retained = image_codec_convert_profile(restored, "source", 16, &error);
        g_assert_no_error(error);
        const void *original_profile = NULL, *retained_profile = NULL;
        size_t original_size = 0, retained_size = 0;
        g_assert_cmpint(vips_image_get_blob(encoded, VIPS_META_ICC_NAME,
            &original_profile, &original_size), ==, 0);
        g_assert_cmpint(vips_image_get_blob(retained, VIPS_META_ICC_NAME,
            &retained_profile, &retained_size), ==, 0);
        g_assert_cmpmem(original_profile, original_size, retained_profile, retained_size);
        g_object_unref(restored);
        g_object_unref(encoded);
    }
    g_object_unref(input);
}

static void profile_alpha_reference(void)
{
    g_autoptr(GError) error = NULL;
    g_autoptr(VipsImage) input = constant_image(.18, TRUE);
    for (int depth = 8; depth <= 16; depth += 8) {
        double max = depth == 16 ? 65535 : 255;
        g_autoptr(VipsImage) encoded = image_codec_convert_profile(input, "srgb", depth, &error);
        g_assert_no_error(error);
        g_assert_nonnull(encoded);
        g_assert_cmpfloat_with_epsilon(sample(encoded, 3), round(.375 * max), .001);
        g_autoptr(VipsImage) decoded = image_codec_to_linear(encoded, &error);
        g_assert_no_error(error);
        g_assert_nonnull(decoded);
        g_assert_cmpfloat_with_epsilon(sample(decoded, 3), round(.375 * max) / max, 1e-6);
        g_assert_cmpfloat_with_epsilon(sample(decoded, 0), .18, .005);
    }
}

/** Exercises unequal 16-bit RGB values and independent alpha without an XYZ raster. */
static void profile_precision_reference(void)
{
    const float pixel[] = {.53125f, .34375f, .12345f, .75f};
    float samples[32 * 32 * 4];
    for (unsigned i = 0; i < G_N_ELEMENTS(samples); i += 4) {
        memcpy(samples + i, pixel, sizeof(pixel));
    }
    g_autoptr(GError) error = NULL;
    g_autoptr(VipsImage) input = vips_image_new_from_memory_copy(samples, sizeof(samples),
        32, 32, 4, VIPS_FORMAT_FLOAT);
    input->Type = VIPS_INTERPRETATION_scRGB;
    g_autoptr(VipsImage) encoded = image_codec_convert_profile(input, "srgb", 16, &error);
    g_assert_no_error(error);
    g_assert_nonnull(encoded);
    g_assert_cmpint(encoded->BandFmt, ==, VIPS_FORMAT_USHORT);
    g_autoptr(VipsImage) restored = image_codec_to_linear(encoded, &error);
    g_assert_no_error(error);
    g_assert_nonnull(restored);
    for (unsigned i = 0; i < 4; i++) {
        g_assert_cmpfloat_with_epsilon(sample(restored, i), pixel[i], .0002);
    }
}

static void p3_primary_reference(void)
{
    GError *error = NULL;
    VipsImage *gray = constant_image(.18, FALSE);
    VipsImage *profiled = image_codec_convert_profile(gray, "display-p3", 16, &error);
    g_assert_no_error(error);
    guint8 red[64 * 32 * 3];
    for (int p = 0; p < 64 * 32; p++) {
        red[p * 3] = 255;
        red[p * 3 + 1] = red[p * 3 + 2] = 0;
    }
    VipsImage *input =
        vips_image_new_from_memory_copy(red, sizeof(red), 64, 32, 3, VIPS_FORMAT_UCHAR);
    input->Type = VIPS_INTERPRETATION_sRGB;
    const void *profile;
    size_t size;
    g_assert_cmpint(vips_image_get_blob(profiled, VIPS_META_ICC_NAME, &profile, &size), ==, 0);
    vips_image_set_blob_copy(input, VIPS_META_ICC_NAME, profile, size);
    VipsImage *linear = image_codec_to_linear(input, &error);
    g_assert_no_error(error);
    g_test_message("P3 red → linear sRGB: %.6f %.6f %.6f", sample(linear, 0), sample(linear, 1),
                   sample(linear, 2));
    g_assert_cmpfloat_with_epsilon(sample(linear, 0), 1.224745, .005);
    g_assert_cmpfloat_with_epsilon(sample(linear, 1), -.042058, .005);
    g_assert_cmpfloat_with_epsilon(sample(linear, 2), -.019642, .005);
    g_object_unref(linear);
    g_object_unref(input);
    g_object_unref(profiled);
    g_object_unref(gray);
}

static void exr_roundtrip(void)
{
    GError *error = NULL;
    char *dir = g_dir_make_tmp("majoris-image-exr-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "hdr.exr", NULL);
    VipsImage *input = constant_image(4.1234567f, TRUE);
    for (int depth = 16; depth <= 32; depth += 16) {
        gboolean written = image_codec_exr_encode(input, path, depth, &error);
        g_assert_no_error(error);
        g_assert_true(written);
        VipsImage *loaded = image_codec_exr_image(path, 0, &error);
        g_assert_no_error(error);
        g_assert_nonnull(loaded);
        g_assert_cmpfloat_with_epsilon(sample(loaded, 0), 4.1234567f, depth == 16 ? .003 : .000001);
        g_assert_cmpfloat_with_epsilon(sample(loaded, 3), .375, .001);
        g_object_unref(loaded);
        g_unlink(path);
    }
    g_object_unref(input);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

static void hdr_tiff_roundtrip(void)
{
    GError *error = NULL;
    char *dir = g_dir_make_tmp("majoris-image-tiff-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "hdr.tiff", NULL);
    VipsImage *input = constant_image(4, TRUE);
    image_codec_tag_linear(input);
    g_assert_cmpint(vips_image_write_to_file(input, path, "compression",
                                             VIPS_FOREIGN_TIFF_COMPRESSION_DEFLATE, NULL),
                    ==, 0);
    VipsImage *loaded = vips_image_new_from_file(path, NULL);
    g_assert_nonnull(loaded);
    VipsImage *linear = image_codec_to_linear(loaded, &error);
    g_assert_no_error(error);
    g_assert_cmpfloat_with_epsilon(sample(linear, 0), 4, .01);
    g_assert_cmpfloat_with_epsilon(sample(linear, 3), .375, .001);
    g_object_unref(linear);
    g_object_unref(loaded);
    g_object_unref(input);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

/** Reopens linear neutral TIFF output without clipping negative or extended-range samples. */
static void hdr_gray_tiff_roundtrip(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *directory = g_dir_make_tmp("imagekit-gray-hdr-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(directory, "gray.tiff", NULL);
    const float pixels[] = {-0.125f, -0.125f, -0.125f, 0.375f,
                            4.25f, 4.25f, 4.25f, 0.75f};
    g_autoptr(VipsImage) input = vips_image_new_from_memory_copy(
        pixels, sizeof(pixels), 2, 1, 4, VIPS_FORMAT_FLOAT);
    g_assert_true(image_codec_precision_write(input, path, "tiff", 32, "grayscale-alpha", &error));
    g_assert_no_error(error);
    g_autoptr(VipsImage) loaded = vips_image_new_from_file(path, NULL);
    g_assert_nonnull(loaded);
    g_autoptr(VipsImage) linear = image_codec_to_linear(loaded, &error);
    g_assert_no_error(error);
    g_assert_nonnull(linear);
    g_assert_cmpint(linear->Bands, ==, 4);
    size_t length = 0;
    g_autofree float *actual = vips_image_write_to_memory(linear, &length);
    g_assert_cmpmem(actual, length, pixels, sizeof(pixels));
    g_clear_object(&linear);
    g_clear_object(&loaded);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(directory), ==, 0);
}

static void hdr_jxl_roundtrip(void)
{
    GError *error = NULL;
    char *dir = g_dir_make_tmp("majoris-image-jxl-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "hdr.jxl", NULL);
    VipsImage *input = constant_image(4, TRUE);
    gboolean written = image_codec_jxl_encode(input, path, 32, 100, TRUE, &error);
    g_assert_no_error(error);
    g_assert_true(written);
    VipsImage *loaded = vips_image_new_from_file(path, NULL);
    g_assert_nonnull(loaded);
    g_assert_cmpint(loaded->BandFmt, ==, VIPS_FORMAT_FLOAT);
    g_assert_cmpfloat_with_epsilon(sample(loaded, 0), 4, .001);
    g_assert_cmpfloat_with_epsilon(sample(loaded, 3), .375, .001);
    g_object_unref(loaded);
    g_object_unref(input);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

/** Verifies native JPEG XL tone metadata and rejection of an inaccurate lower bound. */
static void jxl_tone_metadata(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("imagekit-jxl-tone-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "tone.jxl", NULL);
    g_autoptr(VipsImage) input = constant_image(2, FALSE);
    vips_image_set_int(input, "majoris-image-working-linear", 1);
    const int transfers[] = {8, 16, 18};
    for (unsigned i = 0; i < G_N_ELEMENTS(transfers); i++) {
        int transfer = transfers[i];
        gboolean relative = transfer == 18;
        double threshold = relative ? .25 : 100;
        gboolean written = transfer == 8 ?
            image_codec_jxl_encode_tone(input, path, 32, 100, TRUE, 1, threshold,
                relative, &error) :
            image_codec_direct_jxl_write_tone(input, path, 16, transfer, 203,
                transfer == 16 ? 10000 : 1000, 100, TRUE, "reject", 1, threshold,
                relative, &error);
        g_assert_no_error(error);
        g_assert_true(written);
        g_autofree char *bytes = NULL;
        gsize size = 0;
        g_assert_true(g_file_get_contents(path, &bytes, &size, &error));
        g_assert_no_error(error);
        JxlDecoder *decoder = JxlDecoderCreate(NULL);
        g_assert_nonnull(decoder);
        g_assert_cmpint(JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO), ==,
            JXL_DEC_SUCCESS);
        g_assert_cmpint(JxlDecoderSetInput(decoder, (const uint8_t *)bytes, size), ==,
            JXL_DEC_SUCCESS);
        JxlDecoderCloseInput(decoder);
        g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_BASIC_INFO);
        JxlBasicInfo info;
        g_assert_cmpint(JxlDecoderGetBasicInfo(decoder, &info), ==, JXL_DEC_SUCCESS);
        g_assert_cmpfloat_with_epsilon(info.min_nits, 1, .002);
        g_assert_cmpfloat_with_epsilon(info.linear_below, threshold, .002);
        g_assert_cmpint(info.relative_to_max_display, ==, relative);
        JxlDecoderDestroy(decoder);
        g_assert_cmpint(g_unlink(path), ==, 0);
    }
    g_assert_false(image_codec_jxl_encode_tone(input, path, 32, 100, TRUE,
        500, 100, FALSE, &error));
    g_assert_nonnull(error);
    g_clear_error(&error);
    g_assert_false(g_file_test(path, G_FILE_TEST_EXISTS));
    g_assert_cmpint(g_rmdir(dir), ==, 0);
}

static void jxl_decoded_reference(gconstpointer data)
{
    gboolean lossless = GPOINTER_TO_INT(data);
    int depth = lossless ? 32 : 16;
    int bands = lossless ? 4 : 3;
    const float reference[] = {-.125f, .5f, 2, .375f};
    float pixels[64 * 32 * 4];
    for (int i = 0; i < 64 * 32 * bands; i++) {
        pixels[i] = reference[i % bands];
    }
    g_autoptr(VipsImage) input = vips_image_new_from_memory(pixels, 64 * 32 * bands * sizeof(float),
                                                            64, 32, bands, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(input);
    input->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(input, "majoris-image-working-linear", 1);
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("imagekit-jxl-reference-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "pixels.jxl", NULL);
    g_assert_true(image_codec_jxl_encode(input, path, depth, 90, lossless, &error));
    g_assert_no_error(error);

    g_autofree char *encoded = NULL;
    gsize size;
    g_assert_true(g_file_get_contents(path, &encoded, &size, &error));
    g_assert_no_error(error);
    JxlDecoder *decoder = JxlDecoderCreate(NULL);
    g_assert_nonnull(decoder);
    g_assert_cmpint(JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING |
                                                           JXL_DEC_FULL_IMAGE),
                    ==, JXL_DEC_SUCCESS);
    g_assert_cmpint(JxlDecoderSetInput(decoder, (const guint8 *)encoded, size), ==,
                    JXL_DEC_SUCCESS);
    JxlDecoderCloseInput(decoder);
    g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_BASIC_INFO);
    JxlBasicInfo info;
    g_assert_cmpint(JxlDecoderGetBasicInfo(decoder, &info), ==, JXL_DEC_SUCCESS);
    g_assert_cmpuint(info.xsize, ==, 64);
    g_assert_cmpuint(info.ysize, ==, 32);
    g_assert_cmpuint(info.bits_per_sample, ==, depth);
    g_assert_cmpuint(info.exponent_bits_per_sample, ==, depth == 16 ? 5 : 8);
    g_assert_cmpuint(info.num_color_channels, ==, 3);
    g_assert_cmpuint(info.alpha_bits, ==, lossless ? depth : 0);
    g_assert_cmpuint(info.alpha_exponent_bits, ==, lossless ? 8 : 0);
    g_assert_false(info.alpha_premultiplied);
    g_assert_true(info.uses_original_profile);
    g_assert_cmpfloat_with_epsilon(info.intensity_target, 406, .01);

    g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_COLOR_ENCODING);
    JxlColorEncoding color;
    g_assert_cmpint(
        JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_ORIGINAL, &color), ==,
        JXL_DEC_SUCCESS);
    g_assert_cmpint(color.color_space, ==, JXL_COLOR_SPACE_RGB);
    g_assert_cmpint(color.white_point, ==, JXL_WHITE_POINT_D65);
    g_assert_cmpint(color.primaries, ==, JXL_PRIMARIES_SRGB);
    g_assert_cmpint(color.transfer_function, ==, JXL_TRANSFER_FUNCTION_LINEAR);
    g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_NEED_IMAGE_OUT_BUFFER);
    JxlPixelFormat format = {bands, JXL_TYPE_FLOAT, JXL_NATIVE_ENDIAN, 0};
    float decoded[64 * 32 * 4];
    g_assert_cmpint(JxlDecoderSetImageOutBuffer(decoder, &format, decoded, sizeof decoded), ==,
                    JXL_DEC_SUCCESS);
    g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_FULL_IMAGE);
    for (int i = 0; i < 64 * 32 * bands; i++) {
        g_assert_cmpfloat_with_epsilon(decoded[i], reference[i % bands], lossless ? 1e-6 : .025);
    }
    g_assert_cmpint(JxlDecoderProcessInput(decoder), ==, JXL_DEC_SUCCESS);
    JxlDecoderDestroy(decoder);
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(dir), ==, 0);
}

static void jxl_encode_failures(void)
{
    const float rejected[] = {NAN, INFINITY, -INFINITY, 65505, -65505};
    g_autoptr(GError) error = NULL;
    g_autofree char *dir = g_dir_make_tmp("imagekit-jxl-failures-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "invalid.jxl", NULL);
    for (gsize i = 0; i < G_N_ELEMENTS(rejected); i++) {
        float rgba[] = {1, rejected[i], .5f, .375f};
        g_autoptr(VipsImage) input =
            vips_image_new_from_memory(rgba, sizeof rgba, 1, 1, 4, VIPS_FORMAT_FLOAT);
        g_assert_nonnull(input);
        input->Type = VIPS_INTERPRETATION_scRGB;
        vips_image_set_int(input, "majoris-image-working-linear", 1);
        g_assert_false(
            image_codec_jxl_encode(input, path, isfinite(rejected[i]) ? 16 : 32, 90, TRUE, &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_FAILED);
        g_clear_error(&error);
        g_assert_false(g_file_test(path, G_FILE_TEST_EXISTS));
    }
    g_autoptr(VipsImage) input = constant_image(2, TRUE);
    g_assert_false(image_codec_jxl_encode(input, path, 0, 90, TRUE, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
    g_clear_error(&error);
    g_assert_false(g_file_test(path, G_FILE_TEST_EXISTS));
    g_assert_false(image_codec_jxl_encode(input, dir, 32, 90, TRUE, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_FAILED);
    g_clear_error(&error);
    if (g_file_test("/dev/full", G_FILE_TEST_EXISTS)) {
        g_assert_false(image_codec_jxl_encode(input, "/dev/full", 32, 90, TRUE, &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_FAILED);
        g_clear_error(&error);
    }
    g_assert_cmpint(g_rmdir(dir), ==, 0);
}

static void svg_region_scaling(void)
{
    GError *error = NULL;
    char *dir = g_dir_make_tmp("majoris-image-svg-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "fine.svg", NULL);
    g_assert_true(
        g_file_set_contents(path,
                            "<svg xmlns='http://www.w3.org/2000/svg' width='100' "
                            "height='100'><rect x='40' width='.1' height='100' fill='red'/></svg>",
                            -1, &error));
    g_assert_no_error(error);
    VipsImage *tile = image_codec_svg_region(path, .4, 0, .001, .002, 100, 100, 1024, &error);
    g_assert_no_error(error);
    g_assert_nonnull(tile);
    g_assert_cmpint(tile->Xsize, ==, 512);
    g_assert_cmpint(tile->Ysize, ==, 1024);
    g_assert_cmpfloat_with_epsilon(sample(tile, 0), 255, 1);
    g_assert_cmpfloat_with_epsilon(sample(tile, 1), 0, 1);
    g_assert_cmpfloat(sample(tile, 3), ==, 255);
    g_object_unref(tile);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

static void heif_transfer_reference(gconstpointer parameter)
{
    int transfer = GPOINTER_TO_INT(parameter);
    GError *error = NULL;
    char *dir = g_dir_make_tmp("majoris-image-heif-transfer-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "transfer.avif", NULL);
    struct heif_context *context = heif_context_alloc();
    struct heif_encoder *encoder = NULL;
    if (heif_context_get_encoder_for_format(context, heif_compression_AV1, &encoder).code !=
        heif_error_Ok) {
        g_test_skip("No HEIF AV1 encoder plugin");
        heif_context_free(context);
        g_rmdir(dir);
        g_free(path);
        g_free(dir);
        return;
    }
    struct heif_image *image = NULL;
    g_assert_cmpint(
        heif_image_create(64, 32, heif_colorspace_RGB, heif_chroma_interleaved_RRGGBB_LE, &image)
            .code,
        ==, heif_error_Ok);
    g_assert_cmpint(heif_image_add_plane(image, heif_channel_interleaved, 64, 32, 10).code, ==,
                    heif_error_Ok);
    int stride;
    guint8 *plane = heif_image_get_plane(image, heif_channel_interleaved, &stride);
    int code = transfer == 16 ? 520 : 1023;
    for (int y = 0; y < 32; y++) {
        for (int x = 0; x < 64 * 3; x++) {
            ((guint16 *)(plane + y * stride))[x] = code;
        }
    }
    struct heif_color_profile_nclx *profile = heif_nclx_color_profile_alloc();
    profile->color_primaries = heif_color_primaries_ITU_R_BT_2020_2_and_2100_0;
    profile->transfer_characteristics = (enum heif_transfer_characteristics)transfer;
    profile->matrix_coefficients = heif_matrix_coefficients_ITU_R_BT_2020_2_non_constant_luminance;
    profile->full_range_flag = 1;
    g_assert_cmpint(heif_image_set_nclx_color_profile(image, profile).code, ==, heif_error_Ok);
    heif_encoder_set_lossless(encoder, 1);
    struct heif_encoding_options *options = heif_encoding_options_alloc();
    options->output_nclx_profile = profile;
    struct heif_image_handle *handle = NULL;
    g_assert_cmpint(heif_context_encode_image(context, image, encoder, options, &handle).code, ==,
                    heif_error_Ok);
    g_assert_cmpint(heif_context_write_to_file(context, path).code, ==, heif_error_Ok);
    heif_image_handle_release(handle);
    heif_encoding_options_free(options);
    heif_nclx_color_profile_free(profile);
    heif_image_release(image);
    heif_encoder_release(encoder);
    heif_context_free(context);
    VipsImage *loaded = vips_image_new_from_file(path, NULL);
    g_assert_nonnull(loaded);
    image_codec_annotate_heif(loaded, path);
    VipsImage *linear = image_codec_to_linear(loaded, &error);
    g_assert_no_error(error);
    double expected =
        transfer == 16 ? image_codec_pq_to_linear(code / 1023.0) / 203.0 : 1000.0 / 203.0;
    g_test_message("transfer %d: encoded %.3f → linear %.6f (expected %.6f)", transfer,
                   sample(loaded, 0), sample(linear, 0), expected);
    g_assert_cmpfloat_with_epsilon(sample(linear, 0), expected, .02);
    g_object_unref(linear);
    g_object_unref(loaded);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

/** Verifies inverse transfer reference values and rejects invalid peak requests. */
static void hdr_transfer_reference(void)
{
    const float values[] = {100.0f / 203, 100.0f / 203, 100.0f / 203};
    double codes[3];
    g_assert_true(image_codec_hdr_codes(values, 16, 203, 10000, codes));
    g_assert_cmpfloat_with_epsilon(codes[0], .5080784215, 1e-6);
    g_assert_true(image_codec_hdr_codes(values, 18, 203, 1000, codes));
    double scene = image_codec_hlg_to_linear(codes[0]);
    g_assert_cmpfloat_with_epsilon(1000 * pow(scene, 1.2), 100, .001);
    g_assert_false(image_codec_hdr_codes(values, 18, 203, 2000, codes));
    const float over_peak[] = {6, 6, 6};
    g_assert_false(image_codec_hdr_codes(over_peak, 16, 203, 1000, codes));
    g_assert_true(image_codec_hdr_codes_policy(over_peak, 16, 203, 1000, "compress", codes));
    g_assert_cmpfloat_with_epsilon(image_codec_pq_to_linear(codes[0]), 1000, .001);
    g_assert_true(image_codec_hdr_codes_policy(over_peak, 18, 203, 600, "clip", codes));
    g_assert_cmpfloat_with_epsilon(1000 * pow(image_codec_hlg_to_linear(codes[0]), 1.2),
                                   600, .001);
    const double green_scene[] = {0, .5, 0};
    g_assert_cmpfloat_with_epsilon(image_codec_hlg_display_scale(green_scene, 1),
        pow(.7152 * .5, .2) * 1000 / 203, 1e-9);
    g_assert_cmpfloat_with_epsilon(image_codec_hlg_display_scale(green_scene, 12),
        pow(.69173852 * .5, .2) * 1000 / 203, 1e-9);
    g_assert_cmpfloat_with_epsilon(image_codec_hlg_display_scale(green_scene, 9),
        pow(.6780 * .5, .2) * 1000 / 203, 1e-9);
    const float invalid[] = {NAN, 1, 1};
    g_assert_false(image_codec_hdr_codes_policy(invalid, 16, 203, 1000, "clip", codes));
    guint8 mdcv[24], clli[8];
    g_assert_true(image_codec_hdr_metadata_pack("rec2020", .0005, 1000, 800, 200, mdcv, clli));
    const guint8 expected_mdcv[] = {0x8a, 0x48, 0x39, 0x08, 0x21, 0x34, 0x9b, 0xaa,
        0x19, 0x96, 0x08, 0xfc, 0x3d, 0x13, 0x40, 0x42, 0, 0x98, 0x96, 0x80, 0, 0, 0, 5};
    g_assert_cmpmem(mdcv, sizeof(mdcv), expected_mdcv, sizeof(expected_mdcv));
    g_assert_false(image_codec_hdr_metadata_pack("none", 1, 0, 800, 200, mdcv, clli));
}

/** Checks the new writer and reader through actual encoded pixels and color signaling. */
static void direct_hdr_roundtrip(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *directory = g_dir_make_tmp("imagekit-direct-hdr-XXXXXX", &error);
    g_assert_no_error(error);
    g_autoptr(VipsImage) input = constant_image(2, TRUE);
    vips_image_set_int(input, "majoris-image-working-linear", 1);
    const char *formats[] = {"png", "heif", "avif", "jxl", "tiff"};
    for (unsigned index = 0; index < G_N_ELEMENTS(formats); index++) {
        const char *format = formats[index];
        g_assert_true(image_codec_direct_hdr_available(format));
        for (int transfer = 16; transfer <= 18; transfer += 2) {
            int depth = index == 1 || index == 2 ? (transfer == 16 ? 10 : 12) : 16;
            g_autofree char *name = g_strdup_printf("direct-%d.%s", transfer, format);
            g_autofree char *path = g_build_filename(directory, name, NULL);
            gboolean static_metadata = index <= 2;
            g_assert_true(image_codec_direct_hdr_write_policy(input, path, format, depth,
                transfer, 203, 1000, 100, 6, index == 3, "reject",
                static_metadata ? "rec2020" : "none", static_metadata ? .0005 : 0,
                static_metadata ? 1000 : 0, static_metadata ? 800 : 0,
                static_metadata ? 200 : 0, &error));
            g_assert_no_error(error);
            g_autoptr(VipsImage) encoded = index == 0 || index == 4 ?
                vips_image_new_from_file(path, NULL) : index == 3 ?
                image_codec_jxl_direct_read(path, &error) :
                image_codec_direct_heif_read(path, &error);
            g_assert_no_error(error);
            g_assert_nonnull(encoded);
            if (index == 0) {
                g_assert_true(image_codec_annotate_png_hdr(encoded, path, &error));
                g_assert_no_error(error);
            } else if (index == 4) {
                g_assert_true(image_codec_annotate_tiff_hdr(encoded, &error));
                g_assert_no_error(error);
            }
            if (static_metadata) {
                double max_cll = 0;
                double max_mastering = 0;
                g_assert_cmpint(vips_image_get_double(encoded, "hdr-max-cll-nits", &max_cll),
                                ==, 0);
                g_assert_cmpfloat(max_cll, ==, 800);
                g_assert_cmpint(vips_image_get_double(encoded, "hdr-mastering-max-nits",
                                                       &max_mastering), ==, 0);
                g_assert_cmpfloat(max_mastering, ==, 1000);
                g_autofree char *retained = g_build_filename(directory, "retained.png", NULL);
                g_assert_true(image_codec_direct_hdr_write_retaining_mastering(input, retained,
                    "png", 16, transfer, 203, 1000, 100, 6, FALSE, "reject", path,
                    0, 0, &error));
                g_assert_no_error(error);
                ImageHdrPngMetadata expected, actual;
                guint8 unused[8];
                g_assert_true(image_codec_hdr_metadata_pack("rec2020", .0005, 1000, 0, 0,
                    expected.mdcv, unused));
                g_assert_true(image_codec_hdr_png_metadata(retained, &actual));
                g_assert_true(actual.has_mdcv);
                g_assert_false(actual.has_clli);
                g_assert_cmpmem(actual.mdcv, 24, expected.mdcv, 24);
                g_unlink(retained);
            }
            int primaries, actual_transfer;
            g_assert_cmpint(vips_image_get_int(encoded, "majoris-image-primaries",
                                               &primaries), ==, 0);
            g_assert_cmpint(primaries, ==, 9);
            g_assert_cmpint(vips_image_get_int(encoded, "majoris-image-transfer",
                                               &actual_transfer), ==, 0);
            g_assert_cmpint(actual_transfer, ==, transfer);
            g_autoptr(VipsImage) linear = image_codec_to_linear(encoded, &error);
            g_assert_no_error(error);
            g_assert_nonnull(linear);
            g_assert_cmpint(linear->Bands, ==, 4);
            g_assert_cmpfloat_with_epsilon(sample(linear, 0), 2, depth == 16 ? .001 : .08);
            g_assert_cmpfloat_with_epsilon(sample(linear, 3), .375, depth == 16 ? .001 : .02);
            g_unlink(path);
        }
    }
    g_rmdir(directory);
}

/** Checks the native range callback receives exact timing in ascending order. */
static bool verify_range_frame(const ImageSequenceFrame *frame, unsigned index, void *context)
{
    unsigned *next = context;
    g_assert_cmpuint(index, ==, *next);
    g_assert_cmpuint(frame->count, ==, 257);
    g_assert_cmpuint(frame->loops, ==, 2);
    g_assert_cmpuint(frame->duration_us, ==, 75000);
    g_assert_cmpuint(frame->timestamp_us, ==, (guint64)index * 75000);
    g_assert_nonnull(frame->pixels);
    (*next)++;
    return true;
}

/** Verifies the extended APNG range and reads the last frame without precision loss. */
static void long_sequence_roundtrip(void)
{
    const guint32 count = 257;
    g_autoptr(GError) error = NULL;
    g_autofree char *directory = g_dir_make_tmp("imagekit-long-sequence-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *stage = g_build_filename(directory, "frames.ias", NULL);
    g_autofree char *target = g_build_filename(directory, "animation.png", NULL);
    g_autoptr(VipsImage) linear = constant_image(.5f, TRUE);
    g_autoptr(VipsImage) srgb = NULL;
    g_assert_cmpint(vips_colourspace(linear, &srgb, VIPS_INTERPRETATION_sRGB, NULL), ==, 0);
    void *encoded = NULL;
    size_t encoded_size = 0;
    g_assert_cmpint(vips_pngsave_buffer(srgb, &encoded, &encoded_size, NULL), ==, 0);
    g_autofree void *png = encoded;
    g_assert_cmpuint(encoded_size, <=, G_MAXUINT32);
    g_autoptr(GByteArray) sequence = g_byte_array_new();
    guint32 header[] = {GUINT32_TO_BE(0x49415331), GUINT32_TO_BE(count), GUINT32_TO_BE(2)};
    g_byte_array_append(sequence, (const guint8 *)header, sizeof header);
    for (guint32 index = 0; index < count; index++) {
        guint32 frame[] = {GUINT32_TO_BE(75), GUINT32_TO_BE((guint32)encoded_size)};
        g_byte_array_append(sequence, (const guint8 *)frame, sizeof frame);
        g_byte_array_append(sequence, png, encoded_size);
    }
    g_assert_true(g_file_set_contents(stage, (const char *)sequence->data, sequence->len, &error));
    g_assert_no_error(error);
    g_assert_true(image_codec_write_sequence(stage, target, "png", 8, 13, 90, FALSE,
                                             "deflate", &error));
    g_assert_no_error(error);
    g_autoptr(VipsImage) last = image_codec_read_apng(target, count - 1);
    g_assert_nonnull(last);
    int pages;
    double duration, start;
    g_assert_cmpint(vips_image_get_int(last, "n-pages", &pages), ==, 0);
    g_assert_cmpint(pages, ==, count);
    g_assert_cmpint(vips_image_get_double(last, "majoris-image-frame-seconds", &duration), ==, 0);
    g_assert_cmpfloat_with_epsilon(duration, .075, 1e-8);
    g_assert_cmpint(vips_image_get_double(last, "majoris-image-frame-pts", &start), ==, 0);
    g_assert_cmpfloat_with_epsilon(start, (count - 1) * .075, 1e-8);
    g_assert_cmpfloat_with_epsilon(sample(last, 0), sample(srgb, 0), 1);
    unsigned next = count - 3;
    g_assert_true(image_sequence_visit_apng(target, next, 3, verify_range_frame, &next));
    g_assert_cmpuint(next, ==, count);
    g_unlink(target);
    g_assert_true(g_file_set_contents(stage, (const char *)sequence->data,
                                      sequence->len - 1, &error));
    g_assert_no_error(error);
    g_assert_false(image_codec_write_sequence(stage, target, "png", 8, 13, 90, FALSE,
                                              "deflate", &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_false(g_file_test(target, G_FILE_TEST_EXISTS));
    g_unlink(stage);
    g_rmdir(directory);
}

/** Verifies multi-icon geometry, transparency, and malformed untimed staging. */
static void icon_collection_roundtrip(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *directory = g_dir_make_tmp("imagekit-icon-collection-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *stage = g_build_filename(directory, "icons.ias", NULL);
    g_autoptr(VipsImage) linear = constant_image(.5, TRUE);
    g_autoptr(VipsImage) srgb = NULL;
    g_assert_cmpint(vips_colourspace(linear, &srgb, VIPS_INTERPRETATION_sRGB, NULL), ==, 0);
    g_autoptr(GByteArray) sequence = g_byte_array_new();
    guint32 header[] = {GUINT32_TO_BE(0x49415331), GUINT32_TO_BE(2), 0};
    g_byte_array_append(sequence, (const guint8 *)header, sizeof(header));
    for (int size = 16; size <= 32; size *= 2) {
        g_autoptr(VipsImage) icon = NULL;
        g_assert_cmpint(vips_crop(srgb, &icon, 0, 0, size, size, NULL), ==, 0);
        void *encoded = NULL;
        size_t length = 0;
        g_assert_cmpint(vips_pngsave_buffer(icon, &encoded, &length, NULL), ==, 0);
        g_autofree void *png = encoded;
        guint32 record[] = {0, GUINT32_TO_BE((guint32)length)};
        g_byte_array_append(sequence, (const guint8 *)record, sizeof(record));
        g_byte_array_append(sequence, png, length);
    }
    g_assert_true(g_file_set_contents(stage, (const char *)sequence->data, sequence->len, &error));
    g_assert_no_error(error);
    const char *formats[] = {"ico", "icns"};
    for (unsigned i = 0; i < G_N_ELEMENTS(formats); i++) {
        g_autofree char *target = g_build_filename(directory, formats[i], NULL);
        g_assert_true(image_codec_write_collection(stage, target, formats[i], 8, 13, 90,
                                                    FALSE, &error));
        g_assert_no_error(error);
        for (int page = 0; page < 2; page++) {
            g_autoptr(VipsImage) icon = image_codec_raster_read(target, formats[i], page, &error);
            g_assert_no_error(error);
            g_assert_nonnull(icon);
            int count = 0;
            g_assert_cmpint(vips_image_get_int(icon, "n-pages", &count), ==, 0);
            g_assert_cmpint(count, ==, 2);
            g_assert_cmpint(icon->Xsize, ==, 16 << page);
            g_assert_cmpint(icon->Ysize, ==, 16 << page);
            g_assert_true(vips_image_hasalpha(icon));
        }
        g_unlink(target);
    }
    g_assert_true(g_file_set_contents(stage, (const char *)sequence->data, sequence->len - 1,
                                      &error));
    g_assert_no_error(error);
    g_autofree char *invalid = g_build_filename(directory, "invalid.ico", NULL);
    g_assert_false(image_codec_write_collection(stage, invalid, "ico", 8, 13, 90, FALSE, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    g_assert_false(g_file_test(invalid, G_FILE_TEST_EXISTS));
    g_unlink(stage);
    g_rmdir(directory);
}

static void gainmap_roundtrip(gconstpointer data)
{
    int format = GPOINTER_TO_INT(data);
    GError *error = NULL;
    char *dir = g_dir_make_tmp("majoris-image-gainmap-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "gainmap", NULL);
    VipsImage *input = constant_image(4, FALSE);
    gboolean written = image_codec_ultra_encode(input, path, format, 95, &error);
    g_assert_no_error(error);
    g_assert_true(written);
    g_assert_true(image_codec_ultra_probe(path));
    VipsImage *hdr = image_codec_ultra_decode(path, FALSE, &error);
    g_assert_no_error(error);
    g_assert_nonnull(hdr);
    VipsImage *sdr = image_codec_ultra_decode(path, TRUE, &error);
    g_assert_no_error(error);
    g_assert_nonnull(sdr);
    g_test_message("gain-map format %d: HDR %.5f SDR %.5f", format, sample(hdr, 0), sample(sdr, 0));
    g_assert_cmpfloat_with_epsilon(sample(hdr, 0), 4, .4);
    g_assert_cmpfloat(sample(sdr, 0), <=, 1.001);
    g_object_unref(sdr);
    g_object_unref(hdr);
    g_object_unref(input);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

#ifdef IMAGE_CODEC_UHDR_AVAILABLE
/** Verifies both independently supplied opaque renditions in every enabled carrier. */
static void gainmap_pair_roundtrip(gconstpointer data)
{
    int format = GPOINTER_TO_INT(data);
    g_autoptr(GError) error = NULL;
    g_autofree char *directory = g_dir_make_tmp("imagekit-ultra-pair-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(directory, "pair", NULL);
    float low[32 * 32 * 4], high[32 * 32 * 4];
    for (unsigned i = 0; i < G_N_ELEMENTS(low); i += 4) {
        low[i] = low[i + 1] = low[i + 2] = .25f;
        high[i] = high[i + 1] = high[i + 2] = 2;
        low[i + 3] = high[i + 3] = 1;
    }
    g_autoptr(VipsImage) sdr = vips_image_new_from_memory_copy(low, sizeof(low),
        32, 32, 4, VIPS_FORMAT_FLOAT);
    g_autoptr(VipsImage) hdr = vips_image_new_from_memory_copy(high, sizeof(high),
        32, 32, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(sdr);
    g_assert_nonnull(hdr);
    sdr->Type = hdr->Type = VIPS_INTERPRETATION_scRGB;
    g_assert_true(image_codec_ultra_encode_pair(sdr, hdr, path, format, &error));
    g_assert_no_error(error);
    g_autoptr(VipsImage) decoded_low = image_codec_ultra_decode(path, TRUE, &error);
    g_assert_no_error(error);
    g_assert_nonnull(decoded_low);
    g_autoptr(VipsImage) decoded_high = image_codec_ultra_decode(path, FALSE, &error);
    g_assert_no_error(error);
    g_assert_nonnull(decoded_high);
    for (unsigned c = 0; c < 3; c++) {
        // These are lossy containers; compare both intents independently.
        g_assert_cmpfloat_with_epsilon(sample(decoded_low, c), .25, .035);
        g_assert_cmpfloat_with_epsilon(sample(decoded_high, c), 2, .2);
    }
    const double native_low[] = {.08, .75, .16};
    const double native_high[] = {.16, 1.5, .32};
    for (int primaries = 9; primaries <= 12; primaries += 3) {
        double working_low[3], working_high[3];
        g_assert_true(image_codec_hdr_convert_primaries(native_low, primaries, 1, working_low));
        g_assert_true(image_codec_hdr_convert_primaries(native_high, primaries, 1, working_high));
        for (unsigned i = 0; i < G_N_ELEMENTS(low); i += 4) {
            for (unsigned c = 0; c < 3; c++) {
                low[i + c] = working_low[c];
                high[i + c] = working_high[c];
            }
        }
        g_autoptr(VipsImage) wide_sdr = vips_image_new_from_memory_copy(low, sizeof(low),
            32, 32, 4, VIPS_FORMAT_FLOAT);
        g_autoptr(VipsImage) wide_hdr = vips_image_new_from_memory_copy(high, sizeof(high),
            32, 32, 4, VIPS_FORMAT_FLOAT);
        g_assert_nonnull(wide_sdr);
        g_assert_nonnull(wide_hdr);
        wide_sdr->Type = wide_hdr->Type = VIPS_INTERPRETATION_scRGB;
        g_assert_true(image_codec_ultra_encode_pair_primaries(wide_sdr, wide_hdr, path,
            format, primaries, &error));
        g_assert_no_error(error);
        g_autoptr(VipsImage) wide_low = image_codec_ultra_decode(path, TRUE, &error);
        g_assert_no_error(error);
        g_assert_nonnull(wide_low);
        g_autoptr(VipsImage) wide_high = image_codec_ultra_decode(path, FALSE, &error);
        g_assert_no_error(error);
        g_assert_nonnull(wide_high);
        for (unsigned c = 0; c < 3; c++) {
            g_assert_cmpfloat_with_epsilon(sample(wide_low, c), working_low[c], .035);
            g_assert_cmpfloat_with_epsilon(sample(wide_high, c), working_high[c], .2);
        }
    }
    low[3] = .5f;
    g_autoptr(VipsImage) transparent = vips_image_new_from_memory_copy(low, sizeof(low),
        32, 32, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(transparent);
    g_autofree char *invalid = g_build_filename(directory, "invalid", NULL);
    g_assert_false(image_codec_ultra_encode_pair(transparent, hdr, invalid, format, &error));
    g_assert_nonnull(error);
    g_assert_false(g_file_test(invalid, G_FILE_TEST_EXISTS));
    g_assert_cmpint(g_unlink(path), ==, 0);
    g_assert_cmpint(g_rmdir(directory), ==, 0);
}

#endif

/** Appends an explicit bounded JPEG APP1 metadata segment. */
static void append_motion_app1(GByteArray *bytes, const guint8 *payload, size_t size)
{
    g_assert_cmpuint(size, <=, 65533);
    const guint8 header[] = {0xff, 0xe1, (guint8)((size + 2) >> 8), (guint8)(size + 2)};
    g_byte_array_append(bytes, header, sizeof(header));
    g_byte_array_append(bytes, payload, size);
}

/** Appends one Extended XMP fragment with an explicit offset and declared total. */
static void append_motion_extension(GByteArray *bytes, const char *guid, const guint8 *xml,
                                    guint32 total, guint32 offset, guint32 size)
{
    const char signature[] = "http://ns.adobe.com/xmp/extension/";
    g_autoptr(GByteArray) packet = g_byte_array_new();
    guint32 fields[] = {GUINT32_TO_BE(total), GUINT32_TO_BE(offset)};
    g_byte_array_append(packet, (const guint8 *)signature, sizeof(signature));
    g_byte_array_append(packet, (const guint8 *)guid, 32);
    g_byte_array_append(packet, (const guint8 *)fields, sizeof(fields));
    g_byte_array_append(packet, xml + offset, size);
    append_motion_app1(bytes, packet->data, packet->len);
}

/** Checks metadata-driven range discovery without needing any video decoder. */
static void motion_container_reference(void)
{
    g_autoptr(GError) error = NULL;
    g_autofree char *directory = g_dir_make_tmp("majoris-image-motion-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(directory, "motion.jpg", NULL);
    const unsigned char video[] = {
        0, 0, 0, 16, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 0, 0,
        0, 0, 0, 9, 'm', 'o', 'o', 'v', 0,
        0, 0, 0, 9, 'm', 'd', 'a', 't', 0
    };
    // Minimal marker fixture tests the inspector, not JPEG or video decoding.
    const char xmp[] = "http://ns.adobe.com/xap/1.0/\0"
        "<r:RDF xmlns:r='http://www.w3.org/1999/02/22-rdf-syntax-ns#' "
        "xmlns:g='http://ns.google.com/photos/1.0/camera/' "
        "xmlns:c='http://ns.google.com/photos/1.0/container/' "
        "xmlns:i='http://ns.google.com/photos/1.0/container/item/'>"
        "<r:Description g:MotionPhoto='1' g:MotionPhotoPresentationTimestampUs='42000'>"
        "<c:Directory><r:Seq><r:li><c:Item i:Mime='image/jpeg' i:Semantic='Primary'/>"
        "</r:li><r:li><c:Item i:Mime='video/mp4' i:Semantic='MotionPhoto' i:Length='34'/>"
        "</r:li></r:Seq></c:Directory></r:Description></r:RDF>";
    size_t segment_size = sizeof(xmp) + 1;
    const unsigned char header[] = {0xff, 0xd8, 0xff, 0xe1,
        (unsigned char)(segment_size >> 8), (unsigned char)segment_size};
    const unsigned char scan[] = {0xff, 0xda, 0, 2, 0xff, 0xd9};
    g_autoptr(GByteArray) bytes = g_byte_array_new();
    g_byte_array_append(bytes, header, sizeof(header));
    g_byte_array_append(bytes, (const guint8 *)xmp, sizeof(xmp) - 1);
    g_byte_array_append(bytes, scan, sizeof(scan));
    size_t expected_offset = bytes->len;
    g_byte_array_append(bytes, video, sizeof(video));
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    int64_t offset, length, timestamp;
    int kind;
    g_assert_cmpint(image_motion_probe(path, &offset, &length, &timestamp, &kind), ==, 1);
    g_assert_cmpint(offset, ==, expected_offset);
    g_assert_cmpint(length, ==, sizeof(video));
    g_assert_cmpint(timestamp, ==, 42000);
    g_assert_cmpint(kind, ==, 1);
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len - 1, &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_motion_probe(path, &offset, &length, &timestamp, &kind), ==, -1);
    g_assert_true(g_file_set_contents(path, (const char *)video, sizeof(video), &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_motion_companion_size(path), ==, sizeof(video));
    g_assert_cmpint(image_motion_probe(path, &offset, &length, &timestamp, &kind), ==, 0);
    // The extension can precede the standard XMP packet and arrive out of order.
    const char standard[] = "http://ns.adobe.com/xap/1.0/";
    const guint8 *xml = (const guint8 *)xmp + sizeof(standard);
    guint32 xml_length = sizeof(xmp) - 1 - sizeof(standard);
    g_autofree char *digest = g_compute_checksum_for_data(G_CHECKSUM_MD5, xml, xml_length);
    g_autofree char *guid = g_ascii_strup(digest, -1);
    g_autofree char *link = g_strdup_printf("<r:RDF "
        "xmlns:r='http://www.w3.org/1999/02/22-rdf-syntax-ns#' "
        "xmlns:n='http://ns.adobe.com/xmp/note/'><r:Description n:HasExtendedXMP='%s'/>"
        "</r:RDF>", guid);
    g_autoptr(GByteArray) linked = g_byte_array_new();
    g_byte_array_append(linked, (const guint8 *)standard, sizeof(standard));
    g_byte_array_append(linked, (const guint8 *)link, strlen(link));
    const guint8 soi[] = {0xff, 0xd8};
    g_byte_array_set_size(bytes, 0);
    g_byte_array_append(bytes, soi, sizeof(soi));
    append_motion_extension(bytes, guid, xml, xml_length, 20, xml_length - 20);
    append_motion_app1(bytes, linked->data, linked->len);
    append_motion_extension(bytes, guid, xml, xml_length, 0, 20);
    g_byte_array_append(bytes, scan, sizeof(scan));
    expected_offset = bytes->len;
    g_byte_array_append(bytes, video, sizeof(video));
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_motion_probe(path, &offset, &length, &timestamp, &kind), ==, 1);
    g_assert_cmpint(offset, ==, expected_offset);
    g_assert_cmpint(timestamp, ==, 42000);
    // Break the reconstructed digest, without changing the marker's framing.
    bytes->data[2 + 4 + sizeof("http://ns.adobe.com/xmp/extension/") + 40] ^= 1;
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_motion_probe(path, &offset, &length, &timestamp, &kind), ==, -1);
    const guint8 exif[] = {
        0x45, 0x78, 0x69, 0x66, 0x00, 0x00, 0x4d, 0x4d, 0x00, 0x2a, 0x00, 0x00,
        0x00, 0x08, 0x00, 0x01, 0x87, 0x69, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01,
        0x00, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x92, 0x7c,
        0x00, 0x07, 0x00, 0x00, 0x00, 0x45, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00,
        0x00, 0x00, 0x41, 0x70, 0x70, 0x6c, 0x65, 0x20, 0x69, 0x4f, 0x53, 0x00,
        0x00, 0x01, 0x4d, 0x4d, 0x00, 0x01, 0x00, 0x11, 0x00, 0x02, 0x00, 0x00,
        0x00, 0x25, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x30, 0x31,
        0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x2d, 0x38, 0x39, 0x41, 0x42, 0x2d,
        0x43, 0x44, 0x45, 0x46, 0x2d, 0x30, 0x31, 0x32, 0x33, 0x2d, 0x34, 0x35,
        0x36, 0x37, 0x38, 0x39, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x00,
    };
    g_byte_array_set_size(bytes, 0);
    g_byte_array_append(bytes, soi, sizeof(soi));
    append_motion_app1(bytes, exif, sizeof(exif));
    g_byte_array_append(bytes, scan, sizeof(scan));
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    int status;
    g_autofree char *identifier = image_motion_identifier(path, &status);
    g_assert_cmpint(status, ==, 1);
    g_assert_cmpstr(identifier, ==, "01234567-89AB-CDEF-0123-456789ABCDEF");
    g_byte_array_set_size(bytes, 0);
    const unsigned char pixel_header[] = {'M', 'I', 'F', '1', 0, 0, 0, 1, 0, 0, 0, 1};
    float pixel[] = {2.0f, -0.1f, 0.5f, 1.0f};
    g_byte_array_append(bytes, pixel_header, sizeof(pixel_header));
    g_byte_array_append(bytes, (const guint8 *)pixel, sizeof(pixel));
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_media_validate_pixels(path), ==, 1);
    bytes->data[3] = '2';
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_media_validate_staged_pixels(path), ==, 1);
    g_assert_cmpint(image_media_validate_pixels(path), ==, 0);
    bytes->data[3] = '1';

    pixel[3] = NAN;
    memcpy(bytes->data + sizeof(pixel_header), pixel, sizeof(pixel));
    g_assert_true(g_file_set_contents(path, (const char *)bytes->data, bytes->len, &error));
    g_assert_no_error(error);
    g_assert_cmpint(image_media_validate_pixels(path), ==, 0);
    g_unlink(path);
    g_rmdir(directory);
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    VIPS_INIT("majoris-image-imaging-tests");
    vips_cache_set_max(0);
    vips_concurrency_set(2);
    g_test_add_func("/imaging/linear-alpha", linear_reference);
    g_test_add_func("/imaging/motion-container-reference", motion_container_reference);
    g_test_add_func("/imaging/pq-reference-white", pq_reference);
    g_test_add_func("/imaging/hdr-transfer-encoding", hdr_transfer_reference);
    g_test_add_func("/imaging/direct-hdr-roundtrip", direct_hdr_roundtrip);
    g_test_add_func("/imaging/long-sequence-roundtrip", long_sequence_roundtrip);
    g_test_add_func("/imaging/icon-collection-roundtrip", icon_collection_roundtrip);
    g_test_add_func("/imaging/rec2020-primary-reference", rec2020_primary_reference);
    g_test_add_func("/imaging/float-buffer-boundaries", float_buffer_boundaries);
    g_test_add_func("/imaging/staged-pixel-transport", staged_pixel_transport);
    g_test_add_data_func("/imaging/float-buffer-sequential-narrow", GINT_TO_POINTER(1),
                         float_buffer_sequential);
    g_test_add_data_func("/imaging/float-buffer-sequential-wide", GINT_TO_POINTER(8193),
                         float_buffer_sequential);
    g_test_add_func("/imaging/float-buffer-failures", float_buffer_failures);
    g_test_add_func("/imaging/icc-roundtrip", profile_reference);
    g_test_add_func("/imaging/p3-primary-reference", p3_primary_reference);
    g_test_add_func("/imaging/icc-alpha-roundtrip", profile_alpha_reference);
    g_test_add_func("/imaging/icc-precision-roundtrip", profile_precision_reference);
    g_test_add_func("/imaging/exr-roundtrip", exr_roundtrip);
    g_test_add_func("/imaging/hdr-tiff-roundtrip", hdr_tiff_roundtrip);
    g_test_add_func("/imaging/hdr-gray-tiff-roundtrip", hdr_gray_tiff_roundtrip);
    g_test_add_func("/imaging/hdr-jxl-roundtrip", hdr_jxl_roundtrip);
    g_test_add_func("/imaging/jxl-tone-metadata", jxl_tone_metadata);
    g_test_add_data_func("/imaging/jxl-rgba-lossless-float", GINT_TO_POINTER(TRUE),
                         jxl_decoded_reference);
    g_test_add_data_func("/imaging/jxl-rgb-lossy-half", GINT_TO_POINTER(FALSE),
                         jxl_decoded_reference);
    g_test_add_func("/imaging/jxl-encode-failures", jxl_encode_failures);
    g_test_add_func("/imaging/svg-source-region-scaling", svg_region_scaling);
    g_test_add_data_func("/imaging/pq-avif-10bit", GINT_TO_POINTER(16), heif_transfer_reference);
    g_test_add_data_func("/imaging/hlg-avif-10bit", GINT_TO_POINTER(18), heif_transfer_reference);
#ifdef IMAGE_CODEC_UHDR_AVAILABLE
    g_test_add_data_func("/imaging/gainmap-jpeg", GINT_TO_POINTER(0), gainmap_roundtrip);
    g_test_add_data_func("/imaging/gainmap-pair-jpeg", GINT_TO_POINTER(0), gainmap_pair_roundtrip);
#ifdef IMAGE_CODEC_UHDR_CONTAINERS
    g_test_add_data_func("/imaging/gainmap-heif", GINT_TO_POINTER(1), gainmap_roundtrip);
    g_test_add_data_func("/imaging/gainmap-avif", GINT_TO_POINTER(2), gainmap_roundtrip);
    g_test_add_data_func("/imaging/gainmap-pair-heif", GINT_TO_POINTER(1), gainmap_pair_roundtrip);
    g_test_add_data_func("/imaging/gainmap-pair-avif", GINT_TO_POINTER(2), gainmap_pair_roundtrip);
#endif
#endif
    return g_test_run();
}
