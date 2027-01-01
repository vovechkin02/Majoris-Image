using GLib;
using Majoris.Image;

/** Reads a frozen fixture for the bytes/stream entry points of the public API. */
private Bytes fixture_bytes (string root, string name) throws Error {
    uint8[] data;
    FileUtils.get_data (Path.build_filename (root, "images", name), out data);
    return new Bytes.take ((owned) data);
}

/** Supplies deterministic bytes without seek or size metadata. */
private class TransportInput : InputStream {
    /** Bytes still available to the reader. */
    private size_t remaining;
    /** Maximum bytes supplied by one read. */
    private size_t maximum_read;
    /** Whether the end of the stream raises a read error. */
    private bool fail_at_end;

    /** Limits each read independently of the caller's buffer size. */
    public TransportInput (size_t length, size_t maximum_read, bool fail_at_end = false) {
        this.remaining = length;
        this.maximum_read = maximum_read;
        this.fail_at_end = fail_at_end;
    }

    /** Returns short reads or a deliberate error once all bytes are consumed. */
    public override ssize_t read (uint8[] buffer, Cancellable? cancellable = null) throws IOError {
        if (cancellable != null) {
            cancellable.set_error_if_cancelled ();
        }
        if (remaining == 0 && fail_at_end) {
            throw new IOError.FAILED ("Transport test read failure");
        }
        size_t length = size_t.min (remaining, size_t.min (maximum_read, buffer.length));
        Memory.set (buffer, 0x6d, length);
        remaining -= length;
        return (ssize_t) length;
    }

    /** Allows the caller to close this synthetic stream. */
    public override bool close (Cancellable? cancellable = null) throws IOError {
        return true;
    }
}

/** Denies initial or growth allocation only in the non-installed test build. */
[CCode (cname = "image_test_input_allow_allocations", cheader_filename = "input-memory.h")]
private extern void allow_input_allocations (int attempts);

/** Observes actual encoded backing allocations, including GBytes ownership. */
[CCode (cname = "image_test_input_live_allocations", cheader_filename = "input-memory.h")]
private extern int live_input_allocations ();

/** Tests host allocation failure, release and slot reuse through the real loading path. */
private async void verify_input_allocation_failures (ImageView view) throws Error {
    assert (live_input_allocations () == 0);
    foreach (int allowance in new int[] {0, 1}) {
        var stream = new TransportInput (65537, 65536);
        allow_input_allocations (allowance);
        try {
            try {
                yield view.load_stream_async (stream);
                assert_not_reached ();
            } catch (ImageError.RESOURCE_LIMIT error) {
                assert (view.load_state == LoadState.FAILED && view.info == null);
                assert (!stream.is_closed () && live_input_allocations () == 0);
                assert (ImageView.active_preparations_for_test () == 0);
            }
        } finally {
            allow_input_allocations (-1);
        }
    }
    var source = new TransportInput (65537, 173);
    Bytes? encoded = yield ImageLoader.read_limited (source, 65537, new Cancellable ());
    assert (encoded != null && encoded.get_size () == 65537);
    assert (live_input_allocations () == 1);
    encoded = null;
    assert (live_input_allocations () == 0 && !source.is_closed ());
    var failed = new TransportInput (65537, 65536, true);
    try {
        yield ImageLoader.read_limited (failed, 65537, new Cancellable ());
        assert_not_reached ();
    } catch (IOError.FAILED error) {
        assert (live_input_allocations () == 0 && !failed.is_closed ());
    }
    view.clear ();
}

/** Verifies bounded stream accumulation across chunk boundaries and EOF. */
private async void verify_input_transport () throws Error {
    var source = new uint8[131073];
    for (int index = 0; index < source.length; index++) {
        source[index] = (uint8) (index % 251);
    }
    foreach (int length in new int[] {0, 1, 65535, 65536, 65537, 131073}) {
        var expected = new Bytes (source[0:length]);
        var stream = new MemoryInputStream.from_bytes (expected);
        var actual = yield ImageLoader.read_limited (stream, (size_t) length, new Cancellable ());
        assert (actual.compare (expected) == 0 && !stream.is_closed ());
        if (length > 0) {
            var oversized = new MemoryInputStream.from_bytes (expected);
            try {
                yield ImageLoader.read_limited (oversized, (size_t) (length - 1),
                    new Cancellable ());
                assert_not_reached ();
            } catch (ImageError.RESOURCE_LIMIT error) {
                assert (!oversized.is_closed ());
            }
        }
    }
    var short_stream = new TransportInput (65537, 197);
    var short_result = yield ImageLoader.read_limited (short_stream, 65537, new Cancellable ());
    var expected_short = new uint8[65537];
    Memory.set (expected_short, 0x6d, expected_short.length);
    assert (short_result.compare (new Bytes.take ((owned) expected_short)) == 0 &&
            !short_stream.is_closed ());

    foreach (int delta in new int[] {-1, 0, 1}) {
        size_t length = (size_t) ((int) ImageLoader.MAX_INPUT + delta);
        var stream = new TransportInput (length, 65536);
        try {
            var actual = yield ImageLoader.read_limited (stream, ImageLoader.MAX_INPUT, new Cancellable ());
            assert (delta <= 0 && actual.get_size () == length);
            unowned uint8[]? data = actual.get_data ();
            assert (data != null && data[0] == 0x6d && data[(int) length - 1] == 0x6d);
        } catch (ImageError.RESOURCE_LIMIT error) {
            assert (delta == 1);
        }
        assert (!stream.is_closed ());
    }
    var failed = new TransportInput (129, 17, true);
    try {
        yield ImageLoader.read_limited (failed, 65536, new Cancellable ());
        assert_not_reached ();
    } catch (IOError.FAILED error) {
        assert (!failed.is_closed ());
    }
    var cancelled = new TransportInput (1, 1);
    var request = new Cancellable ();
    request.cancel ();
    try {
        yield ImageLoader.read_limited (cancelled, 1, request);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (!cancelled.is_closed ());
    }
}

/** Waits for frame-clock geometry or the existing five-second watchdog. */
private void wait_for_mapping (ImageView view) {
    if (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0) {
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
        if (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0) {
            loop.quit ();
        }
        return Source.CONTINUE;
    });
    watchdog.attach (context);
    loop.run ();
    watchdog.destroy ();
    view.remove_tick_callback (tick);
    assert (view.get_mapped () && view.get_width () > 0 && view.get_height () > 0);
}

/** Waits for a fresh painted frame so the previous image cannot satisfy a new test. */
private Gsk.RenderNode? snapshot_view (ImageView view) {
    wait_for_mapping (view);
    var clock = view.get_frame_clock ();
    assert (clock != null);
    var context = MainContext.ref_thread_default ();
    var loop = new MainLoop (context);
    var watchdog = new TimeoutSource (5000);
    watchdog.set_callback (() => {
        loop.quit ();
        return Source.REMOVE;
    });
    bool painted = false;
    ulong handler = clock.after_paint.connect (() => {
        painted = true;
        loop.quit ();
    });
    view.queue_draw ();
    watchdog.attach (context);
    if (!painted) {
        loop.run ();
    }
    watchdog.destroy ();
    clock.disconnect (handler);
    assert (painted);
    var snapshot = new Gtk.Snapshot ();
    view.snapshot (snapshot);
    return snapshot.to_node ();
}

/** Converts a little-endian canonical oracle sample to an eight-bit visual expectation. */
private int oracle_sample (uint8[] oracle, int offset, int sample_bytes) {
    if (sample_bytes == 1) {
        return oracle[offset];
    }
    return ((int) oracle[offset] + ((int) oracle[offset + 1] << 8) + 128) / 257;
}

