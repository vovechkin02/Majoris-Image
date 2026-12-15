#include "texture-color.h"
#include "tone-map.h"

#ifdef GDK_WINDOWING_WAYLAND
#include <gdk/wayland/gdkwayland.h>
#include <unistd.h>
#include <wayland-client.h>
#include "image-color-protocol.h"

/** Read-only compositor feedback for one mapped widget's native surface. */
typedef struct OutputFeedback {
    /** Widget owning this feedback; destroyed before its surface is released. */
    GtkWidget *widget;
    /** Registry listening on GTK's existing Wayland connection. */
    struct wl_registry *registry;
    /** Registry name of the currently bound color manager. */
    uint32_t manager_name;
    /** True if the manager can return a parametric preferred description. */
    gboolean parametric;
    /** Native surface, borrowed from GDK. */
    struct wl_surface *surface;
    /** Bound color manager, used only to obtain read-only feedback. */
    struct wp_color_manager_v1 *manager;
    /** Preferred-description change subscription. */
    struct wp_color_management_surface_feedback_v1 *feedback;
    /** Current asynchronous description request. */
    struct wp_image_description_v1 *description;
    /** Current asynchronous information request. */
    struct wp_image_description_info_v1 *information;
    /** Explicit named transfer supplied by the compositor. */
    uint32_t transfer;
    /** Preferred encoding reference luminance in cd/m². */
    uint32_t reference;
    /** Target peak luminance when separately supplied. */
    uint32_t target_peak;
    /** Whether an ICC-only description was supplied. */
    gboolean icc;
    /** True only after receiving a qualified HDR description. */
    gboolean hdr;
} OutputFeedback;

/** Updates presentation only when the compositor's reported state changes. */
static void
set_hdr(OutputFeedback *state, gboolean hdr)
{
    if (state->hdr != hdr) {
        state->hdr = hdr;
        gtk_widget_queue_draw(state->widget);
    }
}

/** Releases pending requests; late events for destroyed proxies are discarded by Wayland. */
static void
clear_description(OutputFeedback *state)
{
    if (state->information) {
        wp_image_description_info_v1_destroy(state->information);
        state->information = NULL;
    }
    if (state->description) {
        wp_image_description_v1_destroy(state->description);
        state->description = NULL;
    }
}

/** Completes a preferred-description query; unknown, ICC-only and SDR states use fallback. */
static void
info_done(void *data, struct wp_image_description_info_v1 *info)
{
    OutputFeedback *state = data;
    state->information = NULL;
    wp_image_description_info_v1_destroy(info);
    uint32_t reference = state->reference;
    // Encoding peak (PQ may imply 10000 nits) is not destination headroom.
    uint32_t peak = state->target_peak;
    // Extended-linear is HDR-capable only with explicit positive target headroom.
    gboolean extended_range = state->transfer == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_ST2084_PQ ||
        state->transfer == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_HLG ||
        state->transfer == WP_COLOR_MANAGER_V1_TRANSFER_FUNCTION_EXT_LINEAR;
    set_hdr(state, image_output_has_hdr(extended_range, state->icc, reference, peak));
    clear_description(state);
}

/** An ICC-only destination cannot establish HDR on the supported GTK baseline. */
static void
info_icc(void *data, struct wp_image_description_info_v1 *info, int32_t fd,
         uint32_t size)
{
    (void)info;
    (void)size;
    ((OutputFeedback *)data)->icc = TRUE;
    close(fd);
}

/** Chromaticities are handled by GTK; only the preferred dynamic range is needed here. */
static void
info_primaries(void *data, struct wp_image_description_info_v1 *info,
               int32_t rx, int32_t ry, int32_t gx, int32_t gy, int32_t bx,
               int32_t by, int32_t wx, int32_t wy)
{
    (void)data; (void)info; (void)rx; (void)ry; (void)gx; (void)gy;
    (void)bx; (void)by; (void)wx; (void)wy;
}

/** Ignores fields that do not establish output dynamic range. */
static void
info_unused(void *data, struct wp_image_description_info_v1 *info, uint32_t value)
{
    (void)data; (void)info; (void)value;
}

