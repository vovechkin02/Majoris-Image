#include "test-color-texture.h"
#include "texture-color.h"
#include "tone-map.h"
#include <string.h>

/** Verifies source state and downloads without applying display color conversion. */
GBytes *
test_color_texture_download(GdkTexture *texture, GdkMemoryFormat format,
    guint primaries, guint transfer, gsize *stride)
{
    GdkCicpParams *params = gdk_cicp_params_new();
    gdk_cicp_params_set_color_primaries(params, primaries);
    gdk_cicp_params_set_transfer_function(params, transfer);
    gdk_cicp_params_set_matrix_coefficients(params, 0);
    gdk_cicp_params_set_range(params, GDK_CICP_RANGE_FULL);
    GError *error = NULL;
    GdkColorState *expected = gdk_cicp_params_build_color_state(params, &error);
    g_assert_no_error(error);
    g_assert_nonnull(expected);
    g_assert_true(gdk_color_state_equal(expected, gdk_texture_get_color_state(texture)));
    g_assert_cmpint(gdk_texture_get_format(texture), ==, format);
    GdkTextureDownloader *downloader = gdk_texture_downloader_new(texture);
    gdk_texture_downloader_set_format(downloader, format);
    gdk_texture_downloader_set_color_state(downloader, expected);
    GBytes *bytes = gdk_texture_downloader_download_bytes(downloader, stride);
    gdk_texture_downloader_free(downloader);
    gdk_color_state_unref(expected);
    g_object_unref(params);
    return bytes;
}

/** Reproduces the former strip downloads for an independent conversion-path comparison. */
static GBytes *
reference_fallback(GdkTexture *texture, GBytes *source, gsize source_stride, double peak_nits)
{
    int width = gdk_texture_get_width(texture);
    int height = gdk_texture_get_height(texture);
    gsize row_bytes = (gsize)width * 4 * sizeof(float);
    int strip_rows = MAX(1, (int)((1024 * 1024) / row_bytes));
    // These small, generated tests may assemble contiguous reference pixels.
    g_autofree float *linear = g_new(float, (gsize)width * height * 4);
    for (int y = 0; y < height; y += strip_rows) {
        int rows = MIN(strip_rows, height - y);
        GBytes *slice = g_bytes_new_from_bytes(source, (gsize)y * source_stride,
            (gsize)rows * source_stride);
        GdkMemoryTextureBuilder *builder = gdk_memory_texture_builder_new();
        gdk_memory_texture_builder_set_width(builder, width);
        gdk_memory_texture_builder_set_height(builder, rows);
        gdk_memory_texture_builder_set_format(builder, gdk_texture_get_format(texture));
        gdk_memory_texture_builder_set_stride(builder, source_stride);
        gdk_memory_texture_builder_set_color_state(builder, gdk_texture_get_color_state(texture));
        gdk_memory_texture_builder_set_bytes(builder, slice);
        GdkTexture *strip = gdk_memory_texture_builder_build(builder);
        g_object_unref(builder);
        g_bytes_unref(slice);
        g_assert_nonnull(strip);
        GdkTextureDownloader *downloader = gdk_texture_downloader_new(strip);
        gdk_texture_downloader_set_format(downloader, GDK_MEMORY_R32G32B32A32_FLOAT);
        gdk_texture_downloader_set_color_state(downloader, gdk_color_state_get_srgb_linear());
        gsize stride = 0;
        GBytes *converted = gdk_texture_downloader_download_bytes(downloader, &stride);
        gdk_texture_downloader_free(downloader);
        g_object_unref(strip);
        g_assert_nonnull(converted);
        g_assert_cmpuint(stride, >=, row_bytes);
        g_assert_cmpuint(g_bytes_get_size(converted), >=, stride * (gsize)(rows - 1) + row_bytes);
        const guint8 *pixels = g_bytes_get_data(converted, NULL);
        for (int row = 0; row < rows; row++) {
            memcpy(linear + (gsize)(y + row) * width * 4, pixels + (gsize)row * stride,
                row_bytes);
        }
        g_bytes_unref(converted);
    }
    gsize count = (gsize)width * height * 4;
    guint16 *expected = g_new(guint16, count);
    g_assert_true(image_tone_map_sdr(linear, row_bytes / sizeof(float), width, height,
        peak_nits / 203.0, expected, NULL, NULL));
    return g_bytes_new_take(expected, count * sizeof(guint16));
}

