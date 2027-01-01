using GLib;
using Majoris.Image;

/** Produces a wide, asymmetric four-color image with stable pixel interiors. */
private Bytes quadrant_image () {
    var builder = new StringBuilder ("P3\n80 40\n255\n");
    for (int y = 0; y < 40; y++) {
        for (int x = 0; x < 80; x++) {
            if (y < 20) {
                builder.append (x < 40 ? "255 0 0 " : "0 255 0 ");
            } else {
                builder.append (x < 40 ? "0 0 255 " : "255 255 0 ");
            }
        }
    }
    return new Bytes (builder.str.data);
}

/** Waits on the frame clock for mapped or changed geometry with a bounded watchdog. */
private void wait_for_geometry (ImageView view, int previous_width = -1) {
    if (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0 &&
        view.get_width () != previous_width) {
        return;
    }
    var context = MainContext.ref_thread_default ();
    var loop = new MainLoop (context);
    var watchdog = new TimeoutSource (5000);
    watchdog.set_callback (() => {
        loop.quit ();
        return Source.REMOVE;
    });
    uint tick = view.add_tick_callback ((widget, clock) => {
        if (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0 &&
            view.get_width () != previous_width) {
            loop.quit ();
        }
        return Source.CONTINUE;
    });
    watchdog.attach (context);
    loop.run ();
    watchdog.destroy ();
    view.remove_tick_callback (tick);
    assert (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0 &&
            view.get_width () != previous_width);
}

/** Waits for real initial allocation instead of assuming the requested window size. */
private void wait_for_mapping (ImageView view) {
    wait_for_geometry (view);
}

/** Waits for a changed child allocation instead of assuming a window manager size. */
private void wait_for_resize (ImageView view, int previous_width) {
    wait_for_geometry (view, previous_width);
}

/** Waits until the visible frame changes or a watchdog expires. */
private void wait_for_frame_change (ImageView view, int previous_index, int64 deadline) {
    if (view.info == null || view.info.image_index != previous_index) {
        return;
    }
    var context = MainContext.ref_thread_default ();
    var loop = new MainLoop (context);
    var watchdog = new TimeoutSource (0);
    watchdog.set_ready_time (deadline);
    watchdog.set_callback (() => {
        loop.quit ();
        return Source.REMOVE;
    });
    ulong handler = view.notify["info"].connect (() => {
        if (view.info == null || view.info.image_index != previous_index) {
            loop.quit ();
        }
    });
    watchdog.attach (context);
    loop.run ();
    watchdog.destroy ();
    view.disconnect (handler);
}

/** Waits for the actual playback stop notification or the original deadline. */
private void wait_for_playback_stop (ImageView view, int64 deadline) {
    if (!view.playing) {
        return;
    }
    var context = MainContext.ref_thread_default ();
    var loop = new MainLoop (context);
    var watchdog = new TimeoutSource (0);
    watchdog.set_ready_time (deadline);
    watchdog.set_callback (() => {
        loop.quit ();
        return Source.REMOVE;
    });
    ulong handler = view.notify["playing"].connect (() => {
        if (!view.playing) {
            loop.quit ();
        }
    });
    watchdog.attach (context);
    loop.run ();
    watchdog.destroy ();
    view.disconnect (handler);
}

/** Tests the actual snapshot render node rather than a separately calculated pixel buffer. */
private void verify_pixel (Gtk.Window window, ImageView view, int x, int y,
                           int red, int green, int blue, int alpha = 255) {
    var snapshot = new Gtk.Snapshot ();
    view.snapshot (snapshot);
    var node = snapshot.to_node ();
    assert (node != null);
    var renderer = window.get_renderer ();
    assert (renderer != null);
    Graphene.Rect viewport = Graphene.Rect ();
    viewport.init (0, 0, view.get_width (), view.get_height ());
    var rendered = renderer.render_texture (node, viewport);
    assert (rendered.get_width () == view.get_width () &&
            rendered.get_height () == view.get_height ());
    var downloader = new Gdk.TextureDownloader (rendered);
    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t stride;
    var pixels = downloader.download_bytes (out stride);
    unowned uint8[]? data = pixels.get_data ();
    assert (data != null && x >= 0 && y >= 0 && x < view.get_width () &&
            y < view.get_height ());
    int offset = (int) ((size_t) y * stride + (size_t) x * 4);
    assert (offset + 3 < pixels.get_size ());
    assert (Math.fabs (data[offset + 3] - alpha) <= 4);
    if (alpha != 0) {
        assert (Math.fabs (data[offset] - red) <= 12 &&
                Math.fabs (data[offset + 1] - green) <= 12 &&
                Math.fabs (data[offset + 2] - blue) <= 12);
    }
}

