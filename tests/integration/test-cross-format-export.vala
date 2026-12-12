using ImageKit;

/** Produces a small QOI whose width exceeds the preview transport's former edge limit. */
private Bytes wide_qoi (uint8 alpha = 128) {
    var data = new ByteArray ();
    data.append ({ 'q', 'o', 'i', 'f', 0, 0, 0x13, 0x89, 0, 0, 0, 2, 4, 0 });
    // One red pixel followed by QOI run opcodes.
    data.append ({ 0xff, 255, 0, 0, alpha });
    var remaining = 5001 * 2 - 1;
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

/** Exercises the actual native and fallback export paths with a small set of formats. */
private async void verify_exports (string jpeg_path) throws Error {
    var decoder = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
    var source = new ImageSource (File.new_for_path (jpeg_path));
    var original = yield decoder.inspect (source);
    var settings = new ExportOptions ();
    settings.metadata = "remove-all";
    settings.dynamic_range = "preserve";
    settings.bit_depth = 0;
    var directory = Environment.get_tmp_dir ();
    var png = File.new_for_path (Path.build_filename (directory, "converted.png"));
    var tiff = File.new_for_path (Path.build_filename (directory, "converted.tiff"));
    yield encoder.encode (source, png, settings);
    settings.format = "tiff";
    yield encoder.encode (new ImageSource (png), tiff, settings);
    var result = yield decoder.open (new ImageSource (tiff));
    assert (result.mime_type == "image/tiff" && result.bit_depth == 16);
    assert (result.width == original.width && result.height == original.height);

    // The standard raster baseline must round-trip; missing encoders are failures, not skips.
    // Use a small but valid canvas for HEVC encoders with minimum block-size requirements.
    settings.width = 64;
    settings.height = 64;
    settings.maintain_aspect = false;
    foreach (var id in new string[] { "jpeg", "gif", "jp2", "j2k", "webp", "avif", "heif", "heic",
        "jxl", "bmp", "ico", "qoi", "tga", "dds", "pbm", "pgm", "ppm", "pnm" }) {
        settings.format = id;
        settings.bit_depth = id == "pbm" ? 1 : id == "pgm" || id == "ppm" ? 16 : 8;
        var destination = File.new_for_path (Path.build_filename (directory, "converted." + id));
        yield encoder.encode (source, destination, settings);
        var decoded = yield decoder.open (new ImageSource (destination));
        assert (decoded.width == 64 && decoded.height == 64);
        assert (!decoded.hdr && !decoded.animated && decoded.page_count == 1);
        if (id == "j2k") {
            assert (decoded.mime_type == "image/x-jp2-codestream");
            var raw = yield destination.load_bytes_async (null, null);
            unowned uint8[] data = raw.get_data ();
            assert (data.length >= 4 && data[0] == 0xff && data[1] == 0x4f &&
                data[2] == 0xff && data[3] == 0x51);
        }
        if (id == "pbm" || id == "pgm" || id == "ppm" || id == "pnm") {
            assert (decoded.mime_type.has_prefix ("image/x-portable-"));
            assert (decoded.bit_depth == settings.bit_depth);
        }
        if (id in new string[] { "bmp", "ico", "qoi", "tga", "dds" }) {
            assert (decoded.decoder == "raster-native");
        }
        // The generated navigation JPEG is a solid red image. Verify actual decoded
        // samples for every baseline encoder, not only dimensions and MIME types.
        if (id == "pbm" || id == "pgm") {
            assert (Math.fabs (sample_channel (decoded.preview, 0) -
                sample_channel (decoded.preview, 1)) < 0.01);
            assert (Math.fabs (sample_channel (decoded.preview, 1) -
                sample_channel (decoded.preview, 2)) < 0.01);
        } else {
            assert (sample_channel (decoded.preview, 0) > 0.65f);
            assert (sample_channel (decoded.preview, 1) < 0.15f);
            assert (sample_channel (decoded.preview, 2) < 0.15f);
        }
        FileUtils.unlink (destination.get_path ());
    }

    // Required additional still modes, including exact depth and explicit decoder selection.
    foreach (var id in new string[] { "pam", "pcx", "xbm", "xpm", "icns", "wbmp",
        "farbfeld", "psd", "psb", "ktx", "ktx2", "astc" }) {
        settings.format = id;
        var monochrome = id == "xbm" || id == "wbmp";
        settings.bit_depth = monochrome ? 1 : id in new string[] {
            "pam", "farbfeld", "psd", "psb" } ? 16 : 8;
        settings.alpha_mode = "automatic";
        var destination = File.new_for_path (Path.build_filename (directory, "converted." + id));
        yield encoder.encode (source, destination, settings);
        var decoded = yield decoder.open (new ImageSource (destination));
        assert (decoded.decoder == "raster-native" && decoded.page_count == 1);
        assert (decoded.width == 64 && decoded.height == 64 && !decoded.hdr);
        assert (decoded.bit_depth == settings.bit_depth);
        if (id == "farbfeld") {
            assert (decoded.supports_regions);
            var tile = yield decoded.render_region (63, 63, 1, 1, 1);
            assert (sample_channel (tile, 0) > 0.9f);
        }

        if (monochrome) {
            assert (sample_channel (decoded.preview, 0) == sample_channel (decoded.preview, 1));
            assert (sample_channel (decoded.preview, 1) == sample_channel (decoded.preview, 2));
        } else {
            assert (sample_channel (decoded.preview, 0) > 0.9f);
        }
        FileUtils.unlink (destination.get_path ());
    }
    settings.alpha_mode = "legacy";
    settings.width = settings.height = 0;
    settings.maintain_aspect = true;
    // QOI is now a mandatory native raster path, independently of Glycin availability.
    var payload = wide_qoi ();
    var qoi = yield ImageSource.from_bytes (payload);
    var output = File.new_for_path (Path.build_filename (directory, "wide.png"));
    settings.format = "png";
    settings.bit_depth = 16;
    var opened = yield decoder.open (qoi);
    assert (opened.width == 5001 && opened.height == 2 && opened.preview.width < 5001);
    yield encoder.encode (qoi, output, settings);
    var exported = yield decoder.open (new ImageSource (output));
    assert (exported.width == 5001 && exported.height == 2 && exported.has_alpha);
    var edge = yield exported.render_region (5000, 1, 1, 1, 1);
    assert (sample_channel (edge, 0) > 0.99f);
    assert (Math.fabs (sample_channel (edge, 3) - 128.0 / 255) < 0.002);
    var retained = yield qoi.file.load_bytes_async (null, null);
    assert (retained.compare (payload) == 0);

    // A still texture and the 16-bit RGBA formats must retain meaningful transparency.
    foreach (var id in new string[] { "pam", "farbfeld", "icns", "ktx", "ktx2" }) {
        settings.format = id;
        settings.bit_depth = id == "pam" || id == "farbfeld" ? 16 : 8;
        settings.alpha_mode = "preserve";
        settings.width = settings.height = 64;
        settings.maintain_aspect = false;
        var target = File.new_for_path (Path.build_filename (directory, "alpha." + id));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.has_alpha && decoded.width == 64 && decoded.height == 64);
        assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) < 0.005);
        FileUtils.unlink (target.get_path ());
    }
    // Verify explicit compressed texture variants through the real worker.
    foreach (var compression in new string[] { "bc1", "bc2", "bc3", "zlib", "zstd" }) {
        settings.format = compression in new string[] { "zlib", "zstd" } ? "ktx2" : "dds";
        settings.compression = compression;
        settings.bit_depth = 8;
        settings.alpha_mode = compression == "bc1" ? "composite" : "preserve";
        var target = File.new_for_path (Path.build_filename (directory,
            "compressed." + settings.format));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.width == 64 && decoded.height == 64);
        if (compression != "bc1") {
            assert (decoded.has_alpha);
            assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) <
                (compression == "bc2" ? 0.04 : 0.02));
        }
        FileUtils.unlink (target.get_path ());
    }
    foreach (var compression in new string[] { "bc1", "bc2", "bc3" }) {
        settings.format = "ktx";
        settings.compression = compression;
        settings.alpha_mode = compression == "bc1" ? "composite" : "preserve";
        var target = File.new_for_path (Path.build_filename (directory, "compressed.ktx"));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.width == 64 && decoded.height == 64);
        if (compression != "bc1") {
            assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) <
                (compression == "bc2" ? 0.04 : 0.02));
        }
        FileUtils.unlink (target.get_path ());
    }
    foreach (var compression in new string[] { "bc1", "bc2", "bc3" }) {
        settings.format = "ktx2";
        settings.compression = compression;
        settings.alpha_mode = compression == "bc1" ? "composite" : "preserve";
        var target = File.new_for_path (Path.build_filename (directory, "compressed.ktx2"));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.width == 64 && decoded.height == 64);
        if (compression != "bc1") {
            assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) <
                (compression == "bc2" ? 0.04 : 0.02));
        }
        FileUtils.unlink (target.get_path ());
    }
    var opaque_qoi = yield ImageSource.from_bytes (wide_qoi (255));
    foreach (var id in new string[] { "dds", "ktx", "ktx2" }) {
        foreach (var compression in new string[] { "bc4", "bc5", "bc4-snorm", "bc5-snorm" }) {
            settings.format = id;
            settings.compression = compression;
            settings.alpha_mode = "preserve";
            var target = File.new_for_path (Path.build_filename (directory,
                "data-texture." + id));
            yield encoder.encode (opaque_qoi, target, settings);
            var decoded = yield decoder.open (new ImageSource (target));
            assert (decoded.width == 64 && decoded.height == 64);
            assert (sample_channel (decoded.preview, 0) > 0.99);
            assert (Math.fabs (sample_channel (decoded.preview, 1)) < 0.01);
            assert (Math.fabs (sample_channel (decoded.preview, 2)) < 0.01);
            FileUtils.unlink (target.get_path ());
            try {
                yield encoder.encode (qoi, target, settings);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                assert (!target.query_exists ());
            }
        }
    }
    foreach (var id in new string[] { "bmp", "ico" }) {
        settings.format = id;
        settings.compression = "indexed8";
        settings.alpha_mode = "composite";
        var target = File.new_for_path (Path.build_filename (directory, "indexed." + id));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.width == 64 && decoded.height == 64);
        FileUtils.unlink (target.get_path ());
    }
    foreach (var compression in new string[] { "rle4", "rle8" }) {
        settings.format = "bmp";
        settings.compression = compression;
        settings.alpha_mode = "composite";
        var target = File.new_for_path (Path.build_filename (directory, "compressed.bmp"));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.width == 64 && decoded.height == 64);
        FileUtils.unlink (target.get_path ());
    }
    settings.format = "icns";
    settings.compression = "jp2";
    settings.alpha_mode = "preserve";
    var jp2_icon = File.new_for_path (Path.build_filename (directory, "jpeg2000.icns"));
    yield encoder.encode (qoi, jp2_icon, settings);
    var jp2_decoded = yield decoder.open (new ImageSource (jp2_icon));
    assert (jp2_decoded.has_alpha && jp2_decoded.width == 64 && jp2_decoded.height == 64);
    assert (Math.fabs (sample_channel (jp2_decoded.preview, 3) - 128.0 / 255) < 0.005);
    FileUtils.unlink (jp2_icon.get_path ());
    settings.format = "ico";
    settings.compression = "dib";
    settings.alpha_mode = "preserve";
    var dib_icon = File.new_for_path (Path.build_filename (directory, "legacy-dib.ico"));
    yield encoder.encode (qoi, dib_icon, settings);
    var dib_decoded = yield decoder.open (new ImageSource (dib_icon));
    assert (dib_decoded.has_alpha && dib_decoded.width == 64 && dib_decoded.height == 64);
    assert (Math.fabs (sample_channel (dib_decoded.preview, 3) - 128.0 / 255) < 0.005);
    FileUtils.unlink (dib_icon.get_path ());
    settings.format = "bmp";
    settings.compression = "rgb565";
    settings.alpha_mode = "composite";
    var bitmap = File.new_for_path (Path.build_filename (directory, "rgb565.bmp"));
    yield encoder.encode (qoi, bitmap, settings);
    var bitmap_decoded = yield decoder.open (new ImageSource (bitmap));
    assert (!bitmap_decoded.has_alpha && bitmap_decoded.width == 64 && bitmap_decoded.height == 64);
    FileUtils.unlink (bitmap.get_path ());
    settings.compression = "rgb555";
    yield encoder.encode (qoi, bitmap, settings);
    bitmap_decoded = yield decoder.open (new ImageSource (bitmap));
    assert (!bitmap_decoded.has_alpha && bitmap_decoded.width == 64 && bitmap_decoded.height == 64);
    FileUtils.unlink (bitmap.get_path ());
    settings.compression = "bgra";
    settings.alpha_mode = "preserve";
    yield encoder.encode (qoi, bitmap, settings);
    bitmap_decoded = yield decoder.open (new ImageSource (bitmap));
    assert (bitmap_decoded.has_alpha && bitmap_decoded.width == 64 && bitmap_decoded.height == 64);
    assert (Math.fabs (sample_channel (bitmap_decoded.preview, 3) - 128.0 / 255) < 0.005);
    FileUtils.unlink (bitmap.get_path ());
    foreach (var id in new string[] { "dds", "ktx", "ktx2" }) {
        settings.format = id;
        foreach (var selector in new string[] { "generate-mipmaps", "generate-mipmaps-bc3" }) {
            settings.compression = selector;
            var target = File.new_for_path (Path.build_filename (directory, "retired." + id));
            FileUtils.set_contents (target.get_path (), "unchanged");
            try {
                yield encoder.encode (qoi, target, settings);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                string contents;
                FileUtils.get_contents (target.get_path (), out contents);
                assert (contents == "unchanged");
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
    }
    settings.lossless = false;
    settings.format = "ktx2";
    settings.alpha_mode = "preserve";
    foreach (var compression in new string[] { "bc3-zlib", "bc3-zstd" }) {
        settings.compression = compression;
        var target = File.new_for_path (Path.build_filename (directory, "supercompressed.ktx2"));
        yield encoder.encode (qoi, target, settings);
        var decoded = yield decoder.open (new ImageSource (target));
        assert (decoded.width == 64 && decoded.height == 64 && decoded.page_count == 1);
        assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) < 0.05);
        FileUtils.unlink (target.get_path ());
    }
    // The codestream's declared precision is distinct from the 16-bit transport.
    settings.lossless = true;
    foreach (var depth in new int[] { 10, 12 }) {
        settings.bit_depth = depth;
        foreach (var id in new string[] { "jp2", "j2k" }) {
            settings.format = id;
            settings.compression = id == "jp2" ? "rgba" : "deflate";
            settings.alpha_mode = id == "jp2" ? "preserve" : "composite";
            var precise = File.new_for_path (Path.build_filename (directory, "precise." + id));
            yield encoder.encode (qoi, precise, settings);
            var precise_document = yield decoder.open (new ImageSource (precise));
            assert (precise_document.source_bit_depth == depth);
            assert (precise_document.width == 64 && precise_document.height == 64);
            assert (precise_document.has_alpha == (id == "jp2"));
            FileUtils.unlink (precise.get_path ());
        }
    }
    settings.lossless = false;
    settings.bit_depth = 12;
    settings.compression = "deflate";
    settings.alpha_mode = "composite";
    foreach (var id in new string[] { "jp2", "j2k" }) {
        settings.format = id;
        var lossy_target = File.new_for_path (Path.build_filename (directory, "lossy." + id));
        yield encoder.encode (qoi, lossy_target, settings);
        var lossy_document = yield decoder.open (new ImageSource (lossy_target));
        assert (lossy_document.source_bit_depth == 12 && !lossy_document.has_alpha);
        assert (lossy_document.width == 64 && lossy_document.height == 64);
        FileUtils.unlink (lossy_target.get_path ());
    }
    settings.lossless = true;
    settings.format = "tiff";
    settings.alpha_mode = "preserve";
    settings.bit_depth = 16;
    foreach (var layout in new string[] { "planar", "tiled" }) {
        settings.compression = layout;
        var layout_target = File.new_for_path (Path.build_filename (directory, layout + ".tiff"));
        yield encoder.encode (qoi, layout_target, settings);
        var layout_document = yield decoder.open (new ImageSource (layout_target));
        assert (layout_document.has_alpha && layout_document.width == 64 &&
            layout_document.height == 64 && layout_document.bit_depth == 16);
        assert (Math.fabs (sample_channel (layout_document.preview, 3) - 128.0 / 255) < 0.005);
        FileUtils.unlink (layout_target.get_path ());
    }
    settings.lossless = false;
    settings.bit_depth = 8;
    settings.compression = "deflate";
    settings.format = "icns";
    settings.width = settings.height = 48;
    settings.alpha_mode = "preserve";
    var legacy_icon = File.new_for_path (Path.build_filename (directory, "legacy.icns"));
    yield encoder.encode (qoi, legacy_icon, settings);
    var legacy_decoded = yield decoder.open (new ImageSource (legacy_icon));
    assert (legacy_decoded.width == 48 && legacy_decoded.height == 48 && legacy_decoded.has_alpha);
    assert (Math.fabs (sample_channel (legacy_decoded.preview, 3) - 128.0 / 255) < 0.005);
    FileUtils.unlink (legacy_icon.get_path ());
    settings.width = settings.height = 64;
    // Check the merged composite for both Adobe containers and both precisions.
    foreach (var id in new string[] { "psd", "psb" }) {
        settings.format = id;
        var flat = File.new_for_path (Path.build_filename (directory, "alpha." + id));
        foreach (var depth in new int[] { 8, 16 }) {
            settings.bit_depth = depth;
            settings.alpha_mode = "preserve";
            yield encoder.encode (qoi, flat, settings);
            var decoded = yield decoder.open (new ImageSource (flat));
            assert (decoded.has_alpha && decoded.width == 64 && decoded.height == 64);
            assert (Math.fabs (sample_channel (decoded.preview, 3) - 128.0 / 255) < 0.005);
            FileUtils.unlink (flat.get_path ());
        }
        settings.alpha_mode = "composite";
        yield encoder.encode (qoi, flat, settings);
        var flattened_document = yield decoder.open (new ImageSource (flat));
        assert (!flattened_document.has_alpha);
        FileUtils.unlink (flat.get_path ());
    }
    settings.format = "png";
    settings.bit_depth = 16;
    settings.alpha_mode = "legacy";
    settings.width = settings.height = 0;
    settings.maintain_aspect = true;

    var recipe = new RenderOptions ();
    recipe.crop_width = 0.5;
    recipe.turns = 1;
    yield encoder.encode (qoi, output, settings, recipe);
    var cropped = yield decoder.inspect (new ImageSource (output));
    assert (cropped.width == 2 && cropped.height == 2500);

    var stop = new Cancellable ();
    stop.cancel ();
    try {
        yield encoder.encode (qoi, output, settings, null, stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        var unchanged = yield decoder.inspect (new ImageSource (output));
        assert (unchanged.width == 2 && unchanged.height == 2500);
    }

    settings.dynamic_range = "sdr";
    settings.alpha_mode = "composite";
    settings.background_blue = 1;
    yield encoder.encode (qoi, output, settings);
    var flattened = yield decoder.open (new ImageSource (output));
    assert (!flattened.has_alpha && flattened.width == 5001);
    var pixel = yield flattened.render_region (5000, 1, 1, 1, 1);
    assert (Math.fabs (sample_channel (pixel, 0) - 128.0 / 255) < 0.005);
    assert (Math.fabs (sample_channel (pixel, 2) - 127.0 / 255) < 0.005);
}

