using ImageKit;

/** Describes the GDK texture using the same native color-state inspector as ImageView. */
[CCode (cname = "image_texture_external_description", cheader_filename = "image-texture.h")]
private extern static unowned string describe_texture (Gdk.Texture texture, out bool sdr,
    out bool hdr);

private void assert_plan (TileBounds bounds, int width, int height, double zoom,
                          bool vector, int expected = 0) {
    var plan = TileCoverage.plan (bounds, width, height, zoom, vector);
    if (plan.count < 1 || plan.count > TileCoverage.MAX_SLOTS) {
        error ("Invalid tile count %d for %dx%d [%g,%g,%g,%g], zoom %g", plan.count,
            width, height, bounds.left, bounds.top, bounds.right, bounds.bottom, zoom);
    }
    if (expected > 0) {
        assert (plan.count == expected && plan.level == 1);
    }

    int clipped_left = (int) Math.floor (bounds.left.clamp (0, width));
    int clipped_top = (int) Math.floor (bounds.top.clamp (0, height));
    int clipped_right = (int) Math.ceil (bounds.right.clamp (0, width));
    int clipped_bottom = (int) Math.ceil (bounds.bottom.clamp (0, height));
    assert (plan.first_x <= clipped_left && plan.first_y <= clipped_top);
    assert (plan.end_x == clipped_right && plan.end_y == clipped_bottom);
    int count = 0;
    int64 covered = 0, bytes = 0;
    for (int64 y = plan.first_y; y < plan.end_y; y += plan.extent) {
        for (int64 x = plan.first_x; x < plan.end_x; x += plan.extent) {
            int64 right = int64.min (width, x + plan.extent);
            int64 bottom = int64.min (height, y + plan.extent);
            int64 read_w = int64.min (width, right + plan.bleed) - int64.max (0, x - plan.bleed);
            int64 read_h = int64.min (height, bottom + plan.bleed) - int64.max (0, y - plan.bleed);
            int64 edge = (int64) Math.ceil (int64.max (read_w, read_h) * plan.level);
            assert (edge >= 1 && edge <= 4096);
            bytes += edge * edge * 16;
            covered += (int64.min (clipped_right, right) - int64.max (clipped_left, x)) *
                       (int64.min (clipped_bottom, bottom) - int64.max (clipped_top, y));
            count++;
        }
    }
    assert (count == plan.count && bytes <= TileCoverage.MAX_BYTES);
    assert (covered == (int64) (clipped_right - clipped_left) * (clipped_bottom - clipped_top));
}

/** Checks shared forward and inverse transforms for every orthogonal orientation. */
private void verify_viewport_round_trip () {
    for (int turn = 0; turn < 4; turn++) {
        for (int mirror = 0; mirror < 4; mirror++) {
            var transform = ViewportTransform (160, 120, -32, -48, 2.5, turn,
                (mirror & 1) != 0, (mirror & 2) != 0);
            double widget_x, widget_y, image_x, image_y;
            transform.to_widget (23.5, 42.5, out widget_x, out widget_y);
            transform.to_image (widget_x, widget_y, out image_x, out image_y);
            assert (Math.fabs (image_x - 23.5) < 0.000001);
            assert (Math.fabs (image_y - 42.5) < 0.000001);
        }
    }
}