/** Inspects the installed event controllers and emits their actual public GTK signals. */
private void verify_controllers (Gtk.Window window, ImageView view, double fitted) {
    Gtk.EventControllerMotion? motion = null;
    Gtk.EventControllerScroll? scroll = null;
    Gtk.GestureDrag? drag = null;
    Gtk.EventControllerKey? keys = null;
    Gtk.GestureZoom? pinch = null;
    var controllers = view.observe_controllers ();
    for (uint i = 0; i < controllers.get_n_items (); i++) {
        var controller = controllers.get_item (i);
        if (controller is Gtk.EventControllerMotion) {
            motion = (Gtk.EventControllerMotion) controller;
        } else if (controller is Gtk.EventControllerScroll) {
            scroll = (Gtk.EventControllerScroll) controller;
        } else if (controller is Gtk.GestureDrag) {
            drag = (Gtk.GestureDrag) controller;
        } else if (controller is Gtk.EventControllerKey) {
            keys = (Gtk.EventControllerKey) controller;
        } else if (controller is Gtk.GestureZoom) {
            pinch = (Gtk.GestureZoom) controller;
        }
    }
    assert (motion != null && scroll != null && drag != null && keys != null && pinch != null);
    assert (view.get_focusable ());
    assert (keys.key_pressed (Gdk.Key.@1, 0, (Gdk.ModifierType) 0));
    assert (!view.fit_mode && view.zoom == 1);
    assert (!keys.key_pressed (Gdk.Key.@0, 0, Gdk.ModifierType.CONTROL_MASK));
    assert (keys.key_pressed (Gdk.Key.@0, 0, (Gdk.ModifierType) 0));
    assert (view.fit_mode && Math.fabs (view.zoom - fitted) < 0.00001);
    assert (!keys.key_pressed (Gdk.Key.Left, 0, (Gdk.ModifierType) 0));

    view.zoom_to (fitted * 2);
    int width = view.get_width ();
    int height = view.get_height ();
    motion.motion (width / 4.0, height / 4.0);
    // The center boundary moves toward the right when zooming around the left quarter.
    int probe_x = (int) (width * 0.525);
    int probe_y = height / 4;
    verify_pixel (window, view, probe_x, probe_y, 0, 255, 0);
    assert (scroll.scroll (0, -1));
    assert (Math.fabs (view.zoom - fitted * 2.4) < 0.00001);
    verify_pixel (window, view, probe_x, probe_y, 255, 0, 0);
    // Smooth input has pixel units: 40 pixels equal one detent, not 40 detents.
    view.fit_to_view ();
    view.zoom_to (fitted * 2);
    assert (view.scroll_for_test (-1, Gdk.ScrollUnit.SURFACE));
    assert (Math.fabs (view.zoom - fitted * 2 * Math.pow (1.2, 1.0 / 40)) < 0.00001);
    assert (view.scroll_for_test (1, Gdk.ScrollUnit.SURFACE));
    assert (Math.fabs (view.zoom - fitted * 2) < 0.00001);
    assert (view.scroll_for_test (-40, Gdk.ScrollUnit.SURFACE));
    assert (Math.fabs (view.zoom - fitted * 2.4) < 0.00001);
    verify_pixel (window, view, probe_x, probe_y, 255, 0, 0);
    motion.leave ();

    // Exercise the actual pinch path after GTK resolves its scale and center.
    view.fit_to_view ();
    view.zoom_to (fitted * 2);
    view.begin_pinch_for_test ();
    view.pinch_for_test (1.2, width / 4.0, height / 4.0);
    assert (Math.fabs (view.zoom - fitted * 2.4) < 0.00001);
    verify_pixel (window, view, probe_x, probe_y, 255, 0, 0);
    view.pinch_for_test (1.5, width / 4.0, height / 4.0);
    assert (Math.fabs (view.zoom - fitted * 3) < 0.00001);
    view.pinch_for_test (1.2, width / 4.0, height / 4.0);
    assert (Math.fabs (view.zoom - fitted * 2.4) < 0.00001);
    view.begin_pinch_for_test ();
    view.pinch_for_test (1.0, width / 4.0, height / 4.0);
    assert (Math.fabs (view.zoom - fitted * 2.4) < 0.00001);

    // A cumulative drag must stop at the pan clamp and reverse without a dead zone.
    drag.drag_begin (width / 2.0, height / 2.0);
    drag.drag_update (1000000, 1000000);
    verify_pixel (window, view, width / 8, height / 8, 255, 0, 0);
    drag.drag_update (-1000000, -1000000);
    verify_pixel (window, view, width * 7 / 8, height * 7 / 8, 255, 255, 0);
    drag.drag_end (-1000000, -1000000);
    assert (keys.key_pressed (Gdk.Key.r, 0, (Gdk.ModifierType) 0));
    assert (view.rotation == 90);
    assert (keys.key_pressed (Gdk.Key.R, 0, Gdk.ModifierType.SHIFT_MASK));
    assert (view.rotation == 0);
    view.fit_to_view ();
}