/** Verifies the fidelity policy through actual HDR, SDR and cropped still round trips. */
private async void verify_fidelity_conversion () throws Error {
    var decoder = new DecoderRegistry ();
    var encoder = new EncoderRegistry ();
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
    var request = ExportOptions.for_conversion ("png");
    var legacy = new ExportOptions ();
    assert (legacy.dynamic_range == "legacy" && legacy.bit_depth == 16 && !legacy.hdr);
    assert (request.dynamic_range == "fidelity" && request.bit_depth == 0 &&
        request.alpha_mode == "preserve" && request.metadata == "compatible");
    try {
        yield new ImageConverter ().convert_pixels (pixels, ImageDynamicRange.HDR, png,
            new ConversionOptions (ImageFormat.PNG));
        var source = yield decoder.open (new ImageSource (png));
        assert (source.hdr && source.has_alpha && source.bit_depth == 16);
        assert (Math.fabs (sample_channel (source.preview, 0) - 2.0) < 0.025);
        assert (Math.fabs (sample_channel (source.preview, 3) - 0.5) < 0.005);
        var jpeg = encoder.plan_conversion (source, ExportOptions.for_conversion ("JPG"));
        assert (jpeg.format == "uhdr" && jpeg.hdr_representation == "gain-map" &&
            jpeg.bit_depth == 0 && jpeg.alpha_mode == "preserve");
        foreach (var id in new string[] { "avif", "heif" }) {
            var plan = encoder.plan_conversion (source, ExportOptions.for_conversion (id));
            assert (plan.hdr_representation == "pq" && plan.profile == "rec2020" &&
                plan.bit_depth == 12 && plan.alpha_mode == "preserve");
        }
        var crop = new RenderOptions ();
        crop.crop_x = crop.crop_y = 0.25;
        crop.crop_width = crop.crop_height = 0.5;
        yield encoder.encode_document (source, tiff, null, crop);
        var cropped = yield decoder.open (new ImageSource (tiff));
        assert (cropped.hdr && cropped.has_alpha && cropped.bit_depth == 32);
        assert (cropped.width == 8 && cropped.height == 8);
        assert (Math.fabs (sample_channel (cropped.preview, 0) - 2.0) < 0.025);
        assert (Math.fabs (sample_channel (cropped.preview, 3) - 0.5) < 0.005);
        var converter = new ImageConverter ();
        var typed_jpeg = converter.plan (source, new ConversionOptions (ImageFormat.JPEG));
        assert (typed_jpeg.format == ImageFormat.ULTRA_HDR_JPEG &&
            typed_jpeg.dynamic_range == ImageDynamicRange.HDR &&
            typed_jpeg.sample_depth == SampleDepth.AUTOMATIC);
        var incompatible = new ConversionOptions (ImageFormat.PNG);
        incompatible.color_space = ConversionColorSpace.SRGB;
        try {
            converter.plan (source, incompatible);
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
        var plan = converter.plan (source, sdr);
        assert (plan.format == ImageFormat.WEBP && plan.dynamic_range == ImageDynamicRange.SDR);
        yield converter.convert_crop (source, webp, sdr, PixelRegion (4, 4, 8, 8));
        var converted = yield decoder.open (new ImageSource (webp));
        assert (!converted.hdr && converted.has_alpha && converted.bit_depth == 8);
        assert (converted.width == 8 && converted.height == 8);
        assert (Math.fabs (sample_channel (converted.preview, 3) - 0.5) < 0.01);
        assert (request.dynamic_range == "fidelity" && request.bit_depth == 0 &&
            request.metadata == "compatible");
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
