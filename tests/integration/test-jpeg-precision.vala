using ImageKit;

/** Creates a small opaque, non-neutral QOI reference without an external encoder. */
private Bytes precision_reference () {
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
private async void verify_still (ImageConverter converter, DecoderRegistry decoder,
                                ImageSource source, PixelBuffer reference, ConversionOptions options,
                                string route, double tolerance) throws Error {
    var target = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "precision.jpg"));
    try {
        yield converter.convert (source, target, options);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.decoder == route && decoded.source_bit_depth == (int) options.sample_depth);
        assert (decoded.width == 24 && decoded.height == 16 && decoded.page_count == 1);
        assert (!decoded.hdr && !decoded.animated);
        for (var channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample (decoded.preview, channel) -
                sample (reference, channel)) < tolerance);
        }
        assert (Math.fabs (sample (decoded.preview, 3) - 1) < 0.01);
        stdout.printf ("JPEG/%d: verified public round trip\n", (int) options.sample_depth);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Verifies ordinary high-precision JPEG through the installed public contract. */
private async void verify_jpeg_precision () throws Error {
    var converter = new ImageConverter ();
    var decoder = new DecoderRegistry ();
    var source = yield ImageSource.from_bytes (precision_reference ());
    var original = yield decoder.open (source);
    var settings = new ConversionOptions (ImageFormat.JPEG);
    settings.metadata_policy = MetadataPolicy.REMOVE;
    settings.dynamic_range = DynamicRangePolicy.SDR;
    settings.color_space = ConversionColorSpace.SRGB;
    settings.alpha_policy = AlphaPolicy.DISCARD;
    settings.sample_depth = SampleDepth.BIT_12;
    settings.quality = 95;
    yield verify_still (converter, decoder, source, original.preview, settings,
        "jpeg-precision-native", 0.04);
}

/** Executes the ordinary precision integration scenario under the isolated test runner. */
int main (string[] args) {
    if (args.length != 1) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_jpeg_precision.begin ( (obj, result) => {
        try {
            verify_jpeg_precision.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
