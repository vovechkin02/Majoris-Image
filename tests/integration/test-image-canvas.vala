using ImageKit;

/** Checks a bounded condition while allowing GTK frames and async completions to run. */
private delegate bool Condition ();

/** Yields to the GTK context for the specified duration. */
private async void delay (uint milliseconds) {
    Timeout.add (milliseconds, () => {
        delay.callback ();
        return Source.REMOVE;
    });
    yield;
}

/** Waits for actual presentation, failing rather than silently skipping an incomplete render. */
private async void wait_for (Condition completed) throws Error {
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (!completed ()) {
        if (get_monotonic_time () >= deadline) {
            throw new IOError.TIMED_OUT ("Canvas presentation did not finish");
        }
        yield delay (10);
    }
}

/** Waits for a tile completion without adding a ten-millisecond polling quantum. */
private async void wait_for_region (ImageCanvas canvas, Condition completed) throws Error {
    if (completed ()) {
        return;
    }
    uint resume_id = 0;
    uint timeout_id = 0;
    ulong handler = canvas.region_presented.connect (() => {
        if (resume_id == 0 && completed ()) {
            resume_id = Idle.add (() => {
                resume_id = 0;
                wait_for_region.callback ();
                return Source.REMOVE;
            });
        }
    });
    timeout_id = Timeout.add (5000, () => {
        timeout_id = 0;
        wait_for_region.callback ();
        return Source.REMOVE;
    });
    yield;
    canvas.disconnect (handler);
    if (timeout_id != 0) {
        Source.remove (timeout_id);
    }
    if (resume_id != 0) {
        Source.remove (resume_id);
    }
    if (!completed ()) {
        throw new IOError.TIMED_OUT ("Canvas tile completion did not arrive");
    }
}

/** Waits for a fresh GTK paint boundary before starting a subsequent timed edit. */
private async void await_canvas_paint (ImageCanvas canvas) throws Error {
    Gdk.FrameClock? clock = canvas.get_frame_clock ();
    if (clock == null) {
        throw new IOError.FAILED ("Mapped canvas has no frame clock");
    }
    bool painted = false;
    uint timeout_id = 0;
    uint resume_id = 0;
    ulong handler = clock.after_paint.connect (() => {
        if (!painted) {
            painted = true;
            resume_id = Idle.add (() => {
                resume_id = 0;
                await_canvas_paint.callback ();
                return Source.REMOVE;
            });
        }
    });
    timeout_id = Timeout.add (5000, () => {
        timeout_id = 0;
        await_canvas_paint.callback ();
        return Source.REMOVE;
    });
    canvas.queue_draw ();
    yield;
    clock.disconnect (handler);
    if (timeout_id != 0) {
        Source.remove (timeout_id);
    }
    if (resume_id != 0) {
        Source.remove (resume_id);
    }
    if (!painted) {
        throw new IOError.TIMED_OUT ("Canvas frame clock did not complete a paint");
    }
}

/** Downloads one rendered pixel in straight RGBA8, not the mutable source buffer. */
private Bytes displayed_pixel (ImageCanvas canvas, double image_x, double image_y) {
    double x, y;
    assert (canvas.image_to_widget (image_x, image_y, out x, out y));
    var snapshot = new Gtk.Snapshot ();
    canvas.get_parent ().snapshot_child (canvas, snapshot);
    var node = snapshot.to_node ();
    assert (node != null);
    Graphene.Point local = {}, parent = {};
    local.init ((float) x, (float) y);
    assert (canvas.compute_point (canvas.get_parent (), local, out parent));
    Graphene.Rect bounds = {};
    bounds.init ((float) Math.floor (parent.x), (float) Math.floor (parent.y), 1, 1);
    var renderer = canvas.get_native ().get_renderer ();
    var downloader = new Gdk.TextureDownloader (renderer.render_texture (node, bounds));
    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t stride;
    return downloader.download_bytes (out stride);
}

