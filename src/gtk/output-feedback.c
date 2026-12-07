#include "output-feedback.h"

#include "hdr-presentation.h"

#include <gdk/wayland/gdkwayland.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>

#include "image-color-management-client.h"

/** Shares one registry and color-manager binding for a GDK display connection. */
typedef struct {
    struct wl_registry *registry;
    struct wp_color_manager_v1 *manager;
    GList *watches;
    uint32_t manager_name;
    gboolean ready;
    gboolean closed;
    uint32_t transfers;
    uint32_t primaries;
    gboolean supports_perceptual;
    gboolean supports_custom_primaries;
    gboolean supports_parametric;
} OutputRegistry;

/** Owns one read-only compositor feedback subscription for a mapped widget. */
typedef struct {
    GtkWidget *widget; // Owned by the qdata association, not by this subscription.
    GdkDisplay *display;
    OutputRegistry *registry;
    struct wl_surface *surface;
    struct wp_color_management_surface_feedback_v1 *feedback;
    struct wp_image_description_v1 *description;
    struct wp_image_description_info_v1 *info;
    uint32_t transfer;
    uint32_t primaries;
    gboolean icc;
    gboolean has_coordinates;
    int32_t coordinates[8];
    gboolean has_luminance;
    uint32_t minimum_1e4;
    uint32_t maximum;
    uint32_t reference;
    uint32_t target_maximum;
    guint notify_idle;
    int preference;
} OutputFeedback;

/** Returns the private widget association key. */
static GQuark feedback_key(void)
{
    return g_quark_from_static_string("imagekit-output-feedback");
}

/** Delivers a coalesced output change outside the Wayland protocol callback. */
static gboolean notify_changed(gpointer data)
{
    OutputFeedback *watch = data;
    watch->notify_idle = 0;
    // Signal handlers may unmap or destroy the widget and free the subscription.
    g_signal_emit_by_name(watch->widget, "output-feedback-changed");
    return G_SOURCE_REMOVE;
}

/** Publishes only changes to the completed or invalidated preference. */
static void set_preference(OutputFeedback *watch, int preference)
{
    if (watch->preference != preference) {
        watch->preference = preference;
        if (!watch->notify_idle) {
            watch->notify_idle = g_idle_add(notify_changed, watch);
        }
    }
}

/** Discards an in-flight description without sending requests to an inert surface. */
static void clear_description(OutputFeedback *watch)
{
    if (watch->info) {
        wp_image_description_info_v1_destroy(watch->info);
        watch->info = NULL;
    }
    if (watch->description) {
        wp_image_description_v1_destroy(watch->description);
        watch->description = NULL;
    }
    watch->transfer = watch->primaries = 0;
    watch->icc = FALSE;
    watch->has_coordinates = FALSE;
    watch->has_luminance = FALSE;
    watch->minimum_1e4 = watch->maximum = watch->reference = watch->target_maximum = 0;
}

/** Tests a server-advertised protocol enum without an unbounded bit shift. */
static gboolean supported_value(uint32_t mask, uint32_t value)
{
    return value > 0 && value < 32 && (mask & (UINT32_C(1) << value));
}

/** Maps the supported Wayland transfer names into the common CICP identifiers. */
static int transfer_cicp(uint32_t transfer)
{
    switch (transfer) {
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ: return 16;
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_HLG: return 18;
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_EXT_LINEAR: return 8;
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_BT1886: return 1;
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_GAMMA22: return 4;
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_SRGB:
    case WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_EXT_SRGB: return 13;
    default: return 0;
    }
}

/** Verifies compatible encoding primaries without confusing them with target primaries. */
static uint32_t preferred_primaries(OutputFeedback *watch)
{
    uint32_t named = watch->primaries;
    if (watch->has_coordinates) {
        uint32_t matching = image_hdr_matches_bt2020(watch->coordinates) ?
            WP_COLOR_MANAGER_V1_PRIMARIES_BT2020 : image_hdr_matches_p3(watch->coordinates) ?
            WP_COLOR_MANAGER_V1_PRIMARIES_DISPLAY_P3 : 0;
        if (named == WP_COLOR_MANAGER_V1_PRIMARIES_BT2020 ||
            named == WP_COLOR_MANAGER_V1_PRIMARIES_DISPLAY_P3 || !named) {
            if (named && named != matching) {
                return 0;
            }
            named = matching;
        }
    }
    return named;
}

