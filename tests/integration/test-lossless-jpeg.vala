using ImageKit;

/** Verifies coefficient transforms, metadata normalization and ordinary HDR conversion. */
async void check (File fixtures) throws Error {
    var directory = File.new_for_path (DirUtils.make_tmp ("imagekit-jpeg-XXXXXX"));
    var registry = new DecoderRegistry ();
    var encoder = new ImageConverter ();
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
    var options = new ConversionOptions (ImageFormat.JPEG);
    options.sample_depth = SampleDepth.BIT_8;
    options.quality = 95;
    options.alpha_policy = AlphaPolicy.DISCARD;
    yield encoder.convert (new ImageSource (seed), source, options);
    var original = yield source.load_bytes_async (null, null);
    var before = yield registry.open (new ImageSource (source));

    options.quality = -1;
    options.compression = CompressionPolicy.LOSSLESS;
    options.alpha_policy = AlphaPolicy.PRESERVE;
    var jpeg_plan = new FormatRegistry ().plan (before, options);
    assert (jpeg_plan.format == ImageFormat.JPEG && jpeg_plan.sample_depth == SampleDepth.BIT_8);
    try {
        var non_jpeg = yield registry.open (new ImageSource (seed));
        new FormatRegistry ().plan (non_jpeg, options);
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        // Lossless JPEG is a source-dependent transform, never a raster encoding.
    }
    var transform = CropRotation.CLOCKWISE_90;
    var first = directory.get_child ("clockwise.jpg");
    yield new ImageConverter ().convert_crop (new ImageCrop (before, PixelRegion (0, 0, before.width, before.height),
        transform), first, options);
    var rotated = yield registry.open (new ImageSource (first));
    assert (rotated.width == before.height && rotated.height == before.width);
    transform = CropRotation.CLOCKWISE_270;
    var restored = directory.get_child ("restored.jpg");
    yield new ImageConverter ().convert_crop (new ImageCrop (rotated, PixelRegion (0, 0, rotated.width, rotated.height),
        transform), restored, options);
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
        transform = CropRotation.CLOCKWISE_90;
        var selection = new ImageCrop (oriented, PixelRegion (0, 0, oriented.width, oriented.height),
            transform);
        yield new ImageConverter ().convert_crop (selection, output, options);
        var result = yield registry.open (new ImageSource (output));
        assert (result.width == oriented.height && result.height == oriented.width);
        var expected = yield selection.render_preview (512);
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
    var converted_file = directory.get_child ("fidelity-tagged.png");
    var source_document = yield registry.open (new ImageSource (tagged));
    var region = PixelRegion (0, 0, 16, 16);
    yield encoder.convert_crop (new ImageCrop (source_document, region), converted_file,
        new ConversionOptions (ImageFormat.PNG));
    var converted = yield registry.open (new ImageSource (converted_file));
    assert (!converted.hdr && converted.width == 16 && converted.height == 16 &&
        converted.bit_depth == 8);
    var precision = new ConversionOptions (ImageFormat.PNG);
    var formats = new FormatRegistry ();
    assert (formats.plan (source_document, precision).sample_depth == SampleDepth.BIT_8);
    precision.sample_depth = SampleDepth.BIT_16;
    assert (formats.plan (source_document, precision).sample_depth == SampleDepth.BIT_16);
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
    var hdr_settings = new ConversionOptions (ImageFormat.PNG);
    hdr_settings.dynamic_range = DynamicRangePolicy.HDR;
    hdr_settings.sample_depth = SampleDepth.BIT_16;
    yield encoder.convert (new ImageSource (tagged), hdr_file, hdr_settings);
    var hdr_document = yield registry.open (new ImageSource (hdr_file));
    assert (hdr_document.hdr && hdr_document.width == 32 && hdr_document.height == 16);
    yield encoder.convert_crop (new ImageCrop (hdr_document, region), hdr_crop,
        new ConversionOptions (ImageFormat.PNG));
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
    var jxl_options = new ConversionOptions (ImageFormat.JPEG_XL);
    var jxl_plan = formats.plan (hdr_cropped, jxl_options);
    assert (jxl_plan.dynamic_range == ImageDynamicRange.HDR && jxl_plan.sample_depth == SampleDepth.BIT_16);
    yield encoder.convert_document (hdr_cropped, hdr_jxl, jxl_options);
    var jxl_document = yield registry.open (new ImageSource (hdr_jxl));
    assert (jxl_document.hdr && jxl_document.width == hdr_cropped.width &&
        jxl_document.height == hdr_cropped.height);
    float* hdr_reference = (float*) hdr_cropped.preview.bytes.get_data ();
    float* jxl_pixels = (float*) jxl_document.preview.bytes.get_data ();
    for (var sample = 0; sample < hdr_cropped.width * hdr_cropped.height * 4; sample++) {
        assert (Math.fabs (hdr_reference[sample] - jxl_pixels[sample]) < 0.025);
    }
    yield encoder.convert_document (jxl_document, hdr_roundtrip, new ConversionOptions (ImageFormat.PNG));
    tagged_metadata.open_path (hdr_roundtrip.get_path ());
    assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit regression");
    var privacy = new ConversionOptions (ImageFormat.PNG);
    privacy.metadata_policy = MetadataPolicy.REMOVE;
    yield encoder.convert_crop (new ImageCrop (hdr_document, region), private_file, privacy);
    var private_document = yield registry.open (new ImageSource (private_file));
    assert (private_document.hdr && private_document.width == 16);
    tagged_metadata.open_path (private_file.get_path ());
    assert (tagged_metadata.try_get_tag_string ("Exif.Image.Artist") == null);
    foreach (var file in new File[] { tagged, converted_file, hdr_file, hdr_crop,
        hdr_jxl, hdr_roundtrip, private_file }) {
        FileUtils.unlink (file.get_path ());
    }

    options.compression = CompressionPolicy.LOSSY;
    options.quality = 95;
    options.alpha_policy = AlphaPolicy.DISCARD;
    var odd_source = directory.get_child ("odd.svg");
    FileUtils.set_contents (odd_source.get_path (),
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"239\" height=\"159\"><rect width=\"239\" height=\"159\" fill=\"red\"/></svg>");
    var odd = directory.get_child ("odd.jpg");
    yield encoder.convert (new ImageSource (odd_source), odd, options);
    FileUtils.unlink (odd_source.get_path ());
    options.quality = -1;
    options.compression = CompressionPolicy.LOSSLESS;
    options.alpha_policy = AlphaPolicy.PRESERVE;
    var odd_document = yield registry.open (new ImageSource (odd));
    var odd_selection = new ImageCrop (odd_document, PixelRegion (0, 0, odd_document.width,
        odd_document.height), transform);
    var source_selection = new ImageCrop (before, PixelRegion (0, 0, before.width, before.height),
        transform);
    try {
        yield new ImageConverter ().convert_crop (odd_selection, directory.get_child ("must-not-exist.jpg"),
            options);
        assert_not_reached ();
    } catch (ImageError.UNSUPPORTED error) {
        // An imperfect coefficient transform must be rejected.
    }
    assert (!directory.get_child ("must-not-exist.jpg").query_exists ());
    var cancel = new Cancellable ();
    cancel.cancel ();
    try {
        yield new ImageConverter ().convert_crop (source_selection, directory.get_child ("cancelled.jpg"),
            options, cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // The canceled export must not publish an output.
    }
    assert (!directory.get_child ("cancelled.jpg").query_exists ());
    try {
        yield new ImageConverter ().convert_crop (source_selection, source, options);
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
