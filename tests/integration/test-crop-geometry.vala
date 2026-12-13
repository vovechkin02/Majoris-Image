using ImageKit;

/** Reads one channel from the original linear float pixel transport. */
private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] bytes = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[y * pixels.stride + 16 * x + 4 * channel], 4);
    return value;
}

/** Checks integer edge transforms independently of decoding and GTK allocation. */
private void verify_region_transforms () {
    var original = PixelRegion (2, 3, 5, 7);
    foreach (var rotation in new CropRotation[] { CropRotation.NONE, CropRotation.CLOCKWISE_90,
        CropRotation.CLOCKWISE_180, CropRotation.CLOCKWISE_270 }) {
        foreach (var flip_x in new bool[] { false, true }) {
            foreach (var flip_y in new bool[] { false, true }) {
                var oriented = original.orient (17, 13, rotation, flip_x, flip_y);
                var width = (int) rotation % 2 == 0 ? 17 : 13;
                var height = (int) rotation % 2 == 0 ? 13 : 17;
                assert (oriented.is_within (width, height));
                var restored = oriented.unorient (17, 13, rotation, flip_x, flip_y);
                assert (restored.x == original.x && restored.y == original.y &&
                    restored.width == original.width && restored.height == original.height);
            }
        }
    }
    var clockwise = original.orient (17, 13, CropRotation.CLOCKWISE_90);
    assert (clockwise.x == 3 && clockwise.y == 2 && clockwise.width == 7 && clockwise.height == 5);
    var invalid = PixelRegion (int.MAX, 0, 2, 2).orient (17, 13, CropRotation.NONE);
    assert (invalid.width == 0 && invalid.height == 0);
}

