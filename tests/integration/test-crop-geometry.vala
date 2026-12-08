using ImageKit;

/** Reads one channel from the original linear float pixel transport. */
private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] bytes = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[y * pixels.stride + 16 * x + 4 * channel], 4);
    return value;
}

/** Verifies all EXIF orientations with independently known colors and a transformed crop. */
private async void verify_orientation (DecoderRegistry decoder, EncoderRegistry encoder,
    string fixture_directory, File destination) throws Error {
    int[,] expected = {
        { 4, 2, 1, 6, 3, 5 }, { 1, 2, 4, 5, 3, 6 },
        { 5, 3, 6, 1, 2, 4 }, { 6, 3, 5, 4, 2, 1 },
        { 4, 6, 2, 3, 1, 5 }, { 6, 4, 3, 2, 5, 1 },
        { 5, 1, 3, 2, 6, 4 }, { 1, 5, 2, 3, 4, 6 }
    };
    var request = new DecodeOptions ();
    request.preview_size = 1;
    for (var orientation = 0; orientation < 8; orientation++) {
        var path = Path.build_filename (fixture_directory,
            "orientation-%d.tiff".printf (orientation + 1));
        var document = yield decoder.open (new ImageSource (File.new_for_path (path)), request);
        var width = orientation < 4 ? 3 : 2;
        var height = orientation < 4 ? 2 : 3;
        assert (document.width == width && document.height == height);
        var recipe = new RenderOptions ();
        recipe.crop_x = (double) (width - 2) / width;
        recipe.crop_y = (double) (height - 1) / height;
        recipe.crop_width = 2.0 / width;
        recipe.crop_height = 1.0 / height;
        recipe.turns = -3;
        recipe.flip_y = true;
        var pixels = yield document.render_edit (recipe, 16);
        assert (pixels.width == 1 && pixels.height == 2);
        var settings = ExportOptions.for_conversion ("png");
        settings.metadata = "remove-all";
        yield encoder.encode_document (document, destination, settings, recipe);
        var restored = yield decoder.open (new ImageSource (destination));
        assert (restored.width == 1 && restored.height == 2);
        for (var row = 0; row < 2; row++) {
            var color = expected[orientation, height * width - 1 - row];
            for (var channel = 0; channel < 3; channel++) {
                var value = (color & (4 >> channel)) != 0 ? 1.0 : 0.0;
                assert (Math.fabs (sample (pixels, 0, row, channel) - value) < 0.005);
                assert (Math.fabs (sample (restored.preview, 0, row, channel) - value) < 0.005);
            }
        }
    }
}

/** Makes an asymmetric image with precision, color and alpha changes across the crop. */
private MediaFrame pattern (bool hdr) throws Error {
    var values = new float[17 * 13 * 4];
    for (var y = 0; y < 13; y++) {
        for (var x = 0; x < 17; x++) {
            var i = 4 * (y * 17 + x);
            values[i] = (float) ((x + 1) * (hdr ? 0.125 : 0.03125));
            values[i + 1] = (float) ((y + 1) * 0.03125);
            values[i + 2] = 0.12345f;
            values[i + 3] = (float) (0.25 + x / 32.0);
        }
    }
    var bytes = new uint8[values.length * 4];
    Memory.copy (bytes, values, bytes.length);
    return new MediaFrame (new PixelBuffer (17, 13, new Bytes (bytes)), hdr);
}

/** Checks that tiny source previews cannot lower the precision of an exported crop. */
private async void verify_precision (DecoderRegistry decoder, EncoderRegistry encoder,
    File input, File output, bool hdr) throws Error {
    var frame = pattern (hdr);
    var options = ExportOptions.for_conversion ("png");
    options.bit_depth = 16;
    yield encoder.encode_media_frame (frame, input, options);
    var request = new DecodeOptions ();
    request.preview_size = 3;
    var document = yield decoder.open (new ImageSource (input), request);
    assert (document.width == 17 && document.height == 13 && document.hdr == hdr);
    assert (document.bit_depth == 16 && document.has_alpha && document.preview.width == 3);
    var recipe = new RenderOptions ();
    recipe.crop_x = 12.0 / 17;
    recipe.crop_y = 7.0 / 13;
    recipe.crop_width = 5.0 / 17;
    recipe.crop_height = 6.0 / 13;
    recipe.turns = 1;
    recipe.flip_x = true;
    var rendered = yield document.render_edit (recipe, 32);
    assert (rendered.width == 6 && rendered.height == 5);
    var settings = ExportOptions.for_conversion ("tiff");
    yield encoder.encode_document (document, output, settings, recipe);
    var restored = yield decoder.open (new ImageSource (output));
    assert (restored.width == 6 && restored.height == 5 && restored.hdr == hdr);
    assert (restored.has_alpha && restored.bit_depth == (hdr ? 32 : 16));
    for (var y = 0; y < 5; y++) {
        for (var x = 0; x < 6; x++) {
            for (var channel = 0; channel < 4; channel++) {
                var expected = sample (frame.pixels, 12 + y, 7 + x, channel);
                var actual = sample (rendered, x, y, channel);
                var exported = sample (restored.preview, x, y, channel);
                if (Math.fabs (actual - expected) >= (hdr ? 0.004 : 0.0002) ||
                    Math.fabs (exported - actual) >= 0.0002) {
                    stderr.printf ("Crop precision (%s) (%d,%d) channel %d: expected %.9g, rendered %.9g, exported %.9g\n",
                        hdr ? "HDR" : "SDR", x, y, channel, expected, actual, exported);
                }
                assert (Math.fabs (actual - expected) < (hdr ? 0.004 : 0.0002));
                assert (Math.fabs (exported - actual) < 0.0002);
            }
        }
    }
}

