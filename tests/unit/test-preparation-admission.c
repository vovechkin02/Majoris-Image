#include "preparation-admission.h"
#include <gio/gio.h>

/** Marks one notification without acquiring or reserving capacity. */
static gboolean
mark_ready(gpointer data)
{
    gboolean *ready = data;
    *ready = TRUE;
    image_preparation_unwatch(g_main_current_source());
    return G_SOURCE_REMOVE;
}

/** Creates an initially disarmed notification on the specified context. */
static GSource *
new_waiter(GMainContext *context, gboolean *ready)
{
    GSource *source = g_timeout_source_new(0);
    g_source_set_ready_time(source, -1);
    g_source_set_callback(source, mark_ready, ready, NULL);
    g_source_attach(source, context);
    return source;
}

/** Fills both slots and verifies a third acquisition is rejected. */
static void
fill_slots(void)
{
    gboolean first = image_preparation_try_acquire();
    gboolean second = image_preparation_try_acquire();
    gboolean third = image_preparation_try_acquire();
    g_assert_true(first);
    g_assert_true(second);
    g_assert_false(third);
    g_assert_cmpint(image_preparation_active_count(), ==, 2);
}

/** Simulates cleanup from a different initiating context/thread. */
static gpointer
release_on_thread(gpointer data)
{
    (void)data;
    image_preparation_release();
    return NULL;
}

/** A release wakes all waiting contexts without allowing more than two slots. */
static void
test_release_notification(void)
{
    fill_slots();
    GMainContext *first = g_main_context_new();
    GMainContext *second = g_main_context_new();
    gboolean first_ready = FALSE, second_ready = FALSE;
    GSource *a = new_waiter(first, &first_ready);
    GSource *b = new_waiter(second, &second_ready);
    image_preparation_watch(a);
    image_preparation_watch(b);
    g_assert_cmpint(g_source_get_ready_time(a), ==, -1);
    g_assert_cmpint(g_source_get_ready_time(b), ==, -1);
    g_main_context_iteration(first, FALSE);
    g_main_context_iteration(second, FALSE);
    g_assert_false(first_ready);
    g_assert_false(second_ready);

    GThread *thread = g_thread_new("release-slot", release_on_thread, NULL);
    g_thread_join(thread);
    g_main_context_iteration(first, FALSE);
    g_main_context_iteration(second, FALSE);
    g_assert_true(first_ready);
    g_assert_true(second_ready);
    g_source_unref(a);
    g_source_unref(b);
    gboolean acquired = image_preparation_try_acquire();
    gboolean excess = image_preparation_try_acquire();
    g_assert_true(acquired);
    g_assert_false(excess);
    image_preparation_release();
    image_preparation_release();
    g_assert_cmpint(image_preparation_active_count(), ==, 0);
    g_main_context_unref(first);
    g_main_context_unref(second);
}

/** Makes a registered source ready without running its owner on the canceling thread. */
static void
wake_on_cancel(GCancellable *cancellable, gpointer data)
{
    (void)cancellable;
    g_source_set_ready_time(data, 0);
}

/** Coordinates the simultaneous start of independent notification threads. */
typedef struct Notification {
    /** Shared start gate, owned by the test until both threads join. */
    GMutex *gate;
    /** Cancellation target, or NULL for a slot release. */
    GCancellable *cancellable;
} Notification;

/** Performs release or cancellation after the context has prepared its poll. */
static gpointer
notify_on_thread(gpointer data)
{
    Notification *notification = data;
    g_mutex_lock(notification->gate);
    g_mutex_unlock(notification->gate);
    if (notification->cancellable) {
        g_cancellable_cancel(notification->cancellable);
    } else {
        image_preparation_release();
    }
    return NULL;
}

/** Arms a real context poll before other threads can release or cancel its waiters. */
static void
dispatch_cross_thread_notification(GMainContext *context, gboolean release,
                                   GCancellable *cancellable)
{
    // Drain the attachment wakeup before testing a new notification.
    g_main_context_iteration(context, FALSE);
    gboolean acquired = g_main_context_acquire(context);
    g_assert_true(acquired);
    gint priority, timeout;
    gboolean ready = g_main_context_prepare(context, &priority);
    g_assert_false(ready);
    GPollFD fds[4];
    gint count = g_main_context_query(context, priority, &timeout, fds, G_N_ELEMENTS(fds));
    g_assert_cmpint(count, >, 0);
    g_assert_cmpint(count, <=, (gint)G_N_ELEMENTS(fds));
    g_assert_cmpint(timeout, ==, -1);

    GMutex gate;
    g_mutex_init(&gate);
    Notification release_notification = {&gate, NULL};
    Notification cancel_notification = {&gate, cancellable};
    GThread *release_thread = NULL;
    GThread *cancel_thread = NULL;
    g_mutex_lock(&gate);
    if (release) {
        release_thread = g_thread_new("release-slot", notify_on_thread, &release_notification);
    }
    if (cancellable) {
        cancel_thread = g_thread_new("cancel-waiter", notify_on_thread, &cancel_notification);
    }
    g_mutex_unlock(&gate);
    // A source made ready after prepare/query must interrupt this poll, not
    // merely be discovered by a subsequent nonblocking context iteration.
    gint events = g_poll(fds, count, 5000);
    g_assert_cmpint(events, >, 0);
    ready = g_main_context_check(context, priority, fds, count);
    g_assert_true(ready);
    g_main_context_dispatch(context);
    g_main_context_release(context);
    if (release_thread) {
        g_thread_join(release_thread);
    }
    if (cancel_thread) {
        g_thread_join(cancel_thread);
    }
    g_mutex_clear(&gate);
    // Both notifications must now be observable, irrespective of their order.
    g_main_context_iteration(context, FALSE);
}

