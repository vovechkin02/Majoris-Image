#pragma once

#include <glib.h>

/** Returns this process's Linux resource-accounting peak RSS in KiB, or -1. */
gint64 viewer_self_peak_rss_kib(void);

/** Tries to release allocator-held free pages; -1 means unsupported. */
gint viewer_probe_allocator_trim(void);