/** Verifies tile geometry against viewport bounds and bounded allocations. */
private void verify_tile_geometry () {
    verify_viewport_round_trip ();
    assert_plan ({ 0, 0, 1920, 1080 }, 20000, 10000, 1, false, 12);
    assert_plan ({ 0, 0, 3840, 2160 }, 20000, 10000, 1, false, 40);
    assert_plan ({ 0, 0, 5120, 2880 }, 20000, 10000, 1, false, 60);
    assert_plan ({ 0, 0, 7680, 4320 }, 20000, 10000, 1, false, 135);
    assert_plan ({ 0, 0, 7680, 2160 }, 20000, 10000, 1, false, 75);
    assert_plan ({ 511, 511, 8191, 4831 }, 20000, 10000, 1, false, 160);
    assert_plan ({ 111.2, 42.4, 11926.6, 6688.55 }, 20000, 10000, 0.65, false);
    assert_plan ({ -50, -80, 12000, 8000 }, 11000, 7800, 2.5, true);
    assert_plan ({ 0, 0, int.MAX, int.MAX }, int.MAX, int.MAX, 8, true);
    assert (TileCoverage.plan ({ 0, 0, 1, 1 }, 10, 10, double.NAN, false).count == 0);
    assert (TileCoverage.plan ({ -20, -20, -1, -1 }, 10, 10, 1, false).count == 0);

    const uint32 seed = 0x496d674b;
    var random = new Rand.with_seed (seed);
    stderr.printf ("Tile geometry seed %#x\n", seed);
    for (int trial = 0; trial < 160; trial++) {
        int w = random.int_range (600, 16000), h = random.int_range (600, 16000);
        double left = random.double_range (-512, w - 100);
        double top = random.double_range (-512, h - 100);
        double right = double.min (w + 512, double.max (10.0, left + random.double_range (64, 8192)));
        double bottom = double.min (h + 512, double.max (10.0, top + random.double_range (64, 8192)));
        TileBounds bounds = { left, top, right, bottom };
        double zoom = random.double_range (0.2, 4.0);
        if (Environment.get_variable ("IMAGEKIT_TEST_TRACE") == "1") {
            stderr.printf ("trial %d: %dx%d [%g,%g,%g,%g], zoom %g\n",
                trial, w, h, left, top, right, bottom, zoom);
        }
        if (right <= 0 || bottom <= 0) {
            assert (TileCoverage.plan (bounds, w, h, zoom, false).count == 0);
        } else {
            assert_plan (bounds, w, h, zoom, zoom > 1.0);
        }
    }

    var rotated = TileBounds.from_view (100, 80, 30, 20, -100, -80, 0.5, 1, true, false);
    assert (rotated.left == 80 && rotated.right == 240);
    assert (rotated.top == 20 && rotated.bottom == 220);
    assert_plan (rotated, 400, 320, 1, false);
    // Inverse rotation must cover the entire screen, not just the old orthogonal bounds.
    var angled = TileBounds.from_view (100, 80, 50, 40, -200, -160, 1, 0,
        false, false, 30);
    var half_width = 50 * Math.cos (Math.PI / 6) + 40 * Math.sin (Math.PI / 6);
    var half_height = 50 * Math.sin (Math.PI / 6) + 40 * Math.cos (Math.PI / 6);
    assert (Math.fabs (angled.left - (200 - half_width)) < 0.000001);
    assert (Math.fabs (angled.right - (200 + half_width)) < 0.000001);
    assert (Math.fabs (angled.top - (160 - half_height)) < 0.000001);
    assert (Math.fabs (angled.bottom - (160 + half_height)) < 0.000001);
    assert_plan (angled, 400, 320, 1, false);

}

private async void delay () {
    Timeout.add (10, () => {
        delay.callback ();
        return Source.REMOVE;
    });
    yield;
}

private const int PLAN_SAMPLES = 7;
private const int PLAN_ITERATIONS = 1000;

