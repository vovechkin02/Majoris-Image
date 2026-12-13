using ImageKit;

/** Reads one channel of the public linear straight-alpha pixel transport. */
private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] bytes = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[y * pixels.stride + 16 * x + 4 * channel], 4);
    return value;
}

/** Compares all four channels in source coordinates, including finite HDR samples. */
private void compare (PixelBuffer expected, PixelBuffer actual, double tolerance) {
    assert (expected.width == actual.width && expected.height == actual.height);
    for (var y = 0; y < expected.height; y++) {
        for (var x = 0; x < expected.width; x++) {
            for (var c = 0; c < 4; c++) {
                var wanted = sample (expected, x, y, c);
                var observed = sample (actual, x, y, c);
                assert (wanted.is_finite () && observed.is_finite ());
                assert (Math.fabs (wanted - observed) < tolerance);
            }
        }
    }
}

/** Exercises the pixel-to-view boundary and a durable original-resolution crop capture. */
private async void verify_crop (ImageCropView crop, File directory, File sdr) throws Error {
    var decoder = new DecoderRegistry ();
    var values = new float[12 * 8 * 4];
    for (var y = 0; y < 8; y++) {
        for (var x = 0; x < 12; x++) {
            var i = 4 * (y * 12 + x);
            values[i] = (float) (1.0 + x / 8.0);
            values[i + 1] = (float) (0.25 + y / 16.0);
            values[i + 2] = 0.5f;
            values[i + 3] = (float) (0.5 + x / 32.0);
        }
    }
    var bytes = new uint8[values.length * 4];
    Memory.copy (bytes, values, bytes.length);
    var pixels = new PixelBuffer (12, 8, new Bytes (bytes));
    var input = directory.get_child ("media.tiff");
    var output = directory.get_child ("crop.png");
    var view = crop.image_view;
    view.presentation_policy = PresentationPolicy.SDR;
    var converter = new ImageConverter ();
    yield converter.convert_pixels (pixels, ImageDynamicRange.HDR, input,
        new ConversionOptions (ImageFormat.TIFF));
    var options = new DecodeOptions ();
    options.preview_size = 2;
    yield view.load_file (input, options);
    assert (view.hdr_source && view.document.has_alpha && view.document.bit_depth == 32);
    assert (view.image_width == 12 && view.image_height == 8 && view.document.preview.width == 2);
    crop.set_region (PixelRegion (5, 3, 3, 2));
    var edit = crop.capture_crop ();
    var expected = yield edit.render_preview (32);
    assert (expected.width == 3 && expected.height == 2);
    assert (Math.fabs (sample (expected, 0, 0, 0) - 1.625) < 0.001);
    var settings = ConversionOptions.for_destination (output);
    var plan = new FormatRegistry ().plan (edit.document, settings);
    assert (plan.dynamic_range == ImageDynamicRange.HDR && plan.sample_depth == SampleDepth.BIT_16);
    assert (settings.dynamic_range == DynamicRangePolicy.AUTOMATIC &&
        settings.sample_depth == SampleDepth.AUTOMATIC);
    view.clear ();
    var png_options = new ConversionOptions (ImageFormat.PNG);
    yield view.load_file (sdr);
    yield new ImageConverter ().convert_crop (edit, output, png_options);
    var result = yield decoder.open (new ImageSource (output));
    assert (result.hdr && result.has_alpha && result.bit_depth == 16);
    compare (expected, result.preview, 0.005);

    // Reject implicit tone mapping and retain the existing destination on failure.
    var existing = directory.get_child ("existing.webp");
    FileUtils.set_contents (existing.get_path (), "existing destination");
    try {
        yield new ImageConverter ().convert_crop (edit, existing, new ConversionOptions (ImageFormat.WEBP));
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        string retained;
        FileUtils.get_contents (existing.get_path (), out retained);
        assert (retained == "existing destination");
    }
    var sdr_settings = new ConversionOptions (ImageFormat.WEBP);
    sdr_settings.dynamic_range = DynamicRangePolicy.SDR;
    yield new ImageConverter ().convert_crop (edit, existing, sdr_settings);
    var converted = yield decoder.open (new ImageSource (existing));
    assert (!converted.hdr && converted.has_alpha && converted.width == 3 && converted.height == 2);
    var canceled = new Cancellable ();
    canceled.cancel ();
    try {
        yield new ImageConverter ().convert_crop (edit, output, png_options, canceled);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        var intact = yield decoder.open (new ImageSource (output));
        compare (result.preview, intact.preview, 0.00001);
    }
}

