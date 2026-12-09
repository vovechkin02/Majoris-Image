#include "image-texture.h"
#include "hdr-presentation.h"

#include <math.h>
#include <string.h>

static void assert_float_rgba_and_color_state(GdkTexture *texture, GdkColorState *state,
                                              const float expected[4])
{
    g_assert_nonnull(texture);
    g_assert_true(gdk_color_state_equal(gdk_texture_get_color_state(texture), state));

    GdkTextureDownloader *downloader = gdk_texture_downloader_new(texture);
    gdk_texture_downloader_set_format(downloader, GDK_MEMORY_R32G32B32A32_FLOAT);
    gdk_texture_downloader_set_color_state(downloader, state);
    float pixel[4] = {0};
    gdk_texture_downloader_download_into(downloader, (guchar *)pixel, sizeof pixel);
    gdk_texture_downloader_free(downloader);
    for (int i = 0; i < 4; i++) {
        g_assert_cmpfloat_with_epsilon(pixel[i], expected[i], 1e-6);
    }
}

static void test_linear_srgb_float_texture(void)
{
    const float hdr[] = {2.5f, 0.125f, 0.25f, 0.5f};
    g_autoptr(GBytes) bytes = g_bytes_new_static(hdr, sizeof hdr);
    g_autoptr(GdkTexture) texture = image_texture_new(bytes, 1, 1, sizeof hdr);
    assert_float_rgba_and_color_state(texture, gdk_color_state_get_srgb_linear(), hdr);
}

/** Holds the result of one async conversion for the existing texture test. */
typedef struct {
    GMainLoop *loop;
    GBytes *bytes;
    GError *error;
} ConversionResult;

/** Collects the asynchronous conversion result on the test main context. */
static void converted(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    ConversionResult *conversion = data;
    conversion->bytes = image_hdr_prepare_finish(result, &conversion->error);
    g_main_loop_quit(conversion->loop);
}

/** Validates the absolute PQ reference-white mapping and cancellation contract. */
static void verify_pq_conversion(void)
{
    const float input[] = {1, 1, 1, 0.375f, 1000.0f / 203, 1000.0f / 203,
                           1000.0f / 203, 0.625f};
    g_autoptr(GBytes) bytes = g_bytes_new_static(input, sizeof input);
    g_autoptr(GCancellable) stop = g_cancellable_new();
    g_autoptr(GMainLoop) loop = g_main_loop_new(NULL, FALSE);
    ConversionResult result = {loop, NULL, NULL};
    image_hdr_prepare_async(bytes, stop, converted, &result);
    g_main_loop_run(loop);
    g_assert_no_error(result.error);
    g_assert_nonnull(result.bytes);
    g_assert_cmpuint(g_bytes_get_size(result.bytes), ==, sizeof input);
    float pixels[8];
    memcpy(pixels, g_bytes_get_data(result.bytes, NULL), sizeof pixels);
    // ST 2084 reference values for 203 and 1000 cd/m², respectively.
    for (int channel = 0; channel < 3; channel++) {
        g_assert_cmpfloat_with_epsilon(pixels[channel], .580689f, .00001);
        g_assert_cmpfloat_with_epsilon(pixels[4 + channel], .751827f, .00001);
    }
    g_assert_cmpfloat(pixels[3], ==, input[3]);
    g_assert_cmpfloat(pixels[7], ==, input[7]);
    g_autoptr(GdkTexture) texture = image_texture_new_pq(result.bytes, 1, 2, 16);
    g_assert_nonnull(texture);
    g_assert_true(gdk_color_state_equal(gdk_texture_get_color_state(texture),
                                       gdk_color_state_get_rec2100_pq()));
    GdkTextureDownloader *downloader = gdk_texture_downloader_new(texture);
    gdk_texture_downloader_set_format(downloader, GDK_MEMORY_R32G32B32A32_FLOAT);
    gdk_texture_downloader_set_color_state(downloader, gdk_color_state_get_rec2100_pq());
    float readback[8] = {0};
    gdk_texture_downloader_download_into(downloader, (guchar *)readback, 16);
    gdk_texture_downloader_free(downloader);
    for (int index = 0; index < 8; index++) {
        g_assert_cmpfloat_with_epsilon(readback[index], pixels[index], 1e-6);
    }
    g_clear_pointer(&result.bytes, g_bytes_unref);
    g_cancellable_cancel(stop);
    image_hdr_prepare_async(bytes, stop, converted, &result);
    g_main_loop_run(loop);
    g_assert_null(result.bytes);
    g_assert_error(result.error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&result.error);
}

