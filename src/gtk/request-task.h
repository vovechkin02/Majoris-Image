#ifndef IMAGE_GTK_REQUEST_TASK_H
#define IMAGE_GTK_REQUEST_TASK_H

#include <gio/gio.h>

/** Forward declaration of the Vala ImageView type used by the task bridge. */
typedef struct _ImageView ImageView;

/**
 * image_view_load_async:
 * @view: (transfer none): the image view on its owning GTK main context
 * @file: (transfer none): the GIO file to open after preparation admission
 * @caller: (transfer none) (nullable): optional caller-owned cancellation token
 * @callback: (scope async) (closure user_data) (nullable): completion callback
 * @user_data: (nullable): caller-owned data valid until @callback completes
 *
 * Replaces the current load and opens and decodes @file asynchronously.
 * The request retains the required references without taking the caller's
 * ownership. The callback runs on the initiating thread-default context;
 * call image_view_load_finish() once with its result.
 * Cancellation of the current request clears the view; failure publishes no
 * partial pixels. Superseded requests cannot change a newer presentation.
 */
void image_view_load_async(ImageView *view, GFile *file,
                           GCancellable *caller, GAsyncReadyCallback callback,
                           gpointer user_data);

/**
 * image_view_load_finish:
 * @view: (transfer none): the same view that initiated the file load
 * @result: (transfer none): the result of image_view_load_async()
 * @error: (out) (optional): return location for a GError, initially NULL, or NULL
 *
 * Completes the matching file load once on the view's main context.
 * Success leaves @error unset; failure propagates the recorded error,
 * including cancellation or timeout. A later cancellation cannot replace
 * an already recorded result. Does not take ownership of @result.
 */
void image_view_load_finish(ImageView *view,
                            GAsyncResult *result, GError **error);

/**
 * image_view_load_stream_async:
 * @view: (transfer none): the image view on its owning GTK main context
 * @stream: (transfer none): the readable GIO stream at its current position
 * @caller: (transfer none) (nullable): optional caller-owned cancellation token
 * @callback: (scope async) (closure user_data) (nullable): completion callback
 * @user_data: (nullable): caller-owned data valid until @callback completes
 *
 * Replaces the current load and asynchronously consumes @stream after
 * admission. The request retains the needed references; the caller retains
 * stream ownership and the stream remains open. Cancellation while queued
 * leaves the stream unread. The callback runs on the initiating thread-default
 * context; call image_view_load_stream_finish() once.
 * A canceled or failed current load publishes no partial pixels, and a
 * superseded load cannot change a newer presentation.
 */
void image_view_load_stream_async(ImageView *view, GInputStream *stream,
                                  GCancellable *caller, GAsyncReadyCallback callback,
                                  gpointer user_data);

/**
 * image_view_load_stream_finish:
 * @view: (transfer none): the same view that initiated the stream load
 * @result: (transfer none): the result of image_view_load_stream_async()
 * @error: (out) (optional): return location for a GError, initially NULL, or NULL
 *
 * Completes the matching stream load once on the view's main context.
 * Success leaves @error unset; failure propagates the recorded error,
 * including cancellation or timeout. A later cancellation cannot replace
 * the recorded result. Neither consumes @result nor closes the caller's stream.
 */
void image_view_load_stream_finish(ImageView *view,
                                   GAsyncResult *result, GError **error);

/**
 * image_view_load_bytes_async:
 * @view: (transfer none): the image view on its owning GTK main context
 * @bytes: (transfer none): immutable encoded image data
 * @caller: (transfer none) (nullable): optional caller-owned cancellation token
 * @callback: (scope async) (closure user_data) (nullable): completion callback
 * @user_data: (nullable): caller-owned data valid until @callback completes
 *
 * Replaces the current load and asynchronously decodes @bytes without
 * requiring a filename. The request retains the needed references;
 * ownership of the bytes remains with the caller. The callback runs on
 * the initiating thread-default context; call
 * image_view_load_bytes_finish() once.
 * Cancellation or failure of the current load publishes no partial pixels;
 * a superseded load cannot change a newer presentation.
 */