/** Verifies actual texture updates, dirty-region isolation and original-pixel geometry. */
private async void verify_canvas (ImageCanvas canvas) throws Error {
    var buffer = new MutablePixelBuffer (512, 512);
    var red = PixelColor (1, 0, 0, 1);
    var green = PixelColor (0, 1, 0, 1);
    buffer.fill_region (PixelRegion (0, 0, 512, 512), red);
    canvas.show_transparency = false;
    canvas.presentation_policy = PresentationPolicy.SDR;
    int count = 0;
    PixelRegion last = {};
    ulong handler = canvas.region_presented.connect ((region) => {
        count++;
        last = region;
    });
    canvas.buffer = buffer;
    yield wait_for (() => count == 4);
    assert (canvas.presentation_status == PresentationStatus.SDR);
    assert (canvas.error_message == "");
    var first = displayed_pixel (canvas, 100, 100);
    unowned uint8[] first_data = first.get_data ();
    assert (first_data[0] >= 250 && first_data[1] <= 5 && first_data[3] >= 250);
    // Two writes in one main-context turn dirty a single region, not the whole raster.
    buffer.fill_region (PixelRegion (90, 90, 30, 30), green);
    buffer.set_pixel (101, 101, green);
    yield wait_for (() => count == 5);
    assert (last.x == 0 && last.y == 0 && last.width == 256 && last.height == 256);
    var changed = displayed_pixel (canvas, 100, 100);
    unowned uint8[] changed_data = changed.get_data ();
    assert (changed_data[0] <= 5 && changed_data[1] >= 250 && changed_data[3] >= 250);
    yield delay (100);
    assert (count == 5);
    // A write on a sampling margin affects its adjacent tile as well.
    buffer.set_pixel (255, 100, green);
    yield wait_for (() => count == 7);
    buffer.clear_region (PixelRegion (90, 90, 30, 30));
    yield wait_for (() => count == 8);
    var clear = displayed_pixel (canvas, 100, 100);
    unowned uint8[] clear_data = clear.get_data ();
    assert (clear_data[3] <= 5);
    uint64 revision = buffer.revision;
    canvas.show_transparency = true;
    canvas.show_pixel_grid = true;
    canvas.zoom_to (8);
    canvas.pan_by (100, -60);
    double x, y, image_x, image_y;
    assert (canvas.image_to_widget (213.25, 271.75, out x, out y));
    assert (canvas.widget_to_image (x, y, out image_x, out image_y));
    assert (Math.fabs (image_x - 213.25) < 0.000001);
    assert (Math.fabs (image_y - 271.75) < 0.000001);
    assert (!canvas.widget_to_image (-100000, -100000, out image_x, out image_y));
    canvas.actual_size ();
    double scale = canvas.get_native ().get_surface ().get_scale ();
    assert (Math.fabs (canvas.zoom * scale - 1) < 0.000001);
    assert (canvas.image_to_widget (0, 0, out x, out y));
    assert (Math.fabs (x * scale - Math.round (x * scale)) < 0.000001);
    assert (Math.fabs (y * scale - Math.round (y * scale)) < 0.000001);
    assert (buffer.revision == revision);
    canvas.fit_to_view ();
    // Replace the source while presentation work is queued; old writes must not invalidate it.
    var hdr = new MutablePixelBuffer (513, 513, PixelFormat.RGBA32F, ImageDynamicRange.HDR);
    hdr.fill_region (PixelRegion (0, 0, 513, 513), PixelColor (2, 2, 2, 0.5f));
    canvas.buffer = hdr;
    var replacement = new MutablePixelBuffer (7, 9);
    canvas.buffer = replacement;
    count = 0;
    yield wait_for (() => count == 1);
    assert (last.width == 7 && last.height == 9);
    buffer.set_pixel (0, 0, green);
    hdr.set_pixel (0, 0, PixelColor (3, 3, 3, 1));
    yield delay (100);
    assert (count == 1);
    // HDR display uses the shared tone mapping path without mutating source samples.
    var small_hdr = new MutablePixelBuffer (7, 9, PixelFormat.RGBA16F, ImageDynamicRange.HDR);
    small_hdr.fill_region (PixelRegion (0, 0, 7, 9), PixelColor (2, 2, 2, 1));
    canvas.show_transparency = false;
    canvas.show_pixel_grid = false;
    canvas.buffer = small_hdr;
    count = 0;
    yield wait_for (() => count == 1);
    assert (canvas.presentation_status == PresentationStatus.SDR_TONE_MAPPED);
    var sample = small_hdr.get_pixel (3, 3);
    assert (sample.red == 2 && sample.alpha == 1 && small_hdr.revision == 1);
    var mapped = displayed_pixel (canvas, 3, 3);
    unowned uint8[] mapped_data = mapped.get_data ();
    assert (mapped_data[0] > 200 && mapped_data[0] < 250 && mapped_data[3] >= 250);
    // Hide and remap while retaining the current source; clearing disconnects it.
    canvas.visible = false;
    assert (canvas.presentation_status == PresentationStatus.NONE);
    canvas.visible = true;
    count = 0;
    yield wait_for (() => count == 1);
    canvas.buffer = null;
    assert (canvas.presentation_status == PresentationStatus.NONE);
    small_hdr.set_pixel (1, 1, PixelColor (4, 4, 4, 1));
    yield delay (100);
    assert (count == 1 && canvas.error_message == "");
    // Exercise all packed and canonical storage paths through real GTK textures.
    foreach (var format in new PixelFormat[] { PixelFormat.RGB8, PixelFormat.RGBA8,
        PixelFormat.RGB16, PixelFormat.RGBA16, PixelFormat.RGBA16F, PixelFormat.RGBA32F }) {
        var raster = new MutablePixelBuffer (11, 13, format, ImageDynamicRange.SDR);
        raster.fill_region (PixelRegion (0, 0, 11, 13), red);
        count = 0;
        canvas.buffer = raster;
        yield wait_for (() => count == 1);
        var displayed = displayed_pixel (canvas, 5, 6);
        unowned uint8[] data = displayed.get_data ();
        assert (data[0] >= 250 && data[1] <= 5 && data[3] >= 250);
        assert (raster.revision == 1);
    }
    // A raster above the canonical snapshot limit must still render bounded visible tiles.
    var large = new MutablePixelBuffer (6000, 4000, PixelFormat.RGBA8);
    large.fill_region (PixelRegion (2990, 1990, 20, 20), red);
    bool center_presented = false;
    bool first_large_tile = true;
    ulong center_handler = canvas.region_presented.connect ((region) => {
        bool contains_center = 3000 >= region.x && 3000 < region.x + region.width &&
            2000 >= region.y && 2000 < region.y + region.height;
        if (first_large_tile) {
            assert (contains_center);
            first_large_tile = false;
        }
        if (contains_center) {
            center_presented = true;
        }
    });
    var started = get_monotonic_time ();
    canvas.buffer = large;
    canvas.actual_size ();
    yield wait_for_region (canvas, () => center_presented);
    var large_display = displayed_pixel (canvas, 3000, 2000);
    unowned uint8[] large_data = large_display.get_data ();
    assert (large_data[0] >= 250 && large_data[1] <= 5 && large_data[3] >= 250);
    report_raster_phase ("canvas-24mp-visible", started);
    center_presented = false;
    started = get_monotonic_time ();
    large.fill_region (PixelRegion (2990, 1990, 20, 20), green);
    yield wait_for_region (canvas, () => center_presented);
    var modified = displayed_pixel (canvas, 3000, 2000);
    unowned uint8[] modified_data = modified.get_data ();
    assert (modified_data[0] <= 5 && modified_data[1] >= 250 && modified_data[3] >= 250);
    report_raster_phase ("canvas-24mp-dirty", started);
    assert (canvas.presentation_sample_step == 1);
    int64 presented_area = 0;
    int64 estimated_payload = 0;
    ulong fit_handler = canvas.region_presented.connect ((region) => {
        presented_area += (int64) region.width * region.height;
        int step = canvas.presentation_sample_step;
        int columns = (region.width + step - 1) / step + 2;
        int rows = (region.height + step - 1) / step + 2;
        estimated_payload += (int64) columns * rows * 16;
    });
    started = get_monotonic_time ();
    canvas.fit_to_view ();
    assert (canvas.presentation_sample_step > 1);
    yield wait_for_region (canvas, () => presented_area == 24000000);
    assert (estimated_payload <= 64 * 1024 * 1024);
    var fitted = displayed_pixel (canvas, 3000, 2000);
    unowned uint8[] fitted_data = fitted.get_data ();
    assert (fitted_data[0] <= 5 && fitted_data[1] >= 250 && fitted_data[3] >= 250);
    report_raster_phase ("canvas-24mp-fit", started);
    canvas.disconnect (fit_handler);
    // Settle the previous snapshot outside the timed dirty-update workload.
    yield await_canvas_paint (canvas);
    center_presented = false;
    started = get_monotonic_time ();
    large.fill_region (PixelRegion (2990, 1990, 20, 20), red);
    yield wait_for_region (canvas, () => center_presented);
    var fitted_update = displayed_pixel (canvas, 3000, 2000);
    unowned uint8[] fitted_update_data = fitted_update.get_data ();
    assert (fitted_update_data[0] >= 250 && fitted_update_data[1] <= 5 && fitted_update_data[3] >= 250);
    report_raster_phase ("canvas-24mp-fit-dirty", started);
    center_presented = false;
    canvas.actual_size ();
    yield wait_for_region (canvas, () => center_presented);
    assert (canvas.presentation_sample_step == 1);
    // Filter changes invalidate the reduced texture without touching the source.
    var small = new MutablePixelBuffer (512, 512);
    small.fill_region (PixelRegion (0, 0, 512, 512), green);
    canvas.buffer = small;
    canvas.zoom_to (0.25 / scale);
    count = 0;
    yield wait_for (() => count == 1);
    assert (canvas.presentation_sample_step == 4);
    count = 0;
    canvas.nearest_neighbor = false;
    yield wait_for (() => count == 1);
    var filtered = displayed_pixel (canvas, 256, 256);
    unowned uint8[] filtered_data = filtered.get_data ();
    assert (filtered_data[1] >= 250 && filtered_data[3] >= 250 && small.revision == 1);
    canvas.buffer = null;
    canvas.disconnect (center_handler);
    canvas.disconnect (handler);
}

/** Runs the public widget through GtkBuilder and a deterministic compact test window. */
int main (string[] args) {
    if (!Gtk.init_check ()) {
        return 77;
    }
    ImageCanvas.register_type ();
    var builder = new Gtk.Builder.from_string (
        "<interface><object class='ImageKitCanvas' id='canvas'/></interface>", -1);
    var canvas = (ImageCanvas) builder.get_object ("canvas");
    var window = new Gtk.Window ();
    window.title = "Image canvas test";
    window.set_default_size (640, 480);
    window.child = canvas;
    window.present ();
    var loop = new MainLoop ();
    int code = 0;
    verify_canvas.begin (canvas, (obj, result) => {
        try {
            verify_canvas.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            code = 1;
        }
        loop.quit ();
    });
    loop.run ();
    window.destroy ();
    return code;
}
