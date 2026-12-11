using ImageKit;

/** Checks bounded export, reopen and import above the canonical snapshot geometry limit. */
private async void verify_large_raster (File destination, File region_file) throws Error {
    var buffer = new MutablePixelBuffer (6000, 4000, PixelFormat.RGBA8);
    buffer.fill_region (PixelRegion (0, 0, 6000, 4000), PixelColor (0, 0, 0));
    buffer.fill_region (PixelRegion (5998, 3998, 2, 2), PixelColor (1, 0, 0, 0.5f));
    buffer.set_pixel (0, 0, PixelColor (0, 1, 0));
    var converter = new ImageConverter ();
    var options = new ConversionOptions (ImageFormat.PNG);
    var started = get_monotonic_time ();
    yield converter.convert_mutable (buffer, destination, options);
    report_raster_phase ("export-24mp", started);
    var decode = new DecodeOptions ();
    decode.preview_size = 1;
    var decoder = new DecoderRegistry ();
    var document = yield decoder.open (new ImageSource (destination), decode);
    assert (document.width == 6000 && document.height == 4000 && !document.hdr);
    var crop = new ImageCrop (document, PixelRegion (5998, 3998, 2, 2));
    var pixels = yield crop.render_pixels ();
    assert (pixels.get_pixel (1, 1).red > 0.99f);
    assert (Math.fabs (pixels.get_pixel (1, 1).alpha - 0.5f) < 0.005);
    {
        started = get_monotonic_time ();
        var imported = yield MutablePixelBuffer.from_document (document, PixelFormat.RGBA8);
        report_raster_phase ("import-24mp", started);
        assert (imported.width == 6000 && imported.height == 4000 && imported.revision == 0);
        assert (imported.get_pixel (0, 0).green > 0.99f);
        assert (imported.get_pixel (5999, 3999).red > 0.99f);
        started = get_monotonic_time ();
        yield converter.convert_mutable_region (buffer, PixelRegion (5998, 3998, 2, 2),
            region_file, options);
        report_raster_phase ("region-export", started);
        var selected = yield decoder.open (new ImageSource (region_file));
        assert (selected.width == 2 && selected.height == 2);
        assert (selected.preview.get_pixel (1, 1).red > 0.99f);
        var before = yield region_file.load_bytes_async (null, null);
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield converter.convert_mutable (buffer, region_file, options, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert ((yield region_file.load_bytes_async (null, null)).compare (before) == 0);
        }
        try {
            yield MutablePixelBuffer.from_document (document, PixelFormat.RGBA8, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (imported.revision == 0);
        }
        try {
            yield converter.convert_mutable_region (buffer, PixelRegion (6000, 0, 1, 1),
                region_file, options);
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert ((yield region_file.load_bytes_async (null, null)).compare (before) == 0);
        }
    }
    started = get_monotonic_time ();
    yield converter.convert_mutable_region (buffer, PixelRegion (4000, 2000, 2000, 2000),
        region_file, options);
    report_raster_phase ("region-export-4mp", started);
    var large_region = yield decoder.open (new ImageSource (region_file), decode);
    assert (large_region.width == 2000 && large_region.height == 2000);
    var corner = yield large_region.render_region (1999, 1999, 1, 1, 1);
    assert (corner.get_pixel (0, 0).red > 0.99f);
    assert (Math.fabs (corner.get_pixel (0, 0).alpha - 0.5f) < 0.005);
    var rotated_crop = new ImageCrop (document, PixelRegion (0, 0, 6000, 4000),
        CropRotation.CLOCKWISE_90, false, true);
    started = get_monotonic_time ();
    var rotated = yield MutablePixelBuffer.from_crop (rotated_crop, PixelFormat.RGBA8);
    report_raster_phase ("import-24mp-rotated", started);
    assert (rotated.width == 4000 && rotated.height == 6000 && rotated.revision == 0);
    assert (rotated.get_pixel (3999, 5999).green > 0.99f);
    var rotated_corner = rotated.get_pixel (0, 0);
    assert (rotated_corner.red > 0.99f && Math.fabs (rotated_corner.alpha - 0.5f) < 0.005);
}

/** Rejects a stale source document before publishing any imported raster. */
private async void verify_stale_import (File source) throws Error {
    var document = yield new DecoderRegistry ().open (new ImageSource (source));
    FileUtils.set_contents (source.get_path (), "changed source");
    try {
        yield MutablePixelBuffer.from_document (document, PixelFormat.RGBA8);
        assert_not_reached ();
    } catch (ImageError.SOURCE_CHANGED error) {
        // Source validation must fail before starting an import job.
    }
}

/** Rejects a raster edited while the asynchronous staging transaction is pending. */
private async void verify_revision (File destination) throws Error {
    var buffer = new MutablePixelBuffer (64, 64);
    var converter = new ImageConverter ();
    var options = new ConversionOptions (ImageFormat.PNG);
    var before = yield destination.load_bytes_async (null, null);
    AsyncResult? pending = null;
    converter.convert_mutable.begin (buffer, destination, options, null, (obj, result) => {
        pending = result;
        verify_revision.callback ();
    });
    // The initial asynchronous header write yields before reading any mutable rows.
    buffer.set_pixel (1, 1, PixelColor (1, 1, 1));
    if (pending == null) {
        yield;
    }
    assert (pending != null);
    try {
        converter.convert_mutable.end (pending);
        assert_not_reached ();
    } catch (IOError.BUSY error) {
        assert ((yield destination.load_bytes_async (null, null)).compare (before) == 0);
    }
}

/** Exercises HDR and alpha through the same file-backed export route. */
private async void verify_hdr (File destination) throws Error {
    var buffer = new MutablePixelBuffer (2, 2, PixelFormat.RGBA16F, ImageDynamicRange.HDR);
    buffer.fill_region (PixelRegion (0, 0, 2, 2), PixelColor (2, 0.5f, 0.25f, 0.5f));
    var options = new ConversionOptions (ImageFormat.TIFF);
    yield new ImageConverter ().convert_mutable (buffer, destination, options);
    var document = yield new DecoderRegistry ().open (new ImageSource (destination));
    var pixel = document.preview.get_pixel (0, 0);
    assert (document.hdr && Math.fabs (pixel.red - 2) < 0.005 &&
        Math.fabs (pixel.alpha - 0.5f) < 0.005);
}

/** Owns temporary output paths for all large-raster integration cases. */
private async void verify () throws Error {
    var directory = DirUtils.make_tmp ("majoris-large-mutable-XXXXXX");
    var image = File.new_for_path (Path.build_filename (directory, "large.png"));
    var region = File.new_for_path (Path.build_filename (directory, "region.png"));
    var hdr = File.new_for_path (Path.build_filename (directory, "hdr.tiff"));
    try {
        yield verify_large_raster (image, region);
        yield verify_revision (region);
        yield verify_hdr (hdr);
        yield verify_stale_import (region);
    } finally {
        FileUtils.unlink (image.get_path ());
        FileUtils.unlink (region.get_path ());
        FileUtils.unlink (hdr.get_path ());
        DirUtils.remove (directory);
    }
}

/** Runs original-resolution mutable import/export on the real sandboxed worker. */
int main (string[] args) {
    var loop = new MainLoop ();
    int status = 0;
    verify.begin ((obj, result) => {
        try {
            verify.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
