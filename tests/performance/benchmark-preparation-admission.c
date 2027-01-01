#include "preparation-admission.h"

/** Monotonic timestamps for one controlled release and subsequent acquisition. */
typedef struct AdmissionSample {
    /** Timestamp immediately before release. */
    gint64 released;
    /** Timestamp immediately after acquiring the freed slot. */
    gint64 acquired;
} AdmissionSample;

/** Releases one slot at a controlled point in the event loop. */
static gboolean
release_slot(gpointer data)
{
    AdmissionSample *sample = data;
    sample->released = g_get_monotonic_time();
    image_preparation_release();
    return G_SOURCE_REMOVE;
}

/** Attempts acquisition using the same slot operations for both wait policies. */
static gboolean
acquire_slot(gpointer data)
{
    AdmissionSample *sample = data;
    if (!image_preparation_try_acquire()) {
        return G_SOURCE_CONTINUE;
    }
    sample->acquired = g_get_monotonic_time();
    return G_SOURCE_REMOVE;
}

/** Measures dispatch delay, excluding the controlled interval before release. */
static gint64
measure_admission(gboolean event_driven, guint delay_ms)
{
    AdmissionSample sample = {0};
    GMainContext *context = g_main_context_new();
    if (!image_preparation_try_acquire() || !image_preparation_try_acquire()) {
        g_error("Failed to fill admission slots");
    }
    GSource *waiter = g_timeout_source_new(event_driven ? 0 : 25);
    if (event_driven) {
        g_source_set_ready_time(waiter, -1);
    }
    g_source_set_callback(waiter, acquire_slot, &sample, NULL);
    g_source_attach(waiter, context);
    if (event_driven) {
        image_preparation_watch(waiter);
    }
    GSource *release = g_timeout_source_new(delay_ms);
    g_source_set_callback(release, release_slot, &sample, NULL);
    g_source_attach(release, context);
    while (!sample.acquired) {
        g_main_context_iteration(context, TRUE);
    }
    if (event_driven) {
        image_preparation_unwatch(waiter);
    }
    g_source_unref(waiter);
    g_source_unref(release);
    image_preparation_release();
    image_preparation_release();
    g_main_context_unref(context);
    return sample.acquired - sample.released;
}

/** Emits matched raw samples, alternating the order of the two strategies. */
int
main(void)
{
    g_print("delay_ms,poll_us,event_us\n");
    for (guint index = 0; index < 20; index++) {
        guint delay = 2 + (index % 4) * 5;
        gint64 poll, event;
        if ((index + index / 4) % 2) {
            event = measure_admission(TRUE, delay);
            poll = measure_admission(FALSE, delay);
        } else {
            poll = measure_admission(FALSE, delay);
            event = measure_admission(TRUE, delay);
        }
        g_print("%u,%" G_GINT64_FORMAT ",%" G_GINT64_FORMAT "\n", delay, poll, event);
    }
    return 0;
}
