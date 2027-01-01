#include "request-task.h"

/** Completes the private load immediately to isolate the real public GTask bridge. */
void
majoris_image_image_view_load_source_async(MajorisImageImageView *view, GFile *file,
                                          GInputStream *stream, GBytes *bytes, GTask *task,
                                          GAsyncReadyCallback callback, gpointer user_data)
{
    (void)file;
    (void)stream;
    (void)bytes;
    callback(G_OBJECT(view), G_ASYNC_RESULT(task), user_data);
}

/** Supplies a successful load result independent of the caller's cancellation token. */
void
majoris_image_image_view_load_source_finish(MajorisImageImageView *view,
                                           GAsyncResult *result, GError **error)
{
    (void)view;
    (void)result;
    (void)error;
}

/** Completes selection through the bridge's separate private callback. */
void
majoris_image_image_view_select_image_request_async(MajorisImageImageView *view, int index,
                                                   GTask *task, GAsyncReadyCallback callback,
                                                   gpointer user_data)
{
    (void)index;
    callback(G_OBJECT(view), G_ASYNC_RESULT(task), user_data);
}

/** Supplies a deadline error that must survive later caller cancellation. */
void
majoris_image_image_view_select_image_request_finish(MajorisImageImageView *view,
                                                    GAsyncResult *result, GError **error)
{
    (void)view;
    (void)result;
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT, "Deadline reached");
}

/** Checks all finish methods against one completed task before consuming it once. */
static void
check_result(GObject *source, GAsyncResult *result, gpointer user_data)
{
    static void (*const finishes[])(MajorisImageImageView *, GAsyncResult *, GError **) = {
        majoris_image_image_view_load_finish,
        majoris_image_image_view_load_stream_finish,
        majoris_image_image_view_load_bytes_finish,
        majoris_image_image_view_select_image_finish,
    };
    MajorisImageImageView *view = (MajorisImageImageView *)source;
    guint *completed = user_data;
    GError *error = NULL;

    for (guint i = 0; i < G_N_ELEMENTS(finishes); i++) {
        if (i != *completed) {
            g_test_expect_message(NULL, G_LOG_LEVEL_CRITICAL, "*g_async_result_is_tagged*");
            finishes[i](view, result, &error);
            g_test_assert_expected_messages();
            g_assert_no_error(error);
        }
    }
    finishes[*completed](view, result, &error);
    if (*completed == 3) {
        g_assert_error(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT);
        g_clear_error(&error);
    } else {
        g_assert_no_error(error);
    }
    (*completed)++;
}

/** Exercises each operation on the same source with a late caller cancellation. */
static void
test_finish_identity(void)
{
    // The bridge only requires a GObject identity. Private Vala operations are stubbed above.
    MajorisImageImageView *view = g_object_new(G_TYPE_OBJECT, NULL);
    GFile *file = g_file_new_for_path("unused");
    GBytes *bytes = g_bytes_new_static("a", 1);
    GInputStream *stream = g_memory_input_stream_new_from_bytes(bytes);
    guint completed = 0;
    for (guint i = 0; i < 4; i++) {
        GCancellable *caller = g_cancellable_new();
        switch (i) {
            case 0:
                majoris_image_image_view_load_async(view, file, caller, check_result, &completed);
                break;
            case 1:
                majoris_image_image_view_load_stream_async(view, stream, caller,
                                                           check_result, &completed);
                break;
            case 2:
                majoris_image_image_view_load_bytes_async(view, bytes, caller,
                                                          check_result, &completed);
                break;
            case 3:
                majoris_image_image_view_select_image_async(view, 0, caller,
                                                            check_result, &completed);
                break;
        }
        g_cancellable_cancel(caller);
        while (completed == i) {
            g_main_context_iteration(NULL, TRUE);
        }
        g_assert_cmpuint(completed, ==, i + 1);
        g_object_unref(caller);
    }
    g_object_unref(stream);
    g_bytes_unref(bytes);
    g_object_unref(file);
    g_object_unref(view);
}

/** Runs the display-independent bridge regression under the Meson timeout. */
int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/image-view/request/finish-identity", test_finish_identity);
    return g_test_run();
}