/** Classifies a complete preference using only supported GTK color state contracts. */
static void info_done(void *data, struct wp_image_description_info_v1 *info)
{
    OutputFeedback *watch = data;
    if (watch->info != info) {
        return;
    }
    wp_image_description_info_v1_destroy(info);
    watch->info = NULL;
    OutputRegistry *registry = watch->registry;
    uint32_t primaries = preferred_primaries(watch);
    // GTK 4.18 requires a usable parametric sRGB description and perceptual intent.
    gboolean usable = registry->supports_parametric && registry->supports_perceptual &&
        supported_value(registry->transfers, WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_SRGB) &&
        (supported_value(registry->primaries, WP_COLOR_MANAGER_V1_PRIMARIES_SRGB) ||
         registry->supports_custom_primaries);
    ImageOutputDescription description = {
        .parametric = usable,
        .icc = watch->icc,
        .primaries_valid = primaries && (supported_value(registry->primaries, primaries) ||
            registry->supports_custom_primaries),
        .primaries = primaries == WP_COLOR_MANAGER_V1_PRIMARIES_BT2020 ? 9 :
            primaries == WP_COLOR_MANAGER_V1_PRIMARIES_DISPLAY_P3 ? 12 : 1,
        .transfer = transfer_cicp(watch->transfer),
        .transfer_supported = supported_value(registry->transfers, watch->transfer),
        .has_luminance = watch->has_luminance,
        .minimum_1e4 = watch->minimum_1e4,
        .maximum = watch->maximum,
        .reference = watch->reference,
        .target_maximum = watch->target_maximum,
    };
    set_preference(watch, image_presentation_classify(&description));
    wp_image_description_v1_destroy(watch->description);
    watch->description = NULL;
}

/** Closes an ICC descriptor immediately; ICC-only feedback is not an HDR assertion. */
static void info_icc(void *data, struct wp_image_description_info_v1 *info, int32_t fd,
                     uint32_t size)
{
    (void)info;
    (void)size;
    OutputFeedback *watch = data;
    watch->icc = TRUE;
    close(fd);
}

/** Retains the encoding coordinates for consistency checks after all events arrive. */
static void info_coordinates(void *data, struct wp_image_description_info_v1 *info,
    int32_t rx, int32_t ry, int32_t gx, int32_t gy, int32_t bx, int32_t by,
    int32_t wx, int32_t wy)
{
    (void)info;
    const int32_t coordinates[] = {rx, ry, gx, gy, bx, by, wx, wy};
    OutputFeedback *watch = data;
    watch->has_coordinates = TRUE;
    memcpy(watch->coordinates, coordinates, sizeof(coordinates));
}

/** Ignores target gamut coordinates, which need not match the encoding primaries. */
static void info_target_coordinates(void *data, struct wp_image_description_info_v1 *info,
    int32_t rx, int32_t ry, int32_t gx, int32_t gy, int32_t bx, int32_t by,
    int32_t wx, int32_t wy)
{
    (void)data;
    (void)info;
    (void)rx;
    (void)ry;
    (void)gx;
    (void)gy;
    (void)bx;
    (void)by;
    (void)wx;
    (void)wy;
}

/** Retains the named color primaries of the preferred surface encoding. */
static void info_primaries(void *data, struct wp_image_description_info_v1 *info, uint32_t value)
{
    (void)info;
    ((OutputFeedback *)data)->primaries = value;
}

/** Ignores transfer-power and content-light hints; neither establishes PQ support. */
static void info_scalar(void *data, struct wp_image_description_info_v1 *info, uint32_t value)
{
    (void)data;
    (void)info;
    (void)value;
}

/** Retains the named transfer characteristic of the preferred surface encoding. */
static void info_transfer(void *data, struct wp_image_description_info_v1 *info, uint32_t value)
{
    (void)info;
    ((OutputFeedback *)data)->transfer = value;
}

/** Retains declared encoding luminances, not measured monitor luminance. */
static void info_luminances(void *data, struct wp_image_description_info_v1 *info,
                            uint32_t minimum, uint32_t maximum, uint32_t reference)
{
    (void)info;
    OutputFeedback *watch = data;
    watch->has_luminance = TRUE;
    watch->minimum_1e4 = minimum;
    watch->maximum = maximum;
    watch->reference = reference;
}

