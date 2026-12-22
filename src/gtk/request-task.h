#ifndef MAJORIS_IMAGE_REQUEST_TASK_H
#define MAJORIS_IMAGE_REQUEST_TASK_H

#include <gio/gio.h>

/** Forward declaration of the Vala ImageView type used by the task bridge. */
typedef struct _MajorisImageImageView MajorisImageImageView;

/** Starts an asynchronous file load. */
void majoris_image_image_view_load_async(MajorisImageImageView *view, GFile *file,
                                          GCancellable *caller, GAsyncReadyCallback callback,
                                          gpointer user_data);

/** Returns the file load's recorded result. */
void majoris_image_image_view_load_finish(MajorisImageImageView *view,
                                           GAsyncResult *result, GError **error);

/** Starts an asynchronous stream load. */
void majoris_image_image_view_load_stream_async(MajorisImageImageView *view, GInputStream *stream,
                                                 GCancellable *caller, GAsyncReadyCallback callback,
                                                 gpointer user_data);

/** Returns the stream load's recorded result. */
void majoris_image_image_view_load_stream_finish(MajorisImageImageView *view,
                                                  GAsyncResult *result, GError **error);

/** Starts an asynchronous immutable byte load. */
void majoris_image_image_view_load_bytes_async(MajorisImageImageView *view, GBytes *bytes,
                                                GCancellable *caller, GAsyncReadyCallback callback,
                                                gpointer user_data);

/** Returns the immutable byte load's recorded result. */
void majoris_image_image_view_load_bytes_finish(MajorisImageImageView *view,
                                                 GAsyncResult *result, GError **error);

/** Starts the private Vala load implementation. */
void majoris_image_image_view_load_source_async(MajorisImageImageView *view, GFile *file,
                                                 GInputStream *stream, GBytes *bytes, GTask *task,
                                                 GAsyncReadyCallback callback, gpointer user_data);

/** Retrieves the private Vala load implementation's result. */
void majoris_image_image_view_load_source_finish(MajorisImageImageView *view,
                                                  GAsyncResult *result, GError **error);

/** Starts a selection with explicit cancellation error ownership. */
void majoris_image_image_view_select_image_async(MajorisImageImageView *view, int index,
                                                  GCancellable *caller, GAsyncReadyCallback callback,
                                                  gpointer user_data);

/** Propagates the selection's recorded result. */
void majoris_image_image_view_select_image_finish(MajorisImageImageView *view,
                                                   GAsyncResult *result, GError **error);

/** Starts the private Vala selection implementation. */
void majoris_image_image_view_select_image_request_async(MajorisImageImageView *view, int index,
                                                          GTask *task, GAsyncReadyCallback callback,
                                                          gpointer user_data);

/** Retrieves the private Vala selection implementation's result. */
void majoris_image_image_view_select_image_request_finish(MajorisImageImageView *view,
                                                           GAsyncResult *result, GError **error);

#endif
