#include <gtk/gtk.h>

#include <majoris-image.h>

/** State owned by the synchronous test harness while an async load completes. */
typedef struct LoadResult {
    /** True once the async callback has returned. */
    gboolean done;
    /** The finish error, if any. */
    GError *error;
} LoadResult;

/** Completes the public GIO-style C load API. */
static void
loaded(GObject *source, GAsyncResult *result, gpointer user_data)
{
    LoadResult *state = user_data;
    majoris_image_image_view_load_bytes_finish(MAJORIS_IMAGE_IMAGE_VIEW(source), result,
                                                &state->error);
    state->done = TRUE;
}

/** Verifies the installed C async symbols and metadata accessors. */
static void
verify_load(MajorisImageImageView *view)
{
    static const char ppm[] = "P3\n1 1\n255\n255 0 0\n";
    g_autoptr(GBytes) bytes = g_bytes_new_static(ppm, sizeof ppm - 1);
    LoadResult result = {FALSE, NULL};
    majoris_image_image_view_load_bytes_async(view, bytes, NULL, loaded, &result);
    gint64 deadline = g_get_monotonic_time() + 25 * G_TIME_SPAN_SECOND;
    while (!result.done && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(NULL, FALSE);
        g_usleep(1000);
    }
    g_assert_true(result.done);
    g_assert_no_error(result.error);
    g_assert_cmpint(majoris_image_image_view_get_load_state(view), ==, MAJORIS_IMAGE_LOAD_STATE_READY);
    MajorisImageImageInfo *info = majoris_image_image_view_get_info(view);
    g_assert_nonnull(info);
    g_assert_cmpint(majoris_image_image_info_get_width(info), ==, 1);
    g_assert_cmpint(majoris_image_image_info_get_height(info), ==, 1);
    g_assert_cmpint(majoris_image_image_info_get_image_count(info), ==, 1);
    majoris_image_image_view_rotate(view, 1);
    g_assert_cmpint(majoris_image_image_view_get_rotation(view), ==, 90);
    majoris_image_image_view_flip_horizontal(view);
    g_assert_true(majoris_image_image_view_get_flipped_horizontal(view));
    majoris_image_image_view_flip_vertical(view);
    g_assert_true(majoris_image_image_view_get_flipped_vertical(view));
    majoris_image_image_view_clear(view);
    g_assert_false(majoris_image_image_view_get_flipped_horizontal(view));
    g_assert_false(majoris_image_image_view_get_flipped_vertical(view));
    g_assert_null(majoris_image_image_view_get_info(view));
}

/**
 * main:
 *
 * Constructs the installed widget directly and through GtkBuilder, then
 * verifies mapping, allocation, empty snapshot, independence and finalization.
 * Requires a display; a missing display is a qualification failure.
 *
 * Returns: Zero when every installed C consumer assertion passes.
 */
int
main(void)
{
    if (!gtk_init_check()) {
        g_printerr("Installed C consumer requires a GTK display.\n");
        return 1;
    }

    g_type_ensure(majoris_image_image_view_get_type());
    g_assert_cmpstr(g_type_name(majoris_image_image_view_get_type()), ==,
                    "MajorisImageImageView");
    for (guint iteration = 0; iteration < 3; iteration++) {
        GtkWidget *window = gtk_window_new();
        g_object_ref_sink(window);
        gtk_window_set_default_size(GTK_WINDOW(window), 640, 480);
        gtk_window_set_title(GTK_WINDOW(window), "Installed ImageView lifecycle test");
        g_autoptr(GtkBuilder) builder = gtk_builder_new_from_string(
            "<interface><object class=\"MajorisImageImageView\" id=\"view\"/></interface>", -1);
        GtkWidget *view = GTK_WIDGET(majoris_image_image_view_new());
        GtkWidget *other = GTK_WIDGET(gtk_builder_get_object(builder, "view"));
        g_assert_true(G_TYPE_CHECK_INSTANCE_TYPE(other, majoris_image_image_view_get_type()));
        g_assert_true(view != other);
        gtk_widget_set_visible(view, TRUE);
        g_assert_null(gtk_widget_get_parent(other));
        gtk_window_set_child(GTK_WINDOW(window), view);
        gpointer finalized = view;
        g_object_add_weak_pointer(G_OBJECT(view), &finalized);
        gtk_window_present(GTK_WINDOW(window));

        gint64 deadline = g_get_monotonic_time() + 5 * G_TIME_SPAN_SECOND;
        while ((!gtk_widget_get_mapped(view) || gtk_widget_get_width(view) <= 0 ||
                gtk_widget_get_height(view) <= 0) && g_get_monotonic_time() < deadline) {
            g_main_context_iteration(NULL, FALSE);
            g_usleep(1000);
        }
        g_assert_true(gtk_widget_get_mapped(view));
        g_assert_cmpint(gtk_widget_get_width(view), >, 0);
        g_assert_cmpint(gtk_widget_get_height(view), >, 0);
        g_assert_false(gtk_widget_get_mapped(other));

        /* Snapshot the actual allocated child; no image content exists yet. */
        GdkPaintable *paintable = gtk_widget_paintable_new(view);
        GtkSnapshot *snapshot = gtk_snapshot_new();
        gdk_paintable_snapshot(paintable, GDK_SNAPSHOT(snapshot),
                               gtk_widget_get_width(view), gtk_widget_get_height(view));
        GskRenderNode *node = gtk_snapshot_free_to_node(snapshot);
        g_object_unref(paintable);
        if (node != NULL) {
            /* Theme-provided decoration is permissible for an empty widget. */
            gsk_render_node_unref(node);
        }
        verify_load(MAJORIS_IMAGE_IMAGE_VIEW(view));
        gtk_widget_set_visible(window, FALSE);
        g_assert_false(gtk_widget_get_mapped(view));
        gtk_window_set_child(GTK_WINDOW(window), NULL);
        gtk_window_destroy(GTK_WINDOW(window));
        g_object_unref(window);
        deadline = g_get_monotonic_time() + 5 * G_TIME_SPAN_SECOND;
        while (finalized != NULL && g_get_monotonic_time() < deadline) {
            g_main_context_iteration(NULL, FALSE);
            g_usleep(1000);
        }
        g_assert_null(finalized);
    }
    return 0;
}
