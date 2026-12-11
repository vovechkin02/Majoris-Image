using ImageKit;

/** Verifies retained descriptive metadata on edited pixels after the source is deleted. */
private async void verify_editable_metadata (File tagged, File directory) throws Error {
    var source = directory.get_child ("editable-source.jpg");
    var output = directory.get_child ("editable-result.png");
    var decoder = new DecoderRegistry ();
    var converter = new ImageConverter ();
    try {
        yield tagged.copy_async (source, 0, Priority.DEFAULT, null, null);
        var metadata = new GExiv2.Metadata ();
        assert (metadata.open_path (source.get_path ()));
        assert (metadata.try_set_tag_string ("Xmp.xmp.Label", "Editable label"));
        metadata.try_set_orientation ((GExiv2.Orientation) 6);
        assert (metadata.save_file (source.get_path ()));
        var document = yield decoder.open (new ImageSource (source));
        var crop = new ImageCrop (document, PixelRegion (0, 0, 8, 12), CropRotation.CLOCKWISE_90);
        var buffer = yield MutablePixelBuffer.from_crop (crop, PixelFormat.RGBA32F);
        assert (buffer.width == 12 && buffer.height == 8);
        buffer.set_pixel (0, 0, PixelColor (0.25f, 0.5f, 0.75f));
        // Neither a later edit nor a deletion can change the captured metadata.
        assert (FileUtils.unlink (source.get_path ()) == 0);
        var options = new ConversionOptions (ImageFormat.PNG);
        options.sample_depth = SampleDepth.BIT_16;
        yield converter.convert_mutable_region (buffer, PixelRegion (0, 0, 5, 3), output, options);
        var reopened = yield decoder.open (new ImageSource (output));
        assert (reopened.width == 5 && reopened.height == 3);
        assert (Math.fabs (reopened.preview.get_pixel (0, 0).red - 0.25f) < 0.002);
        assert (metadata.open_path (output.get_path ()));
        assert (metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
        assert (metadata.try_get_tag_string ("Exif.Photo.DateTimeOriginal") == "2026:01:01 12:00:00");
        assert (metadata.try_get_tag_string ("Xmp.xmp.Label") == "Editable label");
        assert (metadata.try_get_orientation () == GExiv2.Orientation.NORMAL ||
            !("Exif.Image.Orientation" in metadata.get_exif_tags ()));
        // Immutable snapshots and a new mutable buffer made from them retain the context.
        var snapshot = buffer.snapshot ();
        yield converter.convert_pixels (snapshot, ImageDynamicRange.SDR, output, options);
        assert (metadata.open_path (output.get_path ()));
        assert (metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
        var copied = MutablePixelBuffer.from_pixels (snapshot, PixelFormat.RGBA32F, ImageDynamicRange.SDR);
        yield converter.convert_mutable (copied, output, options);
        assert (metadata.open_path (output.get_path ()));
        assert (metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
        options.metadata_policy = MetadataPolicy.REMOVE;
        yield converter.convert_mutable (copied, output, options);
        assert (metadata.open_path (output.get_path ()));
        assert (!("Exif.Image.Artist" in metadata.get_exif_tags ()));
        assert (!("Xmp.xmp.Label" in metadata.get_xmp_tags ()));
        // The retention choice belongs to an export, not the reusable snapshot.
        options.metadata_policy = MetadataPolicy.PRESERVE;
        yield converter.convert_mutable (copied, output, options);
        assert (metadata.open_path (output.get_path ()));
        assert (metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
        var fresh = new MutablePixelBuffer (2, 2);
        yield converter.convert_mutable (fresh, output, options);
        assert (metadata.open_path (output.get_path ()));
        assert (!("Exif.Image.Artist" in metadata.get_exif_tags ()));
    } finally {
        FileUtils.unlink (source.get_path ());
        FileUtils.unlink (output.get_path ());
    }
}

async void check (File fixtures) throws Error {
    var directory = File.new_for_path (DirUtils.make_tmp ("imagekit-jpeg-XXXXXX"));
    var registry = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
    var source = directory.get_child ("source.jpg");
    var seed = directory.get_child ("asymmetric.svg");
    FileUtils.set_contents (
        seed.get_path (),
        "<svg xmlns='http://www.w3.org/2000/svg' width='32' height='16'>" +
        "<rect width='32' height='16' fill='white'/>" +
        "<rect width='16' height='8' fill='red'/>" +
        "<rect x='16' width='16' height='8' fill='green'/>" +
        "<rect y='8' width='16' height='8' fill='blue'/>" +
        "</svg>"
    );
    var options = new ExportOptions ();
    options.format = "jpeg";
    options.bit_depth = 8;
    options.quality = 95;
    yield encoder.encode (new ImageSource (seed), source, options);
    var original = yield source.load_bytes_async (null, null);
    var before = yield registry.open (new ImageSource (source));

    options.lossless = true;
    var transform = new RenderOptions ();
    transform.turns = 1;
    var first = directory.get_child ("clockwise.jpg");
    yield encoder.encode (new ImageSource (source), first, options, transform);
    var rotated = yield registry.open (new ImageSource (first));
    assert (rotated.width == before.height && rotated.height == before.width);
    transform.turns = 3;
    var restored = directory.get_child ("restored.jpg");
    yield encoder.encode (new ImageSource (first), restored, options, transform);
    var after = yield registry.open (new ImageSource (restored));
    assert (after.preview.bytes.compare (before.preview.bytes) == 0);
    assert ((yield source.load_bytes_async (null, null)).compare (original) == 0);

    foreach (int orientation in new int[] {1, 2, 3, 4, 5, 6, 7, 8}) {
        var input = directory.get_child ("oriented-%d.jpg".printf (orientation));
        yield source.copy_async (input, 0, Priority.DEFAULT, null, null);
        var metadata = new GExiv2.Metadata ();
        metadata.open_path (input.get_path ());
        metadata.try_set_orientation ((GExiv2.Orientation) orientation);
        metadata.save_file (input.get_path ());
        var oriented = yield registry.open (new ImageSource (input));
        var output = directory.get_child ("normalized-%d.jpg".printf (orientation));
        transform.turns = 1;
        yield encoder.encode (new ImageSource (input), output, options, transform);
        var result = yield registry.open (new ImageSource (output));
        assert (result.width == oriented.height && result.height == oriented.width);
        var expected = yield registry.render (new ImageSource (input), transform, 512);
        assert (expected.width == result.preview.width && expected.height == result.preview.height);
        float* reference = (float*) expected.bytes.get_data ();
        float* actual = (float*) result.preview.bytes.get_data ();
        for (int sample = 0; sample < expected.width * expected.height * 4; sample++) {
            assert (Math.fabs (reference[sample] - actual[sample]) < 0.035);
        }
        metadata.open_path (output.get_path ());
        assert (metadata.try_get_orientation () == GExiv2.Orientation.NORMAL);
    }

    // The ordinary conversion policy retains recognized descriptive metadata and
    // does not copy stale geometry/orientation after a crop.
    var tagged = directory.get_child ("fidelity-tagged.jpg");
    yield source.copy_async (tagged, 0, Priority.DEFAULT, null, null);
    var tagged_metadata = new GExiv2.Metadata ();
    tagged_metadata.open_path (tagged.get_path ());
    assert (tagged_metadata.try_set_tag_string ("Exif.Image.Artist", "ImageKit regression"));
    assert (tagged_metadata.try_set_tag_string ("Exif.Photo.DateTimeOriginal", "2026:01:01 12:00:00"));
    assert (tagged_metadata.save_file (tagged.get_path ()));
    yield verify_editable_metadata (tagged, directory);
    var converted_file = directory.get_child ("fidelity-tagged.png");
    var crop = new RenderOptions ();
    crop.crop_width = 0.5;
    yield encoder.encode (new ImageSource (tagged), converted_file,
        ExportOptions.for_conversion ("png"), crop);
    var converted = yield registry.open (new ImageSource (converted_file));
    assert (!converted.hdr && converted.width == 16 && converted.height == 16 &&
        converted.bit_depth == 8);
    var source_document = yield registry.open (new ImageSource (tagged));
    var precision = ExportOptions.for_conversion ("png");
    assert (encoder.plan_conversion (source_document, precision).bit_depth == 8);
    precision.bit_depth = 16;
    assert (encoder.plan_conversion (source_document, precision).bit_depth == 16);
    tagged_metadata.open_path (converted_file.get_path ());
    assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
    assert (tagged_metadata.try_get_tag_string ("Exif.Photo.DateTimeOriginal") ==
        "2026:01:01 12:00:00");
    // A direct HDR container must preserve descriptive tags independently of CICP.
    var hdr_file = directory.get_child ("fidelity-tagged-hdr.png");
    var hdr_crop = directory.get_child ("fidelity-tagged-hdr-crop.png");
    var hdr_jxl = directory.get_child ("fidelity-tagged-hdr.jxl");
    var hdr_roundtrip = directory.get_child ("fidelity-tagged-hdr-roundtrip.png");
    var private_file = directory.get_child ("fidelity-private.png");
    var hdr_settings = new ExportOptions ();
    hdr_settings.format = "png";
    hdr_settings.dynamic_range = "hdr";
    hdr_settings.hdr_representation = "pq";
    hdr_settings.profile = "rec2020";
    hdr_settings.bit_depth = 16;
    hdr_settings.metadata = "compatible";
    yield encoder.encode (new ImageSource (tagged), hdr_file, hdr_settings);
    var hdr_document = yield registry.open (new ImageSource (hdr_file));
    assert (hdr_document.hdr && hdr_document.width == 32 && hdr_document.height == 16);
    yield encoder.encode_document (hdr_document, hdr_crop, ExportOptions.for_conversion ("png"), crop);
    var hdr_cropped = yield registry.open (new ImageSource (hdr_crop));
    assert (hdr_cropped.hdr && hdr_cropped.width == 16 && hdr_cropped.height == 16);
    var editable_hdr = yield MutablePixelBuffer.from_document (hdr_cropped, PixelFormat.RGBA32F);
    var edited_hdr = directory.get_child ("editable-hdr.png");
    try {
        yield new ImageConverter ().convert_mutable (editable_hdr, edited_hdr,
            new ConversionOptions (ImageFormat.PNG));
        var reopened_hdr = yield registry.open (new ImageSource (edited_hdr));
        assert (reopened_hdr.hdr && reopened_hdr.width == 16 && reopened_hdr.height == 16);
        tagged_metadata.open_path (edited_hdr.get_path ());
        assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
    } finally {
        FileUtils.unlink (edited_hdr.get_path ());
    }
    tagged_metadata.open_path (hdr_crop.get_path ());
    assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
    assert (tagged_metadata.try_get_tag_string ("Exif.Photo.DateTimeOriginal") ==
        "2026:01:01 12:00:00");
    var jxl_options = ExportOptions.for_conversion ("jxl");
    var jxl_plan = encoder.plan_conversion (hdr_cropped, jxl_options);
    assert (jxl_plan.hdr_representation == "pq" && jxl_plan.bit_depth == 16);
    yield encoder.encode_document (hdr_cropped, hdr_jxl, jxl_options);
    var jxl_document = yield registry.open (new ImageSource (hdr_jxl));
    assert (jxl_document.hdr && jxl_document.width == hdr_cropped.width &&
        jxl_document.height == hdr_cropped.height);
    float* hdr_reference = (float*) hdr_cropped.preview.bytes.get_data ();
    float* jxl_pixels = (float*) jxl_document.preview.bytes.get_data ();
    for (var sample = 0; sample < hdr_cropped.width * hdr_cropped.height * 4; sample++) {
        assert (Math.fabs (hdr_reference[sample] - jxl_pixels[sample]) < 0.025);
    }
    yield encoder.encode_document (jxl_document, hdr_roundtrip, ExportOptions.for_conversion ("png"));
    tagged_metadata.open_path (hdr_roundtrip.get_path ());
    assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
    var privacy = ExportOptions.for_conversion ("png");
    privacy.metadata = "remove-identifying";
    yield encoder.encode_document (hdr_document, private_file, privacy, crop);
    var private_document = yield registry.open (new ImageSource (private_file));
    assert (private_document.hdr && private_document.width == 16);
    tagged_metadata.open_path (private_file.get_path ());
    assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == null);
    foreach (var file in new File[] { tagged, converted_file, hdr_file, hdr_crop,
        hdr_jxl, hdr_roundtrip, private_file }) {
        FileUtils.unlink (file.get_path ());
    }

    options.lossless = false;
    options.width = 239;
    options.height = 159;
    var odd = directory.get_child ("odd.jpg");
    yield encoder.encode (new ImageSource (fixtures.get_child ("vector.svg")), odd, options);
    options.width = options.height = 0;
    options.lossless = true;
    try {
        yield encoder.encode (new ImageSource (odd), directory.get_child ("must-not-exist.jpg"),
                              options, transform);
        assert_not_reached ();
    } catch (ImageError.UNSUPPORTED error) {
        // An imperfect coefficient transform must be rejected.
    }
    assert (!directory.get_child ("must-not-exist.jpg").query_exists ());
    var cancel = new Cancellable ();
    cancel.cancel ();
    try {
        yield encoder.encode (new ImageSource (source), directory.get_child ("cancelled.jpg"),
                              options, transform, cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // The canceled export must not publish an output.
    }
    assert (!directory.get_child ("cancelled.jpg").query_exists ());
    try {
        yield encoder.encode (new ImageSource (source), source, options, transform);
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        // Source/destination aliasing must be rejected.
    }
}

int main (string[] args) {
    var loop = new MainLoop ();
    int status = 0;
    check.begin (File.new_for_path (args[1]), (obj, result) => {
        try {
            check.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
