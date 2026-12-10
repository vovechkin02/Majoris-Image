#include <math.h>


#include "bridge.h"
#include "hdr-transfer.h"

/** Verifies lazy worker mapping against the shared scalar kernel and retained source pixels. */
static void verify_worker_mapping(void)
{
    const float samples[][4] = {
        {0, 0, 0, 0},
        {.18f, .18f, .18f, .25f},
        {1, 1, 1, .375f},
        {10, 10, 10, .5f},
        {2.4f, -.2f, .4f, .75f},
        {-.1f, .2f, 3, 1},
    };
    const int width = G_N_ELEMENTS(samples);
    const double placements[] = {1.6, .9, 2.4};
    g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples,
        sizeof(samples), width, 1, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-working-linear", 1);
    vips_image_set_int(source, "majoris-image-hdr", 1);
    for (int mode = 0; mode < 3; mode++) {
        g_autoptr(GError) error = NULL;
        g_autoptr(VipsImage) output = image_codec_tone_map(source, mode, &error);
        g_assert_no_error(error);
        g_assert_nonnull(output);
        int hdr = -1;
        int mapped = 0;
        g_assert_cmpint(vips_image_get_int(output, "majoris-image-hdr", &hdr), ==, 0);
        g_assert_cmpint(hdr, ==, 0);
        g_assert_cmpint(vips_image_get_int(output, "majoris-image-tone-mapped", &mapped), ==, 0);
        g_assert_cmpint(mapped, ==, 1);
        g_assert_cmpint(output->Bands, ==, 4);
        g_assert_cmpint(output->BandFmt, ==, VIPS_FORMAT_FLOAT);
        for (int x = 0; x < width; x++) {
            g_autofree double *pixel = NULL;
            int count = 0;
            const double rgb[] = {samples[x][0], samples[x][1], samples[x][2]};
            double expected[3];
            g_assert_true(image_codec_tone_map_rgb(rgb, 1, mode, expected));
            g_assert_cmpint(vips_getpoint(output, &pixel, &count, x, 0, NULL), ==, 0);
            g_assert_cmpint(count, ==, 4);
            for (int channel = 0; channel < 3; channel++) {
                g_assert_cmpfloat_with_epsilon(pixel[channel], expected[channel], 1e-6);
                g_assert_cmpfloat(pixel[channel], >=, 0);
                g_assert_cmpfloat(pixel[channel], <=, 1);
            }
            g_assert_cmpfloat(pixel[3], ==, samples[x][3]);
            if (x < 4) {
                double value = rgb[0] * placements[mode];
                g_assert_cmpfloat_with_epsilon(pixel[0], value / (1 + value), 1e-6);
            }
        }
    }
    int hdr = 0;
    g_assert_cmpint(vips_image_get_int(source, "majoris-image-hdr", &hdr), ==, 0);
    g_assert_cmpint(hdr, ==, 1);
    g_autofree double *original = NULL;
    int count = 0;
    g_assert_cmpint(vips_getpoint(source, &original, &count, 3, 0, NULL), ==, 0);
    g_assert_cmpfloat(original[0], ==, 10);
    g_autoptr(GError) error = NULL;
    g_assert_null(image_codec_tone_map(source, 3, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
}

/** Verifies that the lazy worker preserves extended canonical samples for wide output. */
static void verify_wide_worker_mapping(void)
{
    const double green[] = {0, 2, 0};
    double working[3];
    g_assert_true(image_codec_hdr_convert_primaries(green, 9, 1, working));
    const float samples[] = {(float)working[0], (float)working[1], (float)working[2], .5f};
    g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples,
        sizeof(samples), 1, 1, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-working-linear", 1);
    vips_image_set_int(source, "majoris-image-hdr", 1);
    g_autoptr(GError) error = NULL;
    g_autoptr(VipsImage) output = image_codec_tone_map_for_primaries(source, 0, 9, &error);
    g_assert_no_error(error);
    g_assert_nonnull(output);
    g_autofree double *pixel = NULL;
    int count = 0;
    g_assert_cmpint(vips_getpoint(output, &pixel, &count, 0, 0, NULL), ==, 0);
    g_assert_cmpint(count, ==, 4);
    g_assert_cmpfloat(pixel[0], <, -.01);
    g_assert_cmpfloat(pixel[3], ==, .5);
    double actual[3];
    double expected[3];
    g_assert_true(image_codec_hdr_convert_primaries(pixel, 1, 9, actual));
    g_assert_true(image_codec_tone_map_rgb(green, 9, 0, expected));
    for (unsigned channel = 0; channel < 3; channel++) {
        g_assert_cmpfloat_with_epsilon(actual[channel], expected[channel], 1e-6);
    }
    g_assert_null(image_codec_tone_map_for_primaries(source, 0, 99, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
}

/** Verifies destination ICC mapping and the subsequent 16-bit encoder transform. */
static void verify_profile_mapping(void)
{
    // Independent linear working coordinates for two units of destination green.
    const float samples[][4] = {{-.79667f, 1.99998f, -.08588f, .5f},
        {-1.45509f, 2.46348f, -.30658f, .5f}};
    const char *profiles[] = {"adobe-rgb", "prophoto"};
    for (unsigned index = 0; index < G_N_ELEMENTS(profiles); index++) {
        g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples[index],
            sizeof(samples[index]), 1, 1, 4, VIPS_FORMAT_FLOAT);
        g_assert_nonnull(source);
        source->Type = VIPS_INTERPRETATION_scRGB;
        vips_image_set_int(source, "majoris-image-working-linear", 1);
        vips_image_set_int(source, "majoris-image-hdr", 1);
        g_autoptr(GError) error = NULL;
        g_autoptr(VipsImage) mapped = image_codec_tone_map_for_profile(source, 0,
            profiles[index], &error);
        g_assert_no_error(error);
        g_assert_nonnull(mapped);
        g_autofree double *pixel = NULL;
        int count = 0;
        g_assert_cmpint(vips_getpoint(mapped, &pixel, &count, 0, 0, NULL), ==, 0);
        g_assert_cmpint(count, ==, 4);
        g_assert_cmpfloat(pixel[0], <, -.1);
        g_assert_cmpfloat(pixel[1], >, .5);
        g_assert_cmpfloat(pixel[3], ==, .5);
        g_autoptr(VipsImage) encoded = image_codec_convert_profile(mapped, profiles[index],
            16, &error);
        g_assert_no_error(error);
        g_assert_nonnull(encoded);
        g_autofree double *codes = NULL;
        g_assert_cmpint(vips_getpoint(encoded, &codes, &count, 0, 0, NULL), ==, 0);
        g_assert_cmpint(count, ==, 4);
        g_assert_cmpfloat(codes[0], <, 0.025 * 65535);
        g_assert_cmpfloat(codes[1], >, 0.8 * 65535);
        g_assert_cmpfloat(codes[2], <, 0.025 * 65535);
        g_assert_cmpfloat_with_epsilon(codes[3], 32768, 1);
        // Reuse the actual destination ICC as a custom source-profile request.
        const void *profile = NULL;
        size_t size = 0;
        g_assert_cmpint(vips_image_get_blob(encoded, VIPS_META_ICC_NAME, &profile, &size), ==, 0);
        vips_image_set_blob_copy(source, "majoris-image-source-icc", profile, size);
        g_autoptr(VipsImage) custom = image_codec_tone_map_for_profile(source, 0, "source", &error);
        g_assert_no_error(error);
        g_assert_nonnull(custom);
        g_autofree double *actual = NULL;
        g_assert_cmpint(vips_getpoint(custom, &actual, &count, 0, 0, NULL), ==, 0);
        for (unsigned channel = 0; channel < 4; channel++) {
            g_assert_cmpfloat_with_epsilon(actual[channel], pixel[channel], 1e-6);
        }
        g_assert_null(image_codec_tone_map_for_profile(source, 0, "invalid-profile", &error));
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA);
    }
}

/** Registers the shared-kernel integration test with GLib and libvips. */
int main(int argc, char **argv)
{
    if (VIPS_INIT(argv[0])) {
        return 1;
    }
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/color/tone-map/worker", verify_worker_mapping);
    g_test_add_func("/color/tone-map/wide-worker", verify_wide_worker_mapping);
    g_test_add_func("/color/tone-map/icc-destination", verify_profile_mapping);
    int status = g_test_run();
    vips_shutdown();
    return status;
}