/** Retains the target-volume headroom hint without treating it as a measurement. */
static void info_target_luminance(void *data, struct wp_image_description_info_v1 *info,
                                  uint32_t minimum, uint32_t maximum)
{
    (void)info;
    (void)minimum;
    ((OutputFeedback *)data)->target_maximum = maximum;
}

static const struct wp_image_description_info_v1_listener info_listener = {
    .done = info_done,
    .icc_file = info_icc,
    .primaries = info_coordinates,
    .primaries_named = info_primaries,
    .tf_power = info_scalar,
    .tf_named = info_transfer,
    .luminances = info_luminances,
    .target_primaries = info_target_coordinates,
    .target_luminance = info_target_luminance,
    .target_max_cll = info_scalar,
    .target_max_fall = info_scalar,
};

/** Falls back when the compositor cannot describe the preferred surface encoding. */
static void description_failed(void *data, struct wp_image_description_v1 *description,
                               uint32_t cause, const char *message)
{
    (void)cause;
    (void)message;
    OutputFeedback *watch = data;
    if (watch->description == description) {
        clear_description(watch);
        set_preference(watch, 0);
    }
}

/** Requests read-only information once the preferred image description is ready. */
static void description_ready(void *data, struct wp_image_description_v1 *description,
                              uint32_t identity)
{
    (void)identity;
    OutputFeedback *watch = data;
    if (watch->description == description) {
        watch->info = wp_image_description_v1_get_information(description);
        if (watch->info) {
            wp_image_description_info_v1_add_listener(watch->info, &info_listener, watch);
        } else {
            clear_description(watch);
        }
    }
}

static const struct wp_image_description_v1_listener description_listener = {
    .failed = description_failed,
    .ready = description_ready,
};

/** Replaces an obsolete preference without blocking or committing a GTK-owned surface. */
static void request_preferred(OutputFeedback *watch)
{
    set_preference(watch, 0);
    clear_description(watch);
    if (watch->feedback) {
        watch->description = wp_color_management_surface_feedback_v1_get_preferred_parametric(watch->feedback);
        if (watch->description) {
            wp_image_description_v1_add_listener(watch->description, &description_listener, watch);
        }
    }
}

/** Requeries the preference after a compositor color-mode or output transition. */
static void preferred_changed(void *data, struct wp_color_management_surface_feedback_v1 *feedback,
                              uint32_t identity)
{
    (void)feedback;
    (void)identity;
    request_preferred(data);
}

static const struct wp_color_management_surface_feedback_v1_listener feedback_listener = {
    .preferred_changed = preferred_changed,
};

/** Records the perceptual intent required by GTK color management. */
static void supported_intent(void *data, struct wp_color_manager_v1 *manager, uint32_t value)
{
    (void)manager;
    if (value == WP_COLOR_MANAGER_V1_RENDER_INTENT_PERCEPTUAL) {
        ((OutputRegistry *)data)->supports_perceptual = TRUE;
    }
}

/** Records support for structured parametric color descriptions. */
static void supported_feature(void *data, struct wp_color_manager_v1 *manager, uint32_t value)
{
    (void)manager;
    if (value == WP_COLOR_MANAGER_V1_FEATURE_PARAMETRIC) {
        ((OutputRegistry *)data)->supports_parametric = TRUE;
    } else if (value == WP_COLOR_MANAGER_V1_FEATURE_SET_PRIMARIES) {
        ((OutputRegistry *)data)->supports_custom_primaries = TRUE;
    }
}

/** Records the supported named transfer characteristics. */
static void supported_transfer(void *data, struct wp_color_manager_v1 *manager, uint32_t value)
{
    (void)manager;
    if (value > 0 && value < 32) {
        ((OutputRegistry *)data)->transfers |= UINT32_C(1) << value;
    }
}

/** Records supported named primaries. */
static void supported_primaries(void *data, struct wp_color_manager_v1 *manager, uint32_t value)
{
    (void)manager;
    if (value > 0 && value < 32) {
        ((OutputRegistry *)data)->primaries |= UINT32_C(1) << value;
    }
}

