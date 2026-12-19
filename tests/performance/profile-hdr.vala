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

/** Verifies the painted view has a real GTK render node without retaining a texture copy. */
private void verify_presentation (ImageView view) throws Error {
    var snapshot = new Gtk.Snapshot ();
    view.snapshot (snapshot);
    var node = snapshot.to_node ();
    if (node == null) {
        throw new IOError.FAILED ("Profile view returned no rendered presentation");
    }
}

/** Starts all requested loads before pumping the context, including queued concurrent loads. */
private void load_views (ImageView[] views, File file, int side) throws Error {
    int pending = views.length;
    bool failed = false;
    foreach (var view in views) {
        view.load_async.begin (file, null, (source, result) => {
            var loaded = (ImageView) source;
            try {
                loaded.load_async.end (result);
                var info = loaded.info;
                if (loaded.load_state != LoadState.READY || info == null ||
                    info.width != side || info.height != side || info.bit_depth != 32 ||
                    !info.is_hdr || info.format != ImageFormat.TIFF) {
                    throw new IOError.FAILED ("Incorrect HDR profile image metadata");
                }
                memory_profile_stage ("ready", 0);
            } catch (Error error) {
                failed = true;
                stderr.printf ("HDR profile load: %s\n", error.message);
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
        throw new IOError.TIMED_OUT ("HDR profile load callbacks did not complete");
    }
    if (failed) {
        throw new IOError.FAILED ("HDR profile load failed");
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
private void exercise (string path, int side, int cycles, string scenario) throws Error {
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
            load_views (views, file, side);
            foreach (var view in views) {
                wait_for_paint (view);
                verify_presentation (view);
            }
            memory_profile_stage ("painted", 0);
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
    if (args.length != 5 || !int.try_parse (args[2], out side) ||
        !int.try_parse (args[3], out cycles) || side < 128 || side > 4096 ||
        side % 128 != 0 || cycles < 1 || cycles > 20 ||
        (args[4] != "repeat" && args[4] != "replace" && args[4] != "concurrent" &&
         args[4] != "queued") ||
        (args[4] == "concurrent" && side > 2048) ||
        (args[4] == "queued" && side > 1024) ||
        Environment.get_variable ("MAJORIS_IMAGE_TEST_WORKER") == null ||
        !Gtk.init_check ()) {
        stderr.printf ("Usage: profile-hdr-memory TIFF SIDE CYCLES repeat|replace|concurrent|queued\n");
        return 1;
    }
    try {
        exercise (args[1], side, cycles, args[4]);
        // Exercise has released its local widget/window references at this point.
        settle (250);
        memory_profile_stage ("destroyed", 0);
        return 0;
    } catch (Error error) {
        stderr.printf ("HDR memory profile: %s\n", error.message);
        return 1;
    }
}
