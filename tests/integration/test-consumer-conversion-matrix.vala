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
private MediaFrame make_hdr_frame () throws Error {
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
    return new MediaFrame (new PixelBuffer (128, 128, new Bytes (bytes)), true);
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

/** Exercises each advertised still encoder through the destination-based consumer API. */
private async void verify_matrix (bool require_gain_map) throws Error {
    var decoder = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
    var directory = File.new_for_path (Environment.get_tmp_dir ());
    var hdr_file = directory.get_child ("matrix-source-hdr.png");
    var source = yield ImageSource.from_bytes (make_sdr_source ());
    var decode = new DecodeOptions ();
    decode.preview_size = 16;
    var sdr = yield decoder.open (source, decode);
    assert (sdr.width == 128 && sdr.height == 128 && !sdr.hdr && sdr.preview.width < 128);
    var recipe = new RenderOptions ();
    recipe.crop_x = recipe.crop_y = 0.5;
    recipe.crop_width = recipe.crop_height = 0.5;
    try {
        var hdr_settings = ExportOptions.for_destination (hdr_file);
        hdr_settings.set_composite_background (0, 0, 0);
        yield encoder.encode_media_frame (make_hdr_frame (), hdr_file, hdr_settings);
        var hdr_source = new ImageSource (hdr_file);
        var hdr = yield decoder.open (hdr_source, decode);
        assert (hdr.width == 128 && hdr.height == 128 && hdr.hdr && hdr.preview.width < 128);
        var hdr_before = yield hdr_file.load_bytes_async (null, null);
        var parser = new Json.Parser ();
        parser.load_from_data (yield encoder.installed_encoders ());
        var entries = parser.get_root ().get_object ().get_array_member ("encoders");
        assert (entries.get_length () == 34);
        var completed = 0;
        for (uint index = 0; index < entries.get_length (); index++) {
            unowned Json.Object entry = entries.get_object_element (index);
            var id = entry.get_string_member ("id");
            var use_hdr = id in new string[] { "exr", "hdr", "pfm", "uhdr" };
            var available = entry.get_object_member (use_hdr ? "hdr" : "sdr")
                .get_boolean_member ("available");
            if (id == "uhdr" && !require_gain_map) {
                assert (!available);
                stdout.printf ("Conversion matrix: uhdr unavailable in reduced build\n");
                continue;
            }
            if (!available) {
                throw new IOError.FAILED ("Required conversion matrix encoder unavailable: " + id);
            }
            var destination = directory.get_child ("matrix-" + id + "." +
                entry.get_string_member ("extension"));
            var document = use_hdr ? hdr : sdr;
            // Ultra HDR uses the ordinary .jpg destination; the planner must choose uhdr.
            var settings = ExportOptions.for_destination (destination);
            var plan = encoder.plan_conversion (document, settings);
            assert (plan.format == id);
            stdout.printf ("Conversion matrix: %s (%s, %d-bit)\n", id,
                plan.dynamic_range, plan.bit_depth);
            try {
                yield encoder.encode_document (document, destination, null, recipe);
                var reopened = yield decoder.open (new ImageSource (destination));
                verify_pixels (reopened, id, use_hdr);
                var expected_mime = entry.get_string_member ("mime-type");
                if (reopened.mime_type != expected_mime &&
                    !(id == "heif" && reopened.mime_type == "image/heic")) {
                    throw new IOError.FAILED ("%s: reopened as %s instead of %s".printf (
                        id, reopened.mime_type, expected_mime));
                }
                if (id in new string[] { "pbm", "xbm", "wbmp", "farbfeld" }) {
                    assert (reopened.bit_depth == (id == "farbfeld" ? 16 : 1));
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
