using ImageKit;

/** Defines an asymmetric original-resolution pattern with a known cropped result. */
private bool bright_sample (int x, int y) {
    return x >= 64 && x < 96 && y >= 64;
}

/** Creates an opaque eight-bit source without using an encoder under test. */
private Bytes make_sdr_source () {
    var data = new ByteArray ();
    data.append ("P6\n128 128\n255\n".data);
    for (var y = 0; y < 128; y++) {
        for (var x = 0; x < 128; x++) {
            uint8 value = bright_sample (x, y) ? 255 : 0;
            data.append ({ value, value, value });
        }
    }
    return new Bytes (data.data);
}

/** Creates a known HDR source with opaque neutral pixels at 406 or 0 nits. */
private PixelBuffer make_hdr_pixels () throws Error {
    var samples = new float[128 * 128 * 4];
    for (var y = 0; y < 128; y++) {
        for (var x = 0; x < 128; x++) {
            var offset = (y * 128 + x) * 4;
            float value = bright_sample (x, y) ? 2.0f : 0.0f;
            samples[offset] = samples[offset + 1] = samples[offset + 2] = value;
            samples[offset + 3] = 1.0f;
        }
    }
    var bytes = new uint8[samples.length * 4];
    Memory.copy (bytes, samples, bytes.length);
    return new PixelBuffer (128, 128, new Bytes (bytes));
}

/** Reads a canonical linear RGBA sample from the reopened output. */
private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] data = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &data[y * pixels.stride + x * 16 + channel * 4], 4);
    return value;
}

/** Checks the selected source region, dynamic range and opaque alpha numerically. */
private void verify_pixels (ImageDocument document, string id, bool hdr) throws Error {
    if (document.width != 64 || document.height != 64 || document.animated ||
        document.page_count != 1 || document.hdr != hdr || document.preview.width != 64 ||
        document.preview.height != 64) {
        throw new IOError.FAILED ("%s: unexpected reopened geometry or range".printf (id));
    }
    var pixels = document.preview;
    // Interior samples avoid lossy-codec block boundaries. The source outside
    // this crop is black: exporting the preview or resizing the entire image fails.
    foreach (var y in new int[] { 8, 55 }) {
        foreach (var x in new int[] { 8, 24, 40, 55 }) {
            double expected = x < 32 ? (hdr ? 2.0 : 1.0) : 0.0;
            // JPEG gain maps are quantized reconstructions, unlike float HDR.
            double tolerance = id == "uhdr" ? 0.65 : hdr ? 0.12 : 0.18;
            for (var channel = 0; channel < 4; channel++) {
                float value = sample (pixels, x, y, channel);
                double reference = channel == 3 ? 1.0 : expected;
                double allowed = channel == 3 ? 0.005 : tolerance;
                if (!value.is_finite () || Math.fabs (value - reference) > allowed) {
                    throw new IOError.FAILED (
                        "%s: pixel (%d,%d) channel %d: %.6f, expected %.6f ± %.6f".printf (
                            id, x, y, channel, (double) value, reference, allowed));
                }
            }
        }
    }
}

/** Verifies mutable pixels can be exported and reopened without display-dependent conversion. */
private async void verify_mutable_export (ImageConverter converter, DecoderRegistry decoder,
                                          File directory) throws Error {
    foreach (var hdr in new bool[] { false, true }) {
        var range = hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR;
        var format = hdr ? PixelFormat.RGBA16F : PixelFormat.RGBA8;
        var buffer = new MutablePixelBuffer (8, 6, format, range);
        buffer.fill_region (PixelRegion (0, 0, 8, 6),
            PixelColor (hdr ? 2.0f : 0.25f, 0.125f, 0.0f, 0.5f));
        var snapshot = buffer.snapshot ();
        var output = directory.get_child (hdr ? "mutable-hdr.tiff" : "mutable-sdr.png");
        var settings = new ConversionOptions (hdr ? ImageFormat.TIFF : ImageFormat.PNG);
        try {
            yield converter.convert_pixels (snapshot, buffer.dynamic_range, output, settings);
            var document = yield decoder.open (new ImageSource (output));
            assert (document.width == 8 && document.height == 6 && document.hdr == hdr);
            var crop = new ImageCrop (document, PixelRegion (0, 0, 8, 6));
            var reopened = yield crop.render_pixels ();
            var imported = MutablePixelBuffer.from_pixels (reopened, PixelFormat.RGBA32F, range);
            var actual = imported.get_pixel (4, 3);
            var expected = buffer.get_pixel (4, 3);
            assert (Math.fabs (actual.red - expected.red) < 0.01);
            assert (Math.fabs (actual.green - expected.green) < 0.01);
            assert (Math.fabs (actual.alpha - expected.alpha) < 0.01);
        } finally {
            FileUtils.unlink (output.get_path ());
        }
    }
}

