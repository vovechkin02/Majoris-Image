#pragma once

#include <gio/gio.h>
#include <glycin.h>

/** Begins asynchronous Glycin conversion with an explicit output profile. */
void image_glycin_pixels_profile_async(GlyFrame *frame, int edge, double left, double top,
                                       double region_width, double region_height, gboolean nearest,
                                       gboolean gray_icc, gboolean linear_rgb, GCancellable *stop,
                                       GAsyncReadyCallback callback, gpointer data);

/** Writes full-resolution linear rows to the supplied stream. */
void image_glycin_stage_async(GlyFrame *frame, GOutputStream *storage, gboolean gray_icc,
                             gboolean linear_rgb, GCancellable *stop,
                             GAsyncReadyCallback callback, gpointer data);

/** Writes an original-resolution crop to the supplied stream. */
void image_glycin_stage_crop_async(GlyFrame *frame, GOutputStream *storage, double left,
                                  double top, double width, double height, gboolean gray_icc,
                                  gboolean linear_rgb, GCancellable *stop,
                                  GAsyncReadyCallback callback, gpointer data);

/** Obtains the decoded bytes and dimensions or propagates the async error. */
GBytes *image_glycin_pixels_finish(GAsyncResult *result, int *width, int *height, int *depth,
                                  GError **error);
