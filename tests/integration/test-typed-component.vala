using ImageKit;

/** Verifies destination aliases, typed options and the original-pixel rectangle contract. */
private void verify_options () throws Error {
    assert (ConversionOptions.for_destination (File.new_for_path ("test.jpg")).format ==
        ImageFormat.JPEG);
    assert (ConversionOptions.for_destination (File.new_for_path ("test.apng")).format ==
        ImageFormat.PNG);
    assert (ConversionOptions.for_destination (File.new_for_path ("test.J2K")).format ==
        ImageFormat.JPEG_2000_CODESTREAM);
    assert (ConversionOptions.for_destination (File.new_for_path ("test.heic")).format ==
        ImageFormat.HEIF);
    var options = new ConversionOptions (ImageFormat.PNG);
    assert (options.dynamic_range == DynamicRangePolicy.AUTOMATIC);
    assert (options.alpha_policy == AlphaPolicy.PRESERVE);
    assert (options.sample_depth == SampleDepth.AUTOMATIC);
    options.validate ();
    options.quality = 0;
    try {
        options.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    options.quality = -1;
    options.compression_method = CompressionMethod.NONE;
    options.validate ();
    options.compression_method = CompressionMethod.AUTOMATIC;
    var jpeg = new ConversionOptions (ImageFormat.JPEG);
    jpeg.quality = 75;
    jpeg.validate ();
    var tiff = new ConversionOptions (ImageFormat.TIFF);
    tiff.compression_method = CompressionMethod.LZW;
    tiff.validate ();
    options.alpha_policy = AlphaPolicy.COMPOSITE;
    options.background = CompositeColor (2, 0, 0);
    try {
        options.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    options.background = CompositeColor (1, 0, 0);
    options.validate ();
    options.color_space = ConversionColorSpace.SRGB;
    options.validate ();
    options.compression = CompressionPolicy.LOSSY;
    try {
        options.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    var lossy = new ConversionOptions (ImageFormat.WEBP);
    lossy.compression = CompressionPolicy.LOSSY;
    lossy.validate ();
    assert (PixelRegion (0, 0, 8, 8).is_within (8, 8));
    assert (!PixelRegion (int.MAX, 0, 1, 1).is_within (8, 8));
    assert (!PixelRegion (0, 0, 0, 1).is_within (8, 8));
}

/** Verifies ordinary options on every public format identity without opening a source. */
private void verify_standard_options () throws Error {
    var quality_formats = new ImageFormat[] { ImageFormat.JPEG, ImageFormat.ULTRA_HDR_JPEG,
        ImageFormat.WEBP, ImageFormat.AVIF, ImageFormat.HEIF, ImageFormat.JPEG_XL,
        ImageFormat.JPEG_2000, ImageFormat.JPEG_2000_CODESTREAM };
    foreach (var format in new FormatRegistry ().output_formats ()) {
        var options = new ConversionOptions (format);
        options.validate ();
        options.quality = 75;
        if (format in quality_formats) {
            options.validate ();
        } else {
            try {
                options.validate ();
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                assert (error.message.length > 0);
            }
        }
        options.quality = -1;
        CompressionMethod[] methods = {};
        foreach (var method in new CompressionMethod[] { CompressionMethod.AUTOMATIC,
            CompressionMethod.NONE, CompressionMethod.DEFLATE, CompressionMethod.LZW,
            CompressionMethod.PACKBITS, CompressionMethod.ZSTD, CompressionMethod.ZLIB,
            CompressionMethod.RLE, CompressionMethod.PIZ }) {
            options.compression_method = method;
            try {
                options.validate ();
                methods += method;
            } catch (ImageError.EXPORT error) {
                // Unsupported combinations are not ordinary output methods.
            }
        }
        assert (CompressionMethod.AUTOMATIC in methods);
        var expected_count = format == ImageFormat.PNG || format == ImageFormat.TGA ? 3 :
            format == ImageFormat.TIFF ? 6 : format == ImageFormat.OPEN_EXR ? 5 :
            format in new ImageFormat[] { ImageFormat.KTX2, ImageFormat.PSD, ImageFormat.PSB } ? 4 :
            format == ImageFormat.BMP ? 2 : 1;
        assert (methods.length == expected_count);
        foreach (var method in methods) {
            options.compression_method = method;
            options.validate ();
        }
        if (!(CompressionMethod.DEFLATE in methods)) {
            options.compression_method = CompressionMethod.DEFLATE;
            try {
                options.validate ();
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                assert (error.message.length > 0);
            }
        }
    }
    var png = new ConversionOptions (ImageFormat.PNG);
    foreach (var level in new int[] { -1, 0, 1, 6, 9 }) {
        png.compression_level = level;
        png.validate ();
    }
    png.compression_level = 10;
    try {
        png.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    png.compression_level = 1;
    png.compression_method = CompressionMethod.NONE;
    try {
        png.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    var jpeg = new ConversionOptions (ImageFormat.JPEG);
    jpeg.sample_depth = SampleDepth.BIT_32;
    try {
        jpeg.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    jpeg.sample_depth = SampleDepth.BIT_8;
    jpeg.compression_level = 1;
    try {
        jpeg.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    var ktx = new ConversionOptions (ImageFormat.KTX2);
    ktx.compression_method = CompressionMethod.ZSTD;
    ktx.sample_depth = SampleDepth.BIT_16;
    try {
        ktx.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    var lossless_jpeg = new ConversionOptions (ImageFormat.JPEG);
    lossless_jpeg.compression = CompressionPolicy.LOSSLESS;
    lossless_jpeg.validate ();
    lossless_jpeg.metadata_policy = MetadataPolicy.REMOVE;
    try {
        lossless_jpeg.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (error.message.length > 0);
    }
    foreach (var format in new ImageFormat[] { ImageFormat.ULTRA_HDR_JPEG,
        ImageFormat.GIF, ImageFormat.PBM, ImageFormat.XBM, ImageFormat.XPM,
        ImageFormat.WBMP, ImageFormat.ASTC, ImageFormat.RADIANCE_HDR }) {
        var options = new ConversionOptions (format);
        options.compression = CompressionPolicy.LOSSLESS;
        try {
            options.validate ();
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (error.message.length > 0);
        }
    }
}

/** Verifies discovery and desktop MIME registration against the installed worker. */
private async void verify_registry () throws Error {
    var registry = new FormatRegistry ();
    var identities = registry.output_formats ();
    assert (identities.length == 34);
    var outputs = yield registry.installed_outputs ();
    assert (outputs.length == identities.length);
    for (var index = 0; index < outputs.length; index++) {
        var output = outputs[index];
        assert (output.format == identities[index]);
        assert (output.extension.length > 0 && output.mime_type.length > 0);
        // Ultra HDR shares JPEG's extension but retains a distinct output identity.
        if (output.format != ImageFormat.ULTRA_HDR_JPEG) {
            var inferred = registry.infer_output (File.new_for_path ("test." + output.extension));
            assert (inferred == output.format);
        }
        if (output.format == ImageFormat.PNG) {
            assert ((output.capabilities & OutputCapability.SDR) != 0);
            assert ((output.capabilities & OutputCapability.SDR_ALPHA) != 0);
            assert ((output.capabilities & OutputCapability.DIRECT_HDR) != 0);
            assert (output.supports_still (false) && output.supports_still (true));
            assert (SampleDepth.BIT_16 in output.supported_sample_depths (true));
            assert (!(SampleDepth.BIT_32 in output.supported_sample_depths (false)));
            assert (CompressionMethod.DEFLATE in output.supported_compression_methods (false));
            assert (!output.supports_quality (false));
            assert (output.supports_animation (false));
        }
        if (output.format == ImageFormat.TIFF) {
            assert (output.supports_multipage (false));
            assert (CompressionMethod.PACKBITS in output.supported_compression_methods (false));
        }
        if (output.format == ImageFormat.KTX2) {
            assert (CompressionMethod.ZSTD in output.supported_compression_methods (false));
            assert (!(CompressionMethod.ZSTD in output.supported_compression_methods (true)));
        }
    }
    var inputs = yield registry.installed_inputs ();
    var decoder = new DecoderRegistry ();
    var thumbnail_mimes = yield decoder.thumbnail_mime_types ();
    var seen = new HashTable<string, InputFormatInfo> (str_hash, str_equal);
    foreach (var input in inputs) {
        assert (!seen.contains (input.mime_type));
        seen.insert (input.mime_type, input);
        assert ((input.capabilities & ImageCapabilities.ENCODE) == 0);
        assert ((input.mime_type in thumbnail_mimes) ==
            ((input.capabilities & ImageCapabilities.THUMBNAIL) != 0));
    }
    assert (seen.contains ("image/png"));
    assert (seen.contains ("image/svg+xml"));
    assert (seen.contains ("image/x-adobe-dng"));
    var stop = new Cancellable ();
    stop.cancel ();
    try {
        yield registry.installed_outputs (stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (error.message.length > 0);
    }
    try {
        yield registry.installed_inputs (stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (error.message.length > 0);
    }
}

/** Exercises the typed facade through real decoding, crop export and thumbnail generation. */
private async void verify_component (string input_path) throws Error {
    verify_options ();
    verify_standard_options ();
    yield verify_registry ();
    var directory = DirUtils.make_tmp ("majoris-typed-XXXXXX");
    var destination = File.new_for_path (Path.build_filename (directory, "crop.png"));
    try {
        var decoder = new DecoderRegistry ();
        var source = new ImageSource (File.new_for_path (input_path));
        var document = yield decoder.open (source);
        var converter = new ImageConverter ();
        var options = new ConversionOptions (ImageFormat.PNG);
        options.dynamic_range = DynamicRangePolicy.SDR;
        options.metadata_policy = MetadataPolicy.REMOVE;
        var plan = new FormatRegistry ().plan (document, options);
        assert (plan.format == ImageFormat.PNG && plan.image_count == 1 &&
            plan.dynamic_range == ImageDynamicRange.SDR);
        var width = int.min (document.width, 16);
        var height = int.min (document.height, 12);
        yield converter.convert_crop (new ImageCrop (document, PixelRegion (0, 0, width, height)), destination,
            options);
        var cropped = yield decoder.open (new ImageSource (destination));
        assert (cropped.width == width && cropped.height == height && !cropped.hdr);
        try {
            yield converter.convert_crop (new ImageCrop (document, PixelRegion (int.MAX, 0, 1, 1)), destination,
                options);
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert (error.message.length > 0);
        }
        var unchanged = yield decoder.open (new ImageSource (destination));
        assert (unchanged.width == width && unchanged.height == height);
        var before = yield destination.load_bytes_async (null, null);
        try {
            yield converter.convert (source, destination, options, (ConversionScope) 99);
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert ((yield destination.load_bytes_async (null, null)).compare (before) == 0);
        }
        try {
            yield converter.convert_document (document, destination, options, (ConversionScope) 99);
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert ((yield destination.load_bytes_async (null, null)).compare (before) == 0);
        }
        var canceled = new Cancellable ();
        canceled.cancel ();
        try {
            yield converter.convert (source, destination, options, ConversionScope.COMPLETE, canceled);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (error.message.length > 0);
        }
        var after = yield destination.load_bytes_async (null, null);
        assert (before.compare (after) == 0);
        var lossy = new ConversionOptions (ImageFormat.WEBP);
        lossy.compression = CompressionPolicy.LOSSY;
        lossy.quality = 75;
        lossy.dynamic_range = DynamicRangePolicy.SDR;
        lossy.color_space = ConversionColorSpace.SRGB;
        var webp = File.new_for_path (Path.build_filename (directory, "converted.webp"));
        try {
            yield converter.convert (source, webp, lossy, ConversionScope.COMPLETE);
            var converted = yield decoder.open (new ImageSource (webp));
            assert (converted.mime_type == "image/webp" && !converted.hdr);
            assert (converted.width == document.width && converted.height == document.height);
        } finally {
            FileUtils.unlink (webp.get_path ());
        }
        var generator = new ThumbnailGenerator ();
        var thumbnail = yield generator.generate (source, 128);
        assert (thumbnail.get_size () > 8);
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield generator.generate (source, 256, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (error.message.length > 0);
        }
    } finally {
        FileUtils.unlink (destination.get_path ());
        DirUtils.remove (directory);
    }
}

/** Runs the public Vala binding integration check on a generated raster fixture. */
int main (string[] args) {
    if (args.length != 2) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_component.begin (args[1], (obj, result) => {
        try {
            verify_component.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