void image_view_load_bytes_async(ImageView *view, GBytes *bytes,
                                 GCancellable *caller, GAsyncReadyCallback callback,
                                 gpointer user_data);

/**
 * image_view_load_bytes_finish:
 * @view: (transfer none): the same view that initiated the byte load
 * @result: (transfer none): the result of image_view_load_bytes_async()
 * @error: (out) (optional): return location for a GError, initially NULL, or NULL
 *
 * Completes the matching byte load once on the view's main context.
 * Success leaves @error unset; failure propagates the recorded error,
 * including cancellation or timeout. A later cancellation cannot replace
 * the recorded result. Does not take ownership of @result.
 */
void image_view_load_bytes_finish(ImageView *view,
                                  GAsyncResult *result, GError **error);

/**
 * Starts the private Vala load on the owning GTK context.
 * Exactly one of file, stream, and bytes is non-NULL. Source arguments and
 * the outer public task are transfer-none; the bridge retains its task
 * reference until the internal completion callback. The callback and its
 * user data remain valid through that completion, which forwards the
 * internal error or success to the public task.
 */
void image_view_load_source_async(ImageView *view, GFile *file,
                                  GInputStream *stream, GBytes *bytes, GTask *task,
                                  GAsyncReadyCallback callback, gpointer user_data);

/**
 * Finishes the matching internal Vala load once on the initiating context.
 * The view and result are borrowed; the optional error location must
 * initially contain NULL. The bridge propagates the resulting error or
 * success through its public task rather than finishing that task here.
 */
void image_view_load_source_finish(ImageView *view,
                                   GAsyncResult *result, GError **error);

/**
 * image_view_select_image_async:
 * @view: (transfer none): the image view on its owning GTK main context
 * @index: zero-based presentation index in the current collection
 * @caller: (transfer none) (nullable): optional caller-owned cancellation token
 * @callback: (scope async) (closure user_data) (nullable): completion callback
 * @user_data: (nullable): caller-owned data valid until @callback completes
 *
 * Pauses playback for an accepted manual selection and asynchronously selects
 * a presentation. An out-of-range index fails; a failed or canceled selection
 * retains the last ready presentation unless a newer operation changes it.
 * The callback runs on the initiating thread-default context; call
 * image_view_select_image_finish() once with its result.
 */
void image_view_select_image_async(ImageView *view, int index,
                                   GCancellable *caller, GAsyncReadyCallback callback,
                                   gpointer user_data);

/**
 * image_view_select_image_finish:
 * @view: (transfer none): the same view that initiated selection
 * @result: (transfer none): the result of image_view_select_image_async()
 * @error: (out) (optional): return location for a GError, initially NULL, or NULL
 *
 * Completes the matching selection once on the view's main context.
 * Success leaves @error unset; failure propagates the recorded error,
 * including invalid index, cancellation or timeout. A later cancellation
 * cannot replace the recorded result. Does not take ownership of @result.
 */
void image_view_select_image_finish(ImageView *view,
                                    GAsyncResult *result, GError **error);

/**
 * Starts a private Vala selection on the owning GTK context for the
 * zero-based collection index. The view and public task are transfer-none;
 * the bridge retains its task reference until the internal completion
 * callback. Callback data remains valid until that completion.
 */
void image_view_select_request_async(ImageView *view, int index,
                                     GTask *task, GAsyncReadyCallback callback,
                                     gpointer user_data);

/**
 * Finishes the matching internal Vala selection once on its initiating
 * context. The view and result are borrowed; the optional error location
 * must initially contain NULL. The bridge forwards the recorded outcome
 * to the public task.
 */
void image_view_select_request_finish(ImageView *view,
                                      GAsyncResult *result, GError **error);

#endif