/** Checks fit, manual magnification, clip, natural size and view-only rotation. */
private async void verify_raster_view (Gtk.Window window, Gtk.Widget sidebar,
                                       ImageView view) throws Error {
    yield view.load_bytes_async (quadrant_image ());
    wait_for_mapping (view);
    assert (view.info != null && view.info.width == 80 && view.info.height == 40);
    var original = view.source_texture_for_test ();
    var metadata = view.info;
    int width = view.get_width ();
    int height = view.get_height ();
    double fitted = Math.fmin (width / 80.0, height / 40.0);
    assert (view.fit_mode && Math.fabs (view.zoom - fitted) < 0.00001);
    verify_pixel (window, view, (int) (width / 2.0 - 20 * fitted),
                  (int) (height / 2.0 - 10 * fitted), 255, 0, 0);
    view.zoom_to (0);
    assert (view.fit_mode && Math.fabs (view.zoom - fitted) < 0.00001);
    view.zoom_to (1e-100);
    assert (!view.fit_mode && view.zoom == Math.fmin (1.0 / 64, fitted));
    view.zoom_to (view.zoom / 2);
    assert (view.zoom == Math.fmin (1.0 / 64, fitted));
    view.zoom_to (double.MAX);
    assert (!view.fit_mode && view.zoom == Math.fmax (64, fitted * 4));
    view.zoom_to (1);
    var snapshot = new Gtk.Snapshot ();
    view.snapshot (snapshot);
    var node = snapshot.to_node ();
    assert (node != null);
    var bounds = node.get_bounds ();
    assert (Math.fabs (bounds.size.width - 80) < 0.01 &&
            Math.fabs (bounds.size.height - 40) < 0.01);
    assert (Math.fabs (bounds.origin.x - (width - 80) / 2.0) < 0.01);
    verify_pixel (window, view, 0, 0, 0, 0, 0, 0);
    view.zoom_to (double.NAN);
    view.zoom_to (double.INFINITY);
    view.zoom_to (-double.INFINITY);
    assert (!view.fit_mode && view.zoom == 1);
    view.pan_by (double.NAN, 10000);
    view.pan_by (10000, double.INFINITY);
    view.pan_by (10000, 10000); // Smaller axes must remain centered.
    var centered = new Gtk.Snapshot ();
    view.snapshot (centered);
    var centered_node = centered.to_node ();
    assert (centered_node != null);
    assert (Math.fabs (centered_node.get_bounds ().origin.x - bounds.origin.x) < 0.01);
    view.fit_to_view ();
    view.rotate (1);
    assert (view.rotation == 90 && view.info == metadata);
    double rotated_fit = Math.fmin (width / 40.0, height / 80.0);
    verify_pixel (window, view, (int) (width / 2.0 - 10 * rotated_fit),
                  (int) (height / 2.0 - 20 * rotated_fit), 0, 0, 255);
    int minimum, natural, minimum_baseline, natural_baseline;
    view.measure (Gtk.Orientation.HORIZONTAL, -1, out minimum, out natural,
                  out minimum_baseline, out natural_baseline);
    assert (minimum == 0 && natural == 40);
    view.rotate (-1);
    assert (view.rotation == 0 && view.source_texture_for_test () == original);
    verify_controllers (window, view, fitted);
    view.zoom_to (fitted * 4);
    verify_pixel (window, view, width * 3 / 4, height * 3 / 4, 255, 255, 0);
    view.pan_by (double.NAN, -1000000);
    view.pan_by (1000000, double.INFINITY);
    assert (!view.scroll_for_test (double.NAN, Gdk.ScrollUnit.SURFACE));
    assert (!view.scroll_for_test (double.INFINITY, Gdk.ScrollUnit.WHEEL));
    view.begin_pinch_for_test ();
    view.pinch_for_test (double.NAN, width / 2.0, height / 2.0);
    assert (view.zoom == fitted * 4);
    verify_pixel (window, view, width * 3 / 4, height * 3 / 4, 255, 255, 0);
    view.fit_to_view ();

    // Deliberate child allocation change, independent of window decorations or exact size.
    sidebar.visible = true;
    wait_for_resize (view, width);
    assert (view.fit_mode && Math.fabs (view.zoom - Math.fmin (
        view.get_width () / 80.0, view.get_height () / 40.0)) < 0.00001);
    view.zoom_to (2);
    width = view.get_width ();
    sidebar.visible = false;
    wait_for_resize (view, width);
    assert (!view.fit_mode && view.zoom == 2 && view.source_texture_for_test () == original);
    view.clear ();
    assert (view.info == null && view.load_state == LoadState.EMPTY &&
            view.fit_mode && view.rotation == 0 && view.zoom == 1);
}

/** Asserts the child-requested size through the host's GTK layout manager. */
private void assert_host_natural_size (Gtk.Box host, int width, int height) {
    var layout = host.get_layout_manager ();
    assert (layout != null);
    int minimum, natural, minimum_baseline, natural_baseline;
    layout.measure (host, Gtk.Orientation.HORIZONTAL, -1, out minimum, out natural,
                    out minimum_baseline, out natural_baseline);
    assert (minimum == 0 && natural == width);
    layout.measure (host, Gtk.Orientation.VERTICAL, -1, out minimum, out natural,
                    out minimum_baseline, out natural_baseline);
    assert (minimum == 0 && natural == height);
}

