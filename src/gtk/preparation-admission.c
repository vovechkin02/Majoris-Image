#include "preparation-admission.h"

/** Process-wide maximum for resource-intensive preparation pipelines. */
#define MAX_PREPARATIONS 2

/** Protects the slot count and borrowed sources, including cross-context callers. */
static GMutex admission_mutex;
/** Slots held through actual pipeline cleanup. */
static gint active_preparations;
/** Sources owned by waiting coroutines until they unregister. */
static GSList *waiters;

/** Attempts admission without reserving a slot for a suspended coroutine. */
gboolean
image_preparation_try_acquire(void)
{
    g_mutex_lock(&admission_mutex);
    gboolean acquired = active_preparations < MAX_PREPARATIONS;
    if (acquired) {
        active_preparations++;
    }
    g_mutex_unlock(&admission_mutex);
    return acquired;
}

/** Registers and rechecks capacity atomically to avoid losing a release notification. */
void
image_preparation_watch(GSource *source)
{
    g_assert_nonnull(g_source_get_context(source));
    g_mutex_lock(&admission_mutex);
    waiters = g_slist_prepend(waiters, source);
    if (active_preparations < MAX_PREPARATIONS) {
        g_source_set_ready_time(source, 0);
    }
    g_mutex_unlock(&admission_mutex);
}

/** Removes the borrowed source while excluding concurrent notifications. */
void
image_preparation_unwatch(GSource *source)
{
    g_mutex_lock(&admission_mutex);
    waiters = g_slist_remove(waiters, source);
    g_mutex_unlock(&admission_mutex);
}

/** Wakes waiters without granting ownership; canceled waiters cannot lose capacity. */
void
image_preparation_release(void)
{
    g_mutex_lock(&admission_mutex);
    active_preparations--;
    for (GSList *entry = waiters; entry; entry = entry->next) {
        g_source_set_ready_time(entry->data, 0);
    }
    g_mutex_unlock(&admission_mutex);
}

#ifdef IMAGEVIEW_TEST
/** Observes the actual resource count for integration and unit tests. */
gint
image_preparation_active_count(void)
{
    g_mutex_lock(&admission_mutex);
    gint count = active_preparations;
    g_mutex_unlock(&admission_mutex);
    return count;
}
#endif
