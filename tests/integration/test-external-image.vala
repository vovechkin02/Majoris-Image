using ImageKit;

/** Reads a channel from a public linear RGBA buffer without assuming byte alignment. */
private float sample (PixelBuffer buffer, int x, int y, int c) {
    unowned uint8[] bytes = buffer.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[y * buffer.stride + 16 * x + 4 * c], 4);
    return value;
}

/** Checks an independently described production image and a bounded original-resolution crop. */
private async void verify (string[] args) throws Error {
    var decoder = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
    var source = new ImageSource (File.new_for_path (args[1]));
    var options = new DecodeOptions ();
    options.preview_size = 128;
    options.raw_preview_first = false;
    var document = yield decoder.open (source, options);
    assert (document.mime_type == args[2]);
    assert (document.width == int.parse (args[3]) && document.height == int.parse (args[4]));
    assert (document.hdr == (args[5] == "true") && document.has_alpha == (args[6] == "true"));
    assert (document.source_bit_depth == int.parse (args[7]));
    assert (document.preview.width <= 128 && document.preview.height <= 128);
    if (args[8] == "wide-gamut") {
        assert (document.color_managed);
    }
    var thumbnail = yield new ThumbnailService ().generate (source, 128);
    assert (thumbnail.get_size () > 45);
    // The comparison is a round trip in ImageKit's working space, not an independent ICC oracle.
    var width = int.min (32, document.width);
    var height = int.min (32, document.height);
    var recipe = new RenderOptions ();
    recipe.crop_x = (double) ((document.width - width) / 2) / document.width;
    recipe.crop_y = (double) ((document.height - height) / 2) / document.height;
    recipe.crop_width = (double) width / document.width;
    recipe.crop_height = (double) height / document.height;
    var expected = yield document.render_edit (recipe, 32);
    assert (expected.width == width && expected.height == height);
    var format = document.hdr ? "tiff" : "png";
    var settings = ExportOptions.for_conversion (format);
    var destination = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "external-crop." + format));
    try {
        yield encoder.encode_document (document, destination, settings, recipe);
        var result = yield decoder.open (new ImageSource (destination));
        assert (result.width == width && result.height == height && result.hdr == document.hdr);
        assert (!document.has_alpha || result.has_alpha);
        assert (result.bit_depth >= 16);
        var tolerance = document.hdr ? 0.001 : 0.015;
        for (var y = 0; y < height; y++) {
            for (var x = 0; x < width; x++) {
                for (var c = 0; c < 4; c++) {
                    var wanted = sample (expected, x, y, c);
                    var actual = sample (result.preview, x, y, c);
                    assert (wanted.is_finite () && actual.is_finite ());
                    // Invisible RGB under zero alpha is not a displayed-color requirement.
                    if (c < 3 && sample (expected, x, y, 3) == 0) {
                        continue;
                    }
                    if (Math.fabs (actual - wanted) > tolerance) {
                        throw new ImageError.EXPORT ("Crop sample (%d,%d) channel %d differs: %.6f / %.6f",
                            x, y, c, wanted, actual);
                    }
                }
            }
        }
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

/** Runs one manifest-pinned real-world image through the public Core API. */
int main (string[] args) {
    if (args.length != 9) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify.begin (args, (obj, response) => {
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
