using ImageKit;

/** Produces a small QOI whose width exceeds the preview transport's former edge limit. */
private Bytes wide_qoi () {
    var data = new ByteArray ();
    data.append ({ 'q', 'o', 'i', 'f', 0, 0, 0x13, 0x89, 0, 0, 0, 2, 4, 0 });
    // One red, partially transparent pixel followed by QOI run opcodes.
    data.append ({ 0xff, 255, 0, 0, 128 });
    var remaining = 5001 * 2 - 1;
    while (remaining > 0) {
        var count = int.min (remaining, 62);
        data.append ({ (uint8) (0xc0 | (count - 1)) });
        remaining -= count;
    }
    data.append ({ 0, 0, 0, 0, 0, 0, 0, 1 });
    return new Bytes (data.data);
}

/** Reads a channel from the first pixel in a linear RGBA buffer. */
private float sample_channel (PixelBuffer pixels, int channel) {
    unowned uint8[] bytes = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[4 * channel], 4);
    return value;
}

/** Exercises the actual native and fallback export paths with a small set of formats. */
private async void verify_exports (string jpeg_path) throws Error {
    var decoder = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
    var source = new ImageSource (File.new_for_path (jpeg_path));
    var original = yield decoder.inspect (source);
    var settings = new ExportOptions ();
    settings.metadata = "remove-all";
    settings.dynamic_range = "preserve";
    settings.bit_depth = 0;
    var directory = Environment.get_tmp_dir ();
    var png = File.new_for_path (Path.build_filename (directory, "converted.png"));
    var tiff = File.new_for_path (Path.build_filename (directory, "converted.tiff"));
    yield encoder.encode (source, png, settings);
    settings.format = "tiff";
    yield encoder.encode (new ImageSource (png), tiff, settings);
    var result = yield decoder.open (new ImageSource (tiff));
    assert (result.mime_type == "image/tiff" && result.bit_depth == 16);
    assert (result.width == original.width && result.height == original.height);

    // The standard raster baseline must round-trip; missing encoders are failures, not skips.
    // Use a small but valid canvas for HEVC encoders with minimum block-size requirements.
    settings.width = 64;
    settings.height = 64;
    settings.maintain_aspect = false;
    foreach (var id in new string[] { "jpeg", "gif", "jp2", "webp", "avif", "heif", "heic",
        "jxl", "bmp", "ico", "qoi", "tga", "dds", "pbm", "pgm", "ppm", "pnm" }) {
        settings.format = id;
        settings.bit_depth = id == "pbm" ? 1 : id == "pgm" || id == "ppm" ? 16 : 8;
        var destination = File.new_for_path (Path.build_filename (directory, "converted." + id));
        yield encoder.encode (source, destination, settings);
        var decoded = yield decoder.open (new ImageSource (destination));
        assert (decoded.width == 64 && decoded.height == 64);
        assert (!decoded.hdr && !decoded.animated && decoded.page_count == 1);
        if (id == "pbm" || id == "pgm" || id == "ppm" || id == "pnm") {
            assert (decoded.mime_type.has_prefix ("image/x-portable-"));
            assert (decoded.bit_depth == settings.bit_depth);
        }
        if (id in new string[] { "bmp", "ico", "qoi", "tga", "dds" }) {
            assert (decoded.decoder == "raster-native");
            assert (sample_channel (decoded.preview, 0) > 0.9f);
        }
        FileUtils.unlink (destination.get_path ());
    }

    // Required additional still modes, including exact depth and explicit decoder selection.
    foreach (var id in new string[] { "pam", "pcx", "xbm", "xpm", "icns", "wbmp",
        "farbfeld", "psd", "psb", "ktx", "ktx2", "astc" }) {
        settings.format = id;
        var monochrome = id == "xbm" || id == "wbmp";
        settings.bit_depth = monochrome ? 1 : id in new string[] {
            "pam", "farbfeld", "psd", "psb" } ? 16 : 8;
        settings.alpha_mode = "automatic";
        var destination = File.new_for_path (Path.build_filename (directory, "converted." + id));
        yield encoder.encode (source, destination, settings);
        var decoded = yield decoder.open (new ImageSource (destination));
        assert (decoded.decoder == "raster-native" && decoded.page_count == 1);
        assert (decoded.width == 64 && decoded.height == 64 && !decoded.hdr);
        assert (decoded.bit_depth == settings.bit_depth);
        if (id == "farbfeld") {
            assert (decoded.supports_regions);
            var tile = yield decoded.render_region (63, 63, 1, 1, 1);
            assert (sample_channel (tile, 0) > 0.9f);
        }

        if (monochrome) {
            assert (sample_channel (decoded.preview, 0) == sample_channel (decoded.preview, 1));
            assert (sample_channel (decoded.preview, 1) == sample_channel (decoded.preview, 2));
        } else {
            assert (sample_channel (decoded.preview, 0) > 0.9f);
        }
        FileUtils.unlink (destination.get_path ());
    }
    settings.alpha_mode = "legacy";
    settings.width = settings.height = 0;
    settings.maintain_aspect = true;
    // QOI is now a mandatory native raster path, independently of Glycin availability.
    var payload = wide_qoi ();
    var qoi = yield ImageSource.from_bytes (payload);
    var output = File.new_for_path (Path.build_filename (directory, "wide.png"));
    settings.format = "png";
    settings.bit_depth = 16;
    var opened = yield decoder.open (qoi);
    assert (opened.width == 5001 && opened.height == 2 && opened.preview.width < 5001);
    yield encoder.encode (qoi, output, settings);
    var exported = yield decoder.open (new ImageSource (output));
    assert (exported.width == 5001 && exported.height == 2 && exported.has_alpha);
    var edge = yield exported.render_region (5000, 1, 1, 1, 1);
    assert (sample_channel (edge, 0) > 0.99f);
    assert (Math.fabs (sample_channel (edge, 3) - 128.0 / 255) < 0.002);
    var retained = yield qoi.file.load_bytes_async (null, null);
    assert (retained.compare (payload) == 0);

    // A still texture and the 16-bit RGBA formats must retain meaningful transparency.
    foreach (var id in new string[] { "pam", "farbfeld", "icns", "ktx", "ktx2" }) {
        settings.format = id;
        settings.bit_depth = id == "pam" || id == "farbfeld" ? 16 : 8;
        settings.alpha_mode = "preserve";
        settings.width = settings.height = 64;
        settings.maintain_aspect = false;
        var target = File.new_for_path (Path.build_filename (directory, "alpha." + id));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.has_alpha && decoded.width == 64 && decoded.height == 64);
        assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) < 0.005);
        FileUtils.unlink (target.get_path ());
    }
    // A flattened PSD must not silently lose or corrupt meaningful alpha.
    settings.format = "psd";
    settings.bit_depth = 16;
    settings.alpha_mode = "preserve";
    var flat = File.new_for_path (Path.build_filename (directory, "alpha.psd"));
    try {
        yield encoder.encode (qoi, flat, settings);
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (!flat.query_exists ());
    }
    settings.alpha_mode = "composite";
    yield encoder.encode (qoi, flat, settings);
    var flattened_document = yield decoder.open (new ImageSource (flat));
    assert (!flattened_document.has_alpha);
    FileUtils.unlink (flat.get_path ());
    settings.format = "png";
    settings.bit_depth = 16;
    settings.alpha_mode = "legacy";
    settings.width = settings.height = 0;
    settings.maintain_aspect = true;

    var recipe = new RenderOptions ();
    recipe.crop_width = 0.5;
    recipe.turns = 1;
    yield encoder.encode (qoi, output, settings, recipe);
    var cropped = yield decoder.inspect (new ImageSource (output));
    assert (cropped.width == 2 && cropped.height == 2500);

    var stop = new Cancellable ();
    stop.cancel ();
    try {
        yield encoder.encode (qoi, output, settings, null, stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        var unchanged = yield decoder.inspect (new ImageSource (output));
        assert (unchanged.width == 2 && unchanged.height == 2500);
    }

    settings.dynamic_range = "sdr";
    settings.alpha_mode = "composite";
    settings.background_blue = 1;
    yield encoder.encode (qoi, output, settings);
    var flattened = yield decoder.open (new ImageSource (output));
    assert (!flattened.has_alpha && flattened.width == 5001);
    var pixel = yield flattened.render_region (5000, 1, 1, 1, 1);
    assert (Math.fabs (sample_channel (pixel, 0) - 128.0 / 255) < 0.005);
    assert (Math.fabs (sample_channel (pixel, 2) - 127.0 / 255) < 0.005);
}

/** Runs the focused cross-format export integration scenario. */
int main (string[] args) {
    if (args.length != 2) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_exports.begin (args[1], (obj, result) => {
        try {
            verify_exports.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
