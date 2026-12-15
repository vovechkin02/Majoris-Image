#define _GNU_SOURCE
#include "memory-profile.h"

#include <inttypes.h>
#include <malloc.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/** Reads selected kernel KiB counters in a single pass, leaving unavailable ones at -1. */
static void
read_fields(const char *path, const char *const *keys, int64_t *values, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        values[i] = -1;
    }
    FILE *file = fopen(path, "r");
    if (!file) {
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, file)) {
        char key[64];
        char unit[8];
        int64_t value;
        if (sscanf(line, "%63[^:]: %" SCNd64 " %7s", key, &value, unit) != 3 ||
            strcmp(unit, "kB") != 0 || value < 0) {
            continue;
        }
        for (size_t i = 0; i < count; i++) {
            if (strcmp(keys[i], key) == 0) {
                values[i] = value;
            }
        }
    }
    fclose(file);
}

/** Samples process RSS/PSS, private pages and glibc allocator counters without tracing pixels. */
void
image_memory_profile_stage(const char *stage, uint64_t payload_bytes)
{
    const char *const status_keys[] = {"VmHWM", "RssAnon"};
    const char *const rollup_keys[] = {"Rss", "Pss", "Private_Clean", "Private_Dirty"};
    int64_t status[2];
    int64_t rollup[4];
    struct timespec now;
    // Fallback conversion runs on GIO threads. Keep the measurement lines ordered.
    flockfile(stdout);
    int64_t timestamp = clock_gettime(CLOCK_MONOTONIC, &now) == 0 ?
        (int64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000 : -1;
    struct mallinfo2 heap = mallinfo2();
    read_fields("/proc/self/status", status_keys, status, 2);
    read_fields("/proc/self/smaps_rollup", rollup_keys, rollup, 4);
    fprintf(stdout, "MEMORY\t%s\t%" PRId64 "\t%ld\t%" PRIu64
        "\t%" PRId64 "\t%" PRId64 "\t%" PRId64 "\t%" PRId64
        "\t%" PRId64 "\t%" PRId64 "\t%zu\t%zu\n",
        stage, timestamp, (long)gettid(), payload_bytes, rollup[0], status[0],
        rollup[1], status[1], rollup[2], rollup[3], heap.uordblks, heap.hblkhd);
    fflush(stdout);
    funlockfile(stdout);
}
