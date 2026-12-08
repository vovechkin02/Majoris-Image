#pragma once
#include <gtk/gtk.h>
G_BEGIN_DECLS
/**
 * image_texture_new:
 * @bytes: Reference-counted pixel bytes; retained by the created texture.
 * @width: Width in pixels, a normalized region width, or an output width as declared.
 * @height: Height in pixels, a normalized region height, or an output height as declared.
 * @stride: Distance between consecutive image rows in bytes.
 *
 * Builds a GDK texture from the standard ImageKit float32 pixel layout.
 *
 * Returns: A new GdkTexture reference; the caller must unref it.
 */
GdkTexture *image_texture_new(GBytes *bytes, int width, int height, gsize stride);
/* Samples are straight-alpha RGBA float32 and already encoded in state. */
/**
 * image_texture_new_float_rgba:
 * @bytes: Reference-counted pixel bytes; retained by the created texture.
 * @width: Width in pixels, a normalized region width, or an output width as declared.
 * @height: Height in pixels, a normalized region height, or an output height as declared.
 * @stride: Distance between consecutive image rows in bytes.
 * @state: Output color state associated with the supplied float samples.
 *
 * Builds a color-aware GDK texture from straight-alpha RGBA float pixels.
 *
 * Returns: A new GdkTexture reference; the caller must unref it.
 */
GdkTexture *image_texture_new_float_rgba(GBytes *bytes, int width, int height, gsize stride,
                                         GdkColorState *state);
/**
 * image_texture_external_description:
 * @sdr: Whether the texture/output uses the recognized SDR state.
 * @hdr: Output flag indicating an HDR-capable texture color state.
 *
 * Describes an existing texture color state and HDR/SDR capability.
 *
 * Returns: A borrowed static description string; do not free it.
 */
const char *image_texture_external_description(GdkTexture *texture, gboolean *sdr, gboolean *hdr);
/**
 * image_hdr_output:
 * @widget: GTK widget whose realized output surface is inspected.
 *
 * Legacy renderer realization check; does not establish HDR output.
 *
 * Returns: One for a mapped surface with a realized renderer, otherwise zero.
 */
int image_hdr_output(GtkWidget *widget);
/** Starts asynchronous conversion of packed linear RGBA to PQ RGBA. */
void image_hdr_prepare_async(GBytes *input, GCancellable *stop, GAsyncReadyCallback callback,
                             gpointer data);
/** Finishes asynchronous conversion; the returned bytes are owned by the caller. */
GBytes *image_hdr_prepare_finish(GAsyncResult *result, GError **error);
/** Builds a Rec.2100 PQ texture from already transfer-coded samples. */
GdkTexture *image_texture_new_pq(GBytes *bytes, int width, int height, gsize stride);
/** Starts conversion to the selected presentation encoding on a background thread. */
void image_presentation_prepare_async(GBytes *input, int encoding, GCancellable *stop,
    GAsyncReadyCallback callback, gpointer data);
/** Starts conversion with a selected tone-mapping mode. */
void image_presentation_prepare_with_tone_async(GBytes *input, int encoding, int tone,
    GCancellable *stop, GAsyncReadyCallback callback, gpointer data);
/** Returns the immutable converted buffer or an error. */
GBytes *image_presentation_prepare_finish(GAsyncResult *result, GError **error);
/** Constructs a color-aware texture using already converted samples. */
GdkTexture *image_texture_new_presentation(GBytes *bytes, int width, int height, gsize stride,
    int encoding);
G_END_DECLS
