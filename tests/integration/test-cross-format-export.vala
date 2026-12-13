using ImageKit;

/** Produces a solid red QOI fixture at the requested original dimensions. */
private Bytes solid_qoi (int width, int height, uint8 alpha = 128) {
    var data = new ByteArray ();
    data.append ({ 'q', 'o', 'i', 'f', (uint8) (width >> 24), (uint8) (width >> 16),
        (uint8) (width >> 8), (uint8) width, (uint8) (height >> 24),
        (uint8) (height >> 16), (uint8) (height >> 8), (uint8) height, 4, 0 });
    // One red pixel followed by QOI run opcodes.
    data.append ({ 0xff, 255, 0, 0, alpha });
    var remaining = width * height - 1;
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

/** Exercises original-resolution source conversion, transparency and publication. */
private async void verify_exports (string jpeg_path) throws Error {
    var decoder = new DecoderRegistry ();
    var converter = new ImageConverter ();
    var source = new ImageSource (File.new_for_path (jpeg_path));
    var original = yield decoder.inspect (source);
    var directory = File.new_for_path (DirUtils.make_tmp ("imagekit-cross-format-XXXXXX"));
    var png = directory.get_child ("converted.png");
    var tiff = directory.get_child ("converted.tiff");
    var output = directory.get_child ("wide.png");
    try {
        var options = new ConversionOptions (ImageFormat.PNG);
        options.metadata_policy = MetadataPolicy.REMOVE;
        yield converter.convert (source, png, options);
        var tiff_options = new ConversionOptions (ImageFormat.TIFF);
        tiff_options.metadata_policy = MetadataPolicy.REMOVE;
        tiff_options.sample_depth = SampleDepth.BIT_16;
        yield converter.convert (new ImageSource (png), tiff, tiff_options);
        var result = yield decoder.open (new ImageSource (tiff));
        assert (result.mime_type == "image/tiff" && result.bit_depth == 16);
        assert (result.width == original.width && result.height == original.height);

        // The complete ordinary format and parameter matrix is tested separately.
        // Keep the original-resolution and source-protection assertions here.
        var payload = solid_qoi (5001, 2);
        var qoi = yield ImageSource.from_bytes (payload);
        options.sample_depth = SampleDepth.BIT_16;
        var opened = yield decoder.open (qoi);
        assert (opened.width == 5001 && opened.height == 2 && opened.preview.width < 5001);
        yield converter.convert (qoi, output, options);
        var exported = yield decoder.open (new ImageSource (output));
        assert (exported.width == 5001 && exported.height == 2 && exported.has_alpha);
        var edge = yield exported.render_region (5000, 1, 1, 1, 1);
        assert (sample_channel (edge, 0) > 0.99f);
        assert (Math.fabs (sample_channel (edge, 3) - 128.0 / 255) < 0.002);
        assert ((yield qoi.file.load_bytes_async (null, null)).compare (payload) == 0);

        var selection = new ImageCrop (opened, PixelRegion (0, 0, 2500, 2),
            CropRotation.CLOCKWISE_90);
        yield new ImageConverter ().convert_crop (selection, output, options);
        var cropped = yield decoder.inspect (new ImageSource (output));
        assert (cropped.width == 2 && cropped.height == 2500);
        var saved = yield output.load_bytes_async (null, null);
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield converter.convert (qoi, output, options, ConversionScope.SELECTED, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert ((yield output.load_bytes_async (null, null)).compare (saved) == 0);
        }

        options.dynamic_range = DynamicRangePolicy.SDR;
        options.alpha_policy = AlphaPolicy.COMPOSITE;
        options.background = CompositeColor (0, 0, 1);
        yield converter.convert (qoi, output, options);
        var flattened = yield decoder.open (new ImageSource (output));
        assert (!flattened.has_alpha && flattened.width == 5001);
        var pixel = yield flattened.render_region (5000, 1, 1, 1, 1);
        assert (Math.fabs (sample_channel (pixel, 0) - 128.0 / 255) < 0.005);
        assert (Math.fabs (sample_channel (pixel, 2) - 127.0 / 255) < 0.005);
    } finally {
        foreach (var file in new File[] { png, tiff, output }) {
            FileUtils.unlink (file.get_path ());
        }
        DirUtils.remove (directory.get_path ());
    }
}

/** Verifies the fidelity policy through actual HDR, SDR and cropped still round trips. */
private async void verify_fidelity_conversion () throws Error {
    var decoder = new DecoderRegistry ();
    var directory = File.new_for_path (Environment.get_tmp_dir ());
    var png = directory.get_child ("fidelity-hdr.png");
    var tiff = directory.get_child ("fidelity-crop.tiff");
    var webp = directory.get_child ("fidelity-sdr.webp");
    var samples = new float[16 * 16 * 4];
    for (var index = 0; index < samples.length; index += 4) {
        samples[index] = samples[index + 1] = samples[index + 2] = 2.0f;
        samples[index + 3] = 0.5f;
    }
    var bytes = new uint8[samples.length * 4];
    Memory.copy (bytes, samples, bytes.length);
    var pixels = new PixelBuffer (16, 16, new Bytes (bytes));
    var request = new ConversionOptions (ImageFormat.PNG);
    assert (request.dynamic_range == DynamicRangePolicy.AUTOMATIC &&
        request.sample_depth == SampleDepth.AUTOMATIC && request.alpha_policy == AlphaPolicy.PRESERVE &&
        request.metadata_policy == MetadataPolicy.PRESERVE);
    try {
        yield new ImageConverter ().convert_pixels (pixels, ImageDynamicRange.HDR, png,
            new ConversionOptions (ImageFormat.PNG));
        var source = yield decoder.open (new ImageSource (png));
        assert (source.hdr && source.has_alpha && source.bit_depth == 16);
        assert (Math.fabs (sample_channel (source.preview, 0) - 2.0) < 0.025);
        assert (Math.fabs (sample_channel (source.preview, 3) - 0.5) < 0.005);
        var registry = new FormatRegistry ();
        foreach (var format in new ImageFormat[] { ImageFormat.AVIF, ImageFormat.HEIF }) {
            var plan = registry.plan (source, new ConversionOptions (format));
            assert (plan.format == format && plan.dynamic_range == ImageDynamicRange.HDR &&
                plan.sample_depth == SampleDepth.BIT_12);
        }
        var crop = new ImageCrop (source, PixelRegion (4, 4, 8, 8));
        yield new ImageConverter ().convert_crop (crop, tiff, new ConversionOptions (ImageFormat.TIFF));
        var cropped = yield decoder.open (new ImageSource (tiff));
        assert (cropped.hdr && cropped.has_alpha && cropped.bit_depth == 32);
        assert (cropped.width == 8 && cropped.height == 8);
        assert (Math.fabs (sample_channel (cropped.preview, 0) - 2.0) < 0.025);
        assert (Math.fabs (sample_channel (cropped.preview, 3) - 0.5) < 0.005);
        var converter = new ImageConverter ();
        var typed_jpeg = new FormatRegistry ().plan (source, new ConversionOptions (ImageFormat.JPEG));
        assert (typed_jpeg.format == ImageFormat.ULTRA_HDR_JPEG &&
            typed_jpeg.dynamic_range == ImageDynamicRange.HDR &&
            typed_jpeg.sample_depth == SampleDepth.AUTOMATIC);
        var incompatible = new ConversionOptions (ImageFormat.PNG);
        incompatible.color_space = ConversionColorSpace.SRGB;
        try {
            new FormatRegistry ().plan (source, incompatible);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (error.message.length > 0);
        }
        FileUtils.set_contents (webp.get_path (), "unchanged");
        try {
            yield converter.convert_document (source, webp, new ConversionOptions (ImageFormat.WEBP));
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            string contents;
            FileUtils.get_contents (webp.get_path (), out contents);
            assert (contents == "unchanged");
        }
        var sdr = new ConversionOptions (ImageFormat.WEBP);
        sdr.dynamic_range = DynamicRangePolicy.SDR;
        sdr.color_space = ConversionColorSpace.SRGB;
        var plan = new FormatRegistry ().plan (source, sdr);
        assert (plan.format == ImageFormat.WEBP && plan.dynamic_range == ImageDynamicRange.SDR);
        yield converter.convert_crop (new ImageCrop (source, PixelRegion (4, 4, 8, 8)), webp, sdr);
        var converted = yield decoder.open (new ImageSource (webp));
        assert (!converted.hdr && converted.has_alpha && converted.bit_depth == 8);
        assert (converted.width == 8 && converted.height == 8);
        assert (Math.fabs (sample_channel (converted.preview, 3) - 0.5) < 0.01);
        assert (request.dynamic_range == DynamicRangePolicy.AUTOMATIC &&
            request.sample_depth == SampleDepth.AUTOMATIC &&
            request.metadata_policy == MetadataPolicy.PRESERVE);
    } finally {
        foreach (var file in new File[] { png, tiff, webp }) {
            FileUtils.unlink (file.get_path ());
        }
    }
}

/** Runs the existing baseline and fidelity-focused scenarios in the same isolated job. */
private async void verify_all_exports (string jpeg_path) throws Error {
    yield verify_exports (jpeg_path);
    yield verify_fidelity_conversion ();
}

/** Runs the focused cross-format export integration scenario. */
int main (string[] args) {
    if (args.length != 2) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_all_exports.begin (args[1], (obj, result) => {
        try {
            verify_all_exports.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
