using ImageKit;

[CCode (cname = "g_object_run_dispose", cheader_filename = "glib-object.h")]
private extern void force_dispose (Object object);

private void verify_transform_notifications (ImageView view) {
    int transforms = 0;
    int zoom_changes = 0;
    double observed_zoom = 0;
    FitMode observed_mode = FitMode.CONTAIN;
    ulong transform_handler = view.transformed.connect (() => {
        transforms++;
        observed_zoom = view.zoom;
        observed_mode = view.fit_mode;
    });
    ulong zoom_handler = view.notify["zoom"].connect (() => {
        zoom_changes++;
    });
    view.fit_mode = FitMode.WIDTH;
    assert (transforms == 1 && observed_mode == FitMode.WIDTH);
    assert (observed_zoom == (double) view.get_width () / view.image_width);
    int fitted_zoom_changes = zoom_changes;
    view.zoom_to (2.5, view.get_width () / 3.0, view.get_height () / 3.0);
    assert (transforms == 2 && observed_mode == FitMode.CUSTOM && observed_zoom == 2.5);
    assert (zoom_changes == fitted_zoom_changes + 1);
    view.zoom_to (3.5);
    assert (transforms == 3 && observed_zoom == 3.5 && zoom_changes == fitted_zoom_changes + 2);
    view.zoom_to (3.5, 1, 1);
    assert (transforms == 3 && zoom_changes == fitted_zoom_changes + 2);
    view.freeze_notify ();
    view.actual_size ();
    assert (transforms == 4 && observed_mode == FitMode.ACTUAL && observed_zoom == view.zoom);
    view.thaw_notify ();
    view.actual_size ();
    assert (transforms == 4 && zoom_changes == fitted_zoom_changes + 3);
    view.rotate_clockwise ();
    view.flip_horizontal ();
    assert (transforms == 6 && zoom_changes == fitted_zoom_changes + 3);
    view.reset_view ();
    assert (transforms == 7 && observed_mode == FitMode.CONTAIN && observed_zoom == view.zoom);
    view.fit_to_view ();
    assert (transforms == 7);
    view.disconnect (zoom_handler);
    view.disconnect (transform_handler);
}

private Gsk.RenderNode snapshot_image (ImageView view) {
    var snapshot = new Gtk.Snapshot ();
    view.get_parent ().snapshot_child (view, snapshot);
    var node = snapshot.to_node ();
    assert (node != null);
    return node;
}

private async void verify_transparent_tile_replacement (ImageView view) throws Error {
    // At integer zoom the SDR preview and full-resolution EXR tile sample
    // the same pixels. The fixture includes partially transparent pixels.
    view.zoom_to (2);
    var preview = snapshot_image (view);
    var reference = preview.serialize ();
    Gsk.RenderNode tiled = preview;
    yield wait_for ("transparent EXR tile replacing the preview", () => {
        tiled = snapshot_image (view);
        return tiled.serialize ().compare (reference) != 0;
    });
    var renderer = view.get_native ().get_renderer ();
    var bounds = preview.get_bounds ();
    var before = new Gdk.TextureDownloader (renderer.render_texture (preview, bounds));
    var after = new Gdk.TextureDownloader (renderer.render_texture (tiled, bounds));
    before.set_format (Gdk.MemoryFormat.R8G8B8A8);
    after.set_format (Gdk.MemoryFormat.R8G8B8A8);
    size_t before_stride;
    size_t after_stride;
    var before_pixels = before.download_bytes (out before_stride);
    var after_pixels = after.download_bytes (out after_stride);
    assert (before_stride == after_stride && before_pixels.compare (after_pixels) == 0);
    unowned uint8[] pixels = before_pixels.get_data ();
    var translucent = false;
    for (int offset = 3; offset < pixels.length; offset += 4) {
        if (pixels[offset] > 0 && pixels[offset] < 255) {
            translucent = true;
            break;
        }
    }
    assert (translucent);
}

/** Reads a linear sample for comparing the crop recipe with full-resolution output. */
private float crop_sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] bytes = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[y * pixels.stride + x * 16 + channel * 4], 4);
    return value;
}