/** Carries the actual asynchronous fallback result through the test's main loop. */
typedef struct FallbackResult {
    /** Context loop waiting for the task callback. */
    GMainLoop *loop;
    /** Completed SDR texture, owned by the test. */
    GdkTexture *texture;
    /** Error from the actual asynchronous finish call, if any. */
    GError *error;
} FallbackResult;

/** Completes the real preparation task on its initiating context. */
static void
fallback_finished(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    FallbackResult *completed = data;
    completed->texture = image_texture_sdr_fallback_finish(result, &completed->error);
    g_main_loop_quit(completed->loop);
}

/** Generates deterministic straight-alpha samples, including invisible and late highlights. */
static GBytes *
make_fallback_source(int width, int height, GdkMemoryFormat format, gboolean unaligned,
    gsize *stride)
{
    gsize pixel_size = format == GDK_MEMORY_R32G32B32A32_FLOAT ? 16 :
        format == GDK_MEMORY_R16G16B16A16 ? 8 : 4;
    *stride = (gsize)width * pixel_size;
    gsize size = *stride * (gsize)height;
    gsize offset = unaligned ? 1 : 0;
    guint8 *storage = g_malloc(size + offset);
    guint8 *pixels = storage + offset;
    for (gsize i = 0; i < (gsize)width * height; i++) {
        guint32 value = (guint32)(i % 251);
        float alpha = i % 7 == 0 ? 0.0f : i % 3 == 0 ? 0.5f : 1.0f;
        if (format == GDK_MEMORY_R32G32B32A32_FLOAT) {
            float t = value / 250.0f;
            float rgba[] = {3.0f * t - 0.25f, 0.75f - t, 1.5f * t, alpha};
            if (i == 0) {
                rgba[0] = 100.0f;
            } else if (i == (gsize)width * height - 1) {
                rgba[0] = 6.0f;
                rgba[3] = 1.0f;
            }
            memcpy(pixels + i * pixel_size, rgba, sizeof rgba);
        } else if (format == GDK_MEMORY_R16G16B16A16) {
            guint16 rgba[] = {(guint16)(value * 251), (guint16)((250 - value) * 251),
                (guint16)(value * 137), (guint16)(alpha * 65535)};
            memcpy(pixels + i * pixel_size, rgba, sizeof rgba);
        } else {
            guint8 rgba[] = {(guint8)value, (guint8)(250 - value),
                (guint8)(value / 2), (guint8)(alpha * 255)};
            memcpy(pixels + i * pixel_size, rgba, sizeof rgba);
        }
    }
    GBytes *backing = g_bytes_new_take(storage, size + offset);
    GBytes *bytes = g_bytes_new_from_bytes(backing, offset, size);
    g_bytes_unref(backing);
    return bytes;
}