/** Registration after a release still schedules a wakeup on an attached source. */
static void
test_release_before_watch(void)
{
    fill_slots();
    image_preparation_release();
    GMainContext *context = g_main_context_new();
    gboolean ready = FALSE;
    GSource *source = new_waiter(context, &ready);
    image_preparation_watch(source);
    g_main_context_iteration(context, FALSE);
    g_assert_true(ready);
    g_source_unref(source);
    image_preparation_release();
    g_assert_cmpint(image_preparation_active_count(), ==, 0);
    g_main_context_unref(context);
}

/** A release interrupts an armed context poll without periodic wakeups. */
static void
test_blocked_release(void)
{
    fill_slots();
    GMainContext *context = g_main_context_new();
    gboolean ready = FALSE;
    GSource *source = new_waiter(context, &ready);
    image_preparation_watch(source);
    dispatch_cross_thread_notification(context, TRUE, NULL);
    g_assert_true(ready);
    g_source_unref(source);
    image_preparation_release();
    g_assert_cmpint(image_preparation_active_count(), ==, 0);
    g_main_context_unref(context);
}

/** Real cancellation wakes only the canceled waiter while both slots remain occupied. */
static void
test_cancelled_waiter(void)
{
    fill_slots();
    GMainContext *context = g_main_context_new();
    gboolean cancelled_ready = FALSE, remaining_ready = FALSE;
    GSource *cancelled = new_waiter(context, &cancelled_ready);
    GSource *remaining = new_waiter(context, &remaining_ready);
    GCancellable *request = g_cancellable_new();
    gulong handler = g_cancellable_connect(request, G_CALLBACK(wake_on_cancel), cancelled, NULL);
    image_preparation_watch(cancelled);
    image_preparation_watch(remaining);
    dispatch_cross_thread_notification(context, FALSE, request);
    g_assert_true(cancelled_ready);
    g_assert_true(g_cancellable_is_cancelled(request));
    g_cancellable_disconnect(request, handler);
    g_source_unref(cancelled);
    g_assert_cmpint(image_preparation_active_count(), ==, 2);
    g_assert_false(remaining_ready);

    image_preparation_release();
    g_main_context_iteration(context, FALSE);
    g_assert_true(remaining_ready);
    g_source_unref(remaining);
    image_preparation_release();
    g_assert_cmpint(image_preparation_active_count(), ==, 0);
    g_object_unref(request);
    g_main_context_unref(context);
}

/** Cancellation before callback connection still wakes the already attached source. */
static void
test_already_cancelled_waiter(void)
{
    fill_slots();
    GMainContext *context = g_main_context_new();
    gboolean ready = FALSE;
    GSource *source = new_waiter(context, &ready);
    GCancellable *request = g_cancellable_new();
    g_cancellable_cancel(request);
    gulong handler = g_cancellable_connect(request, G_CALLBACK(wake_on_cancel), source, NULL);
    g_assert_cmpuint(handler, ==, 0);
    image_preparation_watch(source);
    g_main_context_iteration(context, FALSE);
    g_assert_true(ready);
    g_assert_cmpint(image_preparation_active_count(), ==, 2);
    g_source_unref(source);
    image_preparation_release();
    image_preparation_release();
    g_assert_cmpint(image_preparation_active_count(), ==, 0);
    g_object_unref(request);
    g_main_context_unref(context);
}

/** Concurrent release and cancellation cannot reserve or lose the newly freed slot. */
static void
test_concurrent_cancel_release(void)
{
    fill_slots();
    GMainContext *context = g_main_context_new();
    gboolean cancelled_ready = FALSE, remaining_ready = FALSE;
    GSource *cancelled = new_waiter(context, &cancelled_ready);
    GSource *remaining = new_waiter(context, &remaining_ready);
    GCancellable *request = g_cancellable_new();
    gulong handler = g_cancellable_connect(request, G_CALLBACK(wake_on_cancel), cancelled, NULL);
    image_preparation_watch(cancelled);
    image_preparation_watch(remaining);
    dispatch_cross_thread_notification(context, TRUE, request);
    g_assert_true(cancelled_ready);
    g_assert_true(remaining_ready);
    g_assert_true(g_cancellable_is_cancelled(request));
    g_cancellable_disconnect(request, handler);
    g_source_unref(cancelled);
    g_source_unref(remaining);
    g_assert_cmpint(image_preparation_active_count(), ==, 1);
    gboolean acquired = image_preparation_try_acquire();
    gboolean excess = image_preparation_try_acquire();
    g_assert_true(acquired);
    g_assert_false(excess);
    image_preparation_release();
    image_preparation_release();
    g_assert_cmpint(image_preparation_active_count(), ==, 0);
    g_object_unref(request);
    g_main_context_unref(context);
}

/** Runs the admission contracts without GTK or image decoding. */
int
main(int argc, char **argv)
{
    g_test_init(&argc, &argv, NULL);
    g_test_add_func("/preparation/admission/release-notification", test_release_notification);
    g_test_add_func("/preparation/admission/release-before-watch", test_release_before_watch);
    g_test_add_func("/preparation/admission/blocked-release", test_blocked_release);
    g_test_add_func("/preparation/admission/cancelled-waiter", test_cancelled_waiter);
    g_test_add_func("/preparation/admission/already-cancelled-waiter", test_already_cancelled_waiter);
    g_test_add_func("/preparation/admission/concurrent-cancel-release", test_concurrent_cancel_release);
    return g_test_run();
}
