#pragma once

#include <gio/gio.h>
#include <glycin.h>

/** Begins asynchronous Glycin conversion with an explicit output profile. */
void image_glycin_region_pixels_async(GlyFrame *frame, int edge, int left, int top,
                                       int region_width, int region_height, gboolean nearest,
                                       gboolean gray_icc, gboolean linear_rgb, GCancellable *stop,
                                       GAsyncReadyCallback callback, gpointer data);

/** Writes full-resolution linear rows to the supplied stream. */
void image_glycin_stage_async(GlyFrame *frame, GOutputStream *storage, gboolean gray_icc,
                             gboolean linear_rgb, GCancellable *stop,
                             GAsyncReadyCallback callback, gpointer data);

/** Writes an original-resolution crop to the supplied stream. */
void image_glycin_stage_region_async(GlyFrame *frame, GOutputStream *storage, int left,
                                  int top, int width, int height, gboolean gray_icc,
                                  gboolean linear_rgb, GCancellable *stop,
                                  GAsyncReadyCallback callback, gpointer data);

/** Obtains the decoded bytes and dimensions or propagates the async error. */
GBytes *image_glycin_pixels_finish(GAsyncResult *result, int *width, int *height, int *depth,
                                  GError **error);