/** Verifies that viewport orientation and crop edits describe the original image, not its preview. */
private async void verify_crop_export (Gtk.Box parent, File source, File animation, File pages)
    throws Error {
    var crop = new ImageCropView ();
    parent.append (crop);
    try {
        var view = crop.image_view;
        yield view.load_file (source);
        yield wait_for ("mapped crop surface", () => {
            return crop.has_selection && crop.get_mapped () && view.get_width () > 0 &&
                view.get_height () > 0;
        });
        var document = view.document;
        assert (document != null && document.width == 24 && document.height == 16);
        crop.constrain_ratio (1);
        int x, y, width, height;
        assert (crop.get_crop (out x, out y, out width, out height));
        assert (width == 16 && height == 16 && x == 4 && y == 0);
        crop.constrain_ratio (0);
        crop.set_region (PixelRegion (3, 4, 10, 6));
        crop.set_guide (CropGuide.CENTER);
        assert (crop.crop_guide == CropGuide.CENTER);
        crop.set_guide (CropGuide.QUARTERS);
        assert (crop.crop_guide == CropGuide.QUARTERS);
        view.zoom_to (32);
        view.pan_by (32, -24);
        view.rotate_clockwise ();
        view.flip_horizontal ();
        assert (crop.get_crop (out x, out y, out width, out height));
        assert (x == 3 && y == 4 && width == 10 && height == 6);
        var typed_crop = crop.capture_crop ();
        assert (typed_crop.document == document && typed_crop.width == 6 &&
            typed_crop.height == 10 && typed_crop.rotation == CropRotation.CLOCKWISE_90 &&
            typed_crop.flip_x && !typed_crop.flip_y);
        var typed_pixels = yield typed_crop.render_pixels ();
        assert (typed_pixels.width == 6 && typed_pixels.height == 10);
        try {
            crop.set_crop (23, 0, 2, 1);
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            // An invalid rectangle leaves the current selection unchanged.
        }
        var target = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
            "crop-export.png"));
        var typed_options = new ConversionOptions (ImageFormat.PNG);
        typed_options.metadata_policy = MetadataPolicy.REMOVE;
        yield typed_crop.export_to (target, typed_options);
        var exported = yield new DecoderRegistry ().open (new ImageSource (target));
        assert (exported.width == 6 && exported.height == 10);
        // CW rotation followed by display-horizontal flip transposes the selected rectangle.
        for (var row = 0; row < exported.height; row++) {
            for (var column = 0; column < exported.width; column++) {
                for (var channel = 0; channel < 3; channel++) {
                    var expected = crop_sample (document.preview, 3 + row, 4 + column, channel);
                    var actual = crop_sample (exported.preview, column, row, channel);
                    assert (Math.fabs (actual - expected) < 0.005);
                }
            }
        }
        crop.cancel_edit ();
        assert (crop.get_crop (out x, out y, out width, out height));
        assert (x == 0 && y == 0 && width == 24 && height == 16);
        // The selected source is captured with its frame index, not the original animation.
        yield view.load_file (animation);
        yield view.seek_frame (1);
        var frame_edit = crop.capture_crop ();
        assert (frame_edit.document.frame == 1);
        yield view.seek_frame (2);
        assert (frame_edit.document.frame == 1 && view.selected_document.frame == 2);
        yield view.load_file (pages);
        assert (view.page_count == 2 && crop.has_selection);
        crop.set_region (PixelRegion (0, 0, 1, 1));
        var page_crop = crop.capture_crop ();
        var page_cancel = new Cancellable ();
        ulong handler = view.notify["state"].connect (() => {
            if (view.state == ViewState.LOADING) {
                page_cancel.cancel ();
            }
        });
        try {
            yield view.set_page (1, page_cancel);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (view.selected_document == page_crop.document);
            var retained = crop.get_region ();
            assert (retained.width == 1 && retained.height == 1);
        } finally {
            view.disconnect (handler);
        }
        yield view.set_page (1);
        var next = crop.get_region ();
        assert (next.width == view.image_width && next.height == view.image_height);
        assert (page_crop.document.page == 0 && view.selected_document.page == 1);
        view.clear ();
        assert (!crop.has_selection);
        FileUtils.unlink (target.get_path ());
    } finally {
        parent.remove (crop);
        force_dispose (crop);
    }
}

