#include "texture-color.h"
#include "tone-map.h"
#include <stdint.h>
#ifdef IMAGEVIEW_MEMORY_PROFILE
#include "memory-profile.h"
#endif

/** Builds a GDK texture with its actual decoded RGB color state and immutable bytes. */
GdkTexture *
image_texture_new_with_color(int width, int height, GdkMemoryFormat format,
    GBytes *bytes, gsize stride, guint primaries, guint transfer, GError **error)
{
    GdkCicpParams *params = gdk_cicp_params_new();
    gdk_cicp_params_set_color_primaries(params, primaries);
    gdk_cicp_params_set_transfer_function(params, transfer);
    gdk_cicp_params_set_matrix_coefficients(params, 0);
    gdk_cicp_params_set_range(params, GDK_CICP_RANGE_FULL);
    GdkColorState *state = gdk_cicp_params_build_color_state(params, error);
    g_object_unref(params);
    if (!state) {
        return NULL;
    }
    GdkMemoryTextureBuilder *builder = gdk_memory_texture_builder_new();
    gdk_memory_texture_builder_set_width(builder, width);
    gdk_memory_texture_builder_set_height(builder, height);
    gdk_memory_texture_builder_set_format(builder, format);
    gdk_memory_texture_builder_set_stride(builder, stride);
    gdk_memory_texture_builder_set_bytes(builder, bytes);
    gdk_memory_texture_builder_set_color_state(builder, state);
    GdkTexture *texture = gdk_memory_texture_builder_build(builder);
    gdk_color_state_unref(state);
    g_object_unref(builder);
    return texture;
}

/** Checks the existing request token between tone-mapping rows. */
static int
fallback_cancelled(void *data)
{
    return g_cancellable_is_cancelled(data);
}

/** Immutable source data for the two bounded conversion passes. */
typedef struct FallbackSource {
    /** Straight decoded bytes, shared with the original texture. */
    GBytes *bytes;
    /** Source bytes per row. */
    gsize stride;
    /** Source luminance hint in cd/m². */
    double peak_nits;
} FallbackSource;

/** Releases the source reference after the asynchronous operation has finished. */
static void
free_fallback_source(gpointer data)
{
    FallbackSource *source = data;
    g_bytes_unref(source->bytes);
    g_free(source);
}

/** Converts a source strip into the preparation's reusable, tightly packed linear buffer. */
static gboolean
download_strip(GdkMemoryTextureBuilder *builder, GdkTextureDownloader *downloader,
    const FallbackSource *source, int y, int rows, float *scratch, gsize stride)
{
    GBytes *slice = g_bytes_new_from_bytes(source->bytes, (gsize)y * source->stride,
        (gsize)rows * source->stride);
    gdk_memory_texture_builder_set_height(builder, rows);
    gdk_memory_texture_builder_set_bytes(builder, slice);
    g_bytes_unref(slice);
    GdkTexture *strip = gdk_memory_texture_builder_build(builder);
    if (!strip) {
        return FALSE;
    }
    gdk_texture_downloader_set_texture(downloader, strip);
    g_object_unref(strip);
    gdk_texture_downloader_download_into(downloader, (guchar *)scratch, stride);
    return TRUE;
}

#ifdef IMAGEVIEW_TEST
/** Test-only gate after a completed strip; never compiled into the installed library. */
static gint hold_fallback_strips;
/** Counts fallback workers stopped at the test-only checkpoint. */
static gint held_fallback_strips;

/** Enables or releases the deterministic integration-test checkpoint. */
void
image_test_hold_fallback_strips(gboolean hold)
{
    g_atomic_int_set(&hold_fallback_strips, hold);
}

/** Observes workers that have completed an actual mapped strip. */
int
image_test_held_fallback_strips(void)
{
    return g_atomic_int_get(&held_fallback_strips);
}

