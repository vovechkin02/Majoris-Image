#ifndef IMAGE_GTK_PREPARATION_ADMISSION_H
#define IMAGE_GTK_PREPARATION_ADMISSION_H

#include <glib.h>

/** Attempts to acquire one of the two process-wide preparation slots. */
gboolean image_preparation_try_acquire(void);

/** Registers an attached, borrowed timeout source; wakes it if capacity is free. */
void image_preparation_watch(GSource *source);

/** Removes a registered source before its owner destroys or releases it. */
void image_preparation_unwatch(GSource *source);

/** Releases a slot after cleanup and wakes registered sources on their own contexts. */
void image_preparation_release(void);

#ifdef IMAGEVIEW_TEST
/** Returns the current slot count without exposing or reserving any slot. */
gint image_preparation_active_count(void);
#endif

#endif