/** Subscribes to surface feedback once the shared manager is ready. */
static void subscribe(OutputFeedback *watch)
{
    GtkNative *native = gtk_widget_get_native(watch->widget);
    GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
    if (!watch->feedback && watch->registry->ready && !watch->registry->closed &&
        gtk_widget_get_mapped(watch->widget) && surface && !gdk_surface_is_destroyed(surface) &&
        GDK_IS_WAYLAND_SURFACE(surface) &&
        gdk_wayland_surface_get_wl_surface(surface) == watch->surface) {
        watch->feedback = wp_color_manager_v1_get_surface_feedback(watch->registry->manager,
                                                                    watch->surface);
        if (watch->feedback) {
            wp_color_management_surface_feedback_v1_add_listener(watch->feedback,
                                                                  &feedback_listener, watch);
            request_preferred(watch);
        }
    }
}

/** Completes feature enumeration and starts the waiting surface subscriptions. */
static void manager_done(void *data, struct wp_color_manager_v1 *manager)
{
    (void)manager;
    OutputRegistry *registry = data;
    registry->ready = TRUE;
    for (GList *item = registry->watches; item; item = item->next) {
        subscribe(item->data);
    }
}

static const struct wp_color_manager_v1_listener manager_listener = {
    .supported_intent = supported_intent,
    .supported_feature = supported_feature,
    .supported_tf_named = supported_transfer,
    .supported_primaries_named = supported_primaries,
    .done = manager_done,
};

/** Binds version 1 only, which is sufficient for read-only preferred feedback. */
static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version)
{
    OutputRegistry *state = data;
    if (!state->manager && version >= 1 && !strcmp(interface, "wp_color_manager_v1")) {
        state->manager_name = name;
        state->manager = wl_registry_bind(registry, name, &wp_color_manager_v1_interface, 1);
        if (state->manager) {
            wp_color_manager_v1_add_listener(state->manager, &manager_listener, state);
        }
    }
}

/** Releases a surface subscription without touching the GTK-owned wl_surface. */
static void release_subscription(OutputFeedback *watch)
{
    if (watch->registry->closed) {
        // A disconnected Wayland display has already invalidated its proxies.
        watch->description = NULL;
        watch->info = NULL;
    } else {
        clear_description(watch);
        if (watch->feedback) {
            wp_color_management_surface_feedback_v1_destroy(watch->feedback);
        }
    }
    watch->feedback = NULL;
}

/** Invalidates all surface preferences when the shared manager disappears. */
static void release_manager(OutputRegistry *registry)
{
    for (GList *item = registry->watches; item; item = item->next) {
        OutputFeedback *watch = item->data;
        release_subscription(watch);
        set_preference(watch, 0);
    }
    if (registry->manager && !registry->closed) {
        wp_color_manager_v1_destroy(registry->manager);
    }
    registry->manager = NULL;
    registry->ready = FALSE;
    registry->transfers = registry->primaries = 0;
    registry->supports_parametric = registry->supports_perceptual =
        registry->supports_custom_primaries = FALSE;
    registry->manager_name = 0;
}

/** Invalidates feedback when its global is removed. */
static void registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    (void)registry;
    OutputRegistry *state = data;
    if (state->manager && state->manager_name == name) {
        release_manager(state);
    }
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_remove,
};

/** Drops proxy references when the display connection closes. */
static void display_closed(GdkDisplay *display, gboolean is_error, gpointer data)
{
    (void)display;
    (void)is_error;
    OutputRegistry *registry = data;
    registry->closed = TRUE;
    release_manager(registry);
    registry->registry = NULL;
}

/** Releases the display-owned registry association after the last widget is gone. */
static void registry_free(gpointer data)
{
    OutputRegistry *registry = data;
    // GDK owns the connection and destroys remaining proxies on disconnect.
    // Registry resources are intentionally retained for the connection lifetime.
    g_list_free(registry->watches);
    g_free(registry);
}

/** Reuses a single registry per connection, avoiding registry resources on every remap. */
static OutputRegistry *get_registry(GdkDisplay *display, struct wl_display *connection)
{
    GQuark key = g_quark_from_static_string("imagekit-output-registry");
    OutputRegistry *registry = g_object_get_qdata(G_OBJECT(display), key);
    if (registry) {
        return registry->closed ? NULL : registry;
    }
    if (gdk_display_is_closed(display)) {
        return NULL;
    }
    registry = g_new0(OutputRegistry, 1);
    registry->registry = wl_display_get_registry(connection);
    if (!registry->registry) {
        g_free(registry);
        return NULL;
    }
    g_object_set_qdata_full(G_OBJECT(display), key, registry, registry_free);
    g_signal_connect(display, "closed", G_CALLBACK(display_closed), registry);
    wl_registry_add_listener(registry->registry, &registry_listener, registry);
    return registry;
}