/** Verifies linear alpha-aware arbitrary-angle sampling using a constant HDR foreground. */
private async void verify_rotation (DecoderRegistry decoder, EncoderRegistry encoder,
    File output) throws Error {
    var values = new float[23 * 17 * 4];
    for (var y = 0; y < 17; y++) {
        for (var x = 0; x < 23; x++) {
            var i = 4 * (y * 23 + x);
            // Fully transparent blue must not contaminate the visible red foreground.
            values[i] = x < 11 ? 2.0f : 0.0f;
            values[i + 2] = x < 11 ? 0.0f : 3.0f;
            values[i + 3] = x < 11 ? 0.5f : 0.0f;
        }
    }
    var bytes = new uint8[values.length * 4];
    Memory.copy (bytes, values, bytes.length);
    var frame = new MediaFrame (new PixelBuffer (23, 17, new Bytes (bytes)), true);
    var recipe = new RenderOptions ();
    recipe.version = 3;
    recipe.angle = 23;
    recipe.crop_x = 1.0 / 23;
    recipe.crop_width = 21.0 / 23;
    recipe.crop_y = 1.0 / 17;
    recipe.crop_height = 15.0 / 17;
    foreach (var trim in new bool[] { false, true }) {
        recipe.straighten_crop = trim;
        var result = yield decoder.render_media_frame (frame, recipe);
        if (trim) {
            int width, height;
            RenderOptions.straightened_size (21, 15, 23, out width, out height);
            assert (result.pixels.width == width && result.pixels.height == height);
        }
        var mixed = false;
        for (var y = 0; y < result.pixels.height; y++) {
            for (var x = 0; x < result.pixels.width; x++) {
                var alpha = sample (result.pixels, x, y, 3);
                if (alpha > 0.02 && alpha < 0.48) {
                    mixed = true;
                    assert (Math.fabs (sample (result.pixels, x, y, 0) - 2) < 0.001);
                    assert (Math.fabs (sample (result.pixels, x, y, 2)) < 0.001);
                }
            }
        }
        assert (mixed);
        yield encoder.encode_media_frame (frame, output, ExportOptions.for_conversion ("tiff"), recipe);
        var restored = yield decoder.open (new ImageSource (output));
        assert (restored.hdr && restored.has_alpha && restored.width == result.pixels.width &&
            restored.height == result.pixels.height);
        for (var y = 0; y < restored.height; y++) {
            for (var x = 0; x < restored.width; x++) {
                for (var c = 0; c < 4; c++) {
                    assert (Math.fabs (sample (restored.preview, x, y, c) -
                        sample (result.pixels, x, y, c)) < 0.001);
                }
            }
        }
    }
    recipe.nearest_neighbor = true;
    var nearest = yield decoder.render_media_frame (frame, recipe);
    for (var y = 0; y < nearest.pixels.height; y++) {
        for (var x = 0; x < nearest.pixels.width; x++) {
            var alpha = sample (nearest.pixels, x, y, 3);
            assert (Math.fabs (alpha) < 0.001 || Math.fabs (alpha - 0.5) < 0.001);
        }
    }
}

/** Runs the focused crop regressions with independent temporary outputs. */
private async void verify (string fixture) throws Error {
    var decoder = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
    var directory = File.new_for_path (Environment.get_tmp_dir ());
    var input = directory.get_child ("geometry-source.png");
    var output = directory.get_child ("geometry-output.tiff");
    var oriented = directory.get_child ("geometry-oriented.png");
    try {
        yield verify_orientation (decoder, encoder, Path.get_dirname (fixture), oriented);
        yield verify_precision (decoder, encoder, input, output, false);
        yield verify_precision (decoder, encoder, input, output, true);
        yield verify_rotation (decoder, encoder, output);
    } finally {
        foreach (var file in new File[] { input, output, oriented }) {
            FileUtils.unlink (file.get_path ());
        }
    }
}

/** Runs the headless crop and geometry regression suite. */
int main (string[] args) {
    if (args.length != 2) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify.begin (args[1], (obj, response) => {
        try {
            verify.end (response);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