/** Exercises timing and durable selected-frame export after the host clears the viewer. */
private async void verify_animation (ImageView view, File animation, File directory)
                                     throws Error {
    view.presentation_policy = PresentationPolicy.SDR;
    yield view.load_file (animation);
    assert (view.animated && view.document.hdr && view.document.frame_count == 4);
    var timing = yield view.document.read_frame_durations ();
    assert (timing.length == 4 && timing[0] == 40000 && timing[1] == 70000 &&
        timing[2] == 120000 && timing[3] == 200000);
    yield view.seek_frame (1);
    assert (view.current_frame == 1 && view.selected_document.frame == 1);
    var selected = view.selected_document;
    var decoder = new DecoderRegistry ();
    var still = directory.get_child ("displayed.TIF");
    view.rotate (CropRotation.CLOCKWISE_90);
    var captured = view.capture_image ();
    yield new ImageConverter ().convert_crop (captured, still, ConversionOptions.for_destination (still));
    var rotated = yield decoder.open (new ImageSource (still));
    var selection = new ImageCrop (selected, PixelRegion (0, 0, selected.width, selected.height),
        CropRotation.CLOCKWISE_90);
    var expected = yield selection.render_preview (4096);
    assert (rotated.hdr && rotated.has_alpha);
    compare (expected, rotated.preview, 0.001);
    view.rotate (CropRotation.CLOCKWISE_270);
    var converter = new ImageConverter ();
    var incompatible = directory.get_child ("complete.tiff");
    FileUtils.set_contents (incompatible.get_path (), "unchanged");
    try {
        yield converter.convert_document (selected, incompatible,
            ConversionOptions.for_destination (incompatible), ConversionScope.COMPLETE);
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        string contents;
        FileUtils.get_contents (incompatible.get_path (), out contents);
        assert (contents == "unchanged");
    }
    var complete = directory.get_child ("complete.apng");
    yield converter.convert_document (selected, complete, ConversionOptions.for_destination (complete),
        ConversionScope.COMPLETE);
    var restored = yield decoder.open (new ImageSource (complete));
    assert (restored.animated && restored.hdr && restored.has_alpha && restored.frame_count == 4);
    assert (restored.loop_count == selected.loop_count);
    var durations = yield restored.read_frame_durations ();
    assert (durations.length == timing.length);
    for (var index = 0; index < durations.length; index++) {
        assert (durations[index] == timing[index]);
    }
    view.clear ();
    try {
        view.capture_image ();
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        var intact = yield decoder.open (new ImageSource (still));
        compare (rotated.preview, intact.preview, 0.00001);
    }
    var first = directory.get_child ("frame3.tiff");
    var second = directory.get_child ("frame1.tiff");
    var reference = yield selected.open_frame (3);
    yield converter.convert_document (reference, first, new ConversionOptions (ImageFormat.TIFF));
    yield converter.convert_document (selected, second, new ConversionOptions (ImageFormat.TIFF));
    var last = yield decoder.open (new ImageSource (first));
    var middle = yield decoder.open (new ImageSource (second));
    assert (last.hdr && middle.hdr && !last.animated && !middle.animated);
    assert (last.has_alpha && middle.has_alpha);
    compare (reference.preview, last.preview, 0.001);
    compare (selected.preview, middle.preview, 0.001);
}

/** Verifies the typed canvas-to-conversion workflow independently of the display policy. */
private async void verify_canvas_export (ImageCropView crop, File directory) throws Error {
    var canvas = new ImageCanvas ();
    var raster = new MutablePixelBuffer (8, 6, PixelFormat.RGBA16F, ImageDynamicRange.HDR);
    raster.fill_region (PixelRegion (0, 0, 8, 6), PixelColor (2.0f, 0.125f, 0.0f, 0.5f));
    canvas.buffer = raster;
    canvas.presentation_policy = PresentationPolicy.SDR;
    var saved = raster.snapshot ();
    raster.set_pixel (2, 2, PixelColor (0, 0, 1));
    assert (saved.get_pixel (2, 2).red == 2 && raster.get_pixel (2, 2).red == 0);
    var converter = new ImageConverter ();
    var hdr = directory.get_child ("canvas-hdr.tiff");
    var settings = new ConversionOptions (ImageFormat.TIFF);
    yield converter.convert_pixels (saved, raster.dynamic_range, hdr, settings);
    yield crop.image_view.load_file (hdr);
    assert (crop.image_view.document.hdr);
    crop.constrain_ratio (0);
    crop.set_region (PixelRegion (1, 1, 4, 3));
    var selection = crop.capture_crop ();
    var selected = yield selection.render_pixels ();
    assert (selected.width == 4 && selected.height == 3);
    assert (Math.fabs (selected.get_pixel (1, 1).red - 2) < 0.01);
    assert (Math.fabs (selected.get_pixel (1, 1).alpha - 0.5) < 0.01);
    var output = directory.get_child ("canvas-sdr.png");
    var sdr = new ConversionOptions (ImageFormat.PNG);
    sdr.dynamic_range = DynamicRangePolicy.SDR;
    var imported = yield MutablePixelBuffer.from_crop (selection, PixelFormat.RGBA32F);
    yield converter.convert_mutable (imported, output, sdr);
    var document = yield new DecoderRegistry ().open (new ImageSource (output));
    assert (!document.hdr && document.has_alpha && document.width == 4 && document.height == 3);
    assert (raster.get_pixel (1, 1).red == 2);
    canvas.buffer = null;
}

/** Runs the same consumer workflow using build-tree or installed public bindings. */
private async void verify (ImageCropView crop, ImageView view, string[] args) throws Error {
    var directory = File.new_for_path (Environment.get_tmp_dir ());
    yield verify_crop (crop, directory, File.new_for_path (args[1]));
    yield verify_animation (view, File.new_for_path (args[2]), directory);
    yield verify_canvas_export (crop, directory);
}

/** Hosts the two GTK controls on a main context for the public workflow regression. */
int main (string[] args) {
    if (args.length != 3) {
        return 2;
    }
    if (!Gtk.init_check ()) {
        return 77;
    }
    var crop = new ImageCropView ();
    var view = new ImageView ();
    var box = new Gtk.Box (Gtk.Orientation.HORIZONTAL, 8);
    box.append (crop);
    box.append (view);
    var window = new Gtk.Window ();
    window.set_default_size (960, 720);
    window.child = box;
    window.present ();
    var loop = new MainLoop ();
    var status = 0;
    verify.begin (crop, view, args, (obj, result) => {
        try {
            verify.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    window.destroy ();
    return status;
}
