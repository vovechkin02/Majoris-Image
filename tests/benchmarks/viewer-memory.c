#include "viewer-memory.h"

#include <sys/resource.h>

#ifdef __GLIBC__
#include <malloc.h>
#endif

/** Reads RUSAGE_SELF only; child workers are not part of this observation. */
gint64 viewer_self_peak_rss_kib(void)
{
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) != 0 || usage.ru_maxrss <= 0) {
        return -1;
    }
    return (gint64) usage.ru_maxrss;
}

/** Runs only after the diagnostic workload's final sample, never during acceptance. */
gint viewer_probe_allocator_trim(void)
{
#ifdef __GLIBC__
    return malloc_trim(0);
#else
    return -1;
#endif
}