/** Checks cached host measurements across turns, clear and differently sized indexed entries. */
private async void verify_host_measurement (Gtk.Box host, ImageView view,
                                            string fixture_root) throws Error {
    yield view.load_bytes_async (quadrant_image ());
    assert_host_natural_size (host, 80, 40);
    view.rotate (1);
    assert_host_natural_size (host, 40, 80);
    view.rotate (2);
    assert_host_natural_size (host, 40, 80);
    view.clear ();
    assert_host_natural_size (host, 0, 0);

    var file = File.new_for_path (Path.build_filename (fixture_root, "images", "ico-multiple.ico"));
    yield view.load_async (file);
    assert (view.info.image_index == 0 && view.info.image_count == 2);
    assert_host_natural_size (host, 32, 32);
    yield view.select_image_async (1);
    assert (view.info.image_index == 1);
    assert_host_natural_size (host, 16, 16);
    yield view.select_image_async (0);
    assert_host_natural_size (host, 32, 32);
    view.clear ();
    assert_host_natural_size (host, 0, 0);
}

/** Checks rendered quadrant colors after reflections and clockwise rotation. */
private async void verify_flips (Gtk.Window window, ImageView view) throws Error {
    view.clear ();
    view.flip_horizontal ();
    view.flip_vertical ();
    assert (!view.flipped_horizontal && !view.flipped_vertical);
    yield view.load_bytes_async (quadrant_image ());
    var source = view.source_texture_for_test ();
    var metadata = view.info;
    view.fit_to_view ();
    double fitted = view.zoom;
    int x = (int) (view.get_width () / 2.0 - 20 * fitted);
    int y = (int) (view.get_height () / 2.0 - 10 * fitted);
    verify_pixel (window, view, x, y, 255, 0, 0);
    view.flip_horizontal ();
    verify_pixel (window, view, x, y, 0, 255, 0);
    view.flip_vertical ();
    verify_pixel (window, view, x, y, 255, 255, 0);
    view.flip_horizontal ();
    verify_pixel (window, view, x, y, 0, 0, 255);
    assert (!view.flipped_horizontal && view.flipped_vertical && view.zoom == fitted);
    view.rotate (1);
    assert (view.flipped_horizontal && !view.flipped_vertical && view.rotation == 90);
    x = (int) (view.get_width () / 2.0 - 10 * view.zoom);
    y = (int) (view.get_height () / 2.0 - 20 * view.zoom);
    verify_pixel (window, view, x, y, 255, 0, 0);
    view.flip_horizontal ();
    verify_pixel (window, view, x, y, 0, 0, 255);
    view.zoom_to (view.zoom * 2);
    view.pan_by (10, -10);
    view.flip_vertical ();
    assert (view.source_texture_for_test () == source && view.info == metadata);
    view.clear ();
    assert (!view.flipped_horizontal && !view.flipped_vertical);
}

/** Checks changing zoom bounds with a tiny image whose fit exceeds normal limits. */
private async void verify_zoom_bounds (Gtk.Widget sidebar, ImageView view) throws Error {
    var tiny = new Bytes ("P3\n4 1\n255\n255 0 0 255 0 0 255 0 0 255 0 0\n".data);
    yield view.load_bytes_async (tiny);
    int width = view.get_width ();
    int height = view.get_height ();
    double fitted = Math.fmin (width / 4.0, height);
    view.zoom_to (double.MAX);
    double original_max = Math.fmax (64, fitted * 4);
    assert (view.zoom == original_max);
    sidebar.visible = true;
    wait_for_resize (view, width);
    double resized_fit = Math.fmin (view.get_width () / 4.0, view.get_height ());
    double resized_max = Math.fmax (64, resized_fit * 4);
    assert (!view.fit_mode && view.zoom == Math.fmin (original_max, resized_max));
    double previous = view.zoom;
    view.zoom_to (previous * 1.2);
    assert (view.zoom >= previous && view.zoom <= resized_max);
    width = view.get_width ();
    sidebar.visible = false;
    wait_for_resize (view, width);
    fitted = Math.fmin (view.get_width () / 4.0, view.get_height ());
    view.zoom_to (double.MAX);
    original_max = Math.fmax (64, fitted * 4);
    view.rotate (1);
    double rotated_fit = Math.fmin (view.get_width (), view.get_height () / 4.0);
    double rotated_max = Math.fmax (64, rotated_fit * 4);
    assert (!view.fit_mode && view.rotation == 90 &&
            view.zoom == Math.fmin (original_max, rotated_max));
    previous = view.zoom;
    view.zoom_to (previous * 1.2);
    assert (view.zoom >= previous && view.zoom <= rotated_max);
    view.clear ();
}

