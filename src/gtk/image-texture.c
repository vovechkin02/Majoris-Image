#include "image-texture.h"
#include "hdr-presentation.h"

/** Builds a color-aware GDK texture from straight-alpha RGBA float pixels. */
GdkTexture *image_texture_new_float_rgba(GBytes *bytes, int width, int height, gsize stride,
                                         GdkColorState *state)
{
    const gsize pixel = 4 * sizeof(float);
    if (!bytes || !state || width <= 0 || height <= 0 || (gsize)width > G_MAXSIZE / pixel) {
        return NULL;
    }
    gsize row = (gsize)width * pixel;
    if (stride < row || stride % sizeof(float) || (gsize)height > G_MAXSIZE / stride ||
        (gsize)height * stride > g_bytes_get_size(bytes)) {
        return NULL;
    }

    GdkMemoryTextureBuilder *builder = gdk_memory_texture_builder_new();
    gdk_memory_texture_builder_set_width(builder, width);
    gdk_memory_texture_builder_set_height(builder, height);
    gdk_memory_texture_builder_set_stride(builder, stride);
    gdk_memory_texture_builder_set_format(builder, GDK_MEMORY_R32G32B32A32_FLOAT);
    gdk_memory_texture_builder_set_color_state(builder, state);
    gdk_memory_texture_builder_set_bytes(builder, bytes);
    GdkTexture *texture = gdk_memory_texture_builder_build(builder);
    g_object_unref(builder);
    return texture;
}

/** Builds a GDK texture from the standard ImageKit float32 pixel layout. */
GdkTexture *image_texture_new(GBytes *bytes, int width, int height, gsize stride)
{
    return image_texture_new_float_rgba(bytes, width, height, stride,
                                        gdk_color_state_get_srgb_linear());
}

/** Describes an existing texture color state and HDR/SDR capability. */
const char *image_texture_external_description(GdkTexture *texture, gboolean *sdr, gboolean *hdr)
{
    GdkColorState *state = gdk_texture_get_color_state(texture);
    *sdr = gdk_color_state_equal(state, gdk_color_state_get_srgb());
    *hdr = gdk_color_state_equal(state, gdk_color_state_get_rec2100_pq()) ||
           gdk_color_state_equal(state, gdk_color_state_get_rec2100_linear());

    if (*sdr) {
        return "External sRGB texture.";
    }
    if (gdk_color_state_equal(state, gdk_color_state_get_srgb_linear())) {
        return "External linear sRGB texture. Range is unverified; GTK renders the original "
               "texture.";
    }
    if (gdk_color_state_equal(state, gdk_color_state_get_rec2100_pq())) {
        return "External Rec. 2100 PQ texture. GTK renders the original texture; HDR output is "
               "unverified.";
    }
    if (*hdr) {
        return "External linear Rec. 2100 texture. GTK renders the original texture; HDR output is "
               "unverified.";
    }
    return "External texture with another color state. GTK renders the original texture; output is "
           "unverified.";
}

/** Preserves the legacy renderer realization check without asserting HDR support. */
int image_hdr_output(GtkWidget *widget)
{
    GtkNative *native = gtk_widget_get_native(widget);
    if (!native) {
        return 0;
    }
    GdkSurface *surface = gtk_native_get_surface(native);
    GskRenderer *renderer = gtk_native_get_renderer(native);
    if (!surface || !gdk_surface_get_mapped(surface) || !renderer ||
        !gsk_renderer_is_realized(renderer)) {
        return 0;
    }
    // GTK publicly exposes a realized renderer and color-managed float
    // textures. Those capabilities alone do not prove HDR output or scanout.
    return 1;
}

/** Checks cancellation without accessing GTK objects from the conversion thread. */
static bool conversion_canceled(void *data)
{
    return data && g_cancellable_is_cancelled(data);
}

/** Converts one immutable pixel buffer on the GTask thread pool. */
static void prepare_hdr(GTask *task, gpointer object, gpointer data, GCancellable *stop)
{
    (void)object;
    GBytes *input = data;
    ImagePresentationEncoding encoding = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(task),
        "imagekit-presentation-encoding"));
    ImagePresentationTone tone = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(task),
        "imagekit-presentation-tone"));
    gsize size = 0;
    const void *source = g_bytes_get_data(input, &size);
    if (g_task_return_error_if_cancelled(task)) {
        return;
    }
    if (!size || size > 16777216u * 16u || size % 16) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Invalid HDR presentation pixel layout");
        return;
    }
    void *output = g_try_malloc(size);
    if (!output) {
        g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                "Cannot allocate HDR presentation samples");
        return;
    }
    if (!image_presentation_convert_with_tone(source, output, size, encoding, tone,
        conversion_canceled, stop)) {
        g_free(output);
        if (!g_task_return_error_if_cancelled(task)) {
            g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                    "Invalid HDR presentation samples");
        }
        return;
    }
    g_task_return_pointer(task, g_bytes_new_take(output, size), (GDestroyNotify)g_bytes_unref);
}