private async void benchmark_viewport (ImageDocument document, int width, int height) throws Error {
    var cache = new TileCache ();
    cache.reset (document);
    TileBounds bounds = { 511, 511, 511 + width, 511 + height };
    int64 first = 0;
    int64 complete = 0;
    int redraws = 0;
    int64 redraw_time = 0;
    int64 started = get_monotonic_time ();
    ulong changed = cache.changed.connect (() => {
        int64 redraw_started = get_monotonic_time ();
        var visible = cache.visible (bounds, 1);
        redraw_time += get_monotonic_time () - redraw_started;
        redraws++;
        if (first == 0 && visible.any_match (tile => tile.texture != null)) {
            first = get_monotonic_time () - started;
        }
        if (complete == 0 && visible.all_match (tile => tile.texture != null)) {
            complete = get_monotonic_time () - started;
        }
    });
    var visible = cache.visible (bounds, 1);
    int tile_count = visible.size;
    int64 deadline = started + 120 * TimeSpan.SECOND;
    while (complete == 0 && get_monotonic_time () < deadline) {
        yield delay ();
    }
    cache.disconnect (changed);
    if (complete == 0) {
        cache.reset (null);
        throw new IOError.TIMED_OUT ("Incomplete %dx%d benchmark viewport", width, height);
    }
    // Release the caller's reference before cycling through other viewport plans.
    visible = null;
    stdout.printf ("%dx%d: %d tiles, first %s us, complete %s us, %d redraws at %.2f us each\n",
        width, height, tile_count, first.to_string (), complete.to_string (), redraws,
        (double) redraw_time / redraws);

    string[] workloads = { "unchanged", "small pan", "large pan", "zoom", "reset" };
    foreach (var workload in workloads) {
        var samples = new Gee.ArrayList<int64?> ();
        for (int sample = 0; sample < PLAN_SAMPLES; sample++) {
            int64 start = get_monotonic_time ();
            for (int iteration = 0; iteration < PLAN_ITERATIONS; iteration++) {
                TileBounds request = bounds;
                double zoom = 1;
                int offset = iteration % 2;
                switch (workload) {
                    case "small pan":
                        request.left += offset;
                        request.right += offset;
                        break;
                    case "large pan":
                        request.left += offset * 8192;
                        request.right += offset * 8192;
                        break;
                    case "zoom":
                        zoom -= offset * 0.55;
                        break;
                    case "reset":
                        cache.reset (null);
                        cache.reset (document);
                        break;
                }
                cache.visible (request, zoom);
            }
            samples.add (get_monotonic_time () - start);
        }
        samples.sort ((a, b) => a < b ? -1 : a > b ? 1 : 0);
        stdout.printf ("  %s: median %.3f us per call (range %.3f–%.3f)\n", workload,
            (double) samples[PLAN_SAMPLES / 2] / PLAN_ITERATIONS,
            (double) samples[0] / PLAN_ITERATIONS,
            (double) samples[PLAN_SAMPLES - 1] / PLAN_ITERATIONS);
    }
    cache.reset (null);
}

private async void benchmark_tile_cache (string path) throws Error {
    var document = yield new DecoderRegistry ().open (new ImageSource (File.new_for_path (path)));
    int[] widths = { 1920, 3840, 5120, 7680, 7680 };
    int[] heights = { 1080, 2160, 2880, 4320, 2160 };
    for (int i = 0; i < widths.length; i++) {
        yield benchmark_viewport (document, widths[i], heights[i]);
    }
    string memory;
    FileUtils.get_contents ("/proc/self/status", out memory);
    foreach (var line in memory.split ("\n")) {
        if (line.has_prefix ("VmHWM:")) {
            stdout.printf ("%s\n", line);
        }
    }
}

private async void run_tile_coverage (string[] args) throws Error {
    if (args[1] == "--benchmark") {
        yield benchmark_tile_cache (args[2]);
        return;
    }
    verify_tile_geometry ();
    yield verify_tile_cache_coverage_and_cancellation (args[1], args[2],
        args.length > 3 && args[3] == "--complete");
}