/** Compares rendered pixels to source oracle samples, allowing GPU rounding. */
private void verify_pixel_snapshot (Gtk.Window window, ImageView view, uint8[] oracle,
                                    int sample_bytes) {
    var node = snapshot_view (view);
    assert (node != null && view.info != null);
    var renderer = window.get_renderer ();
    assert (renderer != null);
    Graphene.Rect viewport = Graphene.Rect ();
    viewport.init (0, 0, view.get_width (), view.get_height ());
    var rendered = renderer.render_texture (node, viewport);
    var downloader = new Gdk.TextureDownloader (rendered);
    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t stride;
    var pixels = downloader.download_bytes (out stride);
    unowned uint8[]? data = pixels.get_data ();
    assert (data != null);
    int width = rendered.get_width ();
    int height = rendered.get_height ();
    int source_width = view.info.width;
    int source_height = view.info.height;
    assert (width == view.get_width () && height == view.get_height ());
    assert (oracle.length == source_width * source_height * 4 * sample_bytes);
    double horizontal = (double) width / source_width;
    double vertical = (double) height / source_height;
    double scale = horizontal < vertical ? horizontal : vertical;
    double fitted_width = source_width * scale;
    double fitted_height = source_height * scale;
    double left = (width - fitted_width) / 2;
    double top = (height - fitted_height) / 2;
    // Sample pixel centers, not high-contrast resampling boundaries.
    for (int row = 0; row < 2; row++) {
        for (int column = 0; column < 2; column++) {
            int sx = source_width * (1 + column * 2) / 4;
            int sy = source_height * (1 + row * 2) / 4;
            int x = (int) (left + (sx + 0.5) * scale);
            int y = (int) (top + (sy + 0.5) * scale);
            size_t offset = (size_t) y * stride + (size_t) x * 4;
            int expected = (sy * source_width + sx) * 4 * sample_bytes;
            assert (offset + 3 < pixels.get_size ());
            int expected_alpha = oracle_sample (oracle, expected + 3 * sample_bytes,
                                                sample_bytes);
            int actual_alpha = data[(int) offset + 3];
            assert (actual_alpha - expected_alpha >= -8 && actual_alpha - expected_alpha <= 8);
            for (int channel = 0; channel < 3; channel++) {
                int value = oracle_sample (oracle, expected + channel * sample_bytes,
                                           sample_bytes);
                // Premultiplied comparison ignores undefined RGB under zero alpha.
                int delta = (data[(int) offset + channel] * actual_alpha -
                             value * expected_alpha) / 255;
                assert (delta >= -12 && delta <= 12);
            }
        }
    }
    // Check any actual gutter; an image matching the viewport has none.
    if (left > 2 || top > 2) {
        int gutter_x = left > 2 ? (int) (left / 2) : width / 2;
        int gutter_y = left > 2 ? height / 2 : (int) (top / 2);
        size_t first = (size_t) gutter_y * stride + (size_t) gutter_x * 4;
        size_t last = (size_t) (height - 1 - gutter_y) * stride +
            (size_t) (width - 1 - gutter_x) * 4;
        assert (data[(int) first + 3] == 0 && data[(int) last + 3] == 0);
    }
    var bounds = node.get_bounds ();
    assert (bounds.origin.x > left - 1 && bounds.origin.x < left + 1);
    assert (bounds.origin.y > top - 1 && bounds.origin.y < top + 1);
    assert (bounds.size.width > fitted_width - 1 && bounds.size.width < fitted_width + 1);
    assert (bounds.size.height > fitted_height - 1 && bounds.size.height < fitted_height + 1);
    if (sample_bytes == 2) {
        // Check the actual source texture, not just an eight-bit rendered download.
        var direct = new Gtk.Snapshot ();
        view.snapshot (direct);
        var source_node = direct.to_node ();
        assert (source_node != null);
        assert (source_node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
        var source_texture = ((Gsk.TextureNode) source_node).get_texture ();
        assert (source_texture.get_format () == Gdk.MemoryFormat.R16G16B16A16);
    }
}

/** Loads the existing frozen source oracle and checks its rendered representation. */
private void verify_snapshot (Gtk.Window window, ImageView view, string root,
                              string identity) throws Error {
    uint8[] oracle;
    var path = identity.has_prefix ("jpeg-") || identity == "webp-lossy" ?
        Path.build_filename (root, "raster", identity + ".rgba") :
        Path.build_filename (root, "pixels", identity + "-0.bin");
    FileUtils.get_data (path, out oracle);
    int sample_bytes = oracle.length / (view.info.width * view.info.height * 4);
    assert (sample_bytes == 1 || sample_bytes == 2);
    verify_pixel_snapshot (window, view, oracle, sample_bytes);
}

/** Verifies that clearing or failing a load removes the previous rendered content. */
private void verify_empty_snapshot (ImageView view) {
    assert (view.info == null && snapshot_view (view) == null);
}

/** Cancels a genuinely pending pipe read through caller, detach or explicit disposal. */
private async void verify_pending_stream (Gtk.Window window, ImageView view,
                                          string action) throws Error {
    var sleeper = new Subprocess.newv ({"/usr/bin/sleep", "60"}, SubprocessFlags.STDOUT_PIPE);
    var stream = sleeper.get_stdout_pipe ();
    var caller = new Cancellable ();
    bool acted = false;
    var trigger = new IdleSource ();
    trigger.set_callback (() => {
        assert (view.load_state == LoadState.LOADING);
        acted = true;
        switch (action) {
            case "caller":
                caller.cancel ();
                break;
            case "detach":
                window.child = null;
                break;
            case "dispose":
                view.dispose ();
                break;
            default:
                assert_not_reached ();
        }
        return Source.REMOVE;
    });
    trigger.attach (MainContext.ref_thread_default ());
    try {
        try {
            yield view.load_stream_async (stream, caller);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (acted && view.load_state == LoadState.EMPTY && view.info == null);
            assert (!stream.is_closed ());
        }
    } finally {
        trigger.destroy ();
        sleeper.force_exit ();
        try {
            sleeper.wait (null);
        } catch (Error error) {
            GLib.error ("Cannot reap the test subprocess: %s", error.message);
        }
    }
    if (action == "detach") {
        window.child = view;
    }
}

/** Creates a private malformed-worker selector after the recognized PNG signature. */
private Bytes response_case (uint8 selector, bool stall_input = false) {
    uint8[] bytes = {137, 80, 78, 71, 13, 10, 26, 10, selector};
    if (stall_input) {
        var input = new uint8[2 * 1024 * 1024];
        Memory.copy (input, bytes, bytes.length);
        return new Bytes.take ((owned) input);
    }
    return new Bytes (bytes);
}

/** Cancels queued and admitted loads across widgets, then verifies slot reuse. */
private async void verify_preparation_limit () throws Error {
    var first = new ImageView ();
    var second = new ImageView ();
    var queued = new ImageView ();
    var first_token = new Cancellable ();
    var second_token = new Cancellable ();
    var queued_token = new Cancellable ();
    int completed = 0;
    first.load_bytes_async.begin (response_case (43), first_token, (obj, result) => {
        try {
            first.load_bytes_async.end (result);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            completed++;
        } catch (Error error) {
            assert_not_reached ();
        }
    });
    second.load_bytes_async.begin (response_case (43), second_token, (obj, result) => {
        try {
            second.load_bytes_async.end (result);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            completed++;
        } catch (Error error) {
            assert_not_reached ();
        }
    });
    int64 admitted = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (ImageView.active_preparations_for_test () < 2 && get_monotonic_time () < admitted) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    assert (ImageView.active_preparations_for_test () == 2);
    Thread<void*>? cancellation_thread = null;
    var trigger = new TimeoutSource (100);
    trigger.set_callback (() => {
        assert (ImageView.active_preparations_for_test () == 2);
        cancellation_thread = new Thread<void*> ("queued-cancel", () => {
            queued_token.cancel ();
            return null;
        });
        return Source.REMOVE;
    });
    trigger.attach (MainContext.ref_thread_default ());
    var queued_stream = new MemoryInputStream.from_bytes (response_case (42));
    try {
        try {
            yield queued.load_stream_async (queued_stream, queued_token);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (queued.load_state == LoadState.EMPTY && queued.info == null);
            assert (queued_stream.tell () == 0 && !queued_stream.is_closed ());
            assert (ImageView.active_preparations_for_test () == 2);
        }
    } finally {
        trigger.destroy ();
        if (cancellation_thread != null) {
            cancellation_thread.join ();
        }
        first_token.cancel ();
        second_token.cancel ();
    }
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (completed < 2 && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    assert (completed == 2 && ImageView.active_preparations_for_test () == 0);
    assert (first.load_state == LoadState.EMPTY && second.load_state == LoadState.EMPTY);
    yield queued.load_stream_async (queued_stream);
    assert (queued.load_state == LoadState.READY && ImageView.active_preparations_for_test () == 0);
    assert (!queued_stream.is_closed ());
    queued.clear ();
}

/** Two stalled GIO reads hold admission; cancellation releases one slot for a queued load. */
private async void verify_slow_stream_admission () throws Error {
    var first = new ImageView ();
    var second = new ImageView ();
    var queued = new ImageView ();
    var first_token = new Cancellable ();
    var second_token = new Cancellable ();
    var first_sleeper = new Subprocess.newv ({"/usr/bin/sleep", "60"},
        SubprocessFlags.STDOUT_PIPE);
    Subprocess? second_sleeper = null;
    int completed = 0;
    bool queued_ready = false;
    var queued_token = new Cancellable ();
    var queued_stream = new MemoryInputStream.from_bytes (response_case (42));
    try {
        second_sleeper = new Subprocess.newv ({"/usr/bin/sleep", "60"},
            SubprocessFlags.STDOUT_PIPE);
        var first_stream = first_sleeper.get_stdout_pipe ();
        var second_stream = second_sleeper.get_stdout_pipe ();
        first.load_stream_async.begin (first_stream, first_token, (obj, result) => {
            try {
                first.load_stream_async.end (result);
                assert_not_reached ();
            } catch (IOError.CANCELLED error) {
                assert (!first_stream.is_closed ());
                completed++;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        second.load_stream_async.begin (second_stream, second_token, (obj, result) => {
            try {
                second.load_stream_async.end (result);
                assert_not_reached ();
            } catch (IOError.CANCELLED error) {
                assert (!second_stream.is_closed ());
                completed++;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (live_input_allocations () != 2 && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (live_input_allocations () == 2 &&
                ImageView.active_preparations_for_test () == 2);
        queued.load_stream_async.begin (queued_stream, queued_token, (obj, result) => {
            try {
                queued.load_stream_async.end (result);
                queued_ready = true;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        deadline = get_monotonic_time () + 100 * TimeSpan.MILLISECOND;
        while (get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            assert (queued_stream.tell () == 0 && !queued_ready);
            Thread.usleep (1000);
        }
        first_token.cancel ();
        deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while ((!queued_ready || completed != 1) && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (queued_ready && completed == 1 && queued.load_state == LoadState.READY);
        assert (second.load_state == LoadState.LOADING && live_input_allocations () == 1 &&
                ImageView.active_preparations_for_test () == 1 && !queued_stream.is_closed ());
    } finally {
        first_token.cancel ();
        second_token.cancel ();
        queued_token.cancel ();
        first_sleeper.force_exit ();
        if (second_sleeper != null) {
            second_sleeper.force_exit ();
        }
        try {
            first_sleeper.wait (null);
            if (second_sleeper != null) {
                second_sleeper.wait (null);
            }
        } catch (Error error) {
            assert_not_reached ();
        }
    }
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (completed != 2 && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    assert (completed == 2 && live_input_allocations () == 0 &&
            ImageView.active_preparations_for_test () == 0);
    queued.clear ();
}

/** Holds or releases the non-installed fallback worker's actual-strip checkpoint. */
[CCode (cname = "image_test_hold_fallback_strips", cheader_filename = "texture-color.h")]
private extern void hold_fallback_strips (bool hold);

/** Observes workers that have completed their first tone-mapped strip. */
[CCode (cname = "image_test_held_fallback_strips", cheader_filename = "texture-color.h")]
private extern int held_fallback_strips ();

/** Verifies admission spans actual multi-strip HDR fallback work and cleanup. */
private void verify_hdr_preparation_limit () {
    var first = new ImageView ();
    var second = new ImageView ();
    var queued = new ImageView ();
    var first_token = new Cancellable ();
    var second_token = new Cancellable ();
    var queued_token = new Cancellable ();
    bool first_cancelled = false;
    bool second_ready = false;
    bool queued_ready = false;
    assert (ImageView.active_preparations_for_test () == 0 && held_fallback_strips () == 0);
    assert (live_input_allocations () == 0);
    hold_fallback_strips (true);
    try {
        var first_stream = new MemoryInputStream.from_bytes (response_case (44));
        first.load_stream_async.begin (first_stream, first_token, (obj, result) => {
            try {
                first.load_stream_async.end (result);
                assert_not_reached ();
            } catch (IOError.CANCELLED error) {
                first_cancelled = true;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        var second_stream = new MemoryInputStream.from_bytes (response_case (44));
        second.load_stream_async.begin (second_stream, second_token, (obj, result) => {
            try {
                second.load_stream_async.end (result);
                second_ready = true;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (held_fallback_strips () != 2 && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (held_fallback_strips () == 2 && ImageView.active_preparations_for_test () == 2);
        // The backing GBytes destructor must run while both actual HDR conversions
        // are still held, not merely after their load callbacks return.
        assert (live_input_allocations () == 0);
        assert (first.load_state == LoadState.LOADING && second.load_state == LoadState.LOADING);
        var queued_stream = new MemoryInputStream.from_bytes (response_case (44));
        queued.load_stream_async.begin (queued_stream, queued_token, (obj, result) => {
            try {
                queued.load_stream_async.end (result);
                queued_ready = true;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        // Give the waiting request several admission polling intervals.
        deadline = get_monotonic_time () + 100 * TimeSpan.MILLISECOND;
        while (get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            assert (held_fallback_strips () == 2 &&
                    ImageView.active_preparations_for_test () == 2 && !queued_ready);
            Thread.usleep (1000);
        }
        assert (queued.load_state == LoadState.LOADING && queued.info == null);
        first_token.cancel ();
        deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        // The second worker remains held. The third must replace the canceled first.
        while ((!first_cancelled || held_fallback_strips () != 2) &&
               get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (first_cancelled && first.load_state == LoadState.EMPTY && first.info == null);
        assert (held_fallback_strips () == 2 && ImageView.active_preparations_for_test () == 2);
        // The backing GBytes destructor must run while both actual HDR conversions
        // are still held, not merely after their load callbacks return.
        assert (live_input_allocations () == 0);
        assert (!second_ready && !queued_ready);
    } finally {
        hold_fallback_strips (false);
    }
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while ((!second_ready || !queued_ready) && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    assert (second_ready && queued_ready && held_fallback_strips () == 0 &&
            ImageView.active_preparations_for_test () == 0);
    assert (second.load_state == LoadState.READY && second.info.is_hdr &&
            second.info.width == 1024 && second.info.height == 1024);
    assert (queued.load_state == LoadState.READY && queued.info.is_hdr &&
            queued.info.width == 1024 && queued.info.height == 1024);
    assert (live_input_allocations () == 0);
    second.clear ();
    queued.clear ();
}

/** Exercises the ordinary load and validated selection routing inside the sandbox. */
private async void verify_indexed_request_routing (ImageView view) throws Error {
    // The isolated test worker accepts only the correct command and count for
    // each source. Replacing JPEG XL with a different count, GIF or TIFF must reset
    // the validation context; clearing and reloading must also use a full load.
    foreach (uint8 selector in new uint8[] {68, 69, 71, 70, 68}) {
        yield view.load_bytes_async (response_case (selector));
        view.pause ();
        int count = selector == 68 ? 3 : 2;
        assert (view.load_state == LoadState.READY && view.info.image_index == 0 &&
            view.info.image_count == count &&
            view.info.format == (selector == 70 ? ImageFormat.TIFF :
                selector == 71 ? ImageFormat.GIF : ImageFormat.JXL));
        yield view.select_image_async (count - 1);
        assert (view.load_state == LoadState.READY && view.info.image_index == count - 1 &&
            view.info.image_count == count);
        yield view.select_image_async (0);
        assert (view.info.image_index == 0 && view.info.image_count == count);
    }
    view.clear ();
    yield view.load_bytes_async (response_case (69));
    view.pause ();
    assert (view.info.image_count == 2 && view.info.image_index == 0);
    yield view.select_image_async (1);
    assert (view.info.image_count == 2 && view.info.image_index == 1);
    view.clear ();
}

/** Exercises range-only fallback, fail-closed response validation and active cancellation. */
private async void verify_avif_range_responses (ImageView view) throws Error {
    wait_for_mapping (view);
    foreach (uint8 selector in new uint8[] {72, 73, 74, 75, 77}) {
        // Verify the exact error class independently of automatic playback's error handling.
        try {
            yield ImageLoader.decode_async (response_case (selector), new Cancellable (),
                0, 0, 1, 0, ImageFormat.AVIF, 2);
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED error) {
            assert (selector == 72);
        } catch (ImageError.INVALID_DATA error) {
            assert (selector != 72);
        }

        // Every selector accepts the ordinary command, so an accidental fallback
        // would publish frame one rather than retaining the previous READY image.
        yield view.load_bytes_async (response_case (selector));
        view.pause ();
        var initial_info = view.info;
        var initial_texture = view.source_texture_for_test ();
        assert (initial_info.format == ImageFormat.AVIF && initial_info.image_index == 0);
        view.play ();
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (view.playing && view.info == initial_info && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        if (selector == 72) {
            assert (view.info.image_index == 1 && view.playing);
            // A second range at wraparound would be rejected by the test worker.
            // Successful wrap therefore proves the ineligible source stays on ordinary requests.
            deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
            while (view.playing && view.info.image_index != 0 && get_monotonic_time () < deadline) {
                MainContext.default ().iteration (false);
                Thread.usleep (1000);
            }
            assert (view.playing && view.info.image_index == 0);
            view.pause ();
        } else {
            assert (!view.playing && view.info == initial_info &&
                view.source_texture_for_test () == initial_texture);
        }
        assert (view.load_state == LoadState.READY && view.avif_lookahead_for_test () == 0 &&
                view.running_selection_for_test () == null &&
                ImageView.active_preparations_for_test () == 0);
    }

    // The range worker sends its first frame and stalls. Neither pause nor
    // replacement may publish that speculative frame or leave a preparation slot held.
    foreach (bool replace in new bool[] {false, true}) {
        yield view.load_bytes_async (response_case (76));
        view.pause ();
        var initial_info = view.info;
        var initial_texture = view.source_texture_for_test ();
        view.play ();
        int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (!view.automatic_selection_for_test () && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        var running = view.running_selection_for_test ();
        assert (running != null && view.automatic_selection_for_test ());
        // Allow the worker to enter its response stall, without waiting for its deadline.
        int64 observe_until = get_monotonic_time () + 250 * TimeSpan.MILLISECOND;
        while (get_monotonic_time () < observe_until) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (view.running_selection_for_test () == running &&
                view.info == initial_info && view.avif_lookahead_for_test () == 0 &&
                ImageView.active_preparations_for_test () == 1);
        if (replace) {
            yield view.load_bytes_async (response_case (70));
            assert (view.info.format == ImageFormat.TIFF && view.info.image_index == 0);
        } else {
            view.pause ();
            assert (view.info == initial_info && view.source_texture_for_test () == initial_texture);
        }
        deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (ImageView.active_preparations_for_test () != 0 && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (running.is_cancelled () && !view.playing && view.load_state == LoadState.READY &&
                view.running_selection_for_test () == null && view.avif_lookahead_for_test () == 0 &&
                ImageView.active_preparations_for_test () == 0);
        assert (replace ? view.info.format == ImageFormat.TIFF : view.info == initial_info);
    }
    view.clear ();
}

/** Verifies selection cancellation, timeout, retained pixels and subsequent slot reuse. */
private async void verify_selection_deadline (ImageView view) throws Error {
    yield view.load_bytes_async (response_case (67));
    assert (view.info.image_count == 2 && view.info.image_index == 0 && !view.playing);
    var ready = view.source_texture_for_test ();
    var ready_info = view.info;
    var caller = new Cancellable ();
    var thread = new Thread<void*> ("selection-cancel", () => {
        Thread.usleep (250000);
        caller.cancel ();
        return null;
    });
    try {
        try {
            yield view.select_image_async (1, caller);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (view.info == ready_info && view.source_texture_for_test () == ready &&
                    view.load_state == LoadState.READY && !view.playing);
        }
    } finally {
        thread.join ();
    }
    assert (view.running_selection_for_test () == null &&
            ImageView.active_preparations_for_test () == 0);

    // Forward a late caller cancellation from the private token's deadline signal.
    // The already-recorded deadline must retain its classification.
    var late_caller = new Cancellable ();
    bool finished = false;
    bool timed_out = false;
    int64 started = get_monotonic_time ();
    view.select_image_async.begin (1, late_caller, (source, result) => {
        try {
            view.select_image_async.end (result);
        } catch (ImageError.TIMED_OUT error) {
            timed_out = true;
        } catch (Error error) {
            assert_not_reached ();
        }
        finished = true;
    });
    var running = view.running_selection_for_test ();
    assert (running != null);
    ulong observer = running.connect ((source) => { late_caller.cancel (); });
    int64 deadline = started + 30 * TimeSpan.SECOND;
    while (!finished && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    running.disconnect (observer);
    assert (finished && timed_out && late_caller.is_cancelled () &&
            get_monotonic_time () - started >= 19 * TimeSpan.SECOND);
    assert (view.info == ready_info && view.source_texture_for_test () == ready &&
            view.load_state == LoadState.READY && !view.playing);
    assert (view.running_selection_for_test () == null &&
            ImageView.active_preparations_for_test () == 0);
    yield view.load_bytes_async (response_case (67));
    assert (view.load_state == LoadState.READY && view.info.image_count == 2);
    view.clear ();
}

/** Tests each invalid response and a stalled isolated worker's real deadline. */
private async void verify_invalid_responses (ImageView view) throws Error {
    for (uint8 selector = 0; selector < 42; selector++) {
        if (selector == 8) {
            continue;
        }
        try {
            yield view.load_bytes_async (response_case (selector));
            GLib.error ("Unexpected success for invalid worker response %u", selector);
        } catch (ImageError.INVALID_DATA error) {
            // Trailing data is rejected after the declared payload, not after the global cap.
        }
        assert (view.load_state == LoadState.FAILED && view.info == null);
    }
    foreach (uint8 selector in new uint8[] {46, 47}) {
        try {
            yield view.load_bytes_async (response_case (selector));
            assert_not_reached ();
        } catch (ImageError.DECODER_FAILED error) {
            assert (view.load_state == LoadState.FAILED && view.info == null);
        }
    }
    yield view.load_bytes_async (response_case (48));
    assert (view.info != null && view.info.width == 4097 && view.info.height == 4096 &&
            !view.info.is_hdr && view.load_state == LoadState.READY);
    view.flip_horizontal ();
    view.rotate (1);
    assert (view.flipped_vertical && view.rotation == 90);
    view.clear ();
    try {
        yield view.load_bytes_async (response_case (49));
        assert_not_reached ();
    } catch (ImageError.INVALID_DATA error) {
        assert (view.load_state == LoadState.FAILED && view.info == null);
    }
    foreach (uint8 selector in new uint8[] {50, 51, 52, 53, 57}) {
        yield view.load_bytes_async (response_case (selector));
        assert (view.info != null && view.info.width == 4097 && view.info.height == 4096 &&
                !view.info.is_hdr && view.load_state == LoadState.READY);
        view.clear ();
    }
    foreach (uint8 selector in new uint8[] {54, 55, 58, 59}) {
        try {
            yield view.load_bytes_async (response_case (selector));
            assert_not_reached ();
        } catch (ImageError.INVALID_DATA error) {
            assert (view.load_state == LoadState.FAILED && view.info == null);
        }
    }
    // Check both bytes of RGBA16 alpha, including corruption after the first chunk.
    foreach (uint8 selector in new uint8[] {60, 61, 62}) {
        try {
            yield view.load_bytes_async (response_case (selector));
            assert_not_reached ();
        } catch (ImageError.INVALID_DATA error) {
            assert (view.load_state == LoadState.FAILED && view.info == null);
        }
    }
    foreach (uint8 selector in new uint8[] {63, 64, 65, 66}) {
        yield view.load_bytes_async (response_case (selector));
        assert (view.info != null && view.info.height == 257 &&
                view.info.bit_depth == (selector == 63 || selector == 65 ? 8 : 16) &&
                view.info.has_alpha == (selector >= 65) && view.load_state == LoadState.READY);
        view.clear ();
    }
    yield view.load_bytes_async (response_case (56));
    assert (view.info != null && view.info.width == 8192 && view.info.height == 4097 &&
            !view.info.is_hdr && view.load_state == LoadState.READY);
    view.clear ();
    // A valid payload crossing the chunk boundary must still reach READY.
    yield view.load_bytes_async (response_case (42));
    assert (view.info != null && view.info.width == 257 && view.info.height == 256 &&
            view.info.is_hdr && view.load_state == LoadState.READY);
    view.select_destination_for_test (0);
    var snapshot = new Gtk.Snapshot ();
    view.snapshot (snapshot);
    var node = snapshot.to_node ();
    assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
    var shown = ((Gsk.TextureNode) node).get_texture ();
    size_t stride;
    var fallback = download_color_texture (shown, Gdk.MemoryFormat.R16G16B16A16,
        1, 13, out stride);
    unowned uint8[]? pixels = fallback.get_data ();
    assert (pixels != null && pixels.length >= stride * 256);
    uint16 first = 0;
    uint16 last = 0;
    Memory.copy (&first, &pixels[0], 2);
    Memory.copy (&last, &pixels[255 * (int) stride + 256 * 8], 2);
    assert (first > 62000 && first < 64000 && last == 65535);
    view.select_destination_for_test (-1);
    // Cancel during input transmission, before the header and during a partial payload.
    uint8[] stalled = {45, 8, 43};
    foreach (uint8 selector in stalled) {
        var caller = new Cancellable ();
        var trigger = new TimeoutSource (250);
        int64 cancelled_at = 0;
        trigger.set_callback (() => {
            assert (view.load_state == LoadState.LOADING);
            cancelled_at = get_monotonic_time ();
            caller.cancel ();
            return Source.REMOVE;
        });
        trigger.attach (MainContext.ref_thread_default ());
        try {
            try {
                yield view.load_bytes_async (response_case (selector, selector == 45), caller);
                assert_not_reached ();
            } catch (IOError.CANCELLED error) {
                assert (cancelled_at > 0 && view.load_state == LoadState.EMPTY && view.info == null);
                stdout.printf ("Transport cancellation %u: %" + int64.FORMAT + " us\n",
                    selector, get_monotonic_time () - cancelled_at);
            }
        } finally {
            trigger.destroy ();
        }
    }
    yield verify_preparation_limit ();
    yield verify_slow_stream_admission ();
    verify_hdr_preparation_limit ();
    int64 started = get_monotonic_time ();
    var late_caller = new Cancellable ();
    ulong observer = view.notify["load-state"].connect (() => {
        if (view.load_state == LoadState.FAILED) {
            late_caller.cancel ();
        }
    });
    try {
        yield view.load_bytes_async (response_case (8), late_caller);
        assert_not_reached ();
    } catch (ImageError.TIMED_OUT error) {
        int64 elapsed = get_monotonic_time () - started;
        assert (elapsed >= 19 * TimeSpan.SECOND && elapsed < 30 * TimeSpan.SECOND);
        assert (view.load_state == LoadState.FAILED && view.info == null &&
                late_caller.is_cancelled ());
    } finally {
        view.disconnect (observer);
    }
}

/** Waits for a cancelled earlier callback without accepting an unbounded test hang. */
private async void verify_supersession (ImageView view, Bytes rgb, Bytes? replacement)
                                         throws Error {
    bool old_completed = false;
    bool old_cancelled = false;
    view.load_bytes_async.begin (rgb, null, (source, result) => {
        try {
            view.load_bytes_async.end (result);
        } catch (IOError.CANCELLED error) {
            old_cancelled = true;
        } catch (Error error) {
            stderr.printf ("Superseded request: %s\n", error.message);
        }
        old_completed = true;
    });
    if (replacement != null) {
        yield view.load_bytes_async (replacement);
    } else {
        view.clear ();
    }
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (!old_completed && get_monotonic_time () < deadline) {
        MainContext.default ().iteration (false);
        Thread.usleep (1000);
    }
    assert (old_completed && old_cancelled);
    if (replacement != null) {
        assert (view.load_state == LoadState.READY && view.info.has_alpha);
    } else {
        assert (view.load_state == LoadState.EMPTY && view.info == null);
    }
}

/** Exercises the exact RGBA8 byte ceiling through the real sandbox and mapped renderer. */
private async void verify_maximum_raster (Gtk.Window window, ImageView view) throws Error {
    int count = 8192 * 8192 - 1;
    int runs = count / 62;
    int remainder = count % 62;
    uint8[] encoded = new uint8[14 + 4 + runs + (remainder == 0 ? 0 : 1) + 8];
    uint8[] prefix = {0x71, 0x6f, 0x69, 0x66, 0, 0, 32, 0, 0, 0, 32, 0, 3, 0,
                      0xfe, 255, 0, 0};
    Memory.copy (encoded, prefix, prefix.length);
    for (int index = 0; index < runs; index++) {
        encoded[18 + index] = 253;
    }
    if (remainder != 0) {
        encoded[18 + runs] = (uint8) (191 + remainder);
    }
    encoded[encoded.length - 1] = 1;
    int64 started = get_monotonic_time ();
    yield view.load_bytes_async (new Bytes.take ((owned) encoded));
    assert (view.load_state == LoadState.READY && view.info != null);
    assert (view.info.format == ImageFormat.QOI && view.info.width == 8192 &&
            view.info.height == 8192 && view.info.bit_depth == 8 && !view.info.is_hdr);
    var node = snapshot_view (view);
    assert (node != null);
    var renderer = window.get_renderer ();
    assert (renderer != null);
    Graphene.Rect viewport = Graphene.Rect ();
    viewport.init (0, 0, view.get_width (), view.get_height ());
    var rendered = renderer.render_texture (node, viewport);
    var downloader = new Gdk.TextureDownloader (rendered);
    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t stride;
    var pixels = downloader.download_bytes (out stride);
    unowned uint8[]? data = pixels.get_data ();
    assert (data != null);
    size_t center = (size_t) (rendered.get_height () / 2) * stride +
        (size_t) (rendered.get_width () / 2) * 4;
    assert (data.length > center + 3);
    assert (data[center] >= 250 && data[center + 1] <= 5 &&
            data[center + 2] <= 5 && data[center + 3] == 255);
    int64 elapsed = get_monotonic_time () - started;
    assert (elapsed > 0);
    stdout.printf ("Maximum raster load and render: %" + int64.FORMAT + " us\n", elapsed);
    string status;
    FileUtils.get_contents ("/proc/self/status", out status);
    foreach (string line in status.split ("\n")) {
        if (line.has_prefix ("VmHWM:")) {
            stdout.printf ("Maximum raster consumer peak RSS: %s\n", line.substring (6).strip ());
            view.clear ();
            return;
        }
    }
    throw new IOError.FAILED ("Maximum raster consumer peak RSS unavailable");
}

/** Loads one frozen raster variant through the public isolated API and renders it. */
private async void verify_raster (Gtk.Window window, ImageView view, string root,
                                  string identity, string extension, ImageFormat format,
                                  int width, int height, int depth, bool alpha) throws Error {
    yield view.load_bytes_async (fixture_bytes (root, identity + extension));
    assert (view.load_state == LoadState.READY && view.info != null);
    assert (view.info.format == format && view.info.width == width && view.info.height == height);
    assert (view.info.bit_depth == depth && view.info.has_alpha == alpha && !view.info.is_hdr);
    verify_snapshot (window, view, root, identity);
}

/** Downloads the actual texture in its source RGB state for headless fidelity checks. */
[CCode (cname = "test_color_texture_download", cheader_filename = "test-color-texture.h")]
private extern Bytes download_color_texture (Gdk.Texture texture, Gdk.MemoryFormat format,
    uint primaries, uint transfer, out size_t stride);

/** Exercises large integer HDR through the actual sandbox, native texture and SDR renderer. */
private async void verify_large_hdr (Gtk.Window window, ImageView view, string root,
                                      uint transfer) throws Error {
    string name = transfer == 16 ? "pq" : "hlg";
    {
        // Measure only the production load, fallback and synchronized viewport render.
        view.select_destination_for_test (0);
        var file = File.new_for_path (Path.build_filename (root, "large", name + "16.png"));
        int64 started = get_monotonic_time ();
        yield view.load_async (file);
        assert (view.load_state == LoadState.READY && view.info != null &&
                view.info.format == ImageFormat.PNG && view.info.width == 6000 &&
                view.info.height == 4000 && view.info.bit_depth == 16 && view.info.is_hdr &&
                !view.info.has_alpha);
        var source = view.source_texture_for_test ();
        assert (source != null);
        var node = snapshot_view (view);
        assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
        var fallback = ((Gsk.TextureNode) node).get_texture ();
        assert (fallback != source && fallback.get_width () == 6000 &&
                fallback.get_height () == 4000 && fallback.get_format () == Gdk.MemoryFormat.R16G16B16A16);
        var renderer = window.get_renderer ();
        assert (renderer != null);
        Graphene.Rect bounds = Graphene.Rect ();
        bounds.init (0, 0, view.get_width (), view.get_height ());
        var rendered = renderer.render_texture (node, bounds);
        var downloader = new Gdk.TextureDownloader (rendered);
        downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
        size_t stride;
        var bytes = downloader.download_bytes (out stride);
        int64 elapsed = get_monotonic_time () - started;
        assert (elapsed > 0);
        stdout.printf ("Large HDR %s load and render: %" + int64.FORMAT + " us\n", name, elapsed);
        string status;
        FileUtils.get_contents ("/proc/self/status", out status);
        bool measured = false;
        foreach (string line in status.split ("\n")) {
            if (line.has_prefix ("VmHWM:")) {
                stdout.printf ("Large HDR %s consumer peak RSS: %s\n", name, line.substring (6).strip ());
                measured = true;
                break;
            }
        }
        assert (measured);
        // Validation may download the full source texture. Keep it outside the
        // measured interval and do not carry its high-water mark into the other test.
        unowned uint8[]? pixels = bytes.get_data ();
        assert (pixels != null);
        uint8 previous = 0;
        for (int index = 1; index <= 3; index++) {
            size_t offset = (size_t) (rendered.get_height () * index / 4) * stride +
                (size_t) (rendered.get_width () / 2) * 4;
            assert (pixels.length > offset + 3 && pixels[offset + 3] == 255);
            assert ((int) pixels[offset] - (int) pixels[offset + 1] <= 3 &&
                    (int) pixels[offset + 1] - (int) pixels[offset] <= 3 &&
                    (int) pixels[offset] - (int) pixels[offset + 2] <= 3 &&
                    (int) pixels[offset + 2] - (int) pixels[offset] <= 3);
            if (index == 1) {
                assert (pixels[offset] <= 5);
            } else if (index == 2) {
                assert (pixels[offset] > previous + 5 && pixels[offset] < 250);
            } else {
                assert (pixels[offset] >= 250 && pixels[offset] > previous);
            }
            previous = pixels[offset];
        }
        {
            size_t source_stride;
            var source_bytes = download_color_texture (source, Gdk.MemoryFormat.R16G16B16A16,
                9, transfer, out source_stride);
            unowned uint8[]? source_pixels = source_bytes.get_data ();
            assert (source_pixels != null && source_pixels.length >= source_stride * 3999 + 6000 * 8);
            uint16[] expected = {0, 32768, 65535};
            for (int index = 0; index < 3; index++) {
                size_t offset = (size_t) (index == 0 ? 0 : index == 1 ? 2000 : 3999) * source_stride;
                for (int channel = 0; channel < 4; channel++) {
                    uint16 sample = 0;
                    Memory.copy (&sample, &source_pixels[offset + channel * 2], 2);
                    assert (sample == (channel == 3 ? 65535 : expected[index]));
                }
            }
        }
        view.select_destination_for_test (1);
        var direct = new Gtk.Snapshot ();
        view.snapshot (direct);
        node = direct.to_node ();
        assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE &&
                ((Gsk.TextureNode) node).get_texture () == source);
        view.select_destination_for_test (-1);
    }
    view.clear ();
    assert (ImageView.active_preparations_for_test () == 0);
    if (transfer != 16) {
        return;
    }
    var request = new Cancellable ();
    var cancel_file = File.new_for_path (Path.build_filename (root, "large", "pq16.png"));
    bool cancelled = false;
    hold_fallback_strips (true);
    try {
        view.load_async.begin (cancel_file, request, (obj, result) => {
            try {
                view.load_async.end (result);
                assert_not_reached ();
            } catch (IOError.CANCELLED error) {
                cancelled = true;
            } catch (Error error) {
                assert_not_reached ();
            }
        });
        int64 deadline = get_monotonic_time () + 20 * TimeSpan.SECOND;
        while (held_fallback_strips () != 1 && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (held_fallback_strips () == 1 && view.load_state == LoadState.LOADING);
        request.cancel ();
        deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
        while (!cancelled && get_monotonic_time () < deadline) {
            MainContext.default ().iteration (false);
            Thread.usleep (1000);
        }
        assert (cancelled && held_fallback_strips () == 0 &&
                ImageView.active_preparations_for_test () == 0 &&
                view.load_state == LoadState.EMPTY && view.info == null);
    } finally {
        hold_fallback_strips (false);
    }
}

/** Checks exact fallback pixels against the former per-strip GDK conversion path. */
[CCode (cname = "test_color_texture_fallbacks", cheader_filename = "test-color-texture.h")]
private extern void verify_fallback_conversions ();

/** Checks HDR source metadata, native texture precision, color state and stored pixels. */
private async void verify_modern (Gtk.Window window, ImageView view, string root,
    string identity, string extension, ImageFormat format, int width, int height,
    int depth, bool alpha, bool hdr, uint primaries, uint transfer, int storage,
    int reference_channels, double tolerance) throws Error {
    yield view.load_bytes_async (fixture_bytes (root, identity + extension));
    assert (view.info != null && view.load_state == LoadState.READY);
    assert (view.info.format == format && view.info.width == width && view.info.height == height);
    assert (view.info.bit_depth == depth && view.info.has_alpha == alpha && view.info.is_hdr == hdr);
    var texture = view.source_texture_for_test ();
    assert (texture != null);
    var layout = storage == 32 ? Gdk.MemoryFormat.R32G32B32A32_FLOAT :
        storage == 16 ? Gdk.MemoryFormat.R16G16B16A16 : Gdk.MemoryFormat.R8G8B8A8;
    size_t stride;
    var actual = download_color_texture (texture, layout, primaries, transfer, out stride);
    unowned uint8[]? samples = actual.get_data ();
    uint8[] oracle;
    FileUtils.get_data (Path.build_filename (root, "pixels", identity + "-0.bin"), out oracle);
    int sample_bytes = storage / 8;
    assert (oracle.length == width * height * reference_channels * sample_bytes && samples != null);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            for (int c = 0; c < reference_channels; c++) {
                int offset = (int) ((size_t) y * stride) + (x * 4 + c) * sample_bytes;
                int reference = ((y * width + x) * reference_channels + c) * sample_bytes;
                // On little-endian Debian, float oracles are directly represented as IEEE bytes.
                if (storage == 32) {
                    float value = 0;
                    float expected = 0;
                    Memory.copy (&value, &samples[offset], 4);
                    Memory.copy (&expected, &oracle[reference], 4);
                    assert ((double) value >= expected - tolerance && (double) value <= expected + tolerance);
                } else if (storage == 16) {
                    uint16 value = 0;
                    Memory.copy (&value, &samples[offset], 2);
                    int expected = oracle[reference] | ((int) oracle[reference + 1] << 8);
                    assert ((double) value >= expected - tolerance && (double) value <= expected + tolerance);
                } else {
                    assert ((double) samples[offset] >= oracle[reference] - tolerance &&
                            (double) samples[offset] <= oracle[reference] + tolerance);
                }
            }
        }
    }
    // Also exercise the actual mapped widget snapshot, without claiming physical HDR output.
    var painted = snapshot_view (view);
    assert (painted != null && window.get_renderer () != null);
}

/** Checks color-managed SDR and reconstructed HDR with a mapped widget. */
private async void verify_color_sources (ImageView view, string root) throws Error {
    stdout.printf ("Checking ProPhoto PNG presentation\n");
    yield view.load_bytes_async (fixture_bytes (root, "png-prophoto.png"));
    assert (view.info != null && !view.info.is_hdr);
    var source = view.source_texture_for_test ();
    assert (source != null);
    size_t stride;
    var samples = download_color_texture (source, Gdk.MemoryFormat.R32G32B32A32_FLOAT,
        1, 8, out stride);
    assert (samples.get_size () >= stride && snapshot_view (view) != null);
    view.select_destination_for_test (1);
    var sdr_snapshot = new Gtk.Snapshot ();
    view.snapshot (sdr_snapshot);
    var sdr_node = sdr_snapshot.to_node ();
    assert (sdr_node != null && sdr_node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
    assert (((Gsk.TextureNode) sdr_node).get_texture () == source);
    view.select_destination_for_test (-1);
    uint8[] encoded;
    FileUtils.get_data (Path.build_filename (root, "color", "avif-gainmap.avif"), out encoded);
    stdout.printf ("Checking AVIF gain-map presentation\n");
    yield view.load_bytes_async (new Bytes.take ((owned) encoded));
    assert (view.info != null && view.info.is_hdr && view.info.width == 4 && view.info.height == 2);
    source = view.source_texture_for_test ();
    assert (source != null);
    samples = download_color_texture (source, Gdk.MemoryFormat.R32G32B32A32_FLOAT,
        9, 8, out stride);
    unowned uint8[]? pixels = samples.get_data ();
    assert (pixels != null && pixels.length >= 16);
    float highlight = 0;
    Memory.copy (&highlight, &pixels[0], 4);
    assert (highlight > 2.30f && highlight < 2.32f);
    // A higher-priority idle must run while the fallback task is awaiting completion.
    var request = new Cancellable ();
    var trigger = new IdleSource ();
    bool dispatched = false;
    trigger.set_priority (Priority.HIGH);
    trigger.set_callback (() => {
        dispatched = true;
        request.cancel ();
        return Source.REMOVE;
    });
    trigger.attach (MainContext.ref_thread_default ());
    try {
        yield ImageView.prepare_fallback_for_test (source, samples, stride, request);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (dispatched && view.source_texture_for_test () == source);
    } finally {
        trigger.destroy ();
    }
    view.select_destination_for_test (0);
    var direct = new Gtk.Snapshot ();
    view.snapshot (direct);
    var node = direct.to_node ();
    assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
    var shown = ((Gsk.TextureNode) node).get_texture ();
    assert (shown != source);
    var fallback = download_color_texture (shown, Gdk.MemoryFormat.R16G16B16A16,
        1, 13, out stride);
    unowned uint8[]? rendered = fallback.get_data ();
    assert (rendered != null && rendered.length >= 8);
    uint16 red = 0;
    uint16 alpha = 0;
    Memory.copy (&red, &rendered[0], 2);
    Memory.copy (&alpha, &rendered[6], 2);
    assert (red > 64000 && alpha == 65535);
    view.select_destination_for_test (1);
    direct = new Gtk.Snapshot ();
    view.snapshot (direct);
    node = direct.to_node ();
    assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
    assert (((Gsk.TextureNode) node).get_texture () == source);
    view.select_destination_for_test (0);
    direct = new Gtk.Snapshot ();
    view.snapshot (direct);
    node = direct.to_node ();
    assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
    assert (((Gsk.TextureNode) node).get_texture () == shown);
    assert (view.source_texture_for_test () == source && view.info.is_hdr);
    view.select_destination_for_test (-1);
    assert (snapshot_view (view) != null);

    // Exercise native ISO HEIF reconstruction through the installed pixel contract.
    FileUtils.get_data (Path.build_filename (root, "color", "heif-icc12-alpha-rotated.heif"),
        out encoded);
    yield view.load_bytes_async (new Bytes.take ((owned) encoded));
    assert (view.info != null && view.info.format == ImageFormat.HEIF && view.info.is_hdr);
    assert (view.info.width == 2 && view.info.height == 4 && view.info.bit_depth == 12 &&
        view.info.has_alpha);
    source = view.source_texture_for_test ();
    assert (source != null);
    samples = download_color_texture (source, Gdk.MemoryFormat.R32G32B32A32_FLOAT,
        9, 8, out stride);
    unowned uint8[]? heif_pixels = samples.get_data ();
    assert (heif_pixels != null && (size_t) heif_pixels.length >= 3 * stride + 32);
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 2; x++) {
            int offset = (int) ((size_t) y * stride) + x * 16;
            float value = 0;
            float opacity = 0;
            Memory.copy (&value, &heif_pixels[offset], 4);
            Memory.copy (&opacity, &heif_pixels[offset + 12], 4);
            double expected = 4 * Math.pow (((2048 + 3 - y + x * 4) / 4095.0 + 0.055) /
                1.055, 2.4);
            double expected_alpha = (500 + 257 * (3 - y) + 11 * x) / 4095.0;
            assert (Math.fabs (value - expected) < 0.003 &&
                Math.fabs (opacity - expected_alpha) < 0.0001);
        }
    }
    assert (snapshot_view (view) != null);
}

/** Exercises every new family with the existing numerical fixtures through ImageView. */
private async void verify_modern_formats (Gtk.Window window, ImageView view, string root) throws Error {
    yield verify_modern (window, view, root, "png-pq16", ".png", ImageFormat.PNG,
        32, 32, 16, false, true, 9, 16, 16, 4, 0);
    yield verify_modern (window, view, root, "png-hlg16", ".png", ImageFormat.PNG,
        32, 32, 16, false, true, 9, 18, 16, 4, 0);
    yield verify_modern (window, view, root, "tiff-float", ".tiff", ImageFormat.TIFF,
        32, 32, 32, false, true, 1, 8, 32, 3, 0.0001);
    yield verify_modern (window, view, root, "avif-sdr", ".avif", ImageFormat.AVIF,
        32, 32, 8, false, false, 1, 13, 8, 4, 10);
    yield verify_modern (window, view, root, "avif-alpha", ".avif", ImageFormat.AVIF,
        32, 32, 8, true, false, 1, 13, 8, 4, 10);
    yield verify_modern (window, view, root, "avif-pq", ".avif", ImageFormat.AVIF,
        32, 32, 10, false, true, 9, 16, 16, 4, 100);
    yield verify_modern (window, view, root, "avif-hlg", ".avif", ImageFormat.AVIF,
        32, 32, 10, false, true, 9, 18, 16, 4, 100);
    yield verify_modern (window, view, root, "heif-uncompressed", ".heif", ImageFormat.HEIF,
        32, 32, 8, false, false, 1, 13, 8, 4, 0);
    yield verify_modern (window, view, root, "jxl-lossless", ".jxl", ImageFormat.JXL,
        32, 32, 8, false, false, 1, 13, 8, 4, 0);
    yield verify_modern (window, view, root, "jxl-hdr", ".jxl", ImageFormat.JXL,
        32, 32, 32, false, true, 1, 8, 32, 3, 0.0001);
    yield verify_modern (window, view, root, "exr-float", ".exr", ImageFormat.EXR,
        32, 32, 32, false, true, 1, 8, 32, 3, 0.0001);
    yield verify_modern (window, view, root, "exr-half", ".exr", ImageFormat.EXR,
        16, 8, 16, false, true, 1, 8, 32, 3, 0.0001);
    yield verify_modern (window, view, root, "radiance-rgbe", ".hdr", ImageFormat.RADIANCE,
        32, 32, 8, false, true, 1, 8, 32, 3, 0.001);
    yield verify_modern (window, view, root, "pfm-le", ".pfm", ImageFormat.PFM,
        32, 32, 32, false, true, 1, 8, 32, 3, 0.0001);
    yield verify_modern (window, view, root, "pfm-be", ".pfm", ImageFormat.PFM,
        32, 32, 32, false, true, 1, 8, 32, 3, 0.0001);
    yield verify_modern (window, view, root, "ultra-hdr-gain-map", ".jpg", ImageFormat.ULTRA_HDR,
        32, 32, 8, false, true, 1, 8, 32, 3, 0.03);
}

/** Exercises the compact reader-specific HDR and modern regression corpus. */
private async void verify_modern_regressions (Gtk.Window window, ImageView view,
                                              string root) throws Error {
    var supplemental = Path.build_filename (root, "modern");
    yield verify_modern (window, view, supplemental, "jxl-alpha16", ".jxl", ImageFormat.JXL,
        16, 8, 16, true, false, 1, 13, 16, 4, 0);
    yield verify_modern (window, view, supplemental, "jxl-lossy", ".jxl", ImageFormat.JXL,
        16, 8, 8, false, false, 1, 13, 8, 4, 2);
    yield verify_modern (window, view, supplemental, "jxl-pq", ".jxl", ImageFormat.JXL,
        16, 8, 16, false, true, 9, 16, 16, 4, 2);
    yield verify_modern (window, view, supplemental, "jxl-hlg", ".jxl", ImageFormat.JXL,
        16, 8, 16, false, true, 9, 18, 16, 4, 2);
    yield verify_modern (window, view, supplemental, "heif-alpha", ".heif", ImageFormat.HEIF,
        16, 8, 8, true, false, 1, 13, 8, 4, 0);
    yield verify_modern (window, view, supplemental, "exr-tiled-window", ".exr", ImageFormat.EXR,
        4, 3, 16, true, true, 1, 8, 32, 4, 0.0001);
    yield verify_modern (window, view, supplemental, "ultra-hdr-oriented", ".jpg",
        ImageFormat.ULTRA_HDR, 32, 64, 8, false, true, 1, 8, 32, 3, 0.03);
}

/** Checks generated HEVC still images through the same installed ImageView and GDK path. */
private async void verify_hevc_formats (Gtk.Window window, ImageView view,
                                        string root) throws Error {
    yield verify_modern (window, view, root, "heif-hevc", ".heic", ImageFormat.HEIF,
        64, 32, 8, false, false, 1, 13, 8, 4, 0);
    yield verify_modern (window, view, root, "heif-pq", ".heic", ImageFormat.HEIF,
        32, 32, 10, false, true, 9, 16, 16, 4, 150);
    yield verify_modern (window, view, root, "heif-hlg", ".heic", ImageFormat.HEIF,
        32, 32, 10, false, true, 9, 18, 16, 4, 150);
}

/** Exercises all eight reader families and the new precision and orientation paths. */
private async void verify_rasters (Gtk.Window window, ImageView view, string root) throws Error {
    yield verify_raster (window, view, root, "jpeg-baseline", ".jpg", ImageFormat.JPEG,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "jpeg-orientation-odd", ".jpg", ImageFormat.JPEG,
                         13, 17, 8, false);
    yield verify_raster (window, view, root, "jpeg-cmyk", ".jpg", ImageFormat.JPEG,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "png-indexed", ".png", ImageFormat.PNG,
                         32, 32, 2, false);
    yield verify_raster (window, view, root, "png-gray-odd", ".png", ImageFormat.PNG,
                         17, 13, 8, false);
    yield verify_raster (window, view, root, "png-interlaced", ".png", ImageFormat.PNG,
                         17, 13, 8, false);
    yield verify_raster (window, view, root, "png-sdr16", ".png", ImageFormat.PNG,
                         32, 32, 16, false);
    yield verify_raster (window, view, root, "png-alpha16", ".png", ImageFormat.PNG,
                         17, 13, 16, true);
    yield verify_raster (window, view, root, "tiff-rgb", ".tiff", ImageFormat.TIFF,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "tiff-tiled16", ".tiff", ImageFormat.TIFF,
                         17, 13, 16, true);
    yield verify_raster (window, view, root, "webp-lossless", ".webp", ImageFormat.WEBP,
                         32, 32, 8, true);
    yield verify_raster (window, view, root, "webp-lossy", ".webp", ImageFormat.WEBP,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "gif-static", ".gif", ImageFormat.GIF,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "bmp-indexed", ".bmp", ImageFormat.BMP,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "bmp-rgb-odd", ".bmp", ImageFormat.BMP,
                         17, 13, 8, false);
    yield verify_raster (window, view, root, "qoi-rgb", ".qoi", ImageFormat.QOI,
                         32, 32, 8, false);
    yield verify_raster (window, view, root, "qoi-alpha", ".qoi", ImageFormat.QOI,
                         32, 32, 8, true);
    yield verify_raster (window, view, root, "tga-rle-alpha", ".tga", ImageFormat.TGA,
                         32, 32, 8, true);
    yield verify_raster (window, view, root, "tga-gray", ".tga", ImageFormat.TGA,
                         17, 13, 8, false);
}

/** Exercises every new legacy family through the existing mapped widget texture contract. */
private async void verify_legacy (Gtk.Window window, ImageView view, string root) throws Error {
    yield verify_raster (window, view, root, "pbm-odd", ".pbm", ImageFormat.PBM, 17, 13, 1, false);
    yield verify_raster (window, view, root, "pgm-16", ".pgm", ImageFormat.PGM, 17, 13, 16, false);
    yield verify_raster (window, view, root, "ppm-16", ".ppm", ImageFormat.PPM, 17, 13, 16, false);
    yield verify_raster (window, view, root, "pam-alpha", ".pam", ImageFormat.PAM, 32, 32, 8, true);
    yield verify_raster (window, view, root, "pcx-odd", ".pcx", ImageFormat.PCX, 17, 13, 8, false);
    yield verify_raster (window, view, root, "xbm-odd", ".xbm", ImageFormat.XBM, 17, 13, 1, false);
    yield verify_raster (window, view, root, "xpm-indexed", ".xpm", ImageFormat.XPM, 32, 32, 8, false);
    yield verify_raster (window, view, root, "wbmp-mono", ".wbmp", ImageFormat.WBMP, 32, 32, 1, false);
    yield verify_raster (window, view, root, "farbfeld-alpha", ".ff", ImageFormat.FARBFELD, 32, 32, 16, true);
}

/** Checks each new texture and icon family through the existing mapped widget. */
private async void verify_texture_formats (Gtk.Window window, ImageView view,
    string root) throws Error {
    yield verify_raster (window, view, root, "dds-rgba", ".dds", ImageFormat.DDS,
        32, 32, 8, true);
    yield verify_raster (window, view, root, "ktx-rgba", ".ktx", ImageFormat.KTX,
        32, 32, 8, true);
    yield verify_raster (window, view, root, "ktx2-zlib", ".ktx2", ImageFormat.KTX2,
        32, 32, 8, true);
    yield verify_raster (window, view, root, "ico-png", ".ico", ImageFormat.ICO,
        32, 32, 8, true);
    yield verify_raster (window, view, root, "icns-png", ".icns", ImageFormat.ICNS,
        32, 32, 8, true);
    yield verify_raster (window, view, root, "astc-ldr", ".astc", ImageFormat.ASTC,
        32, 32, 8, true);
    yield verify_modern (window, view, root, "dds-float", ".dds", ImageFormat.DDS,
        16, 8, 16, true, true, 1, 8, 32, 4, 0);
    yield verify_modern (window, view, root, "astc-hdr", ".astc", ImageFormat.ASTC,
        32, 32, 16, true, true, 1, 8, 32, 4, 0);
}

/** Exercises the seven additional families through the mapped, sandboxed widget. */
private async void verify_additional_formats (Gtk.Window window, ImageView view,
                                              string root) throws Error {
    yield verify_raster (window, view, root, "jp2-lossless", ".jp2", ImageFormat.JP2,
        32, 32, 8, false);
    yield verify_raster (window, view, root, "j2k-lossless", ".j2k", ImageFormat.J2K,
        32, 32, 8, false);
    yield verify_raster (window, view, root, "psd-layered", ".psd", ImageFormat.PSD,
        32, 24, 8, false);
    yield verify_raster (window, view, root, "psb-layered", ".psb", ImageFormat.PSB,
        32, 24, 8, false);
    yield verify_raster (window, view, root, "svg-rectangles", ".svg", ImageFormat.SVG,
        32, 32, 8, false);
    yield verify_raster (window, view, root, "svgz-rectangles", ".svgz", ImageFormat.SVGZ,
        32, 32, 8, false);
    yield view.load_bytes_async (fixture_bytes (root, "raw-synthetic-dng.dng"));
    assert (view.info != null && view.info.format == ImageFormat.RAW &&
        view.info.width == 128 && view.info.height == 128 && view.info.bit_depth == 16 &&
        !view.info.has_alpha && !view.info.is_hdr);
    var texture = view.source_texture_for_test ();
    assert (texture != null && texture.get_format () == Gdk.MemoryFormat.R16G16B16A16);
    size_t stride;
    var actual = download_color_texture (texture, Gdk.MemoryFormat.R16G16B16A16,
        1, 1, out stride);
    unowned uint8[]? pixels = actual.get_data ();
    uint8[] oracle;
    FileUtils.get_data (Path.build_filename (root, "pixels", "raw-synthetic-dng-0.bin"),
        out oracle);
    assert (pixels != null && oracle.length == 128 * 128 * 4);
    for (int y = 0; y < 128; y++) {
        for (int x = 0; x < 128 * 4; x++) {
            int offset = (int) ((size_t) y * stride) + x * 2;
            uint16 sample = 0;
            Memory.copy (&sample, &pixels[offset], 2);
            int delta = (sample >> 8) - oracle[y * 128 * 4 + x];
            assert (delta >= -1 && delta <= 1);
        }
    }
    assert (snapshot_view (view) != null);
}

/** Verifies that source precision does not select the GTK pixel storage layout. */
private async void verify_precision (Gtk.Window window, ImageView view, string root,
                                     string filename, string oracle_name, ImageFormat format,
                                     int depth, int sample_bytes, bool alpha) throws Error {
    var path = Path.build_filename (root, "raster", filename);
    yield view.load_async (File.new_for_path (path));
    assert (view.load_state == LoadState.READY && view.info != null);
    assert (view.info.format == format && view.info.bit_depth == depth &&
            view.info.has_alpha == alpha && !view.info.is_hdr);
    uint8[] oracle;
    FileUtils.get_data (Path.build_filename (root, "raster", oracle_name), out oracle);
    verify_pixel_snapshot (window, view, oracle, sample_bytes);
    if (sample_bytes == 2) {
        var snapshot = new Gtk.Snapshot ();
        view.snapshot (snapshot);
        var node = snapshot.to_node ();
        assert (node != null && node.get_node_type () == Gsk.RenderNodeType.TEXTURE_NODE);
        var texture = ((Gsk.TextureNode) node).get_texture ();
        var downloader = new Gdk.TextureDownloader (texture);
        downloader.set_format (Gdk.MemoryFormat.R16G16B16A16);
        size_t stride;
        var pixels = downloader.download_bytes (out stride);
        unowned uint8[]? data = pixels.get_data ();
        assert (data != null && stride >= (size_t) view.info.width * 8);
        assert (pixels.get_size () >= stride * (size_t) (view.info.height - 1) +
                (size_t) view.info.width * 8);
        // Compare native-endian texture samples to the little-endian reference.
        for (int y = 0; y < view.info.height; y++) {
            for (int x = 0; x < view.info.width * 4; x++) {
                size_t offset = (size_t) y * stride + (size_t) x * 2;
                int expected = (y * view.info.width * 4 + x) * 2;
                uint16 actual_value = (uint16) (data[(int) offset] |
                    ((uint16) data[(int) offset + 1] << 8));
                actual_value = uint16.from_little_endian (actual_value);
                uint16 expected_value = (uint16) (oracle[expected] |
                    ((uint16) oracle[expected + 1] << 8));
                assert (actual_value == expected_value);
            }
        }
    }
}

/** Measures publication to mapped painting before checking a rendered center pixel. */
private void record_sequence_sample (Gtk.Window window, ImageView view, int64 ready_us) {
    assert (view.info != null && view.load_state == LoadState.READY);
    var started = get_monotonic_time ();
    var node = snapshot_view (view);
    var paint_us = get_monotonic_time () - started;
    assert (node != null);
    var renderer = window.get_renderer ();
    assert (renderer != null);
    Graphene.Rect viewport = Graphene.Rect ();
    viewport.init (0, 0, view.get_width (), view.get_height ());
    var rendered = renderer.render_texture (node, viewport);
    var downloader = new Gdk.TextureDownloader (rendered);
    downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t stride;
    var pixels = downloader.download_bytes (out stride);
    unowned uint8[]? data = pixels.get_data ();
    assert (data != null);
    size_t offset = (size_t) (rendered.get_height () / 2) * stride +
        (size_t) (rendered.get_width () / 2) * 4;
    assert (offset + 4 <= pixels.get_size ());
    stdout.printf ("SEQUENCE %d %d %d %d %u %u %" + int64.FORMAT + " %" +
                   int64.FORMAT + " %u %u %u %u\n",
                   view.info.image_index, view.info.image_count, view.info.width,
                   view.info.height, view.info.frame_duration_ms, view.info.play_count,
                   ready_us, paint_us, (uint) data[offset], (uint) data[offset + 1],
                   (uint) data[offset + 2], (uint) data[offset + 3]);
}

/** Reads one positive Linux process-memory observation in KiB. */
private int64 sequence_rss (string key) throws Error {
    string status;
    FileUtils.get_contents ("/proc/self/status", out status);
    foreach (var line in status.split ("\n")) {
        if (line.has_prefix (key)) {
            var value = int64.parse (line.substring (key.length).strip ().split (" ")[0]);
            if (value > 0) {
                return value;
            }
        }
    }
    throw new IOError.FAILED ("Sequence consumer memory observation unavailable");
}

/** Exercises automatic AVIF range ownership, cache consumption and explicit invalidation. */
private async void verify_avif_lookahead (ImageView view) throws Error {
    for (int scenario = 0; scenario < 3; scenario++) {
        int stop_index = scenario == 1 ? 2 : 1;
        bool manual = scenario == 2;
        yield view.select_image_async (0);
        int step = 0;
        bool manual_done = false;
        var completion = new TimeoutSource (5000);
        completion.set_callback (() => {
            verify_avif_lookahead.callback ();
            return Source.REMOVE;
        });
        var handler = view.notify["info"].connect (() => {
            if (manual && step == stop_index) {
                return; // Ignore the explicit return to frame zero.
            }
            step++;
            assert (view.info.image_index == step);
            assert (view.avif_lookahead_for_test () == 2 - step);
            if (step == stop_index) {
                if (manual) {
                    // Issue an explicit selection while the unread frame still belongs
                    // to playback, before the next automatic timer can consume it.
                    view.select_image_async.begin (0, null, (obj, result) => {
                        try {
                            view.select_image_async.end (result);
                            manual_done = true;
                        } catch (Error error) {
                            assert_not_reached ();
                        }
                        completion.set_ready_time (0);
                    });
                } else {
                    view.pause ();
                    assert (view.avif_lookahead_for_test () == 0);
                    completion.set_ready_time (0);
                }
            }
        });
        completion.attach (MainContext.ref_thread_default ());
        view.play ();
        yield;
        completion.destroy ();
        view.disconnect (handler);
        if (manual) {
            assert (manual_done && view.info.image_index == 0 && !view.playing &&
                    view.avif_lookahead_for_test () == 0);
        }
        view.pause ();
        assert (step == stop_index && view.avif_lookahead_for_test () == 0);
    }
    yield view.select_image_async (1);
    assert (view.info.image_index == 1 && !view.playing &&
            view.avif_lookahead_for_test () == 0);
}

/** Profiles manual traversal and bounded continuous playback across a wrap. */
private async void verify_sequence_profile (Gtk.Window window, ImageView view,
                                            string path) throws Error {
    wait_for_mapping (view);
    uint8[] encoded;
    FileUtils.get_data (path, out encoded);
    var pause_handler = view.notify["playing"].connect (() => {
        if (view.playing) {
            view.pause ();
        }
    });
    var started = get_monotonic_time ();
    try {
        yield view.load_bytes_async (new Bytes.take ((owned) encoded));
    } finally {
        view.disconnect (pause_handler);
    }
    assert (view.info != null && !view.playing && view.info.image_index == 0);
    record_sequence_sample (window, view, get_monotonic_time () - started);
    int count = view.info.image_count;
    int[] indices = {count / 2, count - 1, 0};
    foreach (var index in indices) {
        started = get_monotonic_time ();
        yield view.select_image_async (index);
        assert (view.info.image_index == index && !view.playing);
        record_sequence_sample (window, view, get_monotonic_time () - started);
    }
    int64 observed_peak = 0;
    if (view.info.is_animated) {
        assert (count >= 32);
        started = get_monotonic_time ();
        yield view.select_image_async (count - 8);
        record_sequence_sample (window, view, get_monotonic_time () - started);
        int step = 0;
        int painted_step = 0;
        int64 last_advance_us = 0;
        int64 playback_limit_us = 180 * TimeSpan.SECOND;
        var clock = view.get_frame_clock ();
        assert (clock != null);
        observed_peak = sequence_rss ("VmRSS:");
        stdout.printf ("SEQUENCE_MEMORY 0 %" + int64.FORMAT + "\n", observed_peak);
        var advance_handler = view.notify["info"].connect (() => {
            step++;
            assert (view.info != null && view.info.image_index == (count - 8 + step) % count);
            last_advance_us = get_monotonic_time () - started;
            stdout.printf ("SEQUENCE_ADVANCE %d %d %" + int64.FORMAT + "\n",
                           step, view.info.image_index, last_advance_us);
            if (step % 8 == 0) {
                try {
                    var rss = sequence_rss ("VmRSS:");
                    if (rss > observed_peak) {
                        observed_peak = rss;
                    }
                    stdout.printf ("SEQUENCE_MEMORY %d %" + int64.FORMAT + "\n", step, rss);
                } catch (Error error) {
                    stderr.printf ("%s\n", error.message);
                    assert_not_reached ();
                }
            }
            if (step == 32) {
                view.pause ();
            }
        });
        var paint_handler = clock.after_paint.connect (() => {
            if (step > painted_step) {
                painted_step = step;
                stdout.printf ("SEQUENCE_PAINT %d %" + int64.FORMAT + "\n",
                               step, get_monotonic_time () - started);
            }
        });
        // Let the normal main context service decoder I/O and rendering without
        // sleeping between dispatches. Resume once on stop or the original deadline.
        var completion = new TimeoutSource ((uint) (playback_limit_us / TimeSpan.MILLISECOND));
        completion.set_callback (() => {
            verify_sequence_profile.callback ();
            return Source.REMOVE;
        });
        var stopped_handler = view.notify["playing"].connect (() => {
            if (!view.playing) {
                completion.set_ready_time (0);
            }
        });
        started = get_monotonic_time ();
        completion.set_ready_time (started + playback_limit_us);
        completion.attach (MainContext.ref_thread_default ());
        view.play ();
        if (!view.playing) {
            // Even a synchronous refusal to start must resume and fail closed.
            completion.set_ready_time (0);
        }
        yield;
        completion.destroy ();
        view.disconnect (stopped_handler);
        view.disconnect (advance_handler);
        view.pause ();
        try {
            // A ready timeout may dispatch after a late publication. Check the
            // recorded publication, not the later cleanup or final paint time.
            if (step != 32 || last_advance_us > playback_limit_us) {
                throw new IOError.FAILED ("Playback stopped or exceeded the measurement deadline");
            }
            record_sequence_sample (window, view, get_monotonic_time () - started);
            assert (painted_step == 32);
        } finally {
            clock.disconnect (paint_handler);
        }
    }
    // Linux RSS accounting can fluctuate; retain every observed value as a peak floor.
    var kernel_peak = sequence_rss ("VmHWM:");
    var peak = observed_peak > kernel_peak ? observed_peak : kernel_peak;
    stdout.printf ("SEQUENCE_RSS %" + int64.FORMAT + " kB\n", peak);
}

/** Exercises the installed or build-tree API, including real sandboxed loading. */
private async void verify_loading (string root, string mode) throws Error {
    if (mode == "fallback-conversions") {
        verify_fallback_conversions ();
        return;
    }
    var window = new Gtk.Window ();
    window.title = "ImageView loading and rendering test";
    window.set_default_size (640, 480);
    var view = new ImageView ();
    window.child = view;
    window.present ();
    try {
        if (mode == "sequence-profile") {
            yield verify_sequence_profile (window, view, root);
            return;
        }
        if (mode == "maximum-raster") {
            yield verify_maximum_raster (window, view);
            return;
        }
        if (mode == "large-hdr" || mode == "large-hlg") {
            yield verify_large_hdr (window, view, root, mode == "large-hdr" ? (uint) 16 : (uint) 18);
            return;
        }
        if (mode == "apple-gain-map") {
            uint8[] encoded;
            FileUtils.get_data (root, out encoded);
            yield view.load_bytes_async (new Bytes.take ((owned) encoded));
            assert (view.load_state == LoadState.READY && view.info != null);
            assert (view.info.format == ImageFormat.HEIF && view.info.is_hdr &&
                view.info.width == 4 && view.info.height == 2 && view.info.bit_depth == 8 &&
                !view.info.has_alpha);
            return;
        }
        if (mode == "hevc") {
            yield verify_hevc_formats (window, view, root);
            return;
        }
        if (mode == "hdr-admission") {
            // Fresh process: measure the existing actual HDR admission workload
            // without peak RSS from unrelated rendering and malformed-input tests.
            int64 started = get_monotonic_time ();
            verify_hdr_preparation_limit ();
            int64 elapsed_us = get_monotonic_time () - started;
            stdout.printf ("Concurrent HDR elapsed: %" + int64.FORMAT + " us\n", elapsed_us);
            string status;
            FileUtils.get_contents ("/proc/self/status", out status);
            foreach (string line in status.split ("\n")) {
                if (line.has_prefix ("VmHWM:")) {
                    stdout.printf ("Peak concurrent HDR consumer RSS: %s\n",
                                   line.substring (6).strip ());
                    return;
                }
            }
            throw new IOError.FAILED ("Concurrent HDR consumer peak RSS unavailable");
        }
        var rgb = fixture_bytes (root, "png-rgb.png");
        var alpha = fixture_bytes (root, "png-alpha.png");
        assert (view.load_state == LoadState.EMPTY && view.info == null);
        if (mode == "missing-worker") {
            try {
                yield view.load_bytes_async (rgb);
                assert_not_reached ();
            } catch (ImageError.DECODER_FAILED error) {
                assert (view.load_state == LoadState.FAILED && view.info == null);
            }
            return;
        }
        if (mode == "invalid-response") {
            yield verify_invalid_responses (view);
            return;
        }
        if (mode == "selection-deadline") {
            yield verify_selection_deadline (view);
            yield verify_indexed_request_routing (view);
            yield verify_avif_range_responses (view);
            return;
        }
        yield verify_input_allocation_failures (view);
        var file = File.new_for_path (Path.build_filename (root, "images", "png-rgb.png"));
        yield view.load_async (file);
        assert (view.load_state == LoadState.READY && view.info != null);
        assert (view.info.format == ImageFormat.PNG && view.info.width == 32);
        assert (view.info.height == 32 && view.info.bit_depth == 8);
        assert (!view.info.has_alpha && !view.info.is_hdr);
        verify_snapshot (window, view, root, "png-rgb");
        yield verify_input_transport ();
        var stream = new MemoryInputStream.from_bytes (alpha);
        yield view.load_stream_async (stream);
        assert (!stream.is_closed () && view.info.has_alpha);
        verify_snapshot (window, view, root, "png-alpha");
        yield view.load_bytes_async (fixture_bytes (root, "png-single-pixel.png"));
        verify_snapshot (window, view, root, "png-single-pixel");
        stdout.printf ("Checking raster fixtures\n");
        yield verify_rasters (window, view, root);
        stdout.printf ("Checking legacy fixtures\n");
        yield verify_legacy (window, view, root);
        stdout.printf ("Checking texture fixtures\n");
        yield verify_texture_formats (window, view, root);
        stdout.printf ("Checking additional formats\n");
        yield verify_additional_formats (window, view, root);
        stdout.printf ("Checking modern fixtures\n");
        yield verify_modern_formats (window, view, root);
        stdout.printf ("Checking modern regressions\n");
        yield verify_modern_regressions (window, view, root);
        stdout.printf ("Checking exact HDR fallback conversion\n");
        verify_fallback_conversions ();
        stdout.printf ("Checking source colors\n");
        yield verify_color_sources (view, root);
        stdout.printf ("Checking palette TIFF precision\n");
        yield verify_precision (window, view, root, "palette.tiff", "palette.rgba16",
                                ImageFormat.TIFF, 8, 2, false);
        stdout.printf ("Checking BMP bitfield precision\n");
        yield verify_precision (window, view, root, "precision.bmp", "precision.rgba16",
                                ImageFormat.BMP, 10, 2, false);
        stdout.printf ("Checking premultiplied TGA\n");
        yield verify_precision (window, view, root, "premultiplied.tga", "premultiplied.rgba",
                                ImageFormat.TGA, 8, 1, true);
        yield view.load_bytes_async (alpha);
        var other = new ImageView ();
        yield other.load_bytes_async (rgb);
        assert (!other.info.has_alpha && view.info.has_alpha);
        other.clear ();
        assert (other.load_state == LoadState.EMPTY && other.info == null);
        stdout.printf ("Checking animated AVIF\n");
        yield view.load_bytes_async (fixture_bytes (root, "avif-animation.avif"));
        view.pause ();
        assert (view.load_state == LoadState.READY && view.info.is_animated &&
                view.info.image_count == 3);
        yield verify_avif_lookahead (view);
        yield view.load_bytes_async (rgb);
        verify_snapshot (window, view, root, "png-rgb");
        try {
            yield view.load_bytes_async (new Bytes ({137, 80, 78, 71, 13, 10, 26, 10}));
            assert_not_reached ();
        } catch (ImageError.INVALID_DATA error) {
            assert (view.load_state == LoadState.FAILED && view.info == null);
        }
        var cancelled = new Cancellable ();
        cancelled.cancel ();
        try {
            yield view.load_bytes_async (rgb, cancelled);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (view.load_state == LoadState.EMPTY && view.info == null);
        }
        yield verify_pending_stream (window, view, "caller");
        yield verify_pending_stream (window, view, "detach");
        var disposed_view = new ImageView ();
        yield verify_pending_stream (window, disposed_view, "dispose");
        try {
            yield disposed_view.load_bytes_async (rgb);
            assert_not_reached ();
        } catch (IOError.CLOSED error) {
            assert (disposed_view.info == null);
        }
        yield verify_supersession (view, rgb, alpha);
        verify_snapshot (window, view, root, "png-alpha");
        yield verify_supersession (view, rgb, null);
        yield view.load_bytes_async (rgb);
        verify_snapshot (window, view, root, "png-rgb");
        view.clear ();
        assert (view.load_state == LoadState.EMPTY && view.info == null);
        verify_empty_snapshot (view);
    } finally {
        window.destroy ();
    }
}

/** Runs the asynchronous test to completion with a display-required skip policy. */
int main (string[] args) {
    if (args.length < 2 || !Gtk.init_check ()) {
        stderr.printf ("A fixture directory and GTK display are required.\n");
        return args.length < 2 ? 1 : 77;
    }
    var loop = new MainLoop ();
    int status = 1;
    bool finished = false;
    verify_loading.begin (args[1], args.length > 2 ? args[2] : "normal", (source, result) => {
        try {
            verify_loading.end (result);
            status = 0;
        } catch (Error error) {
            stderr.printf ("ImageView integration: %s\n", error.message);
        }
        finished = true;
        loop.quit ();
    });
    if (!finished) {
        loop.run ();
    }
    return status;
}