/** Waits only in the test build, while preserving normal cancellation cleanup. */
static void
hold_after_strip(GCancellable *cancellable)
{
    if (!g_atomic_int_get(&hold_fallback_strips)) {
        return;
    }
    g_atomic_int_inc(&held_fallback_strips);
    while (g_atomic_int_get(&hold_fallback_strips) &&
           !g_cancellable_is_cancelled(cancellable)) {
        g_usleep(1000);
    }
    g_atomic_int_add(&held_fallback_strips, -1);
}
#endif

/** Measures then maps strips using one global peak, avoiding a full linear download. */
static GdkTexture *
create_sdr_fallback(GdkTexture *texture, const FallbackSource *source,
    GCancellable *cancellable)
{
    int width = gdk_texture_get_width(texture);
    int height = gdk_texture_get_height(texture);
    GdkMemoryFormat format = gdk_texture_get_format(texture);
    gsize pixel_size = format == GDK_MEMORY_R32G32B32A32_FLOAT ? 16 :
        format == GDK_MEMORY_R16G16B16A16 ? 8 : format == GDK_MEMORY_R8G8B8A8 ? 4 : 0;
    if (g_cancellable_is_cancelled(cancellable) || width <= 0 || height <= 0 ||
        width > 8192 || height > 8192 ||
        (guint64)width * height > (pixel_size == 16 ? 16777216U : 33554432U) ||
        !pixel_size || source->stride != (gsize)width * pixel_size ||
        g_bytes_get_size(source->bytes) != source->stride * (gsize)height) {
        return NULL;
    }
    // Straight float RGBA in exactly linear sRGB needs no conversion or scratch.
    // The source stride and size above also guarantee every row is float-aligned
    // when its first byte is aligned. Other layouts retain GDK conversion.
    const guint8 *source_pixels = g_bytes_get_data(source->bytes, NULL);
    gboolean direct = format == GDK_MEMORY_R32G32B32A32_FLOAT &&
        (uintptr_t)source_pixels % _Alignof(float) == 0 &&
        gdk_color_state_equal(gdk_texture_get_color_state(texture),
            gdk_color_state_get_srgb_linear());
    gsize stride = (gsize)width * 4 * sizeof(float);
    int strip_rows = MIN(height, MAX(1, (int)((1024 * 1024) / stride)));
    gsize count = (gsize)width * height * 4;
    GdkMemoryTextureBuilder *builder = NULL;
    GdkTextureDownloader *downloader = NULL;
    float *scratch = NULL;
    guint16 *samples = NULL;
    GdkTexture *result = NULL;
    double peak = 1.0;
#ifdef IMAGEVIEW_MEMORY_PROFILE
    image_memory_profile_stage("fallback-start", g_bytes_get_size(source->bytes));
#endif
    if (!direct) {
        // At most 1 MiB per admitted preparation, reused across both passes.
        scratch = g_try_malloc(stride * (gsize)strip_rows);
        if (!scratch) {
            goto cleanup;
        }
        builder = gdk_memory_texture_builder_new();
        gdk_memory_texture_builder_set_width(builder, width);
        gdk_memory_texture_builder_set_format(builder, format);
        gdk_memory_texture_builder_set_stride(builder, source->stride);
        gdk_memory_texture_builder_set_color_state(builder, gdk_texture_get_color_state(texture));
        downloader = gdk_texture_downloader_new(texture);
        gdk_texture_downloader_set_format(downloader, GDK_MEMORY_R32G32B32A32_FLOAT);
        gdk_texture_downloader_set_color_state(downloader, gdk_color_state_get_srgb_linear());
    }
    for (int pass = 0; pass < 2; pass++) {
        if (g_cancellable_is_cancelled(cancellable)) {
            goto cleanup;
        }
        if (pass == 1) {
            samples = g_try_new(guint16, count);
            if (!samples) {
                goto cleanup;
            }
#ifdef IMAGEVIEW_MEMORY_PROFILE
            image_memory_profile_stage("fallback-allocated", count * sizeof(guint16));
#endif
        }
        for (int y = 0; y < height; y += strip_rows) {
            if (g_cancellable_is_cancelled(cancellable)) {
                goto cleanup;
            }
            int rows = MIN(strip_rows, height - y);
            const float *pixels;
            if (direct) {
                pixels = (const float *)(source_pixels + (gsize)y * source->stride);
            } else {
                // A single converted strip remains valid for the second pass.
                if ((pass == 0 || height > strip_rows) &&
                    !download_strip(builder, downloader, source, y, rows, scratch, stride)) {
                    goto cleanup;
                }
                pixels = scratch;
            }
            gboolean success;
            if (pass == 0) {
                success = image_tone_map_measure(pixels, stride / sizeof(float),
                    width, rows, &peak, fallback_cancelled, cancellable);
            } else {
                success = image_tone_map_apply(pixels, stride / sizeof(float),
                    width, rows, peak, source->peak_nits / 203.0,
                    samples + (gsize)y * width * 4, fallback_cancelled, cancellable);
            }
#ifdef IMAGEVIEW_MEMORY_PROFILE
            if (success && y == 0) {
                // Logical linear strip bytes, including borrowed source rows.
                image_memory_profile_stage(pass == 0 ? "fallback-measure-strip" :
                    "fallback-map-strip", stride * (gsize)rows);
            }
#endif
            if (!success) {
                goto cleanup;
            }
#ifdef IMAGEVIEW_TEST
            if (pass == 1 && y == 0) {
                hold_after_strip(cancellable);
            }
#endif
        }
#ifdef IMAGEVIEW_MEMORY_PROFILE
        image_memory_profile_stage(pass == 0 ? "fallback-measured" : "fallback-mapped",
            pass == 0 ? 0 : count * sizeof(guint16));
#endif
    }
    if (g_cancellable_is_cancelled(cancellable)) {
        goto cleanup;
    }
    // The output texture owns the complete mapped buffer, not the scratch.
    GBytes *bytes = g_bytes_new_take(g_steal_pointer(&samples), count * sizeof(guint16));
    result = gdk_memory_texture_new(width, height, GDK_MEMORY_R16G16B16A16,
        bytes, (gsize)width * 8);
    g_bytes_unref(bytes);

cleanup:
    g_clear_pointer(&downloader, gdk_texture_downloader_free);
    g_clear_object(&builder);
    g_free(scratch);
    g_free(samples);
#ifdef IMAGEVIEW_MEMORY_PROFILE
    if (result) {
        image_memory_profile_stage("fallback-ready", count * sizeof(guint16));
    }
#endif
    return result;
}

