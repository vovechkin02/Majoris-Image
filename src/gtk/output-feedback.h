#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS
/** Starts read-only Wayland surface color feedback for a mapped widget. */
void image_output_feedback_start(GtkWidget *widget);
/** Stops feedback and discards all associated protocol objects and callbacks. */
void image_output_feedback_stop(GtkWidget *widget);
/** Invalidates a prior preference and requests a fresh surface description. */
void image_output_feedback_refresh(GtkWidget *widget);
/** Returns the completed preference code (unknown, SDR, PQ, linear HDR, HLG, P3, BT.2020 SDR). */
int image_output_feedback_get(GtkWidget *widget);
G_END_DECLS
