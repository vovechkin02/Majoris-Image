using ImageKit;

private class FailingInputStream : InputStream {
    private bool delivered;
    private bool cancel_read;

    public FailingInputStream (bool cancel_read) {
        this.cancel_read = cancel_read;
    }

    public override bool close (Cancellable? cancellable = null) throws IOError {
        return true;
    }

    public override ssize_t read (uint8[] buffer, Cancellable? cancellable = null) throws IOError {
        if (!delivered) {
            delivered = true;
            buffer[0] = 137;
            return 1;
        }
        if (cancel_read) {
            cancellable.cancel ();
            throw new IOError.CANCELLED ("Injected cancellation on the second read");
        }
        throw new IOError.FAILED ("Injected failure on the second read");
    }
}

private async void verify_failed_stream_ownership () throws Error {
    foreach (var cancel_read in new bool[] { false, true }) {
        var stream = new FailingInputStream (cancel_read);
        try {
            yield ImageSource.from_stream (stream, new Cancellable ());
            assert_not_reached ();
        } catch (Error error) {
            if (cancel_read) {
                assert (error is IOError.CANCELLED);
            } else {
                assert (error is IOError.FAILED);
                assert (error.message == "Injected failure on the second read");
            }
        }
        assert (!stream.is_closed ());
        yield stream.close_async ();
        var temporary = Dir.open (Environment.get_tmp_dir ());
        string? entry;
        while ((entry = temporary.read_name ()) != null) {
            assert (!entry.has_prefix ("majoris-image-source-"));
        }
    }
}

private async File verify_staged_document (DecoderRegistry registry, ImageSource fixture)
    throws Error {
    var bytes = yield fixture.file.load_bytes_async (null, null);
    ImageSource? staged = yield ImageSource.from_bytes (bytes);
    var file = staged.file;
    var info = yield file.query_info_async (FileAttribute.UNIX_MODE, 0);
    assert ((info.get_attribute_uint32 (FileAttribute.UNIX_MODE) & 0777) == 0600);
    var document = yield registry.open (staged);
    staged = null;
    assert (file.query_exists ());
    var first = yield document.render_region (0, 0, 1, 1, 1);
    var second = yield document.render_region (0, 0, 1, 1, 1);
    assert (first.bytes.compare (second.bytes) == 0);
    assert ((yield document.open_page (1)).page == 1);
    assert (document == (yield document.open_page (document.page)));
    var canceled = new Cancellable ();
    canceled.cancel ();
    try {
        yield document.open_page (document.page, canceled);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // Reusing a verified page must still honor cancellation.
    }
    info = yield file.query_info_async ("standard::size,time::modified", 0);
    file.set_attribute_uint64 (FileAttribute.TIME_MODIFIED,
        info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED) - 10, FileQueryInfoFlags.NONE);
    assert ((yield file.query_info_async (FileAttribute.STANDARD_SIZE, 0)).get_size () ==
        info.get_size ());
    try {
        yield document.open_page (1);
        assert_not_reached ();
    } catch (ImageError.SOURCE_CHANGED error) {
        // Each page request must validate the retained source again.
    }
    try {
        yield document.open_page (document.page);
        assert_not_reached ();
    } catch (ImageError.SOURCE_CHANGED error) {
        // The already-selected page must not bypass source freshness either.
    }
    try {
        yield document.render_region (0, 0, 1, 1, 1);
        assert_not_reached ();
    } catch (ImageError.SOURCE_CHANGED error) {
        // Previously rendered tiles do not authorize another read.
    }
    return file;
}

private async void verify_source_replacement (DecoderRegistry registry, ImageSource first,
    ImageSource second) throws Error {
    var directory = DirUtils.make_tmp ("majoris-source-test-XXXXXX");
    var path = File.new_for_path (Path.build_filename (directory, "image"));
    var source = new ImageSource (path);
    try {
        yield first.file.copy_async (path, FileCopyFlags.NONE);
        assert ((yield registry.inspect (source)).depth == 16);
        path.delete ();
        try {
            yield registry.open (source);
            assert_not_reached ();
        } catch (IOError.NOT_FOUND error) {
            // Inspection does not authorize a later open.
        }
        yield second.file.copy_async (path, FileCopyFlags.NONE);
        assert ((yield registry.open (source)).bit_depth == 8);
        path.delete ();
        assert (DirUtils.create (path.get_path (), 0700) == 0);
        try {
            yield registry.open (source);
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            // Directory replacements still require regular-file validation.
        }
    } finally {
        FileUtils.remove (path.get_path ());
        DirUtils.remove (directory);
    }
}