/** Starts cancellable color conversion with the selected tone-mapping placement. */
void image_presentation_prepare_with_tone_async(GBytes *input, int encoding, int tone,
    GCancellable *stop, GAsyncReadyCallback callback, gpointer data)
{
    GTask *task = g_task_new(NULL, stop, callback, data);
    g_task_set_task_data(task, g_bytes_ref(input), (GDestroyNotify)g_bytes_unref);
    g_object_set_data(G_OBJECT(task), "imagekit-presentation-encoding", GINT_TO_POINTER(encoding));
    g_object_set_data(G_OBJECT(task), "imagekit-presentation-tone", GINT_TO_POINTER(tone));
    g_task_run_in_thread(task, prepare_hdr);
    g_object_unref(task);
}

/** Starts cancellable color conversion using automatic tone mapping. */
void image_presentation_prepare_async(GBytes *input, int encoding, GCancellable *stop,
    GAsyncReadyCallback callback, gpointer data)
{
    image_presentation_prepare_with_tone_async(input, encoding, IMAGE_TONE_AUTOMATIC,
        stop, callback, data);
}

/** Retains the original asynchronous PQ entry point. */
void image_hdr_prepare_async(GBytes *input, GCancellable *stop, GAsyncReadyCallback callback,
                             gpointer data)
{
    image_presentation_prepare_async(input, IMAGE_PRESENTATION_PQ, stop, callback, data);
}

/** Retrieves the completed immutable PQ sample buffer or its conversion error. */
GBytes *image_hdr_prepare_finish(GAsyncResult *result, GError **error)
{
    return g_task_propagate_pointer(G_TASK(result), error);
}

/** Constructs a PQ-tagged texture only from already converted Rec.2100 samples. */
GdkTexture *image_texture_new_pq(GBytes *bytes, int width, int height, gsize stride)
{
    return image_texture_new_float_rgba(bytes, width, height, stride,
                                        gdk_color_state_get_rec2100_pq());
}

/** Finishes an asynchronous conversion using the original immutable-byte contract. */
GBytes *image_presentation_prepare_finish(GAsyncResult *result, GError **error)
{
    return image_hdr_prepare_finish(result, error);
}

/** Builds a texture tagged with the precise encoding of its already converted pixels. */
GdkTexture *image_texture_new_presentation(GBytes *bytes, int width, int height, gsize stride,
    int encoding)
{
    if (encoding == IMAGE_PRESENTATION_SRGB_TONE_MAPPED) {
        return image_texture_new(bytes, width, height, stride);
    }
    if (encoding == IMAGE_PRESENTATION_PQ) {
        return image_texture_new_pq(bytes, width, height, stride);
    }
    if (encoding == IMAGE_PRESENTATION_LINEAR || encoding == IMAGE_PRESENTATION_BT2020_SDR ||
        encoding == IMAGE_PRESENTATION_BT2020_TONE_MAPPED) {
        return image_texture_new_float_rgba(bytes, width, height, stride,
            gdk_color_state_get_rec2100_linear());
    }
    bool p3 = encoding == IMAGE_PRESENTATION_P3 || encoding == IMAGE_PRESENTATION_P3_TONE_MAPPED;
    if (encoding != IMAGE_PRESENTATION_HLG && encoding != IMAGE_PRESENTATION_HLG_SDR &&
        encoding != IMAGE_PRESENTATION_HLG_TONE_MAPPED && !p3) {
        return NULL;
    }
    g_autoptr(GdkCicpParams) params = gdk_cicp_params_new();
    gdk_cicp_params_set_color_primaries(params, p3 ? 12 : 9);
    gdk_cicp_params_set_transfer_function(params, p3 ? 8 : 18);
    gdk_cicp_params_set_matrix_coefficients(params, 0);
    gdk_cicp_params_set_range(params, GDK_CICP_RANGE_FULL);
    GdkColorState *state = gdk_cicp_params_build_color_state(params, NULL);
    if (!state) {
        return NULL;
    }
    GdkTexture *texture = image_texture_new_float_rgba(bytes, width, height, stride, state);
    gdk_color_state_unref(state);
    return texture;
}
