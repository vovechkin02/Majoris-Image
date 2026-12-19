using Majoris.Image;

/** Reads an encoded fixture without any private decoder or texture interface. */
private Bytes fixture_bytes (string root, string name) throws Error {
    uint8[] data;
    FileUtils.get_data (Path.build_filename (root, "images", name), out data);
    return new Bytes.take ((owned) data);
}

/** Checks the mapped widget through GTK's public paintable interface. */
private void verify_presentation (ImageView view, Gtk.Window? window = null, string identity = "") {
    assert (view.load_state == LoadState.READY && view.info != null);
    var paintable = new Gtk.WidgetPaintable (view);
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    do {
        MainContext.default ().iteration (false);
        var snapshot = new Gtk.Snapshot ();
        paintable.snapshot (snapshot, view.get_width (), view.get_height ());
        var node = snapshot.to_node ();
        if (node != null) {
            if (window != null) {
                var renderer = window.get_renderer ();
                assert (renderer != null);
                Graphene.Rect bounds = Graphene.Rect ();
                bounds.init (0, 0, view.get_width (), view.get_height ());
                var rendered = renderer.render_texture (node, bounds);
                assert (rendered.get_width () == view.get_width () &&
                        rendered.get_height () == view.get_height ());
                if (identity == "maximum-sdr" || identity == "maximum-hdr") {
                    var downloader = new Gdk.TextureDownloader (rendered);
                    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
                    size_t stride;
                    var bytes = downloader.download_bytes (out stride);
                    unowned uint8[]? pixels = bytes.get_data ();
                    size_t center = (size_t) (rendered.get_height () / 2) * stride +
                        (size_t) (rendered.get_width () / 2) * 4;
                    assert (pixels != null && pixels.length > center + 3);
                    assert (pixels[center + 3] == 255);
                    if (identity == "maximum-sdr") {
                        assert (pixels[center] >= 250 && pixels[center + 1] <= 5 &&
                                pixels[center + 2] <= 5);
                        stdout.printf ("Maximum SDR rendered pixel: PASS\n");
                    } else {
                        // The float fixture is uniformly red-dominant with positive
                        // green and blue; allow destination-specific tone mapping.
                        int red = pixels[center];
                        int green = pixels[center + 1];
                        int blue = pixels[center + 2];
                        assert (red >= 180 && red > green + 20 &&
                                green > blue + 8 && blue >= 10);
                        stdout.printf ("Maximum HDR rendered pixel: PASS\n");
                    }
                }
            }
            return;
        }
        Thread.usleep (1000);
    } while (get_monotonic_time () < deadline);
    assert_not_reached ();
}

/** Exercises only the installed API, including all entry points and selection. */
private async void verify_loading (ImageView view, string root) throws Error {
    int notifications = 0;
    view.notify["load-state"].connect (() => { notifications++; });
    var file = File.new_for_path (Path.build_filename (root, "images", "png-rgb.png"));
    yield view.load_async (file);
    assert (view.info.format == ImageFormat.PNG && view.info.width == 32 &&
            view.info.height == 32 && view.info.bit_depth == 8 && !view.info.has_alpha);
    verify_presentation (view);
    var stream = new MemoryInputStream.from_bytes (fixture_bytes (root, "png-alpha.png"));
    yield view.load_stream_async (stream);
    assert (!stream.is_closed () && view.info.has_alpha && !view.info.is_hdr);
    verify_presentation (view);
    yield view.load_bytes_async (fixture_bytes (root, "tiff-pages.tiff"));
    assert (view.info.image_count == 3 && view.info.image_index == 0 && !view.info.is_animated);
    yield view.select_image_async (2);
    assert (view.info.image_index == 2);
    view.zoom_to (2);
    view.pan_by (4, 4);
    view.rotate (1);
    assert (!view.fit_mode && view.zoom == 2 && view.rotation == 90);
    view.flip_horizontal ();
    view.flip_vertical ();
    assert (view.flipped_horizontal && view.flipped_vertical);
    view.fit_to_view ();
    assert (view.fit_mode);
    try {
        yield view.select_image_async (3);
        assert_not_reached ();
    } catch (ImageError.INVALID_DATA error) {
        assert (view.load_state == LoadState.READY && view.info.image_index == 2);
    }
    yield view.load_bytes_async (fixture_bytes (root, "gif-disposal.gif"));
    view.pause ();
    assert (view.info.is_animated && !view.playing && view.info.image_count == 3);
    yield view.select_image_async (1);
    assert (view.info.frame_duration_ms == 160 && view.info.play_count == 3);
    view.play ();
    assert (view.playing);
    view.pause ();
    yield view.load_bytes_async (fixture_bytes (root, "pfm-le.pfm"));
    assert (view.info.format == ImageFormat.PFM && view.info.is_hdr);
    verify_presentation (view);
    view.clear ();
    assert (view.load_state == LoadState.EMPTY && view.info == null && !view.playing);
    try {
        yield view.load_bytes_async (new Bytes ("invalid image".data));
        assert_not_reached ();
    } catch (ImageError error) {
        assert (view.load_state == LoadState.FAILED && view.info == null);
    }
    var caller = new Cancellable ();
    caller.cancel ();
    try {
        yield view.load_bytes_async (fixture_bytes (root, "png-rgb.png"), caller);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // The public GIO cancellation domain must survive the installed interface.
    }
    view.clear ();
    assert (view.load_state == LoadState.EMPTY && view.info == null && notifications > 0);
}