/** Checks original-resolution selected pages, complete collections and protected publication. */
private async void verify_selected_page_export (DecoderRegistry registry, string directory)
    throws Error {
    var fixture = File.new_for_path (Path.build_filename (directory, "multipage.tiff"));
    var source = yield ImageSource.from_bytes (yield fixture.load_bytes_async (null, null));
    var options = new DecodeOptions ();
    options.preview_size = 8;
    var first = yield registry.open (source, options);
    assert (first.page_count == 2 && !first.animated);
    // A caller may reuse its preferences without modifying an open document.
    options.page = 1;
    options.preview_size = 4096;
    var selected = yield first.open_page (1);
    assert (first.page == 0 && selected.page == 1 && selected.preview.width < selected.width);
    assert (selected.preview.width <= 8 && selected.preview.height <= 8);
    var page_parser = new Json.Parser ();
    page_parser.load_from_data (selected.metadata.json);
    assert (page_parser.get_root ().get_object ().get_object_member ("page-descriptive")
        .get_string_member ("creator") == "Creator 2");
    var destination = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "selected-page.tiff"));
    var settings = new ConversionOptions (ImageFormat.TIFF);
    settings.metadata_policy = MetadataPolicy.REMOVE;
    settings.sample_depth = SampleDepth.BIT_16;
    var converter = new ImageConverter ();
    try {
        yield converter.convert_document (selected, destination, settings);
        var result = yield registry.open (new ImageSource (destination));
        assert (!result.animated && result.page_count == 1);
        assert (result.width == selected.width && result.height == selected.height);
        var expected = yield selected.render_region (0, 0, 1, 1, 1);
        assert (Math.fabs (sample (result.preview, 0, 0, 0) - sample (expected, 0, 0, 0)) < 0.001);
        var outputs = yield new FormatRegistry ().installed_outputs ();
        foreach (var output in outputs) {
            if (output.format != ImageFormat.TIFF) {
                continue;
            }
            foreach (var method in output.supported_compression_methods (false)) {
                settings.compression_method = method;
                yield converter.convert_document (selected, destination, settings);
                var still = yield registry.open (new ImageSource (destination));
                assert (still.page_count == 1 && sample (still.preview, 0, 0, 0) > 0.99);
                yield converter.convert_document (first, destination, settings, ConversionScope.COMPLETE);
                var pages = yield registry.open (new ImageSource (destination));
                assert (!pages.animated && pages.page_count == 2);
                var page = yield pages.open_page (1);
                assert (page.width == selected.width && page.height == selected.height);
                assert (sample (page.preview, 0, 0, 0) > 0.99);
            }
        }
        settings.compression_method = CompressionMethod.DEFLATE;
        settings.metadata_policy = MetadataPolicy.PRESERVE;
        yield converter.convert_document (selected, destination, settings, ConversionScope.COMPLETE);
        var retained = yield registry.open (new ImageSource (destination));
        for (var index = 0; index < 2; index++) {
            var page = yield retained.open_page (index);
            page_parser.load_from_data (page.metadata.json);
            var fields = page_parser.get_root ().get_object ().get_object_member ("page-descriptive");
            assert (fields.get_string_member ("creator") == "Creator %d".printf (index + 1));
            assert (fields.get_string_member ("description") == "Description %d".printf (index + 1));
        }
        settings.metadata_policy = MetadataPolicy.REMOVE;
        yield converter.convert_document (first, destination, settings, ConversionScope.COMPLETE);
        var private_page = yield registry.open (new ImageSource (destination));
        page_parser.load_from_data (private_page.metadata.json);
        var private_fields = page_parser.get_root ().get_object ();
        assert (!private_fields.has_member ("page-descriptive") ||
            !private_fields.get_object_member ("page-descriptive").has_member ("creator"));
        settings.dynamic_range = DynamicRangePolicy.HDR;
        yield converter.convert_document (first, destination, settings, ConversionScope.COMPLETE);
        var hdr_collection = yield registry.open (new ImageSource (destination));
        assert (hdr_collection.hdr && !hdr_collection.animated && hdr_collection.page_count == 2);
        var hdr_page = yield hdr_collection.open_page (1);
        assert (hdr_page.hdr && hdr_page.source_bit_depth == 16);
        assert (Math.fabs (sample (hdr_page.preview, 0, 0, 0) - sample (expected, 0, 0, 0)) < 0.01);
        settings.dynamic_range = DynamicRangePolicy.SDR;
        yield converter.convert_document (first, destination, settings, ConversionScope.COMPLETE);

        var collection_source = yield registry.open (new ImageSource (File.new_for_path (
            Path.build_filename (directory, "collection-pages.tiff"))));
        var collection_page = yield collection_source.open_page (1);
        foreach (var format in new string[] { "dds", "ktx", "ktx2" }) {
            var target = File.new_for_path (destination.get_path () + "." + format);
            var parity = ConversionOptions.for_destination (target);
            parity.metadata_policy = MetadataPolicy.REMOVE;
            parity.dynamic_range = DynamicRangePolicy.SDR;
            parity.sample_depth = SampleDepth.BIT_8;
            try {
                yield converter.convert_document (collection_page, target, parity);
                var restored = yield registry.open (new ImageSource (target));
                assert (!restored.hdr && restored.width == 64 && restored.height == 64);
                assert (sample (restored.preview, 0, 0, 0) > 0.85);
                var original = yield target.load_bytes_async (null, null);
                try {
                    yield converter.convert_document (collection_source, target, parity,
                        ConversionScope.COMPLETE);
                    assert_not_reached ();
                } catch (ImageError.EXPORT error) {
                    // Only selected-image texture output is supported.
                }
                assert ((yield target.load_bytes_async (null, null)).compare (original) == 0);
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        foreach (var format in new string[] { "heif", "avif" }) {
            var target = File.new_for_path (destination.get_path () + "." + format);
            var collection_options = ConversionOptions.for_destination (target);
            var hdr = format == "avif";
            collection_options.dynamic_range = hdr ? DynamicRangePolicy.HDR : DynamicRangePolicy.SDR;
            collection_options.sample_depth = hdr ? SampleDepth.BIT_10 : SampleDepth.BIT_8;
            collection_options.quality = 100;
            collection_options.metadata_policy = MetadataPolicy.PRESERVE;
            var still_target = File.new_for_path (target.get_path () + ".png");
            try {
                yield converter.convert_document (collection_source, target, collection_options,
                    ConversionScope.COMPLETE);
                var collection = yield registry.open (new ImageSource (target));
                assert (!collection.animated && collection.page_count == 2 && collection.hdr == hdr);
                for (var index = 0; index < 2; index++) {
                    var page = yield collection.open_page (index);
                    assert (page.width == 64 && page.height == 64 && !page.animated);
                    assert (index == 0 ? sample (page.preview, 0, 0, 0) < 0.1 :
                        sample (page.preview, 0, 0, 0) > 0.85);
                    yield converter.convert_document (page, still_target, new ConversionOptions (ImageFormat.PNG));
                    var tagged = yield registry.open (new ImageSource (still_target));
                    page_parser.load_from_data (tagged.metadata.json);
                    assert (page_parser.get_root ().get_object ().get_string_member ("creator") ==
                        "Creator %d".printf (index + 1));
                    assert (tagged.hdr == hdr);
                }
            } finally {
                FileUtils.unlink (target.get_path ());
                FileUtils.unlink (still_target.get_path ());
            }
        }
        var saved = yield destination.load_bytes_async (null, null);
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield converter.convert_document (selected, destination, settings, ConversionScope.SELECTED, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            // Cancellation must not publish another output.
        }
        var info = yield source.file.query_info_async (FileAttribute.TIME_MODIFIED, 0);
        source.file.set_attribute_uint64 (FileAttribute.TIME_MODIFIED,
            info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED) - 10, FileQueryInfoFlags.NONE);
        try {
            yield converter.convert_document (selected, destination, settings);
            assert_not_reached ();
        } catch (ImageError.SOURCE_CHANGED error) {
            // A stale selection cannot authorize reading changed source pixels.
        }
        assert (saved.compare (yield destination.load_bytes_async (null, null)) == 0);
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

/** Preserves each TIFF page's independent source ICC through typed complete conversion. */
private async void verify_independent_page_profiles (string directory) throws Error {
    var decoder = new DecoderRegistry ();
    var source = new ImageSource (File.new_for_path (Path.build_filename (directory,
        "mixed-profile-pages.tiff")));
    var document = yield decoder.open (source);
    assert (!document.hdr && document.page_count == 2);
    var target = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "mixed-profile-export.tiff"));
    var options = new ConversionOptions (ImageFormat.TIFF);
    options.metadata_policy = MetadataPolicy.REMOVE;
    options.sample_depth = SampleDepth.BIT_16;
    var converter = new ImageConverter ();
    try {
        yield converter.convert_document (document, target, options, ConversionScope.COMPLETE);
        var result = yield decoder.open (new ImageSource (target));
        assert (!result.hdr && result.page_count == 2);
        string? first_digest = null;
        for (var index = 0; index < 2; index++) {
            var expected = yield document.open_page (index);
            var actual = yield result.open_page (index);
            var parser = new Json.Parser ();
            parser.load_from_data (expected.metadata.json);
            string digest = parser.get_root ().get_object ().get_object_member ("colour")
                .get_string_member ("source-icc-sha256");
            parser.load_from_data (actual.metadata.json);
            assert (parser.get_root ().get_object ().get_object_member ("colour")
                .get_string_member ("source-icc-sha256") == digest);
            if (index == 0) {
                first_digest = digest;
            } else {
                assert (digest != first_digest);
            }
            for (var channel = 0; channel < 4; channel++) {
                assert (Math.fabs (sample (expected.preview, 0, 0, channel) -
                    sample (actual.preview, 0, 0, channel)) < 0.001);
            }
            // The editable round trip must retain the selected page's own ICC, not page zero.
            var editable = yield MutablePixelBuffer.from_document (expected, PixelFormat.RGBA32F);
            var edited_path = File.new_for_path (target.get_path () + ".editable.png");
            try {
                var editable_options = new ConversionOptions (ImageFormat.PNG);
                editable_options.sample_depth = SampleDepth.BIT_16;
                editable_options.metadata_policy = MetadataPolicy.REMOVE;
                yield converter.convert_mutable (editable, edited_path, editable_options);
                var edited = yield decoder.open (new ImageSource (edited_path));
                parser.load_from_data (edited.metadata.json);
                assert (parser.get_root ().get_object ().get_object_member ("colour")
                    .get_string_member ("source-icc-sha256") == digest);
                for (var channel = 0; channel < 4; channel++) {
                    assert (Math.fabs (sample (expected.preview, 0, 0, channel) -
                        sample (edited.preview, 0, 0, channel)) < 0.001);
                }
                if (index == 1) {
                    editable_options.color_space = ConversionColorSpace.SRGB;
                    yield converter.convert_mutable (editable, edited_path, editable_options);
                    var converted = yield decoder.open (new ImageSource (edited_path));
                    parser.load_from_data (converted.metadata.json);
                    var color = parser.get_root ().get_object ().get_object_member ("colour");
                    assert (color.get_string_member_with_default ("source-icc-sha256", "") != digest);
                }
            } finally {
                FileUtils.unlink (edited_path.get_path ());
            }
        }
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

async void verify_headless_core_api (string directory, string large_path) throws Error {
    yield verify_failed_stream_ownership ();
    yield verify_selected_page_export (new DecoderRegistry (), directory);
    yield verify_independent_page_profiles (directory);
    var source = new ImageSource (File.new_for_path (Path.build_filename (directory, "rgb16.png")));
    var registry = new DecoderRegistry ();
    var document = yield registry.open (source);
    assert (document.width == 24 && document.height == 16);
    assert (document.bit_depth == 16);
    assert ((document.capabilities & ImageCapabilities.HIGH_DEPTH) != 0);
    assert (document.preview.bytes.get_size () == (size_t) document.preview.stride * document.preview.height);
    var rgb8 = yield registry.open (new ImageSource (File.new_for_path (Path.build_filename (directory, "rgb8.png"))));
    assert (rgb8.bit_depth == 8);
    yield verify_direct_rendering (registry, source, document.preview);
    yield verify_source_replacement (registry, source, rgb8.source);
    var pixels = yield document.render_region (0, 0, 1, 1, 1);
    assert (pixels.width == 1 && pixels.height == 1 && pixels.bytes.get_size () == 16);
    var output = yield new ThumbnailGenerator ().generate (source, 64);
    unowned uint8[] png = output.get_data ();
    assert (png[0] == 137 && png[1] == 'P' && png[2] == 'N' && png[3] == 'G');

    var vector = new ImageSource (File.new_for_path (Path.build_filename (directory, "vector.svg")));
    var svg = yield registry.open (vector);
    assert (svg.vector && svg.supports_regions);
    var compressed_vector = new ImageSource (File.new_for_path (
        Path.build_filename (directory, "vector.svgz")));
    var svgz = yield registry.open (compressed_vector);
    assert (svgz.vector && svgz.supports_regions && svgz.mime_type == "image/svg+xml-compressed");
    assert (svgz.width == svg.width && svgz.height == svg.height);
    assert (svgz.preview.bytes.compare (svg.preview.bytes) == 0);
    var compressed_region = yield svgz.render_region (10, 10, 16, 16, 1);
    var original_region = yield svg.render_region (10, 10, 16, 16, 1);
    assert (compressed_region.bytes.compare (original_region.bytes) == 0);
    var vector_converter = new ImageConverter ();
    var vector_options = new ConversionOptions (ImageFormat.PNG);
    var vector_directory = File.new_for_path (DirUtils.make_tmp ("majoris-vector-XXXXXX"));
    var raster_target = vector_directory.get_child ("vector.png");
    try {
        foreach (var vector_source in new ImageSource[] { vector, compressed_vector }) {
            yield vector_converter.convert (vector_source, raster_target, vector_options);
            var raster = yield registry.open (new ImageSource (raster_target));
            assert (!raster.vector && !raster.hdr && raster.width == svg.width &&
                raster.height == svg.height);
            var pixel = raster.preview.get_pixel (10, 10);
            var expected = svg.preview.get_pixel (10, 10);
            assert (Math.fabs (pixel.green - expected.green) < 0.01);
            assert (Math.fabs (pixel.blue - expected.blue) < 0.01);
            assert (Math.fabs (pixel.alpha - expected.alpha) < 0.01);
        }
    } finally {
        FileUtils.unlink (raster_target.get_path ());
        DirUtils.remove (vector_directory.get_path ());
    }

    var multipart = new ImageSource (File.new_for_path (Path.build_filename (directory, "multipart.exr")));
    var exr = yield registry.open (multipart);
    assert (exr.hdr && exr.bit_depth == 32 && exr.page_count >= 2);
    yield verify_jxl_export (registry, multipart, exr.preview);
    var released = yield verify_staged_document (registry, multipart);
    // The completed coroutine releases its local document after resuming its caller.
    Idle.add (() => {
        verify_headless_core_api.callback ();
        return Source.REMOVE;
    });
    yield;
    assert (!released.query_exists ());
    var exr_stream = yield multipart.file.read_async ();
    var staged = yield ImageSource.from_stream (exr_stream);
    assert (!exr_stream.is_closed ());
    yield exr_stream.close_async ();
    var retained = yield registry.open (staged);
    assert (staged.file.delete ());
    var retained_sdr = yield retained.render_preview (true);
    var retained_hdr = yield retained.render_preview ();
    assert (retained_hdr.bytes.compare (exr.preview.bytes) == 0);
    assert (luminance (retained_sdr, 16, 8) < 1.0);
    assert (Math.fabs (sample (retained_sdr, 16, 8, 3) - 0.75) < 0.0001);
    var part = yield exr.open_page (1);
    assert (part.page == 1 && part.hdr && part.supports_regions);

    var options = new DecodeOptions ();
    options.sdr_presentation = true;
    var sdr = yield registry.open (multipart, options);
    assert (sdr.tone_mapped);
    double original_y = luminance (exr.preview, 16, 8);
    double mapped_y = luminance (sdr.preview, 16, 8);
    assert (Math.fabs (luminance (retained_sdr, 16, 8) - mapped_y) < 0.0001);
    assert (Math.fabs (mapped_y - 1.6 * original_y / (1 + 1.6 * original_y)) < 0.0001);
    assert (Math.fabs (sample (sdr.preview, 16, 8, 3) - 0.75) < 0.0001);
    var sdr_tile = yield sdr.render_region (16, 8, 1, 1, 1, true);
    assert (Math.fabs (luminance (sdr_tile, 0, 0) - mapped_y) < 0.0001);
    yield verify_export_range (registry, multipart, sdr.preview);

    int64 began = get_monotonic_time ();
    var large_source = new ImageSource (File.new_for_path (large_path));
    var large = yield registry.open (large_source);
    assert (large.width == 20000 && large.height == 10000 && large.supports_regions);
    assert (large.preview.bytes.get_size () < 21 * 1024 * 1024);
    var tile = yield large.render_region (19900, 9900, 100, 100, 100);
    assert (tile.width == 100 && tile.height == 100);
    stdout.printf ("200 MP TIFF preview and region %.3f s\n", (get_monotonic_time () - began) / 1000000.0);

    var cancel = new Cancellable ();
    cancel.cancel ();
    try {
        yield registry.open (source, null, cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED e) {
        // Cancellation is the expected result for this request.
    }
    var corrupt = new ImageSource (File.new_for_path (Path.build_filename (directory, "corrupt.bin")));
    try {
        yield registry.open (corrupt);
        assert_not_reached ();
    } catch (ImageError.UNSUPPORTED e) {
        // The fixture or requested operation may be unsupported.
    }

    var temp = DirUtils.make_tmp ("majoris-export-test-XXXXXX");
    var target = File.new_for_path (Path.build_filename (temp, "export.png"));
    try {
        var encoder = new ImageConverter ();
        var original = yield source.file.load_bytes_async (null, null);
        try {
            yield encoder.convert (source, source.file, new ConversionOptions (ImageFormat.PNG));
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert (error.message.contains ("separate destination"));
        }
        yield verify_export_alias (encoder, source, temp);
        var transform = new ImageCrop (document, PixelRegion (0, 0, document.width, document.height),
            CropRotation.CLOCKWISE_90);
        yield new ImageConverter ().convert_crop (transform, target, new ConversionOptions (ImageFormat.PNG));
        var exported = yield registry.open (new ImageSource (target));
        assert (exported.mime_type == "image/png");
        assert (exported.width == 16 && exported.height == 24 && exported.bit_depth == 16);

        var tiff = new ConversionOptions (ImageFormat.TIFF);
        tiff.metadata_policy = MetadataPolicy.REMOVE;
        yield new ImageConverter ().convert_crop (transform, target, tiff);
        var replacement = yield registry.open (new ImageSource (target));
        assert (replacement.mime_type == "image/tiff");
        assert (replacement.width == exported.width && replacement.height == exported.height);
        assert (replacement.bit_depth == exported.bit_depth);
        for (int channel = 0; channel < 3; channel++) {
            float expected = sample (document.preview, 7, document.height - 1 - 5, channel);
            assert (Math.fabs (sample (exported.preview, 5, 7, channel) - expected) < 0.001);
            assert (Math.fabs (sample (replacement.preview, 5, 7, channel) - expected) < 0.001);
        }
        assert (original.compare (yield source.file.load_bytes_async (null, null)) == 0);
        yield verify_export_source_change (encoder, original, target);
    } finally {
        FileUtils.unlink (target.get_path ());
        DirUtils.remove (temp);
    }
}

private string install_export_test_launcher () throws Error {
    string? bwrap = Environment.find_program_in_path ("bwrap");
    if (bwrap == null) {
        throw new IOError.NOT_FOUND ("Bubblewrap is required for the export integration test");
    }
    var temporary = Environment.get_tmp_dir ();
    var directory = DirUtils.make_tmp ("export-test-launcher-XXXXXX");
    var launcher = Path.build_filename (directory, "bwrap");
    var source = Shell.quote (Path.build_filename (temporary, "mutable-export-source.png"));
    var executable = Shell.quote (bwrap);
    var render_action = Shell.quote (Path.build_filename (temporary, "render-action"));
    // The real sandbox and worker finish encoding before the launcher changes the source.
    FileUtils.set_contents (launcher, "#!/bin/sh\n" +
        "if [ -f " + render_action + " ]; then\n" +
        "    job=''\n    for argument in \"$@\"; do\n" +
        "        case \"$argument\" in \"$TMPDIR\"/majoris-image-*) job=\"$argument\";; esac\n" +
        "    done\n    " + executable + " \"$@\" || exit $?\n" +
        "    . " + render_action + "\n    exit $?\nfi\n" +
        "export_job=false\nfor argument in \"$@\"; do\n" +
        "    [ \"$argument\" = export ] && export_job=true\ndone\n" +
        "if $export_job && [ -f " + source + " ]; then\n" +
        "    " + executable + " \"$@\" || exit $?\n" +
        "    printf x >> " + source + "\n" +
        "else\n    exec " + executable + " \"$@\"\nfi\n");
    if (FileUtils.chmod (launcher, 0700) != 0) {
        throw new IOError.FAILED ("Cannot make the export test launcher executable");
    }
    Environment.set_variable ("PATH", directory + ":" + Environment.get_variable ("PATH"), true);
    return launcher;
}

private void assert_render_cleanup () throws Error {
    var jobs = Dir.open (Environment.get_tmp_dir ());
    string? entry;
    while ((entry = jobs.read_name ()) != null) {
        assert (!entry.has_prefix ("majoris-image-") ||
            entry.has_prefix ("majoris-image-source-"));
    }
}

private async void verify_direct_rendering (DecoderRegistry registry, ImageSource fixture,
                                            PixelBuffer reference) throws Error {
    var file = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "mutable-render-source.png"));
    var action = Path.build_filename (Environment.get_tmp_dir (), "render-action");
    var launches = Path.build_filename (Environment.get_tmp_dir (), "render-launches");
    var ready = Path.build_filename (Environment.get_tmp_dir (), "render-ready");
    var gate = Path.build_filename (Environment.get_tmp_dir (), "render-gate");
    var original = yield fixture.file.load_bytes_async (null, null);
    var source = new ImageSource (file);
    var quoted = Shell.quote (file.get_path ());
    var count = "printf x >> " + Shell.quote (launches) + "\n";
    try {
        yield file.replace_contents_bytes_async (original, null, false, FileCreateFlags.NONE,
            null, null);
        var document = yield registry.open (source);
        var transform = new ImageCrop (document, PixelRegion (0, 0, document.width, document.height),
            CropRotation.CLOCKWISE_90);
        var pixels = yield transform.render_preview (64);
        assert (pixels.width == reference.height && pixels.height == reference.width);
        assert (pixels.stride == pixels.width * 16);
        assert (pixels.bytes.get_size () == (size_t) pixels.stride * pixels.height);
        for (int channel = 0; channel < 4; channel++) {
            assert (Math.fabs (sample (pixels, 5, 7, channel) -
                sample (reference, 7, reference.height - 1 - 5, channel)) < 0.001);
        }
        assert (original.compare (yield file.load_bytes_async (null, null)) == 0);
        assert_render_cleanup ();

        // The launcher mutates only after the real decoder exits, before Core consumes output.
        string[] mutations = {
            "touch -m -d @1 " + quoted,
            "printf x | dd of=" + quoted + " bs=1 seek=20 conv=notrunc status=none\n" +
                "touch -m -d @1 " + quoted,
            "printf x >> " + quoted,
            "cp " + quoted + " " + quoted + ".replacement\nmv " + quoted +
                ".replacement " + quoted,
            "rm " + quoted
        };
        foreach (var mutation in mutations) {
            yield file.replace_contents_bytes_async (original, null, false,
                FileCreateFlags.NONE, null, null);
            document = yield registry.open (source);
            transform = new ImageCrop (document, PixelRegion (0, 0, document.width, document.height),
                CropRotation.CLOCKWISE_90);
            FileUtils.set_contents (action, count + mutation + "\n");
            try {
                yield transform.render_preview (64);
                assert_not_reached ();
            } catch (ImageError.SOURCE_CHANGED error) {
                // Source changes invalidate an opened selection.
            } catch (IOError.NOT_FOUND error) {
                assert (!source.file.query_exists ());
            }
            string attempts;
            FileUtils.get_contents (launches, out attempts);
            assert (attempts == "x");
            FileUtils.unlink (launches);
            FileUtils.unlink (action);
            assert_render_cleanup ();
        }

        yield file.replace_contents_bytes_async (original, null, false, FileCreateFlags.NONE,
            null, null);
        document = yield registry.open (source);
        transform = new ImageCrop (document, PixelRegion (0, 0, document.width, document.height),
            CropRotation.CLOCKWISE_90);
        FileUtils.set_contents (action, count + "printf '{' > \"$job/output\"\n");
        try {
            yield transform.render_preview (64);
            assert_not_reached ();
        } catch (ImageError.INVALID_RESPONSE error) {
            // A malformed manifest must retain its classification and bypass fallback.
        }
        string attempts;
        FileUtils.get_contents (launches, out attempts);
        assert (attempts == "x");
        FileUtils.unlink (action);
        FileUtils.unlink (launches);
        assert_render_cleanup ();

        var cancel = new Cancellable ();
        cancel.cancel ();
        try {
            yield transform.render_preview (64, cancel);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            // A canceled request must not launch a worker or fall back.
        }
        assert_render_cleanup ();

        cancel = new Cancellable ();
        var monitor = File.new_for_path (ready).monitor_file (FileMonitorFlags.NONE);
        ulong handler = monitor.changed.connect (() => {
            if (FileUtils.test (ready, FileTest.EXISTS)) {
                cancel.cancel ();
            }
        });
        FileUtils.set_contents (action, count + "mkfifo " + Shell.quote (gate) +
            "\nprintf ready > " + Shell.quote (ready) + "\nread value < " + Shell.quote (gate) + "\n");
        uint previous_timeout = registry.timeout_seconds;
        registry.timeout_seconds = 5;
        try {
            yield transform.render_preview (64, cancel);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            assert (FileUtils.test (ready, FileTest.EXISTS));
        } finally {
            registry.timeout_seconds = previous_timeout;
            monitor.disconnect (handler);
            monitor.cancel ();
        }
        FileUtils.get_contents (launches, out attempts);
        assert (attempts == "x");
        FileUtils.unlink (action);
        assert_render_cleanup ();

        var corrupt = new ImageSource (fixture.file.get_parent ().get_child ("corrupt.bin"));
        try {
            yield registry.open (corrupt);
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED error) {
            // Keep the established corrupt-fixture classification.
        }
        pixels = yield transform.render_preview (64);
        assert (pixels.width == reference.height && pixels.height == reference.width);
        assert (original.compare (yield file.load_bytes_async (null, null)) == 0);
        assert_render_cleanup ();
    } finally {
        foreach (var path in new string[] { file.get_path (), action, launches, ready, gate }) {
            FileUtils.unlink (path);
        }
    }
}

private async void verify_export_source_change (ImageConverter encoder, Bytes original,
                                                 File existing) throws Error {
    var temporary = Environment.get_tmp_dir ();
    var file = File.new_for_path (Path.build_filename (temporary, "mutable-export-source.png"));
    var missing = existing.get_parent ().get_child ("incomplete.png");
    var previous = yield existing.load_bytes_async (null, null);
    var identity = existing.query_info (FileAttribute.UNIX_INODE, 0);
    try {
        var remote = File.new_for_uri ("resource:///imagekit/export-source-change");
        assert (!remote.is_native ());
        foreach (var destination in new File[] { existing, missing, remote }) {
            yield file.replace_contents_bytes_async (original, null, false, FileCreateFlags.NONE,
                null, null);
            try {
                yield encoder.convert (new ImageSource (file), destination, new ConversionOptions (ImageFormat.PNG));
                assert_not_reached ();
            } catch (IOError.BUSY error) {
                assert (error.message == "Image source changed during export");
            }
            var modified = yield file.load_bytes_async (null, null);
            assert (modified.get_size () == original.get_size () + 1);
        }
        assert (!missing.query_exists ());
        assert (previous.compare (yield existing.load_bytes_async (null, null)) == 0);
        assert (existing.query_info (FileAttribute.UNIX_INODE, 0).get_attribute_uint64 (
            FileAttribute.UNIX_INODE) == identity.get_attribute_uint64 (FileAttribute.UNIX_INODE));
        var jobs = Dir.open (temporary);
        string? entry;
        while ((entry = jobs.read_name ()) != null) {
            assert (!entry.has_prefix ("majoris-image-") ||
                entry.has_prefix ("majoris-image-source-"));
        }
        var destinations = Dir.open (existing.get_parent ().get_path ());
        while ((entry = destinations.read_name ()) != null) {
            assert (!entry.has_prefix (".majoris-export-"));
        }
    } finally {
        FileUtils.unlink (file.get_path ());
        FileUtils.unlink (missing.get_path ());
    }
}

private async void verify_export_alias (ImageConverter encoder, ImageSource source,
                                        string directory) throws Error {
    var alias_path = Path.build_filename (directory, "source-link");
    assert (FileUtils.symlink (source.file.get_path (), alias_path) == 0);
    var alias = File.new_for_path (alias_path);
    var attributes = "unix::device,unix::inode";
    var original = yield source.file.query_info_async (attributes, FileQueryInfoFlags.NONE);
    var before = yield source.file.load_bytes_async (null, null);
    try {
        try {
            yield encoder.convert (source, alias, new ConversionOptions (ImageFormat.PNG));
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert (error.message.contains ("separate destination"));
        }
        var current = yield alias.query_info_async (attributes, FileQueryInfoFlags.NONE);
        assert (original.get_attribute_uint32 ("unix::device") ==
            current.get_attribute_uint32 ("unix::device"));
        assert (original.get_attribute_uint64 ("unix::inode") ==
            current.get_attribute_uint64 ("unix::inode"));
        assert (FileUtils.read_link (alias_path) == source.file.get_path ());
        var after = yield source.file.load_bytes_async (null, null);
        assert (Checksum.compute_for_bytes (ChecksumType.SHA256, before) ==
            Checksum.compute_for_bytes (ChecksumType.SHA256, after));
    } finally {
        FileUtils.unlink (alias_path);
    }
}

private async void verify_jxl_export (DecoderRegistry registry, ImageSource source,
                                      PixelBuffer reference) throws Error {
    var directory = DirUtils.make_tmp ("majoris-jxl-export-XXXXXX");
    var path = Path.build_filename (directory, "export.jxl");
    var target = File.new_for_path (path);
    try {
        var options = new ConversionOptions (ImageFormat.JPEG_XL);
        options.sample_depth = SampleDepth.BIT_32;
        options.compression = CompressionPolicy.LOSSLESS;
        options.metadata_policy = MetadataPolicy.REMOVE;
        yield new ImageConverter ().convert (source, target, options);
        var decoded = yield registry.open (new ImageSource (target));
        assert (decoded.width == reference.width && decoded.height == reference.height);
        assert (decoded.has_alpha);
        for (int channel = 0; channel < 4; channel++) {
            float expected = sample (reference, 16, 8, channel);
            float actual = sample (decoded.preview, 16, 8, channel);
            if (!(Math.fabs (actual - expected) < 0.001)) {
                throw new IOError.INVALID_DATA (
                    "JPEG XL channel %d differs from source (%g vs %g)".printf (
                    channel, actual, expected));
            }
        }
    } finally {
        FileUtils.unlink (path);
        DirUtils.remove (directory);
    }
}

/** Checks HDR-to-SDR tone mapping, linear compositing and SDR-to-float conversion. */
private async void verify_export_range (DecoderRegistry registry, ImageSource source,
                                        PixelBuffer reference) throws Error {
    var directory = File.new_for_path (DirUtils.make_tmp ("imagekit-export-range-XXXXXX"));
    var png = directory.get_child ("tone-mapped.png");
    var opaque = directory.get_child ("opaque.png");
    var exr = directory.get_child ("linear.exr");
    var jpeg = directory.get_child ("rejected.jpg");
    var hdr_png = directory.get_child ("pq.png");
    var rgbe = directory.get_child ("linear.hdr");
    var pfm = directory.get_child ("linear.pfm");
    try {
        var encoder = new ImageConverter ();
        var settings = new ConversionOptions (ImageFormat.PNG);
        settings.dynamic_range = DynamicRangePolicy.SDR;
        settings.sample_depth = SampleDepth.BIT_16;
        settings.metadata_policy = MetadataPolicy.REMOVE;
        settings.color_space = ConversionColorSpace.SRGB;
        yield encoder.convert (source, png, settings);
        var decoded = yield registry.open (new ImageSource (png));
        assert (!decoded.hdr && decoded.bit_depth == 16 && decoded.has_alpha);
        for (int channel = 0; channel < 4; channel++) {
            assert (Math.fabs (sample (decoded.preview, 16, 8, channel) -
                sample (reference, 16, 8, channel)) < 0.005);
        }

        settings.dynamic_range = DynamicRangePolicy.AUTOMATIC;
        settings.color_space = ConversionColorSpace.SOURCE;
        yield encoder.convert (source, hdr_png, settings);
        var direct = yield registry.open (new ImageSource (hdr_png));
        var original_hdr = yield registry.open (source);
        assert (direct.hdr && direct.bit_depth == 16 && direct.has_alpha);
        for (int channel = 0; channel < 4; channel++) {
            assert (Math.fabs (sample (direct.preview, 16, 8, channel) -
                sample (original_hdr.preview, 16, 8, channel)) < 0.005);
        }
        // Exercise the new direct still paths through the public worker API.
        foreach (var format in new string[] { "jxl", "tiff" }) {
            var target = directory.get_child ("direct." + format);
            try {
                settings = ConversionOptions.for_destination (target);
                settings.dynamic_range = DynamicRangePolicy.HDR;
                settings.sample_depth = SampleDepth.BIT_16;
                settings.metadata_policy = MetadataPolicy.REMOVE;
                settings.compression = CompressionPolicy.LOSSLESS;
                yield encoder.convert (source, target, settings);
                var restored = yield registry.open (new ImageSource (target));
                assert (restored.hdr && restored.has_alpha && restored.bit_depth == 16);
                for (int channel = 0; channel < 4; channel++) {
                    assert (Math.fabs (sample (restored.preview, 16, 8, channel) -
                        sample (original_hdr.preview, 16, 8, channel)) < 0.005);
                }
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        // Verify public linear HDR texture export and source precision without SDR conversion.
        foreach (var format in new string[] { "dds", "ktx", "ktx2" }) {
            foreach (var depth in new int[] { 16, 32 }) {
                var target = directory.get_child ("linear-texture." + format);
                try {
                    settings = ConversionOptions.for_destination (target);
                    settings.sample_depth = (SampleDepth) depth;
                    settings.metadata_policy = MetadataPolicy.REMOVE;
                    yield encoder.convert (source, target, settings);
                    var restored = yield registry.open (new ImageSource (target));
                    assert (restored.hdr && restored.has_alpha && restored.bit_depth == depth);
                    for (int channel = 0; channel < 4; channel++) {
                        assert (Math.fabs (sample (restored.preview, 16, 8, channel) -
                            sample (original_hdr.preview, 16, 8, channel)) < 0.005);
                    }
                } finally {
                    FileUtils.unlink (target.get_path ());
                }
            }
        }
        // Exercise ordinary linear HDR TIFF storage through the public worker API.
        foreach (var layout in new string[] { "deflate", "lzw" }) {
            var target = directory.get_child (layout + ".tiff");
            try {
                settings = new ConversionOptions (ImageFormat.TIFF);
                settings.sample_depth = SampleDepth.BIT_32;
                settings.compression_method = layout == "deflate" ? CompressionMethod.DEFLATE : CompressionMethod.LZW;
                settings.metadata_policy = MetadataPolicy.REMOVE;
                yield encoder.convert (source, target, settings);
                var restored = yield registry.open (new ImageSource (target));
                assert (restored.hdr && restored.has_alpha && restored.bit_depth == 32);
                for (int channel = 0; channel < 4; channel++) {
                    assert (Math.fabs (sample (restored.preview, 16, 8, channel) -
                        sample (original_hdr.preview, 16, 8, channel)) < 0.005);
                }
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        // Use the independently encoded PQ source employed by the installed editable test.
        FileUtils.set_data (hdr_png.get_path (), Base64.decode (
            "iVBORw0KGgoAAAANSUhEUgAAAAgAAAAGEAIAAAAh95TvAAAABGNJQ1AJEAABTSMj/gAAABhtRENW" +
            "ikg5CCE0m6oZlgj8PRNAQgCYloAAAAAFmDGlxwAAAAhjTExJAHoSAAAehICsFd0tAAAAEElEQVR4" +
            "nGNYXk4aZBiJGgB0qqDhczPRgAAAAABJRU5ErkJggg=="));
        var tagged = yield registry.open (new ImageSource (hdr_png));
        var parser = new Json.Parser ();
        parser.load_from_data (tagged.metadata.json);
        var details = parser.get_root ().get_object ().get_object_member ("image-details");
        assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
        assert (details.get_double_member ("hdr-max-cll-nits") == 800);
        var automatic_png = directory.get_child ("automatic-hdr-metadata.png");
        try {
            var converter = new ImageConverter ();
            var ordinary = new ConversionOptions (ImageFormat.PNG);
            yield converter.convert_document (tagged, automatic_png, ordinary);
            var converted = yield registry.open (new ImageSource (automatic_png));
            parser.load_from_data (converted.metadata.json);
            var automatic_details = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (converted.hdr);
            assert (automatic_details.get_double_member ("hdr-mastering-max-nits") == 1000);
            assert (automatic_details.get_double_member ("hdr-max-cll-nits") > 0);
            assert (automatic_details.get_double_member ("hdr-max-fall-nits") > 0);
            assert (automatic_details.get_double_member ("hdr-max-fall-nits") <=
                automatic_details.get_double_member ("hdr-max-cll-nits"));
            var editable_source = directory.get_child ("editable-hdr-source.png");
            try {
                yield hdr_png.copy_async (editable_source, FileCopyFlags.OVERWRITE);
                var editable_document = yield registry.open (new ImageSource (editable_source));
                var editable = yield MutablePixelBuffer.from_document (editable_document,
                    PixelFormat.RGBA32F);
                assert (FileUtils.unlink (editable_source.get_path ()) == 0);
                editable.set_pixel (0, 0, PixelColor (1.5f, 0.5f, 0.25f));
                yield converter.convert_mutable (editable, automatic_png, ordinary);
                var edited = yield registry.open (new ImageSource (automatic_png));
                parser.load_from_data (edited.metadata.json);
                var edited_details = parser.get_root ().get_object ().get_object_member ("image-details");
                assert (edited.hdr && edited_details.get_double_member ("hdr-mastering-max-nits") == 1000);
                assert (edited_details.get_double_member ("hdr-max-cll-nits") > 0);
                ordinary.metadata_policy = MetadataPolicy.REMOVE;
                yield converter.convert_mutable (editable, automatic_png, ordinary);
                edited = yield registry.open (new ImageSource (automatic_png));
                parser.load_from_data (edited.metadata.json);
                edited_details = parser.get_root ().get_object ().get_object_member ("image-details");
                assert (edited.hdr && !edited_details.has_member ("hdr-mastering-max-nits") &&
                    !edited_details.has_member ("hdr-max-cll-nits"));
                ordinary.metadata_policy = MetadataPolicy.PRESERVE;
            } finally {
                FileUtils.unlink (editable_source.get_path ());
            }
            ordinary.metadata_policy = MetadataPolicy.REMOVE;
            yield converter.convert_document (tagged, automatic_png, ordinary);
            var stripped = yield registry.open (new ImageSource (automatic_png));
            parser.load_from_data (stripped.metadata.json);
            var stripped_details = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (stripped.hdr);
            assert (!stripped_details.has_member ("hdr-mastering-max-nits"));
            assert (!stripped_details.has_member ("hdr-max-cll-nits"));
        } finally {
            FileUtils.unlink (automatic_png.get_path ());
        }
        var tagged_tiff = directory.get_child ("tagged-hdr.tiff");
        var restored_png = directory.get_child ("restored-tiff-mastering.png");
        try {
            var tiff_options = new ConversionOptions (ImageFormat.TIFF);
            tiff_options.sample_depth = SampleDepth.BIT_16;
            tiff_options.dynamic_range = DynamicRangePolicy.HDR;
            yield encoder.convert_document (tagged, tagged_tiff, tiff_options);
            var tiff_document = yield registry.open (new ImageSource (tagged_tiff));
            assert (tiff_document.hdr && tiff_document.source_bit_depth == 16);
            parser.load_from_data (tiff_document.metadata.json);
            var tiff_details = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (tiff_details.get_double_member ("hdr-mastering-max-nits") == 1000);
            assert (Math.fabs (tiff_details.get_double_member ("hdr-max-cll-nits") - 406) < 5);
            yield encoder.convert_document (tiff_document, restored_png, new ConversionOptions (ImageFormat.PNG));
            var restored = yield registry.open (new ImageSource (restored_png));
            parser.load_from_data (restored.metadata.json);
            var retained_details = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (retained_details.get_double_member ("hdr-mastering-max-nits") == 1000);
            assert (retained_details.get_double_member ("hdr-max-cll-nits") > 0);
        } finally {
            FileUtils.unlink (tagged_tiff.get_path ());
            FileUtils.unlink (restored_png.get_path ());
        }
        var unchanged = yield registry.open (new ImageSource (png));
        assert (unchanged.preview.bytes.compare (decoded.preview.bytes) == 0);

        settings = new ConversionOptions (ImageFormat.JPEG);
        settings.dynamic_range = DynamicRangePolicy.SDR;
        try {
            yield encoder.convert (source, jpeg, settings);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (!jpeg.query_exists ());
        }

        settings = new ConversionOptions (ImageFormat.PNG);
        settings.dynamic_range = DynamicRangePolicy.SDR;
        settings.sample_depth = SampleDepth.BIT_16;
        settings.alpha_policy = AlphaPolicy.COMPOSITE;
        settings.color_space = ConversionColorSpace.SRGB;
        settings.background = CompositeColor (0.5, 1.0, 0.0);
        yield encoder.convert (source, opaque, settings);
        var flattened = yield registry.open (new ImageSource (opaque));
        assert (!flattened.has_alpha && !flattened.hdr);
        var background = new double[] { 0.2140411405, 1, 0 };
        var alpha = sample (reference, 16, 8, 3);
        for (int channel = 0; channel < 3; channel++) {
            var expected = sample (reference, 16, 8, channel) * alpha +
                background[channel] * (1 - alpha);
            assert (Math.fabs (sample (flattened.preview, 16, 8, channel) - expected) < 0.005);
        }
        settings = new ConversionOptions (ImageFormat.OPEN_EXR);
        settings.sample_depth = SampleDepth.BIT_32;
        settings.dynamic_range = DynamicRangePolicy.HDR;
        yield encoder.convert (new ImageSource (opaque), exr, settings);
        var linear = yield registry.open (new ImageSource (exr));
        assert (linear.bit_depth == 32 && linear.hdr);
        for (int channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample (linear.preview, 16, 8, channel) -
                sample (flattened.preview, 16, 8, channel)) < 0.001);
        }
        var white_parser = new Json.Parser ();
        white_parser.load_from_data (linear.metadata.json);
        assert (white_parser.get_root ().get_object ().get_object_member ("image-details")
            .get_double_member ("hdr-exr-white-luminance-nits") == 203);
        // PFM retains signed HDR samples. RGBE rejects negatives and keeps positive HDR.
        settings = new ConversionOptions (ImageFormat.RADIANCE_HDR);
        settings.alpha_policy = AlphaPolicy.DISCARD;
        var original = yield registry.open (source);
        try {
            yield encoder.convert (source, rgbe, settings);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (!rgbe.query_exists ());
        }
        float[] positive = { 2.0f, 1.0f, 0.5f, 1.0f };
        var positive_bytes = new uint8[original.width * original.height * 16];
        for (var offset = 0; offset < positive_bytes.length; offset += 16) {
            Memory.copy (&positive_bytes[offset], positive, 16);
        }
        var positive_pixels = new PixelBuffer (original.width, original.height,
            new Bytes (positive_bytes));
        foreach (var file in new File[] { rgbe, pfm }) {
            var radiance = file.equal (rgbe);
            settings = ConversionOptions.for_destination (file);
            settings.alpha_policy = AlphaPolicy.DISCARD;
            if (radiance) {
                yield new ImageConverter ().convert_pixels (positive_pixels,
                    ImageDynamicRange.HDR, file, new ConversionOptions (ImageFormat.RADIANCE_HDR));
            } else {
                yield encoder.convert (source, file, settings);
            }
            var decoded_hdr = yield registry.open (new ImageSource (file));
            assert (decoded_hdr.hdr && decoded_hdr.bit_depth == 32 && !decoded_hdr.has_alpha);
            assert (decoded_hdr.width == original.width && decoded_hdr.height == original.height);
            for (var channel = 0; channel < 3; channel++) {
                var expected = radiance ? positive[channel] : sample (original.preview, 16, 8, channel);
                var actual = sample (decoded_hdr.preview, 16, 8, channel);
                assert (Math.fabs (actual - expected) < double.max (0.02, expected * 0.02));
            }
        }
    } finally {
        foreach (var file in new File[] { png, opaque, exr, jpeg, hdr_png, rgbe, pfm }) {
            FileUtils.unlink (file.get_path ());
        }
        DirUtils.remove (directory.get_path ());
    }
}

private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] data = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &data[y * pixels.stride + 16 * x + 4 * channel], 4);
    return value;
}

private double luminance (PixelBuffer pixels, int x, int y) {
    return 0.2126 * sample (pixels, x, y, 0) + 0.7152 * sample (pixels, x, y, 1) +
           0.0722 * sample (pixels, x, y, 2);
}

int main (string[] args) {
    string launcher;
    try {
        launcher = install_export_test_launcher ();
    } catch (Error error) {
        stderr.printf ("%s\n", error.message);
        return 1;
    }
    var loop = new MainLoop ();
    int result = 0;
    verify_headless_core_api.begin (args[1], args[2], (obj, response) => {
        try {
            verify_headless_core_api.end (response);
        } catch (Error e) {
            stderr.printf ("%s\n", e.message);
            result = 1;
        }
        loop.quit ();
    });
    loop.run ();
    FileUtils.unlink (launcher);
    DirUtils.remove (Path.get_dirname (launcher));
    return result;
}