/** Disposes the surface subscription and its pending main-context notification. */
static void feedback_free(gpointer data)
{
    OutputFeedback *watch = data;
    if (watch->notify_idle) {
        g_source_remove(watch->notify_idle);
    }
    release_subscription(watch);
    watch->registry->watches = g_list_remove(watch->registry->watches, watch);
    g_object_unref(watch->display);
    g_free(watch);
}

/** Checks a GTK flag as a complete token, not as a substring or a hardware claim. */
static gboolean has_flag(const char *variable, const char *flag)
{
    const char *value = g_getenv(variable);
    if (!value) {
        return FALSE;
    }
    g_auto(GStrv) flags = g_strsplit_set(value, ",:; \t", -1);
    return g_strv_contains((const char *const *)flags, flag);
}

/** Starts asynchronous discovery on the GDK Wayland connection's default queue. */
void image_output_feedback_start(GtkWidget *widget)
{
    image_output_feedback_stop(widget);
    GtkNative *native = gtk_widget_get_native(widget);
    GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
    // GTK 4.18 made color management opt-in. Require explicit activation for
    // the supported negotiation path; do not mutate the host environment.
    if (gtk_check_version(4, 18, 0) || !has_flag("GDK_DEBUG", "color-mgmt") ||
        has_flag("GDK_DISABLE", "color-mgmt") || !surface || !gtk_widget_get_mapped(widget) ||
        !GDK_IS_WAYLAND_SURFACE(surface) || gdk_surface_is_destroyed(surface)) {
        return;
    }
    GdkDisplay *display = gdk_surface_get_display(surface);
    if (!GDK_IS_WAYLAND_DISPLAY(display) || gdk_display_is_closed(display)) {
        return;
    }
    struct wl_display *connection = gdk_wayland_display_get_wl_display(display);
    struct wl_surface *wl_surface = gdk_wayland_surface_get_wl_surface(surface);
    if (!connection || !wl_surface) {
        return;
    }
    OutputRegistry *registry = get_registry(display, connection);
    if (!registry) {
        return;
    }
    OutputFeedback *watch = g_new0(OutputFeedback, 1);
    watch->widget = widget;
    watch->display = g_object_ref(display);
    watch->surface = wl_surface;
    watch->registry = registry;
    registry->watches = g_list_prepend(registry->watches, watch);
    g_object_set_qdata_full(G_OBJECT(widget), feedback_key(), watch, feedback_free);
    subscribe(watch);
    // GDK owns dispatch and flushing. No roundtrip, wl_surface commit or color
    // management surface creation is performed by ImageKit.
}

/** Stops the observer before the GTK-owned surface can be unmapped or destroyed. */
void image_output_feedback_stop(GtkWidget *widget)
{
    g_object_set_qdata_full(G_OBJECT(widget), feedback_key(), NULL, NULL);
}

/** Invalidates potentially stale monitor feedback before requesting a new description. */
void image_output_feedback_refresh(GtkWidget *widget)
{
    OutputFeedback *watch = g_object_get_qdata(G_OBJECT(widget), feedback_key());
    if (watch && watch->feedback && !watch->registry->closed) {
        GtkNative *native = gtk_widget_get_native(widget);
        GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
        if (surface && !gdk_surface_is_destroyed(surface) && GDK_IS_WAYLAND_SURFACE(surface) &&
            gdk_wayland_surface_get_wl_surface(surface) == watch->surface) {
            request_preferred(watch);
        } else {
            image_output_feedback_start(widget);
        }
    }
}

/** Returns the currently completed compositor preference, never a physical HDR claim. */
int image_output_feedback_get(GtkWidget *widget)
{
    OutputFeedback *watch = g_object_get_qdata(G_OBJECT(widget), feedback_key());
    if (!watch || watch->registry->closed) {
        return 0;
    }
    GtkNative *native = gtk_widget_get_native(widget);
    GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
    return surface && !gdk_surface_is_destroyed(surface) && GDK_IS_WAYLAND_SURFACE(surface) &&
        gdk_wayland_surface_get_wl_surface(surface) == watch->surface ? watch->preference : 0;
}
