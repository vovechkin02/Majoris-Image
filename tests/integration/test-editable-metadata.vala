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
        options.color_space = ConversionColorSpace.SRGB;
        yield converter.convert_mutable (copied, output, options);
        assert (metadata.open_path (output.get_path ()));
        assert (!("Exif.Image.Artist" in metadata.get_exif_tags ()));
        assert (!("Xmp.xmp.Label" in metadata.get_xmp_tags ()));
        // The retention choice belongs to an export, not the reusable snapshot.
        options.metadata_policy = MetadataPolicy.PRESERVE;
        options.color_space = ConversionColorSpace.SOURCE;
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

/** Verifies automatic HDR retention on edited samples using an independent PQ PNG fixture. */
private async void verify_editable_hdr (File directory) throws Error {
    // 8x6 opaque Rec.2020 PQ, constant 406-nit RGB, 1000-nit mastering,
    // and deliberately different source content-light measurements (800/200 nits).
    var bytes = new Bytes (Base64.decode (
        "iVBORw0KGgoAAAANSUhEUgAAAAgAAAAGEAIAAAAh95TvAAAABGNJQ1AJEAABTSMj/gAAABhtRENW" +
        "ikg5CCE0m6oZlgj8PRNAQgCYloAAAAAFmDGlxwAAAAhjTExJAHoSAAAehICsFd0tAAAAEElEQVR4" +
        "nGNYXk4aZBiJGgB0qqDhczPRgAAAAABJRU5ErkJggg=="));
    var source = directory.get_child ("editable-hdr.png");
    var output = directory.get_child ("editable-hdr-result.png");
    var decoder = new DecoderRegistry ();
    var converter = new ImageConverter ();
    var parser = new Json.Parser ();
    try {
        FileUtils.set_data (source.get_path (), bytes.get_data ());
        var document = yield decoder.open (new ImageSource (source));
        assert (document.hdr && document.width == 8 && document.height == 6);
        parser.load_from_data (document.metadata.json);
        var details = parser.get_root ().get_object ().get_object_member ("image-details");
        assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
        assert (details.get_double_member ("hdr-max-cll-nits") == 800);
        var buffer = yield MutablePixelBuffer.from_document (document, PixelFormat.RGBA32F);
        assert (FileUtils.unlink (source.get_path ()) == 0);
        buffer.fill_region (PixelRegion (0, 0, 8, 6), PixelColor (1.5f, 1.5f, 1.5f));
        var options = new ConversionOptions (ImageFormat.PNG);
        foreach (var preserve in new bool[] { true, false, true }) {
            options.metadata_policy = preserve ? MetadataPolicy.PRESERVE : MetadataPolicy.REMOVE;
            yield converter.convert_mutable (buffer, output, options);
            var reopened = yield decoder.open (new ImageSource (output));
            assert (reopened.hdr && reopened.width == 8 && reopened.height == 6);
            var pixel = reopened.preview.get_pixel (0, 0);
            assert (Math.fabs (pixel.red - 1.5) < 0.02);
            parser.load_from_data (reopened.metadata.json);
            var metadata = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (metadata.has_member ("hdr-mastering-max-nits") == preserve);
            assert (metadata.has_member ("hdr-max-cll-nits") == preserve);
            assert (metadata.has_member ("hdr-max-fall-nits") == preserve);
            if (preserve) {
                assert (metadata.get_double_member ("hdr-mastering-max-nits") == 1000);
                // Neutral 1.5 x 203 nits is approximately 304.5 nits after the edit.
                assert (Math.fabs (metadata.get_double_member ("hdr-max-cll-nits") - 304.5) < 5);
                assert (Math.fabs (metadata.get_double_member ("hdr-max-fall-nits") - 304.5) < 5);
            }
        }
    } finally {
        FileUtils.unlink (source.get_path ());
        FileUtils.unlink (output.get_path ());
    }
}

/** Creates a tagged ordinary JPEG through the public API and runs the editable round trip. */
private async void check () throws Error {
    var directory = File.new_for_path (DirUtils.make_tmp ("imagekit-editable-XXXXXX"));
    var tagged = directory.get_child ("tagged.jpg");
    try {
        var buffer = new MutablePixelBuffer (32, 16, PixelFormat.RGBA8);
        buffer.fill_region (PixelRegion (0, 0, 32, 16), PixelColor (0.25f, 0.5f, 0.75f));
        var options = new ConversionOptions (ImageFormat.JPEG);
        options.quality = 95;
        yield new ImageConverter ().convert_mutable (buffer, tagged, options);
        var metadata = new GExiv2.Metadata ();
        assert (metadata.open_path (tagged.get_path ()));
        assert (metadata.try_set_tag_string ("Exif.Image.Artist", "ImageKit regression"));
        assert (metadata.try_set_tag_string ("Exif.Photo.DateTimeOriginal", "2026:01:01 12:00:00"));
        assert (metadata.save_file (tagged.get_path ()));
        yield verify_editable_metadata (tagged, directory);
        yield verify_editable_hdr (directory);
    } finally {
        FileUtils.unlink (tagged.get_path ());
        DirUtils.remove (directory.get_path ());
    }
}

/** Exercises the same public metadata contract against build-tree and installed libraries. */
int main () {
    var loop = new MainLoop ();
    int status = 0;
    check.begin ((obj, result) => {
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