static void test_pq_float_texture(void)
{
    verify_pq_conversion();
    /* PQ samples are prepared independently, not retagged linear values. */
    const float pq_samples[] = {0.508078f, 0.392871f, 0.299699f, 0.5f};
    g_autoptr(GBytes) pq_bytes = g_bytes_new_static(pq_samples, sizeof pq_samples);
    GdkColorState *pq_state = gdk_color_state_get_rec2100_pq();
    g_autoptr(GdkTexture) pq =
        image_texture_new_float_rgba(pq_bytes, 1, 1, sizeof pq_samples, pq_state);
    assert_float_rgba_and_color_state(pq, pq_state, pq_samples);
    gboolean hdr_texture;
    gboolean sdr_texture;
    g_assert_nonnull(
        g_strstr_len(image_texture_external_description(pq, &sdr_texture, &hdr_texture), -1, "PQ"));
    g_assert_true(hdr_texture);
    g_assert_false(sdr_texture);
}

static void test_linear_rec2100_float_texture(void)
{
    gboolean hdr_texture;
    gboolean sdr_texture;
    const float linear_2020[] = {1.5f, 0.75f, 0.35f, 1.0f};
    g_autoptr(GBytes) linear_bytes = g_bytes_new_static(linear_2020, sizeof linear_2020);
    GdkColorState *linear_state = gdk_color_state_get_rec2100_linear();
    g_autoptr(GdkTexture) linear =
        image_texture_new_float_rgba(linear_bytes, 1, 1, sizeof linear_2020, linear_state);
    assert_float_rgba_and_color_state(linear, linear_state, linear_2020);
    g_assert_nonnull(g_strstr_len(
        image_texture_external_description(linear, &sdr_texture, &hdr_texture), -1, "linear Rec."));
    g_assert_true(hdr_texture);
    g_assert_false(sdr_texture);
}

static void test_p3_float_texture(void)
{
    gboolean hdr_texture;
    gboolean sdr_texture;
    g_autoptr(GdkCicpParams) params = gdk_cicp_params_new();
    gdk_cicp_params_set_color_primaries(params, 12);
    gdk_cicp_params_set_transfer_function(params, 13);
    gdk_cicp_params_set_matrix_coefficients(params, 0);
    gdk_cicp_params_set_range(params, GDK_CICP_RANGE_FULL);
    g_autoptr(GError) error = NULL;
    GdkColorState *p3_state = gdk_cicp_params_build_color_state(params, &error);
    g_assert_no_error(error);
    const float p3_samples[] = {0.25f, 0.5f, 0.75f, 1.0f};
    g_autoptr(GBytes) p3_bytes = g_bytes_new_static(p3_samples, sizeof p3_samples);
    g_autoptr(GdkTexture) p3 =
        image_texture_new_float_rgba(p3_bytes, 1, 1, sizeof p3_samples, p3_state);
    assert_float_rgba_and_color_state(p3, p3_state, p3_samples);
    g_assert_nonnull(g_strstr_len(
        image_texture_external_description(p3, &sdr_texture, &hdr_texture), -1, "another"));
    g_assert_false(hdr_texture);
    g_assert_false(sdr_texture);
    gdk_color_state_unref(p3_state);
}