/** Performs only immutable memory-texture operations on GIO's worker pool. */
static void
prepare_sdr_task(GTask *task, gpointer source, gpointer task_data, GCancellable *cancellable)
{
    if (g_task_return_error_if_cancelled(task)) {
        return;
    }
    GdkTexture *fallback = create_sdr_fallback(GDK_TEXTURE(source),
        task_data, cancellable);
    if (g_task_return_error_if_cancelled(task)) {
        g_clear_object(&fallback);
    } else if (fallback) {
        g_task_return_pointer(task, fallback, g_object_unref);
    } else {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED,
            "Cannot create SDR presentation");
    }
}

/** Prepares the cached fallback off the GTK context, retaining the source texture until done. */
void
image_texture_sdr_fallback_async(GdkTexture *texture, GBytes *bytes, gsize stride,
    double peak_nits, GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data)
{
    GTask *task = g_task_new(texture, cancellable, callback, user_data);
    FallbackSource *source = g_new(FallbackSource, 1);
    source->bytes = g_bytes_ref(bytes);
    source->stride = stride;
    source->peak_nits = peak_nits;
    g_task_set_task_data(task, source, free_fallback_source);
    // Completion follows worker cleanup; cancellation is checked between rows.
    g_task_run_in_thread(task, prepare_sdr_task);
    g_object_unref(task);
}

/** Transfers the completed immutable fallback texture to the initiating context. */
GdkTexture *
image_texture_sdr_fallback_finish(GAsyncResult *result, GError **error)
{
    return g_task_propagate_pointer(G_TASK(result), error);
}