/** Exercises each advertised still encoder through the destination-based consumer API. */
private async void verify_matrix (bool require_gain_map) throws Error {
    var decoder = new DecoderRegistry ();
    var converter = new ImageConverter ();
    var source = yield ImageSource.from_bytes (make_sdr_source ());
    var decode = new DecodeOptions ();
    decode.preview_size = 16;
    var sdr = yield decoder.open (source, decode);
    assert (sdr.width == 128 && sdr.height == 128 && !sdr.hdr && sdr.preview.width < 128);
    var region = PixelRegion (64, 64, 64, 64);
    var directory = File.new_for_path (DirUtils.make_tmp ("majoris-matrix-XXXXXX"));
    var hdr_file = directory.get_child ("matrix-source-hdr.png");
    try {
        yield verify_mutable_export (converter, decoder, directory);
        var hdr_settings = new ConversionOptions (ImageFormat.PNG);
        var pixels = make_hdr_pixels ();
        yield converter.convert_pixels (pixels, ImageDynamicRange.HDR, hdr_file, hdr_settings);
        var hdr_source = new ImageSource (hdr_file);
        var hdr = yield decoder.open (hdr_source, decode);
        assert (hdr.width == 128 && hdr.height == 128 && hdr.hdr && hdr.preview.width < 128);
        var hdr_before = yield hdr_file.load_bytes_async (null, null);
        var outputs = yield new FormatRegistry ().installed_outputs ();
        assert (outputs.length == 34);
        var completed = 0;
        foreach (var output in outputs) {
            var id = output.format == ImageFormat.ULTRA_HDR_JPEG ? "uhdr" : output.extension;
            var use_hdr = output.format in new ImageFormat[] { ImageFormat.OPEN_EXR,
                ImageFormat.RADIANCE_HDR, ImageFormat.PFM, ImageFormat.ULTRA_HDR_JPEG };
            var required = use_hdr ? OutputCapability.HDR : OutputCapability.SDR;
            var available = (output.capabilities & required) != 0;
            if (id == "uhdr" && !require_gain_map) {
                assert (!available);
                stdout.printf ("Conversion matrix: uhdr unavailable in reduced build\n");
                continue;
            }
            if (!available) {
                throw new IOError.FAILED ("Required conversion matrix encoder unavailable: " + id);
            }
            var destination = directory.get_child ("matrix-" + id + "." +
                output.extension);
            var document = use_hdr ? hdr : sdr;
            var settings = new ConversionOptions (output.format);
            if (output.format == ImageFormat.ULTRA_HDR_JPEG) {
                settings = new ConversionOptions (ImageFormat.JPEG);
            }
            var plan = converter.plan (document, settings);
            assert (plan.format == output.format && plan.image_count == 1);
            assert (plan.dynamic_range == (use_hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR));
            stdout.printf ("Conversion matrix: %s (%d-bit)\n", id, (int) plan.sample_depth);
            try {
                yield converter.convert_crop (document, destination, settings, region);
                var reopened = yield decoder.open (new ImageSource (destination));
                verify_pixels (reopened, id, use_hdr);
                var expected_mime = output.mime_type;
                if (reopened.mime_type != expected_mime &&
                    !(id == "heif" && reopened.mime_type == "image/heic")) {
                    throw new IOError.FAILED ("%s: reopened as %s instead of %s".printf (
                        id, reopened.mime_type, expected_mime));
                }
                if (output.format in new ImageFormat[] { ImageFormat.PBM, ImageFormat.XBM,
                    ImageFormat.WBMP, ImageFormat.FARBFELD }) {
                    assert (reopened.bit_depth == (output.format == ImageFormat.FARBFELD ? 16 : 1));
                }
                if (id in new string[] { "exr", "pfm", "hdr" }) {
                    assert (reopened.bit_depth == 32);
                }
                if (id == "uhdr") {
                    assert ((reopened.capabilities & ImageCapabilities.GAIN_MAP) != 0);
                }
                completed++;
            } finally {
                FileUtils.unlink (destination.get_path ());
            }
        }
        assert (completed == (require_gain_map ? 34 : 33));
        var sdr_after = yield source.file.load_bytes_async (null, null);
        var hdr_after = yield hdr_file.load_bytes_async (null, null);
        assert (sdr_after.compare (make_sdr_source ()) == 0 && hdr_after.compare (hdr_before) == 0);
        stdout.printf ("Conversion matrix completed: %d encoders\n", completed);
    } finally {
        FileUtils.unlink (hdr_file.get_path ());
        DirUtils.remove (directory.get_path ());
    }
}

/** Runs the representative conversion matrix in one isolated consumer process. */
int main (string[] args) {
    if (args.length != 2 || !(args[1] in new string[] { "enabled", "disabled" })) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_matrix.begin (args[1] == "enabled", (obj, result) => {
        try {
            verify_matrix.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
