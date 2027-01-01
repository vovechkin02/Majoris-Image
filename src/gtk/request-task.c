#include "request-task.h"

/** Creates a public task whose explicitly recorded first-cause result is authoritative. */
static GTask *
create_request_task(MajorisImageImageView *view, gpointer tag, GCancellable *caller,
                    GAsyncReadyCallback callback, gpointer user_data)
{
    GTask *task = g_task_new(view, caller, callback, user_data);
    g_task_set_source_tag(task, tag);
    // Vala 0.56 automatically checks a Cancellable argument again at async finish.
    // The Vala request implementations handle cancellation and deadlines explicitly.
    g_task_set_check_cancellable(task, FALSE);
    return task;
}

/** Completes a public task and releases the reference owned by its request callback. */
static void
complete_request(GTask *task, GError *error)
{
    if (error) {
        g_task_return_error(task, error);
    } else {
        g_task_return_boolean(task, TRUE);
    }
    g_object_unref(task);
}

/** Returns the recorded error or success from a completed public task. */
static void
finish_request(MajorisImageImageView *view, GAsyncResult *result, gpointer tag, GError **error)
{
    g_return_if_fail(g_task_is_valid(result, view));
    g_return_if_fail(g_async_result_is_tagged(result, tag));
    g_task_propagate_boolean(G_TASK(result), error);
}

/** Completes the public task with the explicit result from the Vala load. */
static void
load_finished(GObject *source, GAsyncResult *result, gpointer user_data)
{
    GError *error = NULL;
    majoris_image_image_view_load_source_finish((MajorisImageImageView *)source, result, &error);
    complete_request(G_TASK(user_data), error);
}

/** Starts the common Vala load operation for a file, stream, or immutable byte source. */
static void
start_load(MajorisImageImageView *view, GFile *file, GInputStream *stream, GBytes *bytes,
           gpointer tag, GCancellable *caller, GAsyncReadyCallback callback, gpointer user_data)
{
    g_return_if_fail(view != NULL);
    GTask *task = create_request_task(view, tag, caller, callback, user_data);
    majoris_image_image_view_load_source_async(view, file, stream, bytes, task,
                                               load_finished, task);
}

/** Starts a file load with explicit cancellation error ownership. */
void
majoris_image_image_view_load_async(MajorisImageImageView *view, GFile *file,
                                    GCancellable *caller, GAsyncReadyCallback callback,
                                    gpointer user_data)
{
    start_load(view, file, NULL, NULL, majoris_image_image_view_load_async,
               caller, callback, user_data);
}

/** Propagates the file load's recorded result. */
void
majoris_image_image_view_load_finish(MajorisImageImageView *view, GAsyncResult *result,
                                     GError **error)
{
    finish_request(view, result, majoris_image_image_view_load_async, error);
}

/** Starts a stream load with explicit cancellation error ownership. */
void
majoris_image_image_view_load_stream_async(MajorisImageImageView *view, GInputStream *stream,
                                           GCancellable *caller, GAsyncReadyCallback callback,
                                           gpointer user_data)
{
    start_load(view, NULL, stream, NULL, majoris_image_image_view_load_stream_async,
               caller, callback, user_data);
}

/** Propagates the stream load's recorded result. */
void
majoris_image_image_view_load_stream_finish(MajorisImageImageView *view, GAsyncResult *result,
                                            GError **error)
{
    finish_request(view, result, majoris_image_image_view_load_stream_async, error);
}

/** Starts an immutable byte load with explicit cancellation error ownership. */
void
majoris_image_image_view_load_bytes_async(MajorisImageImageView *view, GBytes *bytes,
                                          GCancellable *caller, GAsyncReadyCallback callback,
                                          gpointer user_data)
{
    start_load(view, NULL, NULL, bytes, majoris_image_image_view_load_bytes_async,
               caller, callback, user_data);
}

/** Propagates the immutable byte load's recorded result. */
void
majoris_image_image_view_load_bytes_finish(MajorisImageImageView *view, GAsyncResult *result,
                                           GError **error)
{
    finish_request(view, result, majoris_image_image_view_load_bytes_async, error);
}

/** Completes the public task with the explicit result from the Vala selection. */
static void
selection_finished(GObject *source, GAsyncResult *result, gpointer user_data)
{
    GError *error = NULL;
    majoris_image_image_view_select_image_request_finish((MajorisImageImageView *)source,
                                                          result, &error);
    complete_request(G_TASK(user_data), error);
}

/** Starts the selection without GTask replacing the first-cause error at finish time. */
void
majoris_image_image_view_select_image_async(MajorisImageImageView *view, int index,
                                            GCancellable *caller, GAsyncReadyCallback callback,
                                            gpointer user_data)
{
    g_return_if_fail(view != NULL);
    GTask *task = create_request_task(view, majoris_image_image_view_select_image_async,
                                      caller, callback, user_data);
    majoris_image_image_view_select_image_request_async(view, index, task,
                                                          selection_finished, task);
}

/** Returns the error or success already recorded by the public task. */
void
majoris_image_image_view_select_image_finish(MajorisImageImageView *view,
                                             GAsyncResult *result, GError **error)
{
    finish_request(view, result, majoris_image_image_view_select_image_async, error);
}