/** Waits for actual raster replacement while retaining the original source metadata. */
private void wait_for_vector (ImageView view, int width, int height) {
    int64 deadline = get_monotonic_time () + 10 * TimeSpan.SECOND;
    while (get_monotonic_time () < deadline) {
        var texture = view.source_texture_for_test ();
        if (texture != null && texture.get_width () == width &&
            texture.get_height () == height) {
            return;
        }
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    stderr.printf ("Expected vector raster %dx%d\n", width, height);
    assert_not_reached ();
}

/** Waits until the debounced request has actually started, before cancelling it. */
private Cancellable wait_for_vector_request (ImageView view) {
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    Cancellable? request = view.running_vector_request_for_test ();
    while (request == null && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        request = view.running_vector_request_for_test ();
        Thread.usleep (1000);
    }
    assert (request != null);
    return request;
}

/** Pumps a bounded interval so cancelled worker completions can be delivered. */
private void settle_cancelled_refresh () {
    int64 deadline = get_monotonic_time () + 300 * TimeSpan.MILLISECOND;
    while (get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
}

/** Verifies a real worker-start error leaves the previous ready vector intact. */
private void verify_failed_refresh (ImageView view) {
    var original = view.source_texture_for_test ();
    var metadata = view.info;
    // A relative path exercises the real worker-start error without changing the environment.
    ImageLoader.worker_override_for_test = "invalid-worker-path";
    try {
        view.zoom_to (3);
        assert (view.vector_pending_for_test ());
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (view.vector_pending_for_test () && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (!view.vector_pending_for_test ());
        assert (view.load_state == LoadState.READY && view.info == metadata &&
                view.source_texture_for_test () == original);
    } finally {
        ImageLoader.worker_override_for_test = null;
    }
    view.zoom_to (4);
    int scale = view.get_scale_factor ();
    wait_for_vector (view, 128 * scale, 128 * scale);
    assert (view.info == metadata && view.load_state == LoadState.READY);
}

/** Verifies refresh coalescing, density, retained metadata, detach and replacement. */
private async void verify_vector_view (Gtk.Box host, ImageView view, string fixture_root)
                                       throws Error {
    var file = File.new_for_path (Path.build_filename (fixture_root, "images",
                                                       "svg-rectangles.svg"));
    yield view.load_async (file);
    stdout.printf ("Loaded SVG for vector refresh\n");
    var metadata = view.info;
    assert (metadata != null && metadata.width == 32 && metadata.height == 32);
    view.zoom_to (2);
    view.zoom_to (3);
    int scale = view.get_scale_factor ();
    wait_for_vector (view, 96 * scale, 96 * scale);
    assert (view.info == metadata && view.load_state == LoadState.READY);
    view.flip_horizontal ();
    assert (!view.vector_pending_for_test ());
    view.rotate (1);
    assert (view.rotation == 90 && view.zoom == 3 && view.flipped_vertical);
    view.zoom_to (4);
    var detached_request = wait_for_vector_request (view);
    host.remove (view);
    assert (detached_request.is_cancelled ());
    assert (view.info == metadata && view.load_state == LoadState.READY);
    view.zoom_to (5);
    host.prepend (view);
    wait_for_mapping (view);
    wait_for_vector (view, 160 * view.get_scale_factor (), 160 * view.get_scale_factor ());
    assert (view.info == metadata);
    var compressed = File.new_for_path (Path.build_filename (fixture_root, "images",
                                                             "svgz-rectangles.svgz"));
    yield view.load_async (compressed);
    stdout.printf ("Loaded SVGZ after reattaching the widget\n");
    assert (view.info.format == ImageFormat.SVGZ && view.fit_mode && view.rotation == 0);
    view.zoom_to (2);
    wait_for_vector (view, 64 * view.get_scale_factor (), 64 * view.get_scale_factor ());
    verify_failed_refresh (view);
    view.zoom_to (5);
    var cleared_request = wait_for_vector_request (view);
    view.clear ();
    assert (cleared_request.is_cancelled () && !view.vector_pending_for_test ());
    settle_cancelled_refresh ();
    assert (view.load_state == LoadState.EMPTY && view.info == null &&
            view.source_texture_for_test () == null);
    assert (ImageView.active_preparations_for_test () == 0);
    yield view.load_async (compressed);
    stdout.printf ("Reloaded SVGZ after clearing the widget\n");
    view.zoom_to (6);
    var superseded_request = wait_for_vector_request (view);
    yield view.load_bytes_async (quadrant_image ());
    assert (superseded_request.is_cancelled ());
    var original = view.source_texture_for_test ();
    // Pump after cancellation; an obsolete completion must not replace the new raster.
    settle_cancelled_refresh ();
    assert (view.info.format == ImageFormat.PPM && view.info.width == 80 &&
            view.source_texture_for_test () == original && view.rotation == 0 && view.fit_mode);
}

/** Checks the same view transform for HDR and cached SDR destinations without redecoding. */
private async void verify_hdr_view (ImageView view, string fixture_root) throws Error {
    var file = File.new_for_path (Path.build_filename (fixture_root, "images", "pfm-le.pfm"));
    yield view.load_async (file);
    assert (view.info != null && view.info.is_hdr);
    var source = view.source_texture_for_test ();
    var metadata = view.info;
    view.rotate (1);
    view.zoom_to (view.zoom * 2);
    view.pan_by (20, -20);
    view.flip_horizontal ();
    view.flip_vertical ();
    view.select_destination_for_test (0);
    var sdr = new Gtk.Snapshot ();
    view.snapshot (sdr);
    var sdr_node = sdr.to_node ();
    assert (sdr_node != null);
    view.select_destination_for_test (1);
    var hdr = new Gtk.Snapshot ();
    view.snapshot (hdr);
    var hdr_node = hdr.to_node ();
    assert (hdr_node != null);
    var sdr_bounds = sdr_node.get_bounds ();
    var hdr_bounds = hdr_node.get_bounds ();
    assert (Math.fabs (sdr_bounds.origin.x - hdr_bounds.origin.x) < 0.01 &&
            Math.fabs (sdr_bounds.origin.y - hdr_bounds.origin.y) < 0.01 &&
            Math.fabs (sdr_bounds.size.width - hdr_bounds.size.width) < 0.01 &&
            Math.fabs (sdr_bounds.size.height - hdr_bounds.size.height) < 0.01);
    assert (view.source_texture_for_test () == source && view.info == metadata);
    view.select_destination_for_test (-1);
}

/** Exercises the normal detach/dispose sequence with an active vector refresh. */
private async void verify_vector_disposal (Gtk.Box host, ImageView view, string fixture_root)
                                           throws Error {
    var file = File.new_for_path (Path.build_filename (fixture_root, "images",
                                                       "svg-rectangles.svg"));
    yield view.load_async (file);
    view.zoom_to (6);
    var request = wait_for_vector_request (view);
    // GTK requires unparenting a widget before explicit disposal.
    host.remove (view);
    view.dispose ();
    assert (request.is_cancelled () && !view.vector_pending_for_test ());
    settle_cancelled_refresh ();
    assert (view.load_state == LoadState.EMPTY && view.info == null &&
            view.source_texture_for_test () == null);
}

/** Verifies a reentrant no-op selection wins and same-frame cancellation is observed. */
private async void verify_reentrant_selection (ImageView view) throws Error {
    var ready_info = view.info;
    var ready_texture = view.source_texture_for_test ();
    assert (ready_info.is_animated && ready_info.image_index == 0 && view.playing);
    bool nested_started = false;
    bool nested_finished = false;
    ulong observer = view.notify["playing"].connect (() => {
        if (!view.playing && !nested_started) {
            nested_started = true;
            view.select_image_async.begin (0, null, (source, result) => {
                try {
                    view.select_image_async.end (result);
                } catch (Error error) {
                    assert_not_reached ();
                }
                nested_finished = true;
            });
        }
    });
    try {
        try {
            yield view.select_image_async (2);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (nested_started && !view.playing &&
                    view.running_selection_for_test () == null);
        }
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (!nested_finished && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (nested_finished && view.info == ready_info &&
                view.source_texture_for_test () == ready_texture &&
                view.load_state == LoadState.READY && !view.playing);
    } finally {
        view.disconnect (observer);
    }

    view.play ();
    var caller = new Cancellable ();
    observer = view.notify["playing"].connect (() => {
        if (!view.playing) {
            caller.cancel ();
        }
    });
    try {
        try {
            yield view.select_image_async (0, caller);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (caller.is_cancelled () && !view.playing &&
                    view.running_selection_for_test () == null &&
                    view.info == ready_info && view.source_texture_for_test () == ready_texture &&
                    view.load_state == LoadState.READY);
        }
    } finally {
        view.disconnect (observer);
    }
}

/** Validates JPEG XL selection reuse and rejection when the immutable source changes. */
private async void verify_jxl_selection (ImageView view, string fixture_root) throws Error {
    uint8[] data;
    FileUtils.get_data (Path.build_filename (fixture_root, "..", "fixtures-qualified",
        "images", "jxl-animation.jxl"), out data);
    var source = new Bytes.take ((owned) data);
    yield view.load_bytes_async (source);
    view.pause ();
    assert (view.info.format == ImageFormat.JXL && view.info.is_animated &&
            view.info.image_count == 3 && view.info.image_index == 0);
    var initial = view.source_texture_for_test ();
    yield view.select_image_async (2);
    assert (view.info.image_count == 3 && view.info.image_index == 2 &&
            view.info.frame_duration_ms == 300 && view.source_texture_for_test () != initial);
    yield view.select_image_async (1);
    assert (view.info.image_index == 1 && view.info.frame_duration_ms == 200);
    yield view.select_image_async (0);
    assert (view.info.image_index == 0 && view.info.frame_duration_ms == 100);
    // A new, truncated source must undergo full validation despite a prior valid load.
    try {
        yield view.load_bytes_async (new Bytes.from_bytes (source, 0, source.get_size () - 1));
        assert_not_reached ();
    } catch (ImageError.INVALID_DATA error) {
        assert (view.load_state == LoadState.FAILED && view.info == null);
    }
    yield view.load_bytes_async (source);
    view.pause ();
    yield view.select_image_async (2);
    assert (view.load_state == LoadState.READY && view.info.image_index == 2);
    view.clear ();
    assert (view.info == null && view.load_state == LoadState.EMPTY);
}

/** Verifies manual selection, playback, failure retention and cancellation on clear. */
private async void verify_sequence_view (ImageView view, string fixture_root) throws Error {
    var file = File.new_for_path (Path.build_filename (fixture_root, "images", "tiff-pages.tiff"));
    yield view.load_async (file);
    assert (view.info.image_count == 3 && !view.info.is_animated && !view.playing);
    view.zoom_to (2);
    view.rotate (1);
    view.flip_horizontal ();
    var first = view.source_texture_for_test ();
    yield view.select_image_async (2);
    assert (view.flipped_horizontal && !view.flipped_vertical);
    assert (view.info.image_index == 2 && view.rotation == 90 && view.zoom == 2 &&
            view.source_texture_for_test () != first && view.load_state == LoadState.READY);
    int minimum, natural, minimum_baseline, natural_baseline;
    view.measure (Gtk.Orientation.HORIZONTAL, -1, out minimum, out natural,
                  out minimum_baseline, out natural_baseline);
    assert (minimum == 0 && natural == view.info.height);
    view.measure (Gtk.Orientation.VERTICAL, -1, out minimum, out natural,
                  out minimum_baseline, out natural_baseline);
    assert (minimum == 0 && natural == view.info.width);
    var selected = view.source_texture_for_test ();
    try {
        yield view.select_image_async (3);
        assert_not_reached ();
    } catch (ImageError.INVALID_DATA error) {
        assert (view.source_texture_for_test () == selected && view.info.image_index == 2);
    }
    file = File.new_for_path (Path.build_filename (fixture_root, "images", "gif-disposal.gif"));
    yield view.load_async (file);
    yield verify_reentrant_selection (view);
    view.play ();
    assert (view.playing);
    // The host may restart playback synchronously when selection pauses it.
    // The newer play action wins without starting a competing manual decode.
    bool restarted = false;
    ulong playback_observer = view.notify["playing"].connect (() => {
        if (!view.playing && !restarted) {
            restarted = true;
            view.play ();
            assert (view.running_selection_for_test () == null);
        }
    });
    try {
        try {
            yield view.select_image_async (2);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (restarted && view.playing && view.info.image_index == 0 &&
                    (view.running_selection_for_test () == null ||
                     view.automatic_selection_for_test ()));
        }
        int64 restart_deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        wait_for_frame_change (view, 0, restart_deadline);
        assert (view.playing && view.info.image_index == 1);
    } finally {
        view.disconnect (playback_observer);
        view.pause ();
    }
    assert (view.info.is_animated && view.info.image_count == 3 && view.info.play_count == 3);
    // Start from a different frame so manual selection exercises an actual decode.
    yield view.select_image_async (0);
    var prior_frame = view.source_texture_for_test ();
    yield view.select_image_async (1);
    assert (view.info.image_index == 1 && !view.playing && view.info.frame_duration_ms == 160 &&
            view.source_texture_for_test () != prior_frame);
    // Preparing the next frame early must not shorten the current visible delay.
    int64 started = get_monotonic_time ();
    view.play ();
    int64 deadline = started + 5 * TimeSpan.SECOND;
    wait_for_frame_change (view, 1, deadline);
    assert (view.info.image_index == 2 &&
            get_monotonic_time () - started >= 160 * TimeSpan.MILLISECOND);
    deadline = get_monotonic_time () + 15 * TimeSpan.SECOND;
    wait_for_playback_stop (view, deadline);
    assert (!view.playing && view.info.image_index == 2 && view.load_state == LoadState.READY);
    // A hidden view may cancel an attempted wrap, but must not spend a play.
    yield view.select_image_async (2);
    uint wraps = 0;
    ulong observer = view.notify["info"].connect (() => {
        if (view.info != null && view.info.image_index == 0) {
            wraps++;
        }
    });
    view.play ();
    deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (view.running_selection_for_test () == null && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    var wrapping = view.running_selection_for_test ();
    assert (wrapping != null && view.info.image_index == 2);
    view.visible = false;
    assert (wrapping.is_cancelled () && view.playing && view.info.image_index == 2);
    view.visible = true;
    deadline = get_monotonic_time () + 15 * TimeSpan.SECOND;
    wait_for_playback_stop (view, deadline);
    view.disconnect (observer);
    assert (!view.playing && view.info.image_index == 2 && wraps == 2);

    // Replacing validated GIF bytes with a truncated source must fail the full load.
    uint8[] gif_data;
    FileUtils.get_data (Path.build_filename (fixture_root, "images", "gif-disposal.gif"),
        out gif_data);
    var gif_source = new Bytes.take ((owned) gif_data);
    try {
        yield view.load_bytes_async (
            new Bytes.from_bytes (gif_source, 0, gif_source.get_size () - 1));
        assert_not_reached ();
    } catch (ImageError.INVALID_DATA error) {
        assert (view.load_state == LoadState.FAILED && view.info == null && !view.playing &&
                view.source_texture_for_test () == null);
    }
    yield view.load_bytes_async (gif_source);
    view.pause ();
    assert (view.info.format == ImageFormat.GIF && view.info.image_count == 3 &&
            view.info.image_index == 0);
    yield view.select_image_async (2);
    assert (view.load_state == LoadState.READY && view.info.image_index == 2);

    // A real worker-start failure must preserve the selected texture and metadata.
    var ready = view.source_texture_for_test ();
    var ready_info = view.info;
    ImageLoader.worker_override_for_test = "invalid-worker-path";
    try {
        yield view.select_image_async (0);
        assert_not_reached ();
    } catch (ImageError.DECODER_FAILED error) {
        assert (view.info == ready_info && view.source_texture_for_test () == ready &&
                view.load_state == LoadState.READY && !view.playing);
    } finally {
        ImageLoader.worker_override_for_test = null;
    }
    yield view.select_image_async (0);
    var caller = new Cancellable ();
    bool finished = false;
    view.select_image_async.begin (2, caller, (source, result) => {
        try {
            view.select_image_async.end (result);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
        } catch (Error error) {
            assert_not_reached ();
        }
        finished = true;
    });
    view.clear ();
    deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (!finished && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    assert (finished && view.load_state == LoadState.EMPTY && view.info == null && !view.playing);
}

/** Runs mapped interactions through the production worker in an ordinary host layout. */
private async void verify_interactions (string fixture_root) throws Error {
    var window = new Gtk.Window ();
    window.title = "ImageView viewing interaction test";
    window.set_default_size (800, 600);
    var host = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
    var view = new ImageView ();
    view.hexpand = true;
    view.vexpand = true;
    var sidebar = new Gtk.Box (Gtk.Orientation.VERTICAL, 0);
    sidebar.set_size_request (160, -1); // Intentional allocation-change stimulus, not window size.
    sidebar.visible = false;
    host.append (view);
    host.append (sidebar);
    window.child = host;
    window.present ();
    try {
        wait_for_mapping (view);
        stdout.printf ("Checking raster interactions\n");
        yield verify_raster_view (window, sidebar, view);
        yield verify_flips (window, view);
        yield verify_host_measurement (host, view, fixture_root);
        stdout.printf ("Checking zoom bounds\n");
        yield verify_zoom_bounds (sidebar, view);
        stdout.printf ("Checking vector refresh\n");
        yield verify_vector_view (host, view, fixture_root);
        stdout.printf ("Checking HDR texture selection\n");
        yield verify_hdr_view (view, fixture_root);
        stdout.printf ("Checking image sequences\n");
        yield verify_sequence_view (view, fixture_root);
        yield verify_jxl_selection (view, fixture_root);
        stdout.printf ("Checking vector disposal\n");
        yield verify_vector_disposal (host, view, fixture_root);
    } finally {
        view.clear ();
        window.destroy ();
    }
}

/** Queries the actual Wayland preferred-description decision, without a test override. */
[CCode (cname = "image_view_prefers_hdr", cheader_filename = "texture-color.h")]
private extern bool observed_hdr_destination (Gtk.Widget widget);

/** Presents a source on a real mapped surface for manual output measurement. */
private async void verify_output (string path, bool expect_hdr) throws Error {
    var window = new Gtk.Window ();
    window.title = expect_hdr ? "Majoris Image: HDR output qualification" :
                                "Majoris Image: SDR output qualification";
    window.set_default_size (960, 720);
    var view = new ImageView ();
    window.child = view;
    window.present ();
    try {
        wait_for_mapping (view);
        yield view.load_async (File.new_for_path (path));
        view.pause ();
        assert (view.info != null && view.load_state == LoadState.READY);
        // Wait for asynchronous preferred-description feedback; an absent HDR
        // description must never be interpreted as successful HDR output.
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        if (observed_hdr_destination (view) != expect_hdr) {
            throw new IOError.FAILED ("Compositor preferred-description decision differs");
        }
        var snapshot = new Gtk.Snapshot ();
        view.snapshot (snapshot);
        var node = snapshot.to_node ();
        assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
        var shown = ((Gsk.TextureNode) node).get_texture ();
        var source = view.source_texture_for_test ();
        assert (source != null && shown != null);
        bool source_selected = shown == source;
        assert (source_selected == (!view.info.is_hdr || expect_hdr));
        stdout.printf ("Display: %s; scale=%d; encoded HDR=%s; HDR feedback=%s; source texture=%s\n",
                       view.get_display ().get_name (), view.get_scale_factor (),
                       view.info.is_hdr.to_string (), expect_hdr.to_string (),
                       source_selected.to_string ());
        stdout.printf ("Measure the displayed patches now; 30-second observation interval.\n");
        stdout.flush ();
        deadline = get_monotonic_time () + 30 * TimeSpan.SECOND;
        while (get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            if (!view.get_mapped () || observed_hdr_destination (view) != expect_hdr) {
                throw new IOError.FAILED ("Output changed during the observation interval");
            }
            Thread.usleep (1000);
        }
        stdout.printf ("PASS actual surface feedback and snapshot selection; physical " +
                       "luminance is not certified by this test.\n");
    } finally {
        view.clear ();
        window.destroy ();
    }
}

/** Dispatches ordinary interactions or an explicit, non-headless output observation. */
private async void run_scenario (string[] args) throws Error {
    if (args.length == 2) {
        yield verify_interactions (args[1]);
    } else {
        yield verify_output (args[2], args[1] == "--output-hdr");
    }
}

/** Runs async GUI assertions; the qualification runner rejects missing-display skips. */
int main (string[] args) {
    bool valid = args.length == 2 || (args.length == 3 &&
        (args[1] == "--output-hdr" || args[1] == "--output-sdr"));
    if (!valid || !Gtk.init_check ()) {
        stderr.printf ("A fixture directory or output observation mode and GTK display are required.\n");
        return !valid ? 1 : 77;
    }
    var loop = new MainLoop ();
    int status = 1;
    bool finished = false;
    run_scenario.begin (args, (source, result) => {
        try {
            run_scenario.end (result);
            status = 0;
        } catch (Error error) {
            stderr.printf ("ImageView interactions: %s\n", error.message);
        }
        finished = true;
        loop.quit ();
    });
    if (!finished) {
        loop.run ();
    }
    return status;
}
