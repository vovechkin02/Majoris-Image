#pragma once

#include <gio/gio.h>

/**
 * worker_output_read_async:
 * @path: Filesystem path to the source, temporary output or target resource.
 * @limit: Maximum accepted size in bytes; oversized output is rejected.
 * @cancel: Optional cancellation token for pending asynchronous work.
 * @callback: Completion callback invoked when the asynchronous operation finishes.
 * @user_data: Opaque caller data passed back to the completion callback.
 *
 * Starts bounded asynchronous reading of a validated worker output file.
 *
 * Returns: No value; results are delivered to the provided GAsyncReadyCallback.
 */
G_GNUC_INTERNAL void worker_output_read_async(const char *path, gint64 limit, GCancellable *cancel,
                                              GAsyncReadyCallback callback, gpointer user_data);
/* Finish transfers ownership of the validated bytes. */
/**
 * worker_output_read_finish:
 * @result: Result passed to the matching asynchronous finish method.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Returns validated bytes owned by the caller or propagates the read failure.
 *
 * Returns: Validated owned GBytes or NULL on error; the caller releases the bytes.
 */
G_GNUC_INTERNAL GBytes *worker_output_read_finish(GAsyncResult *result, GError **error);

/**
 * worker_output_append_frame_async:
 * @path: Private worker output file, validated without following symlinks.
 * @stream: Exclusively owned sequence staging stream, not closed by this function.
 * @limit: Remaining payload byte budget.
 * @delay_record: Validated timing record (milliseconds or packed APNG fraction), zero for pages.
 * @cancel: Cancellation token.
 * @callback: Completion callback.
 * @user_data: Callback context.
 *
 * Appends one bounded sequence record using a bounded 256 KiB transfer buffer. On failure,
 * discard the entire staging stream; a partial record may have been written.
 */
G_GNUC_INTERNAL void worker_output_append_frame_async(const char *path, GOutputStream *stream,
    gint64 limit, guint32 delay_record, GCancellable *cancel,
    GAsyncReadyCallback callback, gpointer user_data);

/**
 * worker_output_append_frame_finish:
 * @result: Asynchronous append result.
 * @error: Receives the append failure.
 *
 * Returns: Number of appended payload bytes, or -1 on failure.
 */
G_GNUC_INTERNAL gssize worker_output_append_frame_finish(GAsyncResult *result, GError **error);