/** Verifies all EXIF orientations with independently known colors and a transformed crop. */
private async void verify_orientation (DecoderRegistry decoder,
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
        var crop = new ImageCrop (document, PixelRegion (width - 2, height - 1, 2, 1),
            CropRotation.CLOCKWISE_90, false, true);
        assert (crop.width == 1 && crop.height == 2);
        var pixels = yield crop.render_pixels ();
        assert (pixels.width == 1 && pixels.height == 2);
        var settings = new ConversionOptions (ImageFormat.PNG);
        settings.metadata_policy = MetadataPolicy.REMOVE;
        yield new ImageConverter ().convert_crop (crop, destination, settings);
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
private PixelBuffer pattern (bool hdr) throws Error {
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
    return new PixelBuffer (17, 13, new Bytes (bytes));
}

/** Checks that tiny source previews cannot lower the precision of an exported crop. */
private async void verify_precision (DecoderRegistry decoder,
    File input, File output, bool hdr) throws Error {
    var options = new ConversionOptions (ImageFormat.PNG);
    options.sample_depth = SampleDepth.BIT_16;
    var input_pixels = pattern (hdr);
    yield new ImageConverter ().convert_pixels (input_pixels,
        hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR, input, options);
    var request = new DecodeOptions ();
    request.preview_size = 3;
    var document = yield decoder.open (new ImageSource (input), request);
    assert (document.width == 17 && document.height == 13 && document.hdr == hdr);
    assert (document.bit_depth == 16 && document.has_alpha && document.preview.width == 3);
    var crop = new ImageCrop (document, PixelRegion (12, 7, 5, 6),
        CropRotation.CLOCKWISE_90, true);
    assert (crop.dynamic_range == (hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR));
    assert (crop.width == 6 && crop.height == 5);
    var rendered = yield crop.render_pixels ();
    assert (rendered.width == 6 && rendered.height == 5);
    var part = yield crop.render_region (PixelRegion (1, 2, 3, 2));
    assert (part.width == 3 && part.height == 2);
    for (int y = 0; y < part.height; y++) {
        for (int x = 0; x < part.width; x++) {
            for (int channel = 0; channel < 4; channel++) {
                assert (Math.fabs (sample (part, x, y, channel) -
                    sample (rendered, x + 1, y + 2, channel)) < 0.0002);
            }
        }
    }
    var imported = yield MutablePixelBuffer.from_crop (crop, PixelFormat.RGBA32F);
    assert (imported.width == crop.width && imported.height == crop.height && imported.revision == 0);
    assert (Math.fabs (imported.get_pixel (1, 2).red - sample (rendered, 1, 2, 0)) < 0.0002);
    // Compare the packed forward-row path against the existing native orientation path.
    if (!hdr) {
        for (var turn = 0; turn < 4; turn++) {
            for (var mirrors = 0; mirrors < 4; mirrors++) {
                var oriented = new ImageCrop (document, crop.region, (CropRotation) turn,
                    (mirrors & 1) != 0, (mirrors & 2) != 0);
                var expected_pixels = yield oriented.render_pixels ();
                var packed = yield MutablePixelBuffer.from_crop (oriented, PixelFormat.RGBA32F);
                assert (packed.width == oriented.width && packed.height == oriented.height);
                var actual_pixels = packed.snapshot ();
                for (var row = 0; row < packed.height; row++) {
                    for (var column = 0; column < packed.width; column++) {
                        for (var channel = 0; channel < 4; channel++) {
                            assert (Math.fabs (sample (actual_pixels, column, row, channel) -
                                sample (expected_pixels, column, row, channel)) < 0.0002);
                        }
                    }
                }
            }
        }
    }
    var preview = yield crop.render_preview (3);
    assert (preview.width == 3 && preview.height <= 3);
    var settings = new ConversionOptions (ImageFormat.TIFF);
    yield new ImageConverter ().convert_crop (crop, output, settings);
    var restored = yield decoder.open (new ImageSource (output));
    assert (restored.width == 6 && restored.height == 5 && restored.hdr == hdr);
    assert (restored.has_alpha && restored.bit_depth == (hdr ? 32 : 16));
    for (var y = 0; y < 5; y++) {
        for (var x = 0; x < 6; x++) {
            for (var channel = 0; channel < 4; channel++) {
                var expected = sample (input_pixels, 12 + y, 7 + x, channel);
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

/** Exercises exact crops wider than the normal preview ceiling, bounds and cancellation. */
private async void verify_exact_crop (DecoderRegistry decoder, File input, File output)
    throws Error {
    var values = new float[5002 * 32 * 4];
    for (var row = 0; row < 32; row++) {
        for (var column = 0; column < 5002; column++) {
            var index = (row * 5002 + column) * 4;
            values[index] = (float) (column % 2);
            values[index + 3] = 1.0f;
        }
    }
    var bytes = new uint8[values.length * 4];
    Memory.copy (bytes, values, bytes.length);
    var pixels = new PixelBuffer (5002, 32, new Bytes (bytes));
    var converter = new ImageConverter ();
    var options = new ConversionOptions (ImageFormat.PNG);
    yield converter.convert_pixels (pixels, ImageDynamicRange.SDR, input, options);
    var request = new DecodeOptions ();
    request.preview_size = 512;
    var document = yield decoder.open (new ImageSource (input), request);
    var crop = new ImageCrop (document, PixelRegion (1, 0, 5000, 32));
    var exact = yield crop.render_pixels ();
    assert (exact.width == 5000 && exact.height == 32);
    assert (sample (exact, 0, 0, 0) > 0.99 && sample (exact, 4999, 0, 0) < 0.01);
    yield new ImageConverter ().convert_crop (crop, output, new ConversionOptions (ImageFormat.TIFF));
    var restored = yield decoder.open (new ImageSource (output), request);
    assert (restored.width == 5000 && restored.height == 32);
    try {
        new ImageCrop (document, PixelRegion (int.MAX, 0, 1, 1));
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (error.message.length > 0);
    }
    try {
        new ImageCrop (document, PixelRegion (0, 0, 1, 1), (CropRotation) 99);
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (error.message.length > 0);
    }
    var stop = new Cancellable ();
    stop.cancel ();
    try {
        yield crop.render_pixels (stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (error.message.length > 0);
    }
    var before = yield output.load_bytes_async (null, null);
    try {
        yield new ImageConverter ().convert_crop (crop, output, new ConversionOptions (ImageFormat.TIFF), stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (error.message.length > 0);
    }
    var after = yield output.load_bytes_async (null, null);
    assert (before.compare (after) == 0);
    // A captured crop may outlive its viewer, but must not read a changed source.
    yield converter.convert_pixels (new PixelBuffer (1, 1, new Bytes (new uint8[16])),
        ImageDynamicRange.SDR, input, options);
    try {
        yield crop.render_pixels ();
        assert_not_reached ();
    } catch (ImageError.SOURCE_CHANGED error) {
        assert (error.message.length > 0);
    }
}

/** Verifies quarter-turn and mirror geometry preserve HDR samples and straight alpha. */
private async void verify_rotation (DecoderRegistry decoder,
    File input, File output) throws Error {
    var values = new float[23 * 17 * 4];
    for (var y = 0; y < 17; y++) {
        for (var x = 0; x < 23; x++) {
            var i = 4 * (y * 23 + x);
            values[i] = x < 11 ? 2.0f : 0.0f;
            values[i + 2] = x < 11 ? 0.0f : 3.0f;
            values[i + 3] = x < 11 ? 0.5f : 0.0f;
        }
    }
    var bytes = new uint8[values.length * 4];
    Memory.copy (bytes, values, bytes.length);
    var options = new ConversionOptions (ImageFormat.TIFF);
    options.sample_depth = SampleDepth.BIT_32;
    yield new ImageConverter ().convert_pixels (new PixelBuffer (23, 17, new Bytes (bytes)),
        ImageDynamicRange.HDR, input, options);
    var source = yield decoder.open (new ImageSource (input));
    var crop = new ImageCrop (source, PixelRegion (1, 1, 21, 15),
        CropRotation.CLOCKWISE_90, true);
    var result = yield crop.render_pixels ();
    assert (result.width == 15 && result.height == 21);
    for (var y = 0; y < result.height; y++) {
        for (var x = 0; x < result.width; x++) {
            var alpha = sample (result, x, y, 3);
            var visible = y < 10;
            assert (Math.fabs (alpha - (visible ? 0.5 : 0.0)) < 0.001);
            if (visible) {
                assert (Math.fabs (sample (result, x, y, 0) - 2) < 0.001);
                assert (Math.fabs (sample (result, x, y, 2)) < 0.001);
            }
        }
    }
    yield new ImageConverter ().convert_crop (crop, output, options);
    var restored = yield decoder.open (new ImageSource (output));
    assert (restored.hdr && restored.has_alpha && restored.width == result.width &&
        restored.height == result.height);
    for (var y = 0; y < restored.height; y++) {
        for (var x = 0; x < restored.width; x++) {
            for (var c = 0; c < 4; c++) {
                assert (Math.fabs (sample (restored.preview, x, y, c) -
                    sample (result, x, y, c)) < 0.001);
            }
        }
    }
}

/** Compares native multi-strip imports against exact native crops across raster codecs. */
private async void verify_import_codecs (DecoderRegistry decoder, File directory) throws Error {
    var source = new MutablePixelBuffer (2048, 1025, PixelFormat.RGBA8);
    source.fill_region (PixelRegion (0, 0, 2048, 1025), PixelColor (0.25f, 0.5f, 0.75f));
    source.fill_region (PixelRegion (0, 512, 2048, 513), PixelColor (0.75f, 0.25f, 0.5f));
    var converter = new ImageConverter ();
    ImageFormat[] formats = { ImageFormat.JPEG, ImageFormat.TIFF, ImageFormat.HEIF };
    string[] extensions = { "jpg", "tiff", "heif" };
    for (var index = 0; index < formats.length; index++) {
        var destination = directory.get_child ("native-import." + extensions[index]);
        try {
            var options = new ConversionOptions (formats[index]);
            options.sample_depth = formats[index] == ImageFormat.TIFF ?
                SampleDepth.BIT_16 : SampleDepth.BIT_8;
            yield converter.convert_mutable (source, destination, options);
            var request = new DecodeOptions ();
            request.preview_size = 2;
            var document = yield decoder.open (new ImageSource (destination), request);
            var crop = new ImageCrop (document, PixelRegion (0, 0, 2048, 1025),
                CropRotation.CLOCKWISE_90, true);
            var imported = yield MutablePixelBuffer.from_crop (crop, PixelFormat.RGBA32F);
            assert (imported.width == 1025 && imported.height == 2048 && imported.revision == 0);
            assert (imported.color_provenance == PixelColorProvenance.CANONICAL);
            // Probe both sides of the 1024-row boundary and the final partial strip.
            foreach (var x in new int[] { 0, 511, 512, 1023, 1024 }) {
                var reference = yield crop.render_region (PixelRegion (x, 100, 1, 1));
                var expected = reference.get_pixel (0, 0);
                var actual = imported.get_pixel (x, 100);
                assert (Math.fabs (expected.red - actual.red) < 0.0002);
                assert (Math.fabs (expected.green - actual.green) < 0.0002);
                assert (Math.fabs (expected.blue - actual.blue) < 0.0002);
                assert (Math.fabs (expected.alpha - actual.alpha) < 0.0002);
            }
        } finally {
            FileUtils.unlink (destination.get_path ());
        }
    }
}

/** Runs the focused crop regressions with independent temporary outputs. */
private async void verify (string fixture) throws Error {
    verify_region_transforms ();
    var decoder = new DecoderRegistry ();
    var directory = File.new_for_path (Environment.get_tmp_dir ());
    var input = directory.get_child ("geometry-source.png");
    var output = directory.get_child ("geometry-output.tiff");
    var oriented = directory.get_child ("geometry-oriented.png");
    try {
        yield verify_orientation (decoder, Path.get_dirname (fixture), oriented);
        yield verify_precision (decoder, input, output, false);
        yield verify_precision (decoder, input, output, true);
        yield verify_exact_crop (decoder, input, output);
        yield verify_rotation (decoder, input, output);
        yield verify_import_codecs (decoder, directory);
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