/** Records the preferred named transfer. */
static void
info_transfer(void *data, struct wp_image_description_info_v1 *info, uint32_t value)
{
    (void)info;
    ((OutputFeedback *)data)->transfer = value;
}

/** Records the compositor's encoding luminance range. */
static void
info_luminances(void *data, struct wp_image_description_info_v1 *info,
                uint32_t minimum, uint32_t maximum, uint32_t reference)
{
    (void)info; (void)minimum; (void)maximum;
    ((OutputFeedback *)data)->reference = reference;
}

/** Records the preferred target peak when provided. */
static void
info_target(void *data, struct wp_image_description_info_v1 *info,
            uint32_t minimum, uint32_t maximum)
{
    (void)info; (void)minimum;
    ((OutputFeedback *)data)->target_peak = maximum;
}

/** Version-one information callbacks; higher protocol versions are not bound. */
static const struct wp_image_description_info_v1_listener info_listener = {
    .done = info_done, .icc_file = info_icc, .primaries = info_primaries,
    .primaries_named = info_unused, .tf_power = info_unused, .tf_named = info_transfer,
    .luminances = info_luminances, .target_primaries = info_primaries,
    .target_luminance = info_target, .target_max_cll = info_unused,
    .target_max_fall = info_unused,
};

/** A failed description never authorizes native HDR presentation. */
static void
description_failed(void *data, struct wp_image_description_v1 *description,
                   uint32_t cause, const char *message)
{
    (void)description; (void)cause; (void)message;
    OutputFeedback *state = data;
    set_hdr(state, FALSE);
    clear_description(state);
}

/** Requests information only after the preferred description is ready. */
static void
description_ready(void *data, struct wp_image_description_v1 *description, uint32_t identity)
{
    (void)identity;
    OutputFeedback *state = data;
    state->information = wp_image_description_v1_get_information(description);
    if (state->information) {
        wp_image_description_info_v1_add_listener(state->information, &info_listener, state);
    }
}

/** Version-one description lifecycle. */
static const struct wp_image_description_v1_listener description_listener = {
    .failed = description_failed, .ready = description_ready,
};

/** Requests fresh feedback without blocking GTK or modifying its surface color description. */
static void
request_preferred(OutputFeedback *state)
{
    set_hdr(state, FALSE);
    clear_description(state);
    state->transfer = state->reference = state->target_peak = 0;
    state->icc = FALSE;
    state->description = state->parametric ?
        wp_color_management_surface_feedback_v1_get_preferred_parametric(state->feedback) :
        wp_color_management_surface_feedback_v1_get_preferred(state->feedback);
    if (state->description) {
        wp_image_description_v1_add_listener(state->description, &description_listener, state);
    }
}

/** Refreshes on compositor notifications, including monitor changes. */
static void
preferred_changed(void *data, struct wp_color_management_surface_feedback_v1 *feedback,
                  uint32_t identity)
{
    (void)feedback; (void)identity;
    request_preferred(data);
}

/** Version-one preferred-description notification. */
static const struct wp_color_management_surface_feedback_v1_listener feedback_listener = {
    .preferred_changed = preferred_changed,
};

/** Capability enumeration is not used as proof of a surface's HDR state. */
static void
manager_unused(void *data, struct wp_color_manager_v1 *manager, uint32_t value)
{
    (void)data; (void)manager; (void)value;
}

/** Requests parametric feedback only when the compositor explicitly supports it. */
static void
manager_feature(void *data, struct wp_color_manager_v1 *manager, uint32_t value)
{
    (void)manager;
    if (value == WP_COLOR_MANAGER_V1_FEATURE_PARAMETRIC) {
        ((OutputFeedback *)data)->parametric = TRUE;
    }
}

/** Starts surface-specific feedback once manager capability enumeration is complete. */
static void
manager_done(void *data, struct wp_color_manager_v1 *manager)
{
    OutputFeedback *state = data;
    state->feedback = wp_color_manager_v1_get_surface_feedback(manager, state->surface);
    if (state->feedback) {
        wp_color_management_surface_feedback_v1_add_listener(state->feedback, &feedback_listener, state);
        request_preferred(state);
    }
}