/** Verifies that every prepared encoding is tagged without changing its samples. */
static void test_prepared_color_states(void)
{
    const float input[] = {1, 1, 1, .5f};
    g_autoptr(GBytes) bytes = g_bytes_new_static(input, sizeof input);
    g_autoptr(GMainLoop) loop = g_main_loop_new(NULL, FALSE);
    for (int encoding = IMAGE_PRESENTATION_LINEAR; encoding <= IMAGE_PRESENTATION_HLG_TONE_MAPPED;
         encoding++) {
        ConversionResult result = {loop, NULL, NULL};
        image_presentation_prepare_async(bytes, encoding, NULL, converted, &result);
        g_main_loop_run(loop);
        g_assert_no_error(result.error);
        g_assert_nonnull(result.bytes);
        float expected[4];
        memcpy(expected, g_bytes_get_data(result.bytes, NULL), sizeof expected);
        g_autoptr(GdkTexture) texture = image_texture_new_presentation(result.bytes, 1, 1,
            sizeof expected, encoding);
        g_assert_nonnull(texture);
        g_autoptr(GdkCicpParams) params = gdk_cicp_params_new();
        gdk_cicp_params_set_color_primaries(params, encoding == IMAGE_PRESENTATION_P3 ||
            encoding == IMAGE_PRESENTATION_P3_TONE_MAPPED ? 12 : 9);
        gdk_cicp_params_set_transfer_function(params, encoding == IMAGE_PRESENTATION_HLG ||
            encoding == IMAGE_PRESENTATION_HLG_SDR || encoding == IMAGE_PRESENTATION_HLG_TONE_MAPPED ? 18 : 8);
        gdk_cicp_params_set_matrix_coefficients(params, 0);
        gdk_cicp_params_set_range(params, GDK_CICP_RANGE_FULL);
        g_autoptr(GError) error = NULL;
        GdkColorState *state = gdk_cicp_params_build_color_state(params, &error);
        g_assert_no_error(error);
        g_assert_nonnull(state);
        assert_float_rgba_and_color_state(texture, state, expected);
        gdk_color_state_unref(state);
        g_bytes_unref(result.bytes);
    }
    ConversionResult working = {loop, NULL, NULL};
    image_presentation_prepare_async(bytes, IMAGE_PRESENTATION_SRGB_TONE_MAPPED, NULL,
        converted, &working);
    g_main_loop_run(loop);
    g_assert_no_error(working.error);
    g_assert_nonnull(working.bytes);
    float mapped[4];
    memcpy(mapped, g_bytes_get_data(working.bytes, NULL), sizeof mapped);
    g_autoptr(GdkTexture) sdr = image_texture_new_presentation(working.bytes, 1, 1,
        sizeof mapped, IMAGE_PRESENTATION_SRGB_TONE_MAPPED);
    assert_float_rgba_and_color_state(sdr, gdk_color_state_get_srgb_linear(), mapped);
    g_assert_cmpfloat_with_epsilon(mapped[0], 1.6 / 2.6, .00005);
    g_assert_cmpfloat(mapped[3], ==, input[3]);
    g_bytes_unref(working.bytes);
    ConversionResult bright = {loop, NULL, NULL};
    image_presentation_prepare_with_tone_async(bytes, IMAGE_PRESENTATION_P3_TONE_MAPPED,
        IMAGE_TONE_BRIGHT, NULL, converted, &bright);
    g_main_loop_run(loop);
    g_assert_no_error(bright.error);
    float actual[4];
    g_assert_nonnull(bright.bytes);
    memcpy(actual, g_bytes_get_data(bright.bytes, NULL), sizeof actual);
    for (unsigned channel = 0; channel < 3; channel++) {
        g_assert_cmpfloat_with_epsilon(actual[channel], 2.4 / 3.4, .00005);
    }
    g_assert_cmpfloat(actual[3], ==, input[3]);
    g_bytes_unref(bright.bytes);
}

static void test_invalid_float_texture_layout(void)
{
    const float hdr[] = {2.5f, 0.125f, 0.25f, 0.5f};
    g_autoptr(GBytes) bytes = g_bytes_new_static(hdr, sizeof hdr);
    GdkColorState *pq_state = gdk_color_state_get_rec2100_pq();
    g_assert_null(image_texture_new_float_rgba(bytes, 2, 1, sizeof hdr, pq_state));
    g_assert_null(image_texture_new_float_rgba(bytes, 1, 2, sizeof hdr, pq_state));
    g_assert_null(image_texture_new_float_rgba(bytes, 1, 1, sizeof hdr, NULL));
}

int main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/texture/float-rgba/linear-srgb", test_linear_srgb_float_texture);
    g_test_add_func("/texture/float-rgba/rec2100-pq", test_pq_float_texture);
    g_test_add_func("/texture/float-rgba/rec2100-linear", test_linear_rec2100_float_texture);
    g_test_add_func("/texture/float-rgba/display-p3", test_p3_float_texture);
    g_test_add_func("/texture/float-rgba/prepared-color-states", test_prepared_color_states);
    g_test_add_func("/texture/float-rgba/invalid-layout", test_invalid_float_texture_layout);
    return g_test_run();
}
