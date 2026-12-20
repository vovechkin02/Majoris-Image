using GLib;
using Majoris.Image;

namespace Majoris.Image {
    /** Records a stage in the dedicated profiling build, without exposing a public API. */
    [CCode (cname = "image_memory_profile_stage", cheader_filename = "memory-profile.h")]
    internal extern void memory_profile_stage (string stage, uint64 payload_bytes);
}

/** Pumps pending GTK work while keeping the measurement scenarios time-bounded. */
private void settle (int64 milliseconds) {
    int64 until = get_monotonic_time () + milliseconds * TimeSpan.MILLISECOND;
    do {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    } while (get_monotonic_time () < until);
}

/** Waits for an actual frame-clock paint after requesting fresh rendering. */
private void wait_for_paint (ImageView view) throws Error {
    var clock = view.get_frame_clock ();
    if (clock == null || !view.get_mapped () || view.get_width () <= 0 ||
        view.get_height () <= 0) {
        throw new IOError.FAILED ("Profile view is not mapped");
    }
    bool painted = false;
    ulong handler = clock.after_paint.connect (() => { painted = true; });
    view.queue_draw ();
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (!painted && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    clock.disconnect (handler);
    if (!painted) {
        throw new IOError.TIMED_OUT ("Profile view did not paint");
    }
}

/** Synchronizes a viewport render without downloading the full source texture. */
private void verify_readback (Gtk.Window window, ImageView view, string workload) throws Error {
    var snapshot = new Gtk.Snapshot ();
    view.snapshot (snapshot);
    var node = snapshot.to_node ();
    var renderer = window.get_renderer ();
    if (node == null || renderer == null) {
        throw new IOError.FAILED ("Profile viewport unavailable");
    }
    Graphene.Rect bounds = Graphene.Rect ();
    bounds.init (0, 0, view.get_width (), view.get_height ());
    var rendered = renderer.render_texture (node, bounds);
    var downloader = new Gdk.TextureDownloader (rendered);
    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t stride;
    var bytes = downloader.download_bytes (out stride);
    unowned uint8[]? pixels = bytes.get_data ();
    int width = rendered.get_width ();
    int height = rendered.get_height ();
    size_t center = (size_t) (height / 2) * stride + (size_t) (width / 2) * 4;
    if (rendered.get_width () != view.get_width () ||
        rendered.get_height () != view.get_height () ||
        pixels == null || pixels.length <= center + 3 || pixels[center + 3] != 255) {
        throw new IOError.FAILED ("Profile viewport readback is invalid");
    }
    if (workload == "sdr") {
        if (pixels[center] < 250 || pixels[center + 1] > 5 || pixels[center + 2] > 5) {
            throw new IOError.FAILED ("Profile SDR viewport is not red");
        }
    } else if (workload == "float") {
        // The tiled red ramp has constant positive green and lower blue.
        if (pixels[center + 2] < 5 || (int) pixels[center + 1] <= (int) pixels[center + 2] + 4) {
            throw new IOError.FAILED ("Profile float viewport has invalid color");
        }
    } else {
        // Sample the three bands inside the fitted image, not its letterbox.
        // The ordinary SDR fallback must distinguish all three; native HDR
        // downloaded to an 8-bit viewport may clip highlights.
        bool native_hdr = node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE &&
            ((Gsk.TextureNode) node).get_texture () == view.source_texture_for_test ();
        int previous = 0;
        for (int index = 1; index <= 3; index++) {
            int y = (int) (height / 2.0 + (index - 2) * 0.25 * 4000 * view.zoom);
            if (y < 0 || y >= height) {
                throw new IOError.FAILED ("Profile HDR band is outside viewport");
            }
            size_t offset = (size_t) y * stride + (size_t) (width / 2) * 4;
            if (pixels.length <= offset + 3 || pixels[offset + 3] != 255) {
                throw new IOError.FAILED ("Profile HDR band is missing");
            }
            int red = pixels[offset];
            int green = pixels[offset + 1];
            int blue = pixels[offset + 2];
            if (red - green > 3 || green - red > 3 || red - blue > 3 || blue - red > 3 ||
                (index == 1 && red > 5) ||
                (index == 2 && (red <= previous + 5 || (!native_hdr && red >= 250))) ||
                (index == 3 && (native_hdr ? red < previous : red < 250 || red <= previous))) {
                throw new IOError.FAILED ("Profile HDR viewport has invalid band progression");
            }
            previous = red;
        }
    }
}

/** Starts all requested loads before pumping the context, including queued concurrent loads. */
private void load_views (ImageView[] views, File file, int width, int height,
                         string workload) throws Error {
    int pending = views.length;
    bool failed = false;
    foreach (var view in views) {
        view.load_async.begin (file, null, (source, result) => {
            var loaded = (ImageView) source;
            try {
                loaded.load_async.end (result);
                var info = loaded.info;
                if (loaded.load_state != LoadState.READY || info == null ||
                    info.width != width || info.height != height ||
                    info.bit_depth != (workload == "sdr" ? 8 : workload == "float" ? 32 : 16) ||
                    info.is_hdr != (workload != "sdr") ||
                    info.format != (workload == "sdr" ? ImageFormat.QOI :
                        workload == "float" ? ImageFormat.TIFF : ImageFormat.PNG) ||
                    info.has_alpha) {
                    throw new IOError.FAILED ("Incorrect profile image metadata");
                }
                memory_profile_stage ("ready", 0);
            } catch (Error error) {
                failed = true;
                stderr.printf ("Raster profile load: %s\n", error.message);
            }
            pending--;
        });
    }
    int64 deadline = get_monotonic_time () + 30 * TimeSpan.SECOND;
    while (pending > 0 && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    if (pending != 0) {
        throw new IOError.TIMED_OUT ("Raster profile load callbacks did not complete");
    }
    if (failed) {
        throw new IOError.FAILED ("Raster profile load failed");
    }
}

/** Releases public image state and observes a new empty frame before settling. */
private void clear_views (ImageView[] views) throws Error {
    foreach (var view in views) {
        view.clear ();
        if (view.info != null || view.load_state != LoadState.EMPTY || view.playing) {
            throw new IOError.FAILED ("ImageView did not clear its public state");
        }
    }
    foreach (var view in views) {
        wait_for_paint (view);
    }
}

/** Runs repeated clear, replacement or concurrent loads in one mapped consumer process. */
private void exercise (string path, int side, int cycles, string scenario,
                       string workload, bool paint_only) throws Error {
    int width = workload == "float" ? side : workload == "sdr" ? 8192 : 6000;
    int height = workload == "float" ? side : workload == "sdr" ? 8192 : 4000;
    var window = new Gtk.Window ();
    window.set_default_size (640, 480);
    var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
    // Each view needs a viewport even when its sibling becomes ready first.
    box.homogeneous = true;
    window.child = box;
    ImageView[] views = new ImageView[scenario == "queued" ? 4 : scenario == "concurrent" ? 2 : 1];
    for (int i = 0; i < views.length; i++) {
        views[i] = new ImageView ();
        views[i].hexpand = true;
        views[i].vexpand = true;
        box.append (views[i]);
    }
    window.present ();
    try {
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while ((!views[0].get_mapped () || views[0].get_width () <= 0) &&
               get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        foreach (var view in views) {
            wait_for_paint (view);
        }
        var renderer = window.get_renderer ();
        if (renderer == null) {
            throw new IOError.FAILED ("Profile renderer is unavailable");
        }
        stdout.printf ("PROFILE_RENDERER\t%s (%s, scale %d, %dx%d)\n",
            renderer.get_type ().name (), window.get_display ().get_type ().name (),
            window.get_scale_factor (), window.get_width (), window.get_height ());
        stdout.flush ();
        settle (250);
        memory_profile_stage ("mapped", 0);
        var file = File.new_for_path (path);
        for (int cycle = 0; cycle < cycles; cycle++) {
            memory_profile_stage ("cycle-start", 0);
            load_views (views, file, width, height, workload);
            foreach (var view in views) {
                wait_for_paint (view);
            }
            memory_profile_stage ("painted", 0);
            if (!paint_only) {
                foreach (var view in views) {
                    verify_readback (window, view, workload);
                }
                memory_profile_stage ("readback", 0);
            } else {
                // Check the presentation exists without a second renderer pass.
                foreach (var view in views) {
                    var snapshot = new Gtk.Snapshot ();
                    view.snapshot (snapshot);
                    if (snapshot.to_node () == null) {
                        throw new IOError.FAILED ("Profile paint has no presentation");
                    }
                }
            }
            if (scenario != "replace") {
                clear_views (views);
                memory_profile_stage ("cleared", 0);
            }
            settle (250);
            memory_profile_stage ("cycle-end", 0);
        }
        clear_views (views);
        settle (250);
        memory_profile_stage ("final-cleared", 0);
    } finally {
        foreach (var view in views) {
            view.clear ();
        }
        window.destroy ();
    }
}

/** Starts a bounded profile run and rejects invalid arguments or missing display/worker. */
int main (string[] args) {
    int side = 0;
    int cycles = 0;
    string workload = args.length >= 6 ? args[5] : "float";
    bool paint_only = args.length == 7 && args[6] == "paint-only";
    if ((args.length < 5 || args.length > 7 || (args.length == 7 && !paint_only)) || !int.try_parse (args[2], out side) ||
        !int.try_parse (args[3], out cycles) || side < 128 || side > 4096 ||
        side % 128 != 0 || cycles < 1 || cycles > 20 ||
        (args[4] != "repeat" && args[4] != "replace" && args[4] != "concurrent" &&
         args[4] != "queued") ||
        (args[4] == "concurrent" && side > 2048) ||
        (args[4] == "queued" && side > 1024) ||
        (workload != "float" && workload != "sdr" && workload != "pq" && workload != "hlg") ||
        (workload != "float" && args[4] != "repeat" && args[4] != "replace") ||
        Environment.get_variable ("MAJORIS_IMAGE_TEST_WORKER") == null ||
        !Gtk.init_check ()) {
        stderr.printf ("Usage: profile-hdr-memory FILE SIDE CYCLES repeat|replace|concurrent|queued [float|sdr|pq|hlg [paint-only]]\n");
        return 1;
    }
    try {
        exercise (args[1], side, cycles, args[4], workload, paint_only);
        // Exercise has released its local widget/window references at this point.
        settle (250);
        memory_profile_stage ("destroyed", 0);
        return 0;
    } catch (Error error) {
        stderr.printf ("Raster memory profile: %s\n", error.message);
        return 1;
    }
}
