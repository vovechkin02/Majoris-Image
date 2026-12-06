using ImageKit;

/** Creates a small opaque, non-neutral QOI reference without an external encoder. */
private Bytes specialist_reference () {
    var data = new ByteArray ();
    data.append ({ 'q', 'o', 'i', 'f', 0, 0, 0, 24, 0, 0, 0, 16, 4, 0 });
    data.append ({ 0xff, 48, 128, 224, 255 });
    var remaining = 24 * 16 - 1;
    while (remaining > 0) {
        var count = int.min (remaining, 62);
        data.append ({ (uint8) (0xc0 | (count - 1)) });
        remaining -= count;
    }
    data.append ({ 0, 0, 0, 0, 0, 0, 0, 1 });
    return new Bytes (data.data);
}

/** Reads the first pixel of the public float32 RGBA preview. */
private float sample (PixelBuffer pixels, int channel) {
    unowned uint8[] bytes = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[4 * channel], 4);
    return value;
}

/** Verifies the worker's actual codec route, source precision, geometry and decoded color. */
private async void verify_still (EncoderRegistry encoder, DecoderRegistry decoder,
                                ImageSource source, PixelBuffer reference, ExportOptions options,
                                string route, double tolerance) throws Error {
    var target = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "specialist." + (options.format == "jpeg" ? "jpg" : options.format)));
    try {
        yield encoder.encode (source, target, options);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.decoder == route && decoded.source_bit_depth == options.bit_depth);
        assert (decoded.width == 24 && decoded.height == 16 && decoded.page_count == 1);
        assert (!decoded.hdr && !decoded.animated);
        for (var channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample (decoded.preview, channel) -
                sample (reference, channel)) < tolerance);
        }
        assert (Math.fabs (sample (decoded.preview, 3) - 1) < 0.01);
        stdout.printf ("%s/%s/%d: verified public round trip\n", options.format,
            options.compression, options.bit_depth);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Checks Basis arrays with two distinguishable source pages, not duplicated stills. */
private async void verify_basis_array (EncoderRegistry encoder, DecoderRegistry decoder,
                                      ImageDocument planes, string selector) throws Error {
    var settings = new ExportOptions ();
    settings.format = "ktx2";
    settings.compression = selector;
    settings.metadata = "remove-all";
    settings.dynamic_range = "sdr";
    settings.profile = "srgb";
    settings.bit_depth = 8;
    settings.width = 24;
    settings.height = 16;
    settings.maintain_aspect = false;
    var target = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "specialist-array.ktx2"));
    try {
        yield encoder.encode_multipage (planes, target, 0, 2, settings);
        var array = yield decoder.open (new ImageSource (target));
        assert (array.page_count == 2 && !array.animated && !array.hdr);
        var first = yield array.open_page (0);
        var second = yield array.open_page (1);
        foreach (var page in new ImageDocument[] { first, second }) {
            assert (page.width == 24 && page.height == 16);
        }
        for (var channel = 0; channel < 3; channel++) {
            assert (sample (first.preview, channel) > 0.85);
            assert (sample (second.preview, channel) < 0.05);
        }
        stdout.printf ("%s: verified two distinct public array layers\n", selector);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Permanently registers specialist still probes and tests Basis array assembly. */
private async void verify_specialist_codecs (string planes_path) throws Error {
    var encoder = new EncoderRegistry ();
    var decoder = new DecoderRegistry ();
    var source = yield ImageSource.from_bytes (specialist_reference ());
    var original = yield decoder.open (source);
    var settings = new ExportOptions ();
    settings.format = "jpeg";
    settings.metadata = "remove-all";
    settings.dynamic_range = "sdr";
    settings.profile = "srgb";
    settings.alpha_mode = "discard";
    settings.compression = "none";
    settings.bit_depth = 12;
    settings.quality = 95;
    yield verify_still (encoder, decoder, source, original.preview, settings,
        "jpeg-precision-native", 0.04);
    settings.compression = "predictive";
    settings.lossless = true;
    foreach (var depth in new int[] { 8, 12, 16 }) {
        settings.bit_depth = depth;
        yield verify_still (encoder, decoder, source, original.preview, settings,
            "jpeg-precision-native", 0.01);
    }
    settings.format = "ktx2";
    settings.bit_depth = 8;
    settings.lossless = false;
    settings.alpha_mode = "preserve";
    var planes = yield decoder.open (new ImageSource (File.new_for_path (planes_path)));
    assert (planes.page_count == 4);
    foreach (var selector in new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" }) {
        settings.compression = selector;
        yield verify_still (encoder, decoder, source, original.preview, settings,
            "raster-native", 0.15);
        yield verify_basis_array (encoder, decoder, planes, selector);
    }
}

/** Executes the public specialist integration scenario under the isolated test runner. */
int main (string[] args) {
    if (args.length != 2) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_specialist_codecs.begin (args[1], (obj, result) => {
        try {
            verify_specialist_codecs.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