/** Compares actual fallback pixels to the prior GDK strip path without relaxing tolerances. */
static void
verify_fallback(int width, int height, GdkMemoryFormat format, guint primaries, guint transfer,
    gboolean unaligned)
{
    gsize stride = 0;
    GBytes *bytes = make_fallback_source(width, height, format, unaligned, &stride);
    GError *error = NULL;
    GdkTexture *source = image_texture_new_with_color(width, height, format, bytes,
        stride, primaries, transfer, &error);
    g_assert_no_error(error);
    g_assert_nonnull(source);
    const gboolean direct_state = format == GDK_MEMORY_R32G32B32A32_FLOAT &&
        primaries == 1 && transfer == 8;
    if (direct_state) {
        g_assert_true(gdk_color_state_equal(gdk_texture_get_color_state(source),
            gdk_color_state_get_srgb_linear()));
    }
    // The former path and candidate share the already-qualified scalar tone mapper.
    const double peak_nits = 1000.0;
    GBytes *expected = reference_fallback(source, bytes, stride, peak_nits);
    FallbackResult completed = {g_main_loop_new(g_main_context_get_thread_default(), FALSE),
        NULL, NULL};
    GCancellable *request = g_cancellable_new();
    gint64 started = g_get_monotonic_time();
    image_texture_sdr_fallback_async(source, bytes, stride, peak_nits, request,
        fallback_finished, &completed);
    g_main_loop_run(completed.loop);
    gint64 elapsed = g_get_monotonic_time() - started;
    g_assert_no_error(completed.error);
    g_assert_nonnull(completed.texture);
    g_assert_cmpint(gdk_texture_get_width(completed.texture), ==, width);
    g_assert_cmpint(gdk_texture_get_height(completed.texture), ==, height);
    gsize actual_stride = 0;
    GBytes *actual = test_color_texture_download(completed.texture, GDK_MEMORY_R16G16B16A16,
        1, 13, &actual_stride);
    gsize row_bytes = (gsize)width * 8;
    g_assert_cmpuint(actual_stride, >=, row_bytes);
    g_assert_cmpuint(g_bytes_get_size(actual), >=, actual_stride * (gsize)(height - 1) + row_bytes);
    const guint8 *actual_pixels = g_bytes_get_data(actual, NULL);
    const guint8 *expected_pixels = g_bytes_get_data(expected, NULL);
    for (int y = 0; y < height; y++) {
        g_assert_cmpmem(actual_pixels + (gsize)y * actual_stride, row_bytes,
            expected_pixels + (gsize)y * row_bytes, row_bytes);
    }
    g_print("PASS fallback %dx%d format %d CICP %u/%u unaligned %d: %" G_GINT64_FORMAT
        " us\n", width, height, (int)format, primaries, transfer, unaligned, elapsed);
    g_bytes_unref(actual);
    g_bytes_unref(expected);
    g_object_unref(completed.texture);
    g_main_loop_unref(completed.loop);
    g_object_unref(request);
    g_object_unref(source);
    g_bytes_unref(bytes);
}

/** Exercises single, partial-final and multiple strips in all supported fallback layouts. */
void
test_color_texture_fallbacks(void)
{
    // 257-wide float strips contain 255 rows; 259 rows force a partial last strip.
    verify_fallback(1, 1, GDK_MEMORY_R32G32B32A32_FLOAT, 1, 8, FALSE);
    verify_fallback(257, 259, GDK_MEMORY_R32G32B32A32_FLOAT, 1, 8, FALSE);
    verify_fallback(257, 259, GDK_MEMORY_R32G32B32A32_FLOAT, 1, 8, TRUE);
    verify_fallback(257, 259, GDK_MEMORY_R32G32B32A32_FLOAT, 9, 8, FALSE);
    verify_fallback(257, 259, GDK_MEMORY_R32G32B32A32_FLOAT, 12, 8, FALSE);
    verify_fallback(8192, 9, GDK_MEMORY_R32G32B32A32_FLOAT, 9, 8, FALSE);
    verify_fallback(257, 259, GDK_MEMORY_R16G16B16A16, 9, 16, FALSE);
    verify_fallback(257, 259, GDK_MEMORY_R16G16B16A16, 9, 18, FALSE);
    verify_fallback(31, 17, GDK_MEMORY_R16G16B16A16, 9, 16, FALSE);
    verify_fallback(257, 259, GDK_MEMORY_R8G8B8A8, 1, 13, FALSE);
}