async void verify_view_lifecycle_and_navigation (ImageView view, ImageView other,
    string fixture_dir, string webp_path, string[] animations) throws Error {
    var png = File.new_for_path (Path.build_filename (fixture_dir, "rgb16.png"));
    var tiff = File.new_for_path (Path.build_filename (fixture_dir, "multipage.tiff"));
    var canceled = new Cancellable ();
    canceled.cancel ();
    try {
        yield view.load_file (png, null, canceled);
        assert_not_reached ();
    } catch (IOError.CANCELLED e) {
        assert (view.state == ViewState.CANCELED);
    }

    view.visible = false;
    var stream = yield png.read_async (Priority.DEFAULT, null);
    yield view.load_stream (stream);
    assert (!stream.is_closed ());
    yield stream.close_async (Priority.DEFAULT, null);
    assert (view.state == ViewState.READY && view.image_width == 24);
    var opened = view.document;
    yield view.load_document (opened);
    assert (view.document == opened && view.state == ViewState.READY);
    uint8[] encoded;
    FileUtils.get_data (png.get_path (), out encoded);
    yield view.load_bytes (new Bytes (encoded));
    assert (view.state == ViewState.READY && view.image_width == 24);
    bool staged_canceled = false;
    view.load_bytes.begin (new Bytes (encoded), null, null, (object, result) => {
        try {
            view.load_bytes.end (result);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            staged_canceled = true;
        } catch (Error error) {
            assert_not_reached ();
        }
    });
    view.clear ();
    yield wait_for ("superseded staged image", () => staged_canceled);
    assert (view.state == ViewState.EMPTY && view.document == null);
    yield view.load_file (png);
    assert (!view.animated && !view.playing);
    yield view.load_file (File.new_for_path (webp_path));
    assert (view.document.mime_type == "image/webp" && !view.animated && !view.playing);
    view.visible = true;
    yield wait_for ("mapped transform test viewport",
        () => view.get_mapped () && view.get_width () > 0 && view.get_height () > 0);
    verify_transform_notifications (view);
    var window = (Gtk.Window) view.get_root ();
    int old_width = view.get_width ();
    view.fit_mode = FitMode.WIDTH;
    double old_zoom = view.zoom;
    window.set_default_size (800, 600);
    yield wait_for ("resized transform test viewport", () => view.get_width () > old_width);
    assert (view.zoom > old_zoom && view.zoom == (double) view.get_width () / view.image_width);
    view.fit_to_view ();

    var obsolete_finished = false;
    view.load_file.begin (png, null, null, (obj, result) => {
        try {
            view.load_file.end (result);
        } catch (Error e) {
            assert (e is IOError.CANCELLED);
            obsolete_finished = true;
        }
    });
    other.load_file.begin (png, null, null, (obj, result) => {
        try {
            other.load_file.end (result);
        } catch (Error error) {
            assert_not_reached ();
        }
    });
    view.load_file.begin (tiff, null, null, (obj, result) => {
        try {
            view.load_file.end (result);
        } catch (Error error) {
            assert (error is IOError.CANCELLED);
        }
    });
    view.visible = false;
    yield view.load_file (tiff);
    view.visible = true;
    yield wait_for ("second viewer load", () => other.state != ViewState.LOADING);
    assert (obsolete_finished);
    assert (view.page_count == 2 && other.page_count == 1);
    assert (view.current_page == 0 && other.image_width == 24);
    yield view.set_page (1);
    assert (view.current_page == 1 && view.state == ViewState.READY);
    var selected = view.selected_document;
    try {
        yield view.set_page (view.page_count);
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (view.state == ViewState.READY && view.selected_document == selected);
    }
    var page_cancel = new Cancellable ();
    ulong cancel_handler = view.notify["state"].connect (() => {
        if (view.state == ViewState.LOADING) {
            page_cancel.cancel ();
        }
    });
    try {
        yield view.set_page (0, page_cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (view.state == ViewState.READY && view.current_page == 1);
        assert (view.selected_document == selected);
    } finally {
        view.disconnect (cancel_handler);
    }
    view.rotate_clockwise ();
    view.flip_horizontal ();
    view.actual_size ();
    double initial = view.zoom;
    view.zoom_in ();
    assert (view.zoom > initial);
    view.pan_by (10000, -10000);
    view.fit_to_view ();
    assert (view.fit_mode == FitMode.CONTAIN);

    var replacement_done = false;
    ulong followup = view.notify["document"].connect (() => {
        if (view.document == null || view.document.mime_type != "image/tiff") {
            return;
        }
        view.load_file.begin (png, null, null, (obj, result) => {
            try {
                view.load_file.end (result);
            } catch (Error error) {
                assert_not_reached ();
            }
            replacement_done = true;
        });
    });
    try {
        yield view.load_file (tiff);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // Cancellation is the expected result for this request.
    }
    yield wait_for ("replacement callback", () => replacement_done);
    view.disconnect (followup);
    assert (replacement_done && view.document.mime_type == "image/png" && view.image_width == 24);

    var exr = File.new_for_path (Path.build_filename (fixture_dir, "multipart.exr"));
    view.presentation_policy = PresentationPolicy.SDR;
    yield view.load_file (exr);
    var hdr = view.document;
    assert (hdr.hdr && !hdr.tone_mapped);
    assert (view.presentation_status == PresentationStatus.SDR_TONE_MAPPED);
    yield verify_transparent_tile_replacement (view);
    var active_hdr = view.document;
    view.zoom_to (2.5);
    view.pan_by (14, 10);
    double active_zoom = view.zoom;
    view.visible = false;
    view.presentation_policy = PresentationPolicy.HDR_PREFERRED;
    view.presentation_policy = PresentationPolicy.SDR;
    view.visible = true;
    assert (view.document == active_hdr && view.zoom == active_zoom);
    view.presentation_policy = PresentationPolicy.HDR_PREFERRED;
    var require_hdr_submission = Environment.get_variable ("IMAGEKIT_REQUIRE_HDR_SUBMISSION") == "1";
    yield wait_for ("HDR preference presentation", () =>
        (!require_hdr_submission && view.presentation_status == PresentationStatus.HDR_UNAVAILABLE) ||
        view.presentation_status == PresentationStatus.HDR_SUBMITTED);
    if (view.presentation_status == PresentationStatus.HDR_SUBMITTED) {
        assert (view.presentation_diagnostic.contains ("unverified"));
    }
    view.presentation_policy = PresentationPolicy.SDR;
    yield wait_for ("SDR restoration", () =>
        view.presentation_status == PresentationStatus.SDR_TONE_MAPPED);
    view.presentation_policy = PresentationPolicy.AUTOMATIC;
    assert (view.document == hdr);
    view.zoom_to (3);
    view.rotate_clockwise ();
    view.visible = false;
    view.visible = true;
    assert (view.fit_mode == FitMode.CUSTOM && view.zoom == 3);

    var dying = new ImageView ();
    var disposed_callback = false;
    dying.load_file.begin (tiff, null, null, (obj, result) => {
        try {
            dying.load_file.end (result);
            assert_not_reached ();
        } catch (Error error) {
            assert (error is IOError.CANCELLED);
        }
        disposed_callback = true;
    });
    force_dispose (dying);
    yield wait_for ("disposed viewer callback", () => disposed_callback);
    assert (disposed_callback && dying.document == null);

    foreach (var animation in animations) {
        view.presentation_policy = PresentationPolicy.SDR;
        var file = File.new_for_path (animation);
        yield view.load_file (file);
        assert (view.animated && view.frame_duration_ms > 0);
        var hdr_animation = view.document.hdr;
        assert (view.presentation_status == (hdr_animation ?
            PresentationStatus.SDR_TONE_MAPPED : PresentationStatus.SDR));
        if (animation.has_suffix (".apng")) {
            if (animation.has_suffix ("wide.apng")) {
                assert (view.document.decoder == "apng-native" && view.document.color_managed);
            } else {
                assert (view.document.decoder == "Glycin");
            }
            yield view.seek_frame (1);
            assert (view.frame_duration_ms == 170);
            yield view.seek_frame (0);
            assert (view.frame_duration_ms == 40);
        }
        if (view.document.decoder.has_suffix ("-sequence")) {
            yield view.seek_frame (1);
            assert (view.current_frame == 1 && view.frame_duration_ms == 160);
            yield view.seek_frame (0);
        }
        view.play ();
        assert (view.playing);
        view.visible = false;
        assert (!view.playing);
        yield wait_for_main_loop_delay (60);
        view.visible = true;
        assert (view.playing);
        for (int i = 0; view.current_frame == 0 && i < 100; i++) {
            yield wait_for_main_loop_delay (15);
        }
        assert (view.current_frame > 0);
        assert (view.selected_document != null &&
            view.selected_document.frame == view.current_frame);
        if (hdr_animation) {
            view.presentation_policy = PresentationPolicy.HDR_PREFERRED;
            yield wait_for ("HDR animation preference", () =>
                view.presentation_status == PresentationStatus.HDR_UNAVAILABLE ||
                view.presentation_status == PresentationStatus.HDR_SUBMITTED);
            view.presentation_policy = PresentationPolicy.SDR;
            yield wait_for ("SDR animation restoration", () =>
                view.presentation_status == PresentationStatus.SDR_TONE_MAPPED);
        }
        view.pause ();
        view.visible = false;
        view.visible = true;
        assert (!view.playing);
        view.play ();
        if (view.document.loop_count == 0) {
            yield wait_for_main_loop_delay (350);
        } else {
            for (int i = 0; view.playing && i < 150; i++) {
                yield wait_for_main_loop_delay (15);
            }
        }
        assert (view.playing == (view.document.loop_count == 0));
        view.play ();
        yield view.load_file (png);
        assert (!view.animated && !view.playing && view.document.mime_type == "image/png");
    }
    view.clear ();
    assert (view.state == ViewState.EMPTY && view.document == null && other.document != null);

    // Loading and disposing multiple independent viewers must release their
    // documents, metadata and textures without retaining parented widgets.
    var parent = (Gtk.Box) view.get_parent ();
    yield verify_crop_export (parent, png, File.new_for_path (animations[0]), tiff);
    for (int iteration = 0; iteration < 8; iteration++) {
        var temporary = new ImageView ();
        parent.append (temporary);
        yield temporary.load_file (png);
        assert (temporary.document != null && temporary.metadata != null);
        parent.remove (temporary);
        force_dispose (temporary);
        assert (temporary.document == null && temporary.metadata == null);
    }
}

private delegate bool Condition ();

private async void wait_for (string operation, Condition completed) throws Error {
    int64 deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (!completed ()) {
        if (get_monotonic_time () >= deadline) {
            throw new IOError.TIMED_OUT ("GTK test timed out waiting for %s", operation);
        }
        yield wait_for_main_loop_delay (10);
    }
}

private async void wait_for_main_loop_delay (uint milliseconds) {
    Timeout.add (milliseconds, () => {
        wait_for_main_loop_delay.callback ();
        return Source.REMOVE;
    });
    yield;
}

int main (string[] args) {
    if (!Gtk.init_check ()) {
        return 77;
    }
    ImageView.register_type ();
    var builder = new Gtk.Builder.from_string (
        "<interface><object class='ImageKitView' id='test'/></interface>", -1);
    var view = (ImageView) builder.get_object ("test");
    var other = new ImageView ();
    var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 0);
    box.append (view);
    box.append (other);
    var window = new Gtk.Window ();
    window.title = "GTK view lifecycle and navigation test";
    window.set_default_size (640, 480);
    window.child = box;
    window.present ();
    var loop = new MainLoop ();
    int code = 0;
    verify_view_lifecycle_and_navigation.begin (view, other, args[1], args[2], args[3:args.length],
        (obj, result) => {
        try {
            verify_view_lifecycle_and_navigation.end (result);
        } catch (Error e) {
            stderr.printf ("%s\n", e.message);
            code = 1;
        }
        loop.quit ();
    });
    loop.run ();
    window.destroy ();
    return code;
}
