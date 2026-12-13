using ImageKit;

/** Rejects an invalid ordinary conversion before a worker can be launched. */
private void assert_invalid (ConversionOptions options) {
    try {
        options.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        // Invalid caller settings must fail before worker execution.
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks ordinary inference, defaults and parameter validation without source access. */
private void verify_options () throws Error {
    var registry = new FormatRegistry ();
    string[] suffixes = { "APNG", "TIF", "JPG", "HEIC", "PNM", "RGBE", "FF" };
    ImageFormat[] formats = { ImageFormat.PNG, ImageFormat.TIFF, ImageFormat.JPEG,
        ImageFormat.HEIF, ImageFormat.PPM, ImageFormat.RADIANCE_HDR, ImageFormat.FARBFELD };
    for (var index = 0; index < suffixes.length; index++) {
        var destination = File.new_for_path ("photo." + suffixes[index]);
        assert (registry.infer_output (destination) == formats[index]);
        assert (ConversionOptions.for_destination (destination).format == formats[index]);
    }
    foreach (var name in new string[] { "photo", "photo.", ".png", "photo.unknown" }) {
        try {
            registry.infer_output (File.new_for_path (name));
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // A missing or unrecognized extension is not guessed.
        }
    }
    var options = new ConversionOptions (ImageFormat.PNG);
    assert (options.dynamic_range == DynamicRangePolicy.AUTOMATIC &&
        options.sample_depth == SampleDepth.AUTOMATIC && options.alpha_policy == AlphaPolicy.PRESERVE);
    options.validate ();
    options.alpha_policy = AlphaPolicy.COMPOSITE;
    options.background = CompositeColor (0.25, 0.5, 1.0);
    options.validate ();
    options.background = CompositeColor (0.25, -0.1, 1.0);
    assert_invalid (options);
    options.background = CompositeColor (0, 0, 0);
    options.compression_method = CompressionMethod.LZW;
    assert_invalid (options);
    options.compression_method = CompressionMethod.AUTOMATIC;
    options.compression_level = 10;
    assert_invalid (options);
    options.compression_level = -1;
    options.quality = 90;
    assert_invalid (options);
    options.quality = -1;
    options.sample_depth = SampleDepth.BIT_32;
    assert_invalid (options);
    var webp = new ConversionOptions (ImageFormat.WEBP);
    webp.dynamic_range = DynamicRangePolicy.HDR;
    assert_invalid (webp);
    var texture = new ConversionOptions (ImageFormat.KTX2);
    texture.dynamic_range = DynamicRangePolicy.HDR;
    texture.compression_method = CompressionMethod.ZSTD;
    assert_invalid (texture);
    texture.compression_method = CompressionMethod.ZLIB;
    assert_invalid (texture);
    texture.compression_method = CompressionMethod.NONE;
    texture.validate ();
}

/** Checks installed ordinary capabilities through the same public contract used by consumers. */
private async void verify_catalog (bool gain_map, bool avif_sequences,
                                   bool heif_sequences) throws Error {
    var registry = new FormatRegistry ();
    var formats = registry.output_formats ();
    var outputs = yield registry.installed_outputs ();
    assert (formats.length == 34 && outputs.length == formats.length);
    for (var index = 0; index < outputs.length; index++) {
        var output = outputs[index];
        assert (output.format == formats[index]);
        assert (output.extension.length > 0 && output.mime_type.has_prefix ("image/"));
        if (output.format == ImageFormat.ULTRA_HDR_JPEG) {
            assert (output.supports_still (true) == gain_map);
            if (!gain_map) {
                assert (output.supported_sample_depths (true).length == 0);
                assert (output.supported_compression_methods (true).length == 0);
                assert (!output.supports_quality (true));
            }
        } else if (output.format in new ImageFormat[] { ImageFormat.OPEN_EXR,
            ImageFormat.RADIANCE_HDR, ImageFormat.PFM }) {
            assert (output.supports_still (true));
        } else {
            assert (output.supports_still (false));
        }
        if (output.format in new ImageFormat[] { ImageFormat.DDS, ImageFormat.KTX,
            ImageFormat.KTX2, ImageFormat.ASTC }) {
            assert (output.supports_still (true));
            assert (!output.supports_multipage (false));
        }
        if (output.format in new ImageFormat[] { ImageFormat.ICO, ImageFormat.ICNS,
            ImageFormat.OPEN_EXR }) {
            assert (!output.supports_multipage (false) && !output.supports_multipage (true));
        }
        if (output.format == ImageFormat.PNG) {
            assert (SampleDepth.BIT_16 in output.supported_sample_depths (false));
            assert (SampleDepth.BIT_16 in output.supported_sample_depths (true));
            assert (output.supports_compression_level (false));
            assert (CompressionMethod.DEFLATE in output.supported_compression_methods (false));
        }
        if (output.format == ImageFormat.KTX2) {
            assert (CompressionMethod.ZLIB in output.supported_compression_methods (false));
            assert (!(CompressionMethod.ZLIB in output.supported_compression_methods (true)));
            assert (!(CompressionMethod.ZSTD in output.supported_compression_methods (true)));
        }
        if (output.format == ImageFormat.TIFF) {
            assert (output.supports_multipage (false) && output.supports_multipage (true));
            assert (SampleDepth.BIT_32 in output.supported_sample_depths (true));
        }
        bool timed = output.format in new ImageFormat[] { ImageFormat.GIF, ImageFormat.PNG,
            ImageFormat.WEBP, ImageFormat.JPEG_XL } ||
            (output.format == ImageFormat.AVIF && avif_sequences) ||
            (output.format == ImageFormat.HEIF && heif_sequences);
        assert (output.supports_animation (false) == timed);
    }
    var cancel = new Cancellable ();
    cancel.cancel ();
    try {
        yield registry.installed_outputs (cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // Cancellation must not be reported as a successful empty catalog.
    }
}

/** Runs ordinary static and installed-catalog checks. */
int main (string[] args) {
    if (args.length != 4) {
        return 2;
    }
    try {
        verify_options ();
    } catch (Error error) {
        stderr.printf ("%s\n", error.message);
        return 1;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_catalog.begin (args[1] == "enabled", args[2] == "enabled",
        args[3] == "enabled", (obj, result) => {
        try {
            verify_catalog.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