private async void verify_tile_cache_coverage_and_cancellation (string path, string exr_path,
    bool complete) throws Error {
    var document = yield new DecoderRegistry ().open (new ImageSource (File.new_for_path (path)));
    var cache = new TileCache ();
    cache.reset (document);
    var first = cache.visible ({0, 0, 1536, 1536}, 1);
    assert (first.size == 9 && first[0].x == 512 && first[0].y == 512);
    var canceled = first[0].request;
    assert (canceled != null && first[1].request != null && first[2].request == null);
    assert (cache.visible ({ 0, 0, 1536, 1536 }, 1) == first);

    // Reset and immediately submit new geometry. Old worker callbacks still
    // hold their slots. They must neither publish a texture nor lose work.
    cache.reset (null);
    cache.reset (document, true);
    TileBounds revised = { 8192, 512, 9216, 1536 };
    var visible = cache.visible (revised, 1);
    assert (canceled.is_cancelled () && visible[0].request == null);
    for (int attempt = 0; attempt < 500 && !visible.all_match (tile => tile.texture != null); attempt++) {
        yield delay ();
    }
    assert (visible.all_match (tile => tile.texture != null));
    assert (first.all_match (tile => tile.texture == null));
    assert (cache.visible (revised, 1) == visible);

    // Both requests cover the same grid, but cross its center-priority boundary.
    var left = cache.visible ({ 513, 512, 1534, 1024 }, 1);
    var right = cache.visible ({ 514, 512, 1535, 1024 }, 1);
    assert (left != right && left[0].x == 512 && right[0].x == 1024);

    var retained = visible[0].texture;
    for (int i = 0; i < 20; i++) {
        var lower = cache.visible ({8190 - i, 480, 9344, 1920}, 0.45);
        assert (!lower.is_empty);
        var restored = cache.visible (revised, 1);
        assert (restored[0].texture == retained);
    }

    TileBounds returning_bounds = { 2048, 0, 3072, 512 };
    var departing = cache.visible (returning_bounds, 1);
    // Wait for an admitted request, even if earlier pans still occupy slots.
    for (int attempt = 0; attempt < 500 && departing[0].request == null &&
        departing[0].texture == null; attempt++) {
        yield delay ();
    }
    var interrupted = departing[0].request;
    assert (interrupted != null);
    cache.visible (revised, 1);
    assert (interrupted.is_cancelled ());
    var returning = cache.visible (returning_bounds, 1);
    assert (returning[0] == departing[0] && returning[0].request == interrupted);
    for (int attempt = 0; attempt < 500 && !returning.all_match (tile => tile.texture != null);
        attempt++) {
        yield delay ();
    }
    assert (returning.all_match (tile => tile.texture != null));
    assert (cache.visible (returning_bounds, 1) == returning);

    cache.reset (null);
    var hdr = yield new DecoderRegistry ().open (new ImageSource (File.new_for_path (exr_path)));
    assert (hdr.hdr && hdr.has_alpha && hdr.supports_regions);
    cache.reset (hdr, true);
    var hdr_tiles = cache.visible ({0, 0, hdr.width, hdr.height}, 1);
    assert (hdr_tiles.size == 1);
    for (int attempt = 0; attempt < 500 && hdr_tiles[0].texture == null; attempt++) {
        yield delay ();
    }
    assert (hdr_tiles[0].texture != null);
    var preview = yield hdr.render_preview (true);
    var base_texture = texture_for_pixels (preview);
    size_t stride = (size_t) hdr.width * 4;
    uint8[] base_pixels = new uint8[stride * hdr.height];
    uint8[] tile_pixels = new uint8[base_pixels.length];
    base_texture.download (base_pixels, stride);
    hdr_tiles[0].texture.download (tile_pixels, stride);
    for (int i = 0; i < base_pixels.length; i++) {
        assert (base_pixels[i] == tile_pixels[i]);
    }
    // Resetting only the color representation must invalidate all SDR tiles.
    cache.reset (hdr, false, true);
    var pq_tiles = cache.visible ({0, 0, hdr.width, hdr.height}, 1);
    assert (pq_tiles.size == 1 && pq_tiles[0] != hdr_tiles[0]);
    for (int attempt = 0; attempt < 500 && pq_tiles[0].texture == null; attempt++) {
        yield delay ();
    }
    assert (pq_tiles[0].texture != null);
    var pq_preview = yield hdr.render_preview (false);
    var pq_texture = yield presentation_texture_for_encoding (pq_preview, PresentationEncoding.PQ,
        new Cancellable ());
    bool sdr, extended_range;
    assert (describe_texture (pq_texture, out sdr, out extended_range).contains ("PQ"));
    assert (extended_range && !sdr);
    assert (describe_texture (pq_tiles[0].texture, out sdr, out extended_range).contains ("PQ"));
    assert (extended_range && !sdr);
    var base_download = new Gdk.TextureDownloader (pq_texture);
    var tile_download = new Gdk.TextureDownloader (pq_tiles[0].texture);
    base_download.set_format (Gdk.MemoryFormat.R32G32B32A32_FLOAT);
    tile_download.set_format (Gdk.MemoryFormat.R32G32B32A32_FLOAT);
    size_t base_stride, tile_stride;
    var base_pq = base_download.download_bytes (out base_stride);
    var tile_pq = tile_download.download_bytes (out tile_stride);
    assert (base_stride == tile_stride && base_pq.compare (tile_pq) == 0);
    // An encoding-only change invalidates existing tile objects, even when both retain HDR.
    cache.reset_encoding (hdr, false, PresentationEncoding.LINEAR);
    var linear_tiles = cache.visible ({0, 0, hdr.width, hdr.height}, 1);
    assert (linear_tiles.size == 1 && linear_tiles[0] != pq_tiles[0]);
    for (int attempt = 0; attempt < 500 && linear_tiles[0].texture == null; attempt++) {
        yield delay ();
    }
    assert (linear_tiles[0].texture != null);
    assert (describe_texture (linear_tiles[0].texture, out sdr, out extended_range).contains ("linear Rec."));
    assert (extended_range && !sdr);
    cache.reset_encoding (hdr, false, PresentationEncoding.HLG);
    var hlg_tiles = cache.visible ({0, 0, hdr.width, hdr.height}, 1);
    assert (hlg_tiles.size == 1 && hlg_tiles[0] != linear_tiles[0]);
    var wide = Presentation.choose (PresentationPolicy.AUTOMATIC, true, DisplayCapability.PREFERRED_P3);
    assert (wide.same_pixels (Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        DisplayCapability.PREFERRED_P3)));
    assert (!wide.same_pixels (Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        DisplayCapability.UNKNOWN)));
    cache.reset_encoding (hdr, wide.tone_map, wide.encoding);
    var wide_tiles = cache.visible ({0, 0, hdr.width, hdr.height}, 1);
    assert (wide_tiles.size == 1 && wide_tiles[0] != hlg_tiles[0]);
    for (int attempt = 0; attempt < 500 && wide_tiles[0].texture == null; attempt++) {
        yield delay ();
    }
    assert (wide_tiles[0].texture != null);
    var wide_pixels = yield hdr.render_preview (Presentation.worker_tone_map (wide.tone_map,
        wide.encoding));
    var wide_base = yield presentation_texture_for_encoding (wide_pixels, wide.encoding,
        new Cancellable (), hdr.tone_mapping ());
    var wide_base_download = new Gdk.TextureDownloader (wide_base);
    var wide_tile_download = new Gdk.TextureDownloader (wide_tiles[0].texture);
    wide_base_download.set_format (Gdk.MemoryFormat.R32G32B32A32_FLOAT);
    wide_tile_download.set_format (Gdk.MemoryFormat.R32G32B32A32_FLOAT);
    size_t wide_base_stride, wide_tile_stride;
    var wide_base_bytes = wide_base_download.download_bytes (out wide_base_stride);
    var wide_tile_bytes = wide_tile_download.download_bytes (out wide_tile_stride);
    assert (wide_base_stride == wide_tile_stride && wide_base_bytes.compare (wide_tile_bytes) == 0);
    cache.reset (hdr, true, false);
    var sdr_tiles = cache.visible ({0, 0, hdr.width, hdr.height}, 1);
    assert (sdr_tiles[0] != pq_tiles[0]);
    cache.reset (null);

    cache.reset (document);
    TileBounds failure_bounds = { 0, 0, 2048, 512 };
    var with_failure = cache.visible (failure_bounds, 1);
    var rejected = with_failure[2];
    assert (with_failure.size == 4 && rejected.request == null);
    // Force a queued region to fail validation while later work is still waiting.
    rejected.decode_width = 0;
    int64 failure_deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (!with_failure.all_match (tile => tile.texture != null || tile.failed) &&
        get_monotonic_time () < failure_deadline) {
        yield delay ();
    }
    assert (rejected.failed && rejected.request == null && rejected.texture == null);
    assert (with_failure.all_match (tile => tile == rejected || tile.texture != null));
    assert (cache.visible (failure_bounds, 1) == with_failure && rejected.request == null);
    cache.reset (null);

    if (complete) {
        cache.reset (document);
        var eight_k = cache.visible ({511, 511, 8191, 4831}, 1);
        assert (eight_k.size == 160 && eight_k.all_match (tile => tile.texture == null));
        int64 deadline = get_monotonic_time () + 120 * TimeSpan.SECOND;
        while (get_monotonic_time () < deadline && !eight_k.all_match (tile => tile.texture != null)) {
            yield delay ();
        }
        assert (eight_k.all_match (tile => tile.texture != null));
        var same = cache.visible ({511, 511, 8191, 4831}, 1);
        assert (same.size == 160);
        size_t retained_bytes = 0;
        for (int i = 0; i < eight_k.size; i++) {
            var tile = eight_k[i];
            assert (tile.texture == same[i].texture && tile.x % 512 == 0 && tile.y % 512 == 0);
            var texture = tile.texture;
            assert (texture.width == tile.decode_width && texture.height == tile.decode_height);
            var downloader = new Gdk.TextureDownloader (texture);
            downloader.set_format (Gdk.MemoryFormat.R8G8B8A8);
            size_t row_bytes;
            var downloaded = downloader.download_bytes (out row_bytes);
            unowned uint8[] pixels = downloaded.get_data ();
            for (int y = 0; y < texture.height; y++) {
                int source_y = (tile.decode_y + y) % 131;
                for (int x = 0; x < texture.width; x++) {
                    int source_x = (tile.decode_x + x) % 127;
                    size_t offset = y * row_bytes + x * 4;
                    var matches = pixels[offset] == (source_x < 61 ? 255 : 0) &&
                        pixels[offset + 1] == (source_y < 67 ? 255 : 0) &&
                        pixels[offset + 2] == (source_x + source_y < 111 ? 255 : 0) &&
                        pixels[offset + 3] == 255;
                    if (!matches) {
                        throw new IOError.INVALID_DATA ("Incorrect 8K tile at (%d,%d), pixel (%d,%d): %u,%u,%u,%u",
                            tile.x, tile.y, x, y, pixels[offset], pixels[offset + 1],
                            pixels[offset + 2], pixels[offset + 3]);
                    }
                }
            }
            retained_bytes += (size_t) texture.width * texture.height * 16;
        }
        assert (retained_bytes <= TileCoverage.MAX_BYTES);
        string memory;
        FileUtils.get_contents ("/proc/self/status", out memory);
        var measured_peak = false;
        foreach (var line in memory.split ("\n")) {
            if (!line.has_prefix ("VmHWM:")) {
                continue;
            }
            int64 peak = int64.parse (line.substring (6).strip ());
            assert (peak > 0 && peak < 1400 * 1024);
            measured_peak = true;
            stdout.printf ("8K peak host RSS: %s KiB\n", peak.to_string ());
        }
        assert (measured_peak);
        stdout.printf ("All 160 shifted 8K tiles rendered and retained\n");
        cache.reset (null);
    }
    cache.reset (document);
    TileBounds evicted_bounds = { 511, 511, 8191, 4831 };
    var evicted = cache.visible (evicted_bounds, 1);
    // Two disjoint 8K plans cannot coexist under the visible budget or slot cap.
    cache.visible ({ 8703, 511, 16383, 4831 }, 1);
    var rebuilt = cache.visible (evicted_bounds, 1);
    assert (rebuilt.size == evicted.size && rebuilt[0] != evicted[0]);
    assert (cache.visible (evicted_bounds, 1) == rebuilt);
    cache.reset (null);
    // Drain the two canceled jobs before leaving the test main loop.
    for (int i = 0; i < 30; i++) {
        yield delay ();
    }
}

int main (string[] args) {
    var loop = new MainLoop ();
    int status = 0;
    run_tile_coverage.begin (args, (object, response) => {
        try {
            run_tile_coverage.end (response);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