/** Manager callbacks; no surface-setting requests are issued. */
static const struct wp_color_manager_v1_listener manager_listener = {
    .supported_intent = manager_unused, .supported_feature = manager_feature,
    .supported_tf_named = manager_unused, .supported_primaries_named = manager_unused,
    .done = manager_done,
};

/** Binds only the standardized read-only color-feedback protocol, at version one. */
static void
registry_global(void *data, struct wl_registry *registry, uint32_t name,
                const char *interface, uint32_t version)
{
    OutputFeedback *state = data;
    if (!state->manager && version >= 1 && !g_strcmp0(interface, "wp_color_manager_v1")) {
        state->manager = wl_registry_bind(registry, name, &wp_color_manager_v1_interface, 1);
        if (state->manager) {
            state->manager_name = name;
            wp_color_manager_v1_add_listener(state->manager, &manager_listener, state);
        }
    }
}

/** Invalidates stale feedback if the compositor removes the color manager. */
static void
registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
    (void)registry;
    OutputFeedback *state = data;
    if (state->manager && name == state->manager_name) {
        set_hdr(state, FALSE);
        clear_description(state);
        if (state->feedback) {
            wp_color_management_surface_feedback_v1_destroy(state->feedback);
            state->feedback = NULL;
        }
        wp_color_manager_v1_destroy(state->manager);
        state->manager = NULL;
        state->manager_name = 0;
        state->parametric = FALSE;
    }
}

/** Registry callbacks use GTK's existing event dispatch, never a nested round trip. */
static const struct wl_registry_listener registry_listener = {
    .global = registry_global, .global_remove = registry_remove,
};

/** Destroys only this widget's private proxies, never the GTK connection or surface. */
static void
feedback_free(gpointer data)
{
    OutputFeedback *state = data;
    clear_description(state);
    if (state->feedback) {
        wp_color_management_surface_feedback_v1_destroy(state->feedback);
    }
    if (state->manager) {
        wp_color_manager_v1_destroy(state->manager);
    }
    if (state->registry) {
        wl_registry_destroy(state->registry);
    }
    g_free(state);
}
#endif

/** Subscribes to compositor feedback while mapped, or releases it before unmapping. */
void
image_view_track_output(GtkWidget *widget, gboolean mapped)
{
#ifdef GDK_WINDOWING_WAYLAND
    g_object_set_data(G_OBJECT(widget), "image-output-feedback", NULL);
    if (!mapped) {
        return;
    }
    GdkDisplay *display = gtk_widget_get_display(widget);
    GtkNative *native = gtk_widget_get_native(widget);
    GdkSurface *surface = native ? gtk_native_get_surface(native) : NULL;
    if (!surface || !GDK_IS_WAYLAND_DISPLAY(display) || !GDK_IS_WAYLAND_SURFACE(surface) ||
        !gdk_wayland_display_query_registry(display, "wp_color_manager_v1")) {
        return;
    }
    const char *disabled = g_getenv("GDK_DISABLE");
    if (disabled && (g_strrstr(disabled, "color-mgmt") || g_strrstr(disabled, "all"))) {
        return;
    }
    OutputFeedback *state = g_new0(OutputFeedback, 1);
    state->widget = widget;
    state->surface = gdk_wayland_surface_get_wl_surface(surface);
    if (!state->surface) {
        g_free(state);
        return;
    }
    state->registry = wl_display_get_registry(gdk_wayland_display_get_wl_display(display));
    if (!state->registry) {
        g_free(state);
        return;
    }
    g_object_set_data_full(G_OBJECT(widget), "image-output-feedback", state, feedback_free);
    wl_registry_add_listener(state->registry, &registry_listener, state);
#else
    (void)widget; (void)mapped;
#endif
}

/** Unknown or explicitly SDR preferred descriptions select the cached SDR rendition. */
gboolean
image_view_prefers_hdr(GtkWidget *widget)
{
#ifdef GDK_WINDOWING_WAYLAND
    OutputFeedback *state = g_object_get_data(G_OBJECT(widget), "image-output-feedback");
    return state && state->hdr;
#else
    (void)widget;
    return FALSE;
#endif
}