/** Checks the installed worker's external HEVC item loading; pixel tests run separately. */
private async void verify_hevc (ImageView view, string root) throws Error {
    string[] files = {"heif-hevc.heic", "heif-pq.heic", "heif-hlg.heic"};
    for (int index = 0; index < files.length; index++) {
        yield view.load_bytes_async (fixture_bytes (root, files[index]));
        assert (view.info.format == ImageFormat.HEIF && view.info.height == 32 &&
                view.info.width == (index == 0 ? 64 : 32) &&
                view.info.bit_depth == (index == 0 ? 8 : 10) && view.info.is_hdr == (index != 0));
        verify_presentation (view);
    }
}

/** Reports the Linux process high-water RSS, not a whole-system or worker measurement. */
private void report_peak_rss () throws Error {
    string status;
    FileUtils.get_contents ("/proc/self/status", out status);
    foreach (string line in status.split ("\n")) {
        if (line.has_prefix ("VmHWM:")) {
            stdout.printf ("Peak consumer RSS: %s\n", line.substring (6).strip ());
            return;
        }
    }
    throw new IOError.FAILED ("Consumer peak RSS unavailable");
}

/** Loads, selects and renders all verified rows through the installed public API. */
private async void verify_catalog (Gtk.Window window, ImageView view, string path) throws Error {
    string plan;
    FileUtils.get_contents (path, out plan);
    string previous = "";
    foreach (string line in plan.strip ().split ("\n")) {
        string[] fields = line.split ("\t");
        assert (fields.length == 12);
        int index = int.parse (fields[2]);
        int64 started = get_monotonic_time ();
        if (fields[0] != previous) {
            view.clear ();
            yield view.load_async (File.new_for_path (fields[1]));
            view.pause ();
            previous = fields[0];
        }
        assert (view.info != null && view.load_state == LoadState.READY);
        if (view.info.image_index != index) {
            yield view.select_image_async (index);
        }
        assert (view.info != null && view.load_state == LoadState.READY);
        var info = view.info;
        assert (info.image_index == index && info.image_count == int.parse (fields[3]) &&
                (int) info.format == int.parse (fields[4]) &&
                info.width == int.parse (fields[5]) && info.height == int.parse (fields[6]) &&
                info.bit_depth == int.parse (fields[7]) &&
                (fields[8] == "-1" || info.has_alpha == (fields[8] == "1")) &&
                info.is_hdr == (fields[9] == "1") &&
                info.frame_duration_ms == uint.parse (fields[10]) &&
                info.play_count == uint.parse (fields[11]));
        // A mapped paintable is updated by GTK's frame clock. Wait for the next
        // frame after selection so a previous presentation cannot satisfy this test.
        var clock = view.get_frame_clock ();
        assert (clock != null);
        int64 frame = clock.get_frame_counter ();
        view.queue_draw ();
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (clock.get_frame_counter () == frame && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (clock.get_frame_counter () != frame);
        verify_presentation (view, window, fields[0]);
        stdout.printf ("PASS catalog %s %d\n", fields[0], index);
        stdout.printf ("Elapsed %s %d: %.1f ms\n", fields[0], index,
                       (get_monotonic_time () - started) / 1000.0);
        stdout.flush ();
    }
    report_peak_rss ();
    view.clear ();
    assert (view.info == null && view.load_state == LoadState.EMPTY);
}

/** Constructs and maps an independent installed view before exercising its public API. */
private async void exercise (string root, string mode) throws Error {
    var type = typeof (ImageView);
    type.ensure ();
    var builder = new Gtk.Builder.from_string (
        "<interface><object class=\"MajorisImageImageView\" id=\"view\"/></interface>", -1);
    var view = builder.get_object ("view") as ImageView;
    assert (view != null && view is Gtk.Widget);
    var window = new Gtk.Window ();
    window.set_default_size (640, 480);
    window.child = view;
    window.present ();
    try {
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while ((!view.get_mapped () || view.get_width () <= 0 || view.get_height () <= 0) &&
               get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0);
        if (mode == "hevc") {
            yield verify_hevc (view, root);
        } else if (mode == "catalog") {
            yield verify_catalog (window, view, root);
        } else {
            yield verify_loading (view, root);
        }
    } finally {
        view.clear ();
        window.destroy ();
    }
}

/** Fails when any public loading scenario fails, including a missing display. */
int main (string[] args) {
    if (args.length < 2 || !Gtk.init_check ()) {
        stderr.printf ("Installed Vala consumer requires a fixture directory and GTK display.\n");
        return 1;
    }
    var loop = new MainLoop ();
    int status = 1;
    bool finished = false;
    exercise.begin (args[1], args.length > 2 ? args[2] : "", (source, result) => {
        try {
            exercise.end (result);
            status = 0;
        } catch (Error error) {
            stderr.printf ("Installed Vala consumer: %s\n", error.message);
        }
        finished = true;
        loop.quit ();
    });
    if (!finished) {
        loop.run ();
    }
    return status;
}
