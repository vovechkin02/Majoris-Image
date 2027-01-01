#ifndef IMAGE_GTK_TEXTURE_COLOR_H
#define IMAGE_GTK_TEXTURE_COLOR_H

#include <gtk/gtk.h>

/** Creates a color-tagged memory texture using GTK APIs absent from Vala 0.56 bindings. */
G_GNUC_INTERNAL GdkTexture *image_texture_new_with_color(int width, int height,
    GdkMemoryFormat format, GBytes *bytes, gsize stride, guint primaries,
    guint transfer, GError **error);

/** Tracks the compositor's preferred surface description without setting it. */
G_GNUC_INTERNAL void image_view_track_output(GtkWidget *widget, gboolean mapped);
/** Returns true only for an explicitly qualified HDR preferred description. */
G_GNUC_INTERNAL gboolean image_view_prefers_hdr(GtkWidget *widget);
/** Builds a bounded tone-mapped SDR rendition of an HDR texture. */
G_GNUC_INTERNAL void image_texture_sdr_fallback_async(GdkTexture *texture, GBytes *bytes, gsize stride,
    double peak_nits,
    GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);
/** Retrieves the prepared SDR texture on the initiating main context. */
G_GNUC_INTERNAL GdkTexture *image_texture_sdr_fallback_finish(GAsyncResult *result, GError **error);

#ifdef IMAGEVIEW_TEST
/** Enables the test-only checkpoint after the first mapped HDR strip. */
G_GNUC_INTERNAL void image_test_hold_fallback_strips(gboolean hold);
/** Counts workers at the test-only checkpoint. */
G_GNUC_INTERNAL int image_test_held_fallback_strips(void);
#endif

#endif
