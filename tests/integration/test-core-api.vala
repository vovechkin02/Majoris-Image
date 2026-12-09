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

/** Computes an independent ST 2084 reference for a quantized neutral SDR source sample. */
private double expected_item_light (double sample_code, int depth = 10) {
    var linear = Math.pow ((sample_code + 0.055) / 1.055, 2.4);
    var power = Math.pow (linear * 203.0 / 10000.0, 2610.0 / 16384.0);
    var code = Math.pow ((3424.0 / 4096.0 + 2413.0 / 128.0 * power) /
        (1.0 + 2392.0 / 128.0 * power), 2523.0 / 32.0);
    var maximum = (double) ((1 << depth) - 1);
    var quantized = Math.round (code * maximum) / maximum;
    var inverse = Math.pow (quantized, 32.0 / 2523.0);
    return Math.ceil (10000.0 * Math.pow (double.max (0.0, inverse - 3424.0 / 4096.0) /
        (2413.0 / 128.0 - 2392.0 / 128.0 * inverse), 16384.0 / 2610.0));
}

/** Checks a noninitial page export at source resolution and guards stale selections. */
private async void verify_selected_page_export (DecoderRegistry registry, string directory)
    throws Error {
    var fixture = File.new_for_path (Path.build_filename (directory, "multipage.tiff"));
    var bytes = yield fixture.load_bytes_async (null, null);
    var source = yield ImageSource.from_bytes (bytes);
    var options = new DecodeOptions ();
    options.preview_size = 8;
    var first = yield registry.open (source, options);
    assert (first.page_count == 2 && !first.animated);
    var selected = yield first.open_page (1);
    assert (selected.page == 1 && selected.preview.width < selected.width);
    var page_parser = new Json.Parser ();
    page_parser.load_from_data (selected.metadata.json);
    var selected_metadata = page_parser.get_root ().get_object ().get_object_member ("page-descriptive");
    assert (selected_metadata.get_string_member ("creator") == "Creator 2");
    var destination = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "selected-page.tiff"));
    var settings = new ExportOptions ();
    settings.format = "tiff";
    settings.metadata = "remove-all";
    var encoder = new EncoderRegistry ();
    try {
        yield encoder.encode_document (selected, destination, settings);
        var result = yield registry.open (new ImageSource (destination));
        assert (!result.animated && result.page_count == 1);
        assert (result.width == selected.width && result.height == selected.height);
        var expected = yield selected.render_region (0, 0, 1, 1, 1);
        assert (Math.fabs (sample (result.preview, 0, 0, 0) -
            sample (expected, 0, 0, 0)) < 0.001);
        assert (sample (result.preview, 0, 0, 0) > 0.99);
        yield encoder.encode_complete_document (selected, destination, settings);
        var combined = yield registry.open (new ImageSource (destination));
        assert (!combined.animated && combined.page_count == 2);
        var combined_page = yield combined.open_page (1);
        assert (combined_page.width == selected.width && combined_page.height == selected.height);
        assert (sample (combined_page.preview, 0, 0, 0) > 0.99);
        var catalog = new Json.Parser ();
        catalog.load_from_data (yield encoder.installed_encoders ());
        var capabilities = catalog.get_root ().get_object ();
        foreach (var compression in new string[] { "packbits", "zstd" }) {
            if (!capabilities.get_boolean_member ("tiff-" + compression)) {
                continue;
            }
            settings.compression = compression;
            yield encoder.encode_document (selected, destination, settings);
            var compressed_still = yield registry.open (new ImageSource (destination));
            assert (compressed_still.page_count == 1);
            assert (sample (compressed_still.preview, 0, 0, 0) > 0.99);
            yield encoder.encode_multipage (first, destination, 0, 2, settings);
            var compressed_pages = yield registry.open (new ImageSource (destination));
            assert (compressed_pages.page_count == 2);
            var compressed_page = yield compressed_pages.open_page (1);
            assert (sample (compressed_page.preview, 0, 0, 0) > 0.99);
        }
        foreach (var layout in new string[] { "planar", "tiled" }) {
            settings.compression = layout;
            yield encoder.encode_multipage (first, destination, 0, 2, settings);
            var layout_collection = yield registry.open (new ImageSource (destination));
            assert (layout_collection.page_count == 2);
            var layout_page = yield layout_collection.open_page (1);
            assert (layout_page.width == selected.width && layout_page.height == selected.height);
            assert (sample (layout_page.preview, 0, 0, 0) > 0.99);
        }
        settings.compression = "deflate";
        // The selected IFD, rather than the first page, supplies metadata.
        settings.retain_page_metadata = true;
        settings.metadata = "preserve";
        yield encoder.encode_multipage (first, destination, 0, 2, settings);
        var retained = yield registry.open (new ImageSource (destination));
        for (var index = 0; index < 2; index++) {
            var page = yield retained.open_page (index);
            page_parser.load_from_data (page.metadata.json);
            var fields = page_parser.get_root ().get_object ().get_object_member ("page-descriptive");
            assert (fields.get_string_member ("creator") == "Creator %d".printf (index + 1));
            assert (fields.get_string_member ("description") == "Description %d".printf (index + 1));
        }
        settings.metadata = "remove-identifying";
        yield encoder.encode_multipage (first, destination, 0, 2, settings);
        var private_page = yield registry.open (new ImageSource (destination));
        page_parser.load_from_data (private_page.metadata.json);
        assert (!page_parser.get_root ().get_object ().get_object_member ("page-descriptive")
            .has_member ("creator"));
        settings.metadata = "remove-all";
        settings.retain_page_metadata = false;
        foreach (var transfer in new string[] { "pq", "hlg" }) {
            var hdr_pages = new ExportOptions ();
            hdr_pages.format = "tiff";
            hdr_pages.dynamic_range = "hdr";
            hdr_pages.hdr_representation = transfer;
            hdr_pages.profile = "rec2020";
            hdr_pages.metadata = "remove-all";
            hdr_pages.bit_depth = 16;
            hdr_pages.hdr_gamut_policy = "compress";
            hdr_pages.peak_luminance_nits = 600;
            yield encoder.encode_multipage (first, destination, 0, 2, hdr_pages);
            var hdr_collection = yield registry.open (new ImageSource (destination));
            assert (hdr_collection.hdr && !hdr_collection.animated && hdr_collection.page_count == 2);
            var hdr_page = yield hdr_collection.open_page (1);
            assert (hdr_page.hdr && hdr_page.source_bit_depth == 16);
            assert (Math.fabs (sample (hdr_page.preview, 0, 0, 0) -
                sample (expected, 0, 0, 0)) < 0.01);
        }
        // A deterministic two-page fixture independently verifies measured TIFF metadata.
        var tiff_light_source = new ImageSource (File.new_for_path (
            Path.build_filename (directory, "hdr-light-pages.tiff")));
        var tiff_light_document = yield registry.open (tiff_light_source);
        var measured_tiff = File.new_for_path (Path.build_filename (directory,
            "measured-hdr-pages.tiff"));
        var retained_tiff = File.new_for_path (Path.build_filename (directory,
            "retained-hdr-pages.tiff"));
        try {
            var tiff_light_options = new ExportOptions ();
            tiff_light_options.format = "tiff";
            tiff_light_options.dynamic_range = "hdr";
            tiff_light_options.hdr_representation = "pq";
            tiff_light_options.profile = "rec2020";
            tiff_light_options.bit_depth = 16;
            tiff_light_options.metadata = "remove-all";
            tiff_light_options.compression = "tiled";
            tiff_light_options.mastering_display = "display-p3";
            tiff_light_options.mastering_min_nits = 0.0005;
            tiff_light_options.mastering_max_nits = 1000;
            tiff_light_options.max_cll_nits = -1;
            tiff_light_options.max_fall_nits = -1;
            yield encoder.encode_multipage (tiff_light_document, measured_tiff, 0, 2, tiff_light_options);
            var measured_tiff_collection = yield registry.open (new ImageSource (measured_tiff));
            assert (measured_tiff_collection.hdr && measured_tiff_collection.page_count == 2);
            double[] neutral = { 64.0 / 255.0, 192.0 / 255.0 };
            for (var index = 0; index < 2; index++) {
                var item = yield measured_tiff_collection.open_page (index);
                page_parser.load_from_data (item.metadata.json);
                var details = page_parser.get_root ().get_object ()
                    .get_object_member ("image-details");
                assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
                var expected_light = expected_item_light (neutral[index], 16);
                assert (Math.fabs (details.get_double_member ("hdr-max-cll-nits") -
                    expected_light) <= 1.0);
                assert (Math.fabs (details.get_double_member ("hdr-max-fall-nits") -
                    expected_light) <= 1.0);
            }
            tiff_light_options.mastering_display = "none";
            tiff_light_options.mastering_min_nits = 0;
            tiff_light_options.mastering_max_nits = 0;
            tiff_light_options.max_cll_nits = 0;
            tiff_light_options.max_fall_nits = 0;
            tiff_light_options.retain_hdr_mastering = true;
            yield encoder.encode_multipage (measured_tiff_collection, retained_tiff, 0, 2,
                tiff_light_options);
            var retained_tiff_collection = yield registry.open (new ImageSource (retained_tiff));
            for (var index = 0; index < 2; index++) {
                var item = yield retained_tiff_collection.open_page (index);
                page_parser.load_from_data (item.metadata.json);
                var details = page_parser.get_root ().get_object ()
                    .get_object_member ("image-details");
                assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
                assert (!details.has_member ("hdr-max-cll-nits"));
            }
        } finally {
            FileUtils.unlink (measured_tiff.get_path ());
            FileUtils.unlink (retained_tiff.get_path ());
        }
        // Restore the SDR destination used by the publication/cancellation assertions below.
        yield encoder.encode_multipage (first, destination, 0, 2, settings);
        // Advanced collections stage each normalized texture surface once.
        foreach (var format in new string[] { "dds", "ktx", "ktx2" }) {
            foreach (var depth in new int[] { 8, 16, 32 }) {
                var target = File.new_for_path (destination.get_path () + ".advanced-" +
                    depth.to_string () + "." + format);
                var texture = new ExportOptions ();
                texture.format = format;
                texture.metadata = "remove-all";
                texture.dynamic_range = depth == 8 ? "sdr" : "hdr";
                texture.hdr_representation = depth == 8 ? "legacy" : "linear";
                texture.profile = depth == 8 ? "srgb" : "linear-srgb";
                texture.bit_depth = depth;
                texture.compression = depth == 8 ? "bc7-mode6" : "none";
                texture.width = texture.height = 64;
                texture.maintain_aspect = false;
                texture.lossless = depth == 32;
                try {
                    yield encoder.encode_multipage (first, target, 0, 2, texture);
                    var restored = yield registry.open (new ImageSource (target));
                    assert (restored.page_count == 2 && !restored.animated);
                    assert (restored.hdr == (depth != 8));
                    var surface = yield restored.open_page (1);
                    assert (surface.width == 64 && surface.height == 64);
                    assert (surface.hdr == (depth != 8));
                } finally {
                    FileUtils.unlink (target.get_path ());
                }
            }
            var parity = new ExportOptions ();
            parity.format = format;
            parity.metadata = "remove-all";
            parity.dynamic_range = "sdr";
            parity.profile = "srgb";
            parity.bit_depth = 8;
            parity.width = parity.height = 64;
            parity.maintain_aspect = false;
            var target = File.new_for_path (destination.get_path () + ".bc7." + format);
            try {
                foreach (var selector in new string[] { "bc7-balanced", "bc7-linear",
                    "generate-mipmaps-bc7-linear" }) {
                    parity.compression = selector;
                    yield encoder.encode_document (selected, target, parity);
                    var restored = yield registry.open (new ImageSource (target));
                    assert (!restored.hdr && restored.width == 64 && restored.height == 64);
                    assert (sample (restored.preview, 0, 0, 0) > 0.85);
                    if (selector.has_prefix ("generate-mipmaps-")) {
                        assert (restored.page_count > 1);
                        var mip = yield restored.open_page (1);
                        assert (mip.width == 32 && mip.height == 32);
                    }
                }
                parity.compression = format == "ktx2" ? "bc7-linear-zstd" : "bc7-linear";
                yield encoder.encode_multipage (first, target, 0, 2, parity);
                var restored = yield registry.open (new ImageSource (target));
                assert (!restored.hdr && restored.page_count == 2 && !restored.animated);
                var surface = yield restored.open_page (1);
                assert (sample (surface.preview, 0, 0, 0) > 0.85);
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        // Each independent collection retains selection order without becoming an animation.
        foreach (var variant in new string[] { "dds", "dds-bc1", "dds-bc2", "dds-bc3",
            "ktx", "ktx-bc1", "ktx-bc2", "ktx-bc3", "ktx2", "ktx2-zlib", "ktx2-zstd", "ktx2-bc1", "ktx2-bc2", "ktx2-bc3",
            "heif", "avif", "exr" }) {
            var compressed_ktx = variant.has_prefix ("ktx2-");
            var compressed_dds = variant.has_prefix ("dds-bc");
            var block_ktx = variant.has_prefix ("ktx-bc");
            var compressed = compressed_ktx || compressed_dds || block_ktx;
            var format = compressed_ktx ? "ktx2" : compressed_dds ? "dds" :
                block_ktx ? "ktx" : variant;
            var target = File.new_for_path (destination.get_path () +
                (compressed ? "." + variant : "") + "." + format);
            var collection_options = new ExportOptions ();
            collection_options.format = format;
            collection_options.metadata = "remove-all";
            var hdr = format == "exr" || format == "avif";
            collection_options.dynamic_range = hdr ? "hdr" : "sdr";
            collection_options.bit_depth = format == "exr" ? 32 : format == "avif" ? 10 : 8;
            collection_options.hdr_representation = format == "avif" ? "pq" :
                format == "exr" ? "linear" : "legacy";
            collection_options.profile = format == "avif" ? "rec2020" :
                format == "exr" ? "linear-srgb" : "srgb";
            collection_options.width = collection_options.height = 64;
            collection_options.maintain_aspect = false;
            collection_options.quality = 100;
            if (compressed) {
                collection_options.compression = variant.substring (format.length + 1);
            }
            if (format == "exr") {
                collection_options.reference_white_nits = 400;
            }
            if (format == "avif") {
                collection_options.mastering_display = "display-p3";
                collection_options.mastering_min_nits = 0.005;
                collection_options.mastering_max_nits = 1000;
                collection_options.max_cll_nits = 800;
                collection_options.max_fall_nits = 200;
            }
            try {
                yield encoder.encode_multipage (first, target, 0, 2, collection_options);
                var collection = yield registry.open (new ImageSource (target));
                assert (!collection.animated && collection.page_count == 2 &&
                    collection.hdr == hdr);
                var page = yield collection.open_page (1);
                assert (page.width == 64 && page.height == 64 && !page.animated);
                assert (sample (page.preview, 0, 0, 0) > 0.85);
                assert (sample (collection.preview, 0, 0, 0) < 0.1);
                if (format in new string[] { "heif", "avif" }) {
                    var tagged_target = File.new_for_path (target.get_path () + ".tags." + format);
                    var still_target = File.new_for_path (target.get_path () + ".tags.png");
                    collection_options.metadata = "compatible";
                    try {
                        yield encoder.encode_multipage (first, tagged_target, 0, 2,
                            collection_options);
                        var tagged_collection = yield registry.open (new ImageSource (tagged_target));
                        assert (tagged_collection.page_count == 2 && !tagged_collection.animated);
                        for (var index = 0; index < 2; index++) {
                            var tagged_page = yield tagged_collection.open_page (index);
                            yield encoder.encode_document (tagged_page, still_target,
                                ExportOptions.for_conversion ("png"));
                            var tagged_still = yield registry.open (new ImageSource (still_target));
                            page_parser.load_from_data (tagged_still.metadata.json);
                            assert (page_parser.get_root ().get_object ().get_string_member (
                                "creator") == "Creator %d".printf (index + 1));
                            assert (tagged_still.hdr == hdr);
                        }
                    } finally {
                        FileUtils.unlink (tagged_target.get_path ());
                        FileUtils.unlink (still_target.get_path ());
                        collection_options.metadata = "remove-all";
                    }
                }
                if (format == "exr") {
                    foreach (var item in new ImageDocument[] { collection, page }) {
                        page_parser.load_from_data (item.metadata.json);
                        var details = page_parser.get_root ().get_object ()
                            .get_object_member ("image-details");
                        assert (details.get_double_member ("hdr-exr-white-luminance-nits") == 400);
                    }
                }
                if (format == "avif") {
                    foreach (var item in new ImageDocument[] { collection, page }) {
                        page_parser.load_from_data (item.metadata.json);
                        var details = page_parser.get_root ().get_object ()
                            .get_object_member ("image-details");
                        assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
                        assert (details.get_double_member ("hdr-max-cll-nits") == 800);
                    }
                    collection_options.max_cll_nits = -1;
                    collection_options.max_fall_nits = -1;
                    var measured_target = File.new_for_path (target.get_path () + ".measured.avif");
                    try {
                        // Unlike the gradient fixture, these two neutral pages have
                        // independently known, different peak and average light levels.
                        var light_source = new ImageSource (File.new_for_path (
                            Path.build_filename (directory, "hdr-light-pages.tiff")));
                        var light_document = yield registry.open (light_source);
                        assert (light_document.page_count == 2 && !light_document.hdr);
                        yield encoder.encode_multipage (light_document, measured_target, 0, 2,
                            collection_options);
                        var measured_collection = yield registry.open (
                            new ImageSource (measured_target));
                        var measured_page = yield measured_collection.open_page (1);
                        double[] neutral = { 64.0 / 255.0, 192.0 / 255.0 };
                        var index = 0;
                        foreach (var item in new ImageDocument[] { measured_collection, measured_page }) {
                            page_parser.load_from_data (item.metadata.json);
                            var details = page_parser.get_root ().get_object ()
                                .get_object_member ("image-details");
                            assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
                            var expected_light = expected_item_light (neutral[index++]);
                            // Allow one nit for integer rounding and one quantization step.
                            assert (Math.fabs (details.get_double_member ("hdr-max-cll-nits") -
                                expected_light) <= 2.0);
                            assert (Math.fabs (details.get_double_member ("hdr-max-fall-nits") -
                                expected_light) <= 2.0);
                        }
                    } finally {
                        FileUtils.unlink (measured_target.get_path ());
                        collection_options.max_cll_nits = 800;
                        collection_options.max_fall_nits = 200;
                    }
                    var retained_options = collection_options;
                    retained_options.mastering_display = "none";
                    retained_options.mastering_min_nits = 0;
                    retained_options.mastering_max_nits = 0;
                    retained_options.max_cll_nits = 0;
                    retained_options.max_fall_nits = 0;
                    retained_options.retain_hdr_mastering = true;
                    var retained_target = File.new_for_path (target.get_path () + ".retained.avif");
                    try {
                        yield encoder.encode_multipage (collection, retained_target, 0, 2,
                            retained_options);
                        var retained_collection = yield registry.open (
                            new ImageSource (retained_target));
                        var retained_item = yield retained_collection.open_page (1);
                        page_parser.load_from_data (retained_item.metadata.json);
                        var retained_details = page_parser.get_root ().get_object ()
                            .get_object_member ("image-details");
                        assert (retained_details.get_double_member (
                            "hdr-mastering-max-nits") == 1000);
                        assert (!retained_details.has_member ("hdr-max-cll-nits"));
                    } finally {
                        FileUtils.unlink (retained_target.get_path ());
                    }
                }
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        var saved = yield destination.load_bytes_async (null, null);
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield encoder.encode_document (selected, destination, settings, null, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            // Cancellation must not publish another output.
        }
        var info = yield source.file.query_info_async (FileAttribute.TIME_MODIFIED, 0);
        source.file.set_attribute_uint64 (FileAttribute.TIME_MODIFIED,
            info.get_attribute_uint64 (FileAttribute.TIME_MODIFIED) - 10,
            FileQueryInfoFlags.NONE);
        try {
            yield encoder.encode_document (selected, destination, settings);
            assert_not_reached ();
        } catch (ImageError.SOURCE_CHANGED error) {
            // A previously selected page cannot authorize reading changed source pixels.
        }
        var unchanged = yield destination.load_bytes_async (null, null);
        assert (saved.compare (unchanged) == 0);
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

/** Exercises private motion extraction and canonical media-frame rendering and publication. */
private async void verify_media_interop (DecoderRegistry registry, ImageDocument document)
                                         throws Error {
    var directory = File.new_for_path (DirUtils.make_tmp ("imagekit-motion-test-XXXXXX"));
    var jpeg = directory.get_child ("primary.jpg");
    var encoded = directory.get_child ("frame.tiff");
    var motion = directory.get_child ("motion.jpg");
    var video = directory.get_child ("companion.mp4");
    var encoder = new EncoderRegistry ();
    // This is a structural BMFF fixture, not a playable video. Playback validation is Media's job.
    uint8[] companion = {
        0, 0, 0, 16, 'f', 't', 'y', 'p', 'i', 's', 'o', 'm', 0, 0, 0, 0,
        0, 0, 0, 9, 'm', 'o', 'o', 'v', 0,
        0, 0, 0, 9, 'm', 'd', 'a', 't', 0
    };
    try {
        var settings = new ExportOptions ();
        settings.format = "jpeg";
        settings.bit_depth = 8;
        settings.dynamic_range = "sdr";
        settings.profile = "srgb";
        settings.metadata = "remove-all";
        yield encoder.encode_document (document, jpeg, settings);
        var primary = new ImageSource (jpeg);
        assert ((yield MotionPhoto.discover (primary)) == null);
        assert ((yield MotionPhoto.read_still_identifier (primary)) == null);
        var original = yield jpeg.load_bytes_async (null, null);
        unowned uint8[] jpeg_bytes = original.get_data ();
        string xml = "<rdf:RDF xmlns:rdf='http://www.w3.org/1999/02/22-rdf-syntax-ns#' " +
            "xmlns:c='http://ns.google.com/photos/1.0/camera/'>" +
            "<rdf:Description c:MicroVideo='1' c:MicroVideoOffset='34' " +
            "c:MicroVideoPresentationTimestampUs='42000'/></rdf:RDF>";
        var packet = new ByteArray ();
        packet.append ("http://ns.adobe.com/xap/1.0/".data);
        packet.append ({ 0 });
        packet.append (xml.data);
        var length = packet.len + 2;
        var container = new ByteArray ();
        container.append ({ 0xff, 0xd8, 0xff, 0xe1, (uint8) (length >> 8), (uint8) length });
        container.append (packet.data);
        container.append (jpeg_bytes[2:jpeg_bytes.length]);
        var offset = container.len;
        container.append (companion);
        motion.replace_contents (container.data, null, false, FileCreateFlags.PRIVATE,
            null, null);
        var photo = yield MotionPhoto.discover (new ImageSource (motion));
        assert (photo != null && photo.layout == MotionPhotoLayout.GOOGLE_XMP);
        assert (photo.video_offset == offset && photo.video_length == companion.length);
        assert (photo.timestamp_us == 42000);
        MediaClip? clip = yield photo.stage_video ();
        var clip_file = clip.file;
        var content = yield clip_file.load_bytes_async (null, null);
        assert (content.compare (new Bytes (companion)) == 0);
        var info = yield clip_file.query_info_async (FileAttribute.UNIX_MODE, 0);
        assert ((info.get_attribute_uint32 (FileAttribute.UNIX_MODE) & 0777) == 0600);
        clip = null;
        assert (!clip_file.query_exists ());
        var canceled = new Cancellable ();
        canceled.cancel ();
        try {
            yield photo.stage_video (canceled);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            // No partial private clip may survive cancellation.
        }
        motion.replace_contents (jpeg_bytes, null, false, FileCreateFlags.PRIVATE, null, null);
        try {
            yield photo.stage_video ();
            assert_not_reached ();
        } catch (ImageError.SOURCE_CHANGED error) {
            // Captured byte ranges cannot be reused after source replacement.
        }
        video.replace_contents (companion, null, false, FileCreateFlags.PRIVATE, null, null);
        try {
            yield MotionPhoto.pair (primary, video, "still-id", "other-id");
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            // A filename or an unrelated identifier cannot establish pairing.
        }
        var paired = yield MotionPhoto.pair (primary, video, "pair-id", "pair-id", 42000);
        assert (paired.layout == MotionPhotoLayout.PAIRED && paired.video_offset == 0);
        assert (paired.video_length == companion.length && paired.pair_identifier == "pair-id");
        // The still-side identifier must be read from the original JPEG, not trusted caller text.
        uint8[] apple_exif = {
            0x45, 0x78, 0x69, 0x66, 0x00, 0x00, 0x4d, 0x4d, 0x00, 0x2a, 0x00, 0x00,
            0x00, 0x08, 0x00, 0x01, 0x87, 0x69, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01,
            0x00, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x92, 0x7c,
            0x00, 0x07, 0x00, 0x00, 0x00, 0x45, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00,
            0x00, 0x00, 0x41, 0x70, 0x70, 0x6c, 0x65, 0x20, 0x69, 0x4f, 0x53, 0x00,
            0x00, 0x01, 0x4d, 0x4d, 0x00, 0x01, 0x00, 0x11, 0x00, 0x02, 0x00, 0x00,
            0x00, 0x25, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x30, 0x31,
            0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x2d, 0x38, 0x39, 0x41, 0x42, 0x2d,
            0x43, 0x44, 0x45, 0x46, 0x2d, 0x30, 0x31, 0x32, 0x33, 0x2d, 0x34, 0x35,
            0x36, 0x37, 0x38, 0x39, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x00,
        };
        var apple = new ByteArray ();
        var app_length = apple_exif.length + 2;
        apple.append ({ 0xff, 0xd8, 0xff, 0xe1, (uint8) (app_length >> 8),
            (uint8) app_length });
        apple.append (apple_exif);
        apple.append (jpeg_bytes[2:jpeg_bytes.length]);
        motion.replace_contents (apple.data, null, false, FileCreateFlags.PRIVATE, null, null);
        var apple_source = new ImageSource (motion);
        var apple_identifier = yield MotionPhoto.read_still_identifier (apple_source);
        assert (apple_identifier == "01234567-89AB-CDEF-0123-456789ABCDEF");
        try {
            yield MotionPhoto.pair_live_photo (apple_source, video, "unrelated");
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            // The still's independently parsed identifier is authoritative.
        }
        var live = yield MotionPhoto.pair_live_photo (apple_source, video,
            "01234567-89AB-CDEF-0123-456789ABCDEF", 42000);
        assert (live.layout == MotionPhotoLayout.PAIRED && live.timestamp_us == 42000);
        assert (live.pair_identifier == apple_identifier);
        // Full-resolution canonical HDR samples survive the render/export handoff.
        float[] samples = { 2.0f, 1.0f, 0.5f, 1.0f, 3.0f, 0.5f, 0.25f, 1.0f };
        var pixels = new uint8[32];
        Memory.copy (pixels, samples, 32);
        var frame = new MediaFrame (new PixelBuffer (2, 1, new Bytes (pixels)), true,
            42000, 33000);
        var recipe = new RenderOptions ();
        recipe.turns = 1;
        var rendered = yield registry.render_media_frame (frame, recipe);
        assert (rendered.hdr && rendered.timestamp_us == 42000 && rendered.duration_us == 33000);
        assert (rendered.pixels.width == 1 && rendered.pixels.height == 2);
        assert (Math.fabs (sample (rendered.pixels, 0, 0, 0) - 2.0) < 0.001);
        settings.format = "tiff";
        settings.bit_depth = 32;
        settings.profile = "linear-srgb";
        settings.dynamic_range = "preserve";
        settings.hdr_representation = "linear";
        yield encoder.encode_media_frame (frame, encoded, settings, recipe);
        var restored = yield registry.open (new ImageSource (encoded));
        assert (restored.hdr && restored.width == 1 && restored.height == 2);
        assert (Math.fabs (sample (restored.preview, 0, 0, 0) - 2.0) < 0.001);
        var rows = new MemoryInputStream.from_bytes (new Bytes (pixels));
        var large_source = yield MediaFrameSource.from_stream (rows, 2, 1, true, 42000, 33000);
        assert (!rows.is_closed () && large_source.width == 2 && large_source.height == 1);
        var file_preview = yield registry.render_media_source (large_source, recipe, 32);
        assert (file_preview.hdr && file_preview.timestamp_us == 42000);
        assert (file_preview.pixels.width == 1 && file_preview.pixels.height == 2);
        assert (file_preview.pixels.bytes.compare (rendered.pixels.bytes) == 0);
        yield encoder.encode_media_source (large_source, encoded, settings, recipe);
        var file_export = yield registry.open (new ImageSource (encoded));
        assert (file_export.hdr && file_export.width == 1 && file_export.height == 2);
        assert (Math.fabs (sample (file_export.preview, 0, 0, 0) - 2.0) < 0.001);
        foreach (var invalid_length in new int[] { 31, 33 }) {
            var malformed = new MemoryInputStream.from_bytes (new Bytes (new uint8[invalid_length]));
            try {
                yield MediaFrameSource.from_stream (malformed, 2, 1, false);
                assert_not_reached ();
            } catch (IOError.INVALID_DATA error) {
                assert (!malformed.is_closed ());
            }
        }
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield MediaFrameSource.from_stream (new MemoryInputStream (), 2, 1, false, -1, -1, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            // Canceled staging never creates an externally visible frame.
        }
        settings.metadata = "preserve";
        try {
            yield encoder.encode_media_frame (frame, encoded, settings);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // The frame has no original image metadata to preserve.
        }
        samples[3] = 1.5f;
        Memory.copy (pixels, samples, 32);
        var invalid = new MediaFrame (new PixelBuffer (2, 1, new Bytes (pixels)), true);
        try {
            yield registry.render_media_frame (invalid, new RenderOptions ());
            assert_not_reached ();
        } catch (ImageError.CORRUPT error) {
            // Untrusted frame values are rejected by the worker before image processing.
        }
    } finally {
        foreach (var file in new File[] { jpeg, encoded, motion, video }) {
            FileUtils.unlink (file.get_path ());
        }
        DirUtils.remove (directory.get_path ());
    }
}

/** Qualifies the restored public dual-rendition export and its publication guard. */
private async void verify_gain_map_pair (DecoderRegistry registry, string fixture_directory) throws Error {
    var encoder = new EncoderRegistry ();
    var parser = new Json.Parser ();
    parser.load_from_data (yield encoder.installed_encoders ());
    var jxl_pair = parser.get_root ().get_object ().get_boolean_member ("jxl-gain-map-pair");
    float[] low = { 0.1f, 0.4f, 0.9f, 0.5f, 0.0f, 0.7f, 0.4f, 1.0f };
    float[] high = { 1.5f, 0.2f, 0.5f, 0.5f, 2.0f, 0.1f, 0.0f, 1.0f };
    var low_bytes = new uint8[32];
    var high_bytes = new uint8[32];
    Memory.copy (low_bytes, low, 32);
    Memory.copy (high_bytes, high, 32);
    var sdr = new PixelBuffer (2, 1, new Bytes (low_bytes));
    var hdr = new PixelBuffer (2, 1, new Bytes (high_bytes));
    var directory = DirUtils.make_tmp ("imagekit-pair-XXXXXX");
    var target = File.new_for_path (Path.build_filename (directory, "pair.jxl"));
    var png = File.new_for_path (Path.build_filename (directory, "pair.png"));
    assert (parser.get_root ().get_object ().get_boolean_member ("png-gain-map-pair"));
    File[] outputs = jxl_pair ? new File[] { target, png } : new File[] { png };
    try {
        foreach (var transfer in new string[] { "srgb", "pq", "hlg" }) {
            foreach (var output in outputs) {
                yield encoder.encode_gain_map_pair (sdr, hdr, output, transfer);
                var decoded = yield registry.open (new ImageSource (output));
                assert (decoded.hdr && decoded.width == 2 && decoded.height == 1);
                for (var x = 0; x < 2; x++) {
                    for (var channel = 0; channel < 4; channel++) {
                        assert (Math.fabs (sample (decoded.preview, x, 0, channel) -
                            high[x * 4 + channel]) < 0.01);
                    }
                }
            }
        }
        // These samples represent wide-gamut red with negative linear-sRGB channels.
        float[] wide_low = { 0.70f, -0.01f, -0.005f, 0.5f };
        float[] wide_high = { 2.80f, -0.04f, -0.02f, 0.5f };
        var wide_low_bytes = new uint8[16];
        var wide_high_bytes = new uint8[16];
        Memory.copy (wide_low_bytes, wide_low, 16);
        Memory.copy (wide_high_bytes, wide_high, 16);
        var wide_sdr = new PixelBuffer (1, 1, new Bytes (wide_low_bytes));
        var wide_hdr = new PixelBuffer (1, 1, new Bytes (wide_high_bytes));
        foreach (var primaries in new string[] { "display-p3", "rec2020" }) {
            foreach (var transfer in new string[] { "srgb", "pq" }) {
                foreach (var output in outputs) {
                    yield encoder.encode_gain_map_pair_with_primaries (wide_sdr, wide_hdr,
                        output, transfer, primaries);
                    var decoded = yield registry.open (new ImageSource (output));
                    for (var channel = 0; channel < 4; channel++) {
                        assert (Math.fabs (sample (decoded.preview, 0, 0, channel) -
                            wide_high[channel]) < 0.01);
                    }
                }
            }
        }
        string[] profiles = { "custom-rgb-gamma.icc", "custom-rgb-pq.icc", "custom-rgb-hlg.icc" };
        string[] transfers = { "srgb", "pq", "hlg" };
        for (var mode = 0; mode < profiles.length; mode++) {
            var custom_profile = yield File.new_for_path (Path.build_filename (fixture_directory,
                profiles[mode])).load_bytes_async (null, null);
            foreach (var output in outputs) {
                yield encoder.encode_gain_map_pair_with_icc_transfer (wide_sdr, wide_hdr,
                    output, transfers[mode], custom_profile);
                var custom = yield registry.open (new ImageSource (output));
                assert (custom.hdr && custom.width == 1 && custom.height == 1);
                for (var channel = 0; channel < 4; channel++) {
                    assert (Math.fabs (sample (custom.preview, 0, 0, channel) -
                        wide_high[channel]) < 0.01);
                }
            }
        }
        foreach (var output in outputs) {
            var before = yield output.load_bytes_async (null, null);
            try {
                yield encoder.encode_gain_map_pair (hdr, sdr, output);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                // An invalid rendition must not replace a previously published image.
            }
            assert ((yield output.load_bytes_async (null, null)).compare (before) == 0);
        }
    } finally {
        FileUtils.unlink (target.get_path ());
        FileUtils.unlink (png.get_path ());
        DirUtils.remove (directory);
    }
}

/** Exercises explicit Ultra HDR carrier selection and independent public rendition export. */
private async void verify_ultra_pairs (DecoderRegistry registry) throws Error {
    var encoder = new EncoderRegistry ();
    var parser = new Json.Parser ();
    parser.load_from_data (yield encoder.installed_encoders ());
    var root = parser.get_root ().get_object ();
    var low = new float[32 * 32 * 4];
    var high = new float[32 * 32 * 4];
    for (var index = 0; index < low.length; index += 4) {
        for (var channel = 0; channel < 3; channel++) {
            low[index + channel] = 0.25f;
            high[index + channel] = 2.0f;
        }
        low[index + 3] = high[index + 3] = 1.0f;
    }
    var low_bytes = new uint8[low.length * 4];
    var high_bytes = new uint8[high.length * 4];
    Memory.copy (low_bytes, low, low_bytes.length);
    Memory.copy (high_bytes, high, high_bytes.length);
    var sdr = new PixelBuffer (32, 32, new Bytes (low_bytes));
    var hdr = new PixelBuffer (32, 32, new Bytes (high_bytes));
    var directory = DirUtils.make_tmp ("imagekit-ultra-pair-XXXXXX");
    try {
        foreach (var extension in new string[] { "JPEG", "heic", "avif" }) {
            var id = extension == "JPEG" ? "uhdr" : extension == "heic" ? "heif" : "avif";
            if (!root.get_boolean_member (id + "-gain-map-pair")) {
                continue;
            }
            var target = File.new_for_path (Path.build_filename (directory, "pair." + extension));
            try {
                yield encoder.encode_gain_map_pair (sdr, hdr, target);
                var decoded = yield registry.open (new ImageSource (target));
                assert (decoded.hdr && decoded.width == 32 && decoded.height == 32);
                for (var channel = 0; channel < 3; channel++) {
                    assert (Math.fabs (sample (decoded.preview, 16, 16, channel) - 2) < 0.2);
                }
                foreach (var primaries in new string[] { "srgb", "display-p3", "rec2020" }) {
                    yield encoder.encode_gain_map_pair_with_primaries (sdr, hdr, target,
                        "srgb", primaries);
                    var wide = yield registry.open (new ImageSource (target));
                    assert (wide.hdr && wide.width == 32 && wide.height == 32);
                    for (var channel = 0; channel < 3; channel++) {
                        assert (Math.fabs (sample (wide.preview, 16, 16, channel) - 2) < 0.2);
                    }
                }
                var before = yield target.load_bytes_async (null, null);
                try {
                    yield encoder.encode_gain_map_pair (sdr, hdr, target, "pq");
                    assert_not_reached ();
                } catch (ImageError.EXPORT error) {
                    assert ((yield target.load_bytes_async (null, null)).compare (before) == 0);
                }
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        var invalid = File.new_for_path (Path.build_filename (directory, "invalid.tiff"));
        try {
            yield encoder.encode_gain_map_pair (sdr, hdr, invalid);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (!invalid.query_exists ());
        }
    } finally {
        DirUtils.remove (directory);
    }
}

/** Exercises all explicit PNG gain-map profiles through the public worker API. */
private async void verify_png_gain_maps (DecoderRegistry registry) throws Error {
    var encoder = new EncoderRegistry ();
    var parser = new Json.Parser ();
    parser.load_from_data (yield encoder.installed_encoders ());
    assert (parser.get_root ().get_object ().get_boolean_member ("png-gain-map"));
    float[] values = { 0.5f, 1.25f, 2.0f, 0.5f, 0.125f, 0.25f, 0.5f, 1.0f };
    var bytes = new uint8[32];
    Memory.copy (bytes, values, 32);
    var frame = new MediaFrame (new PixelBuffer (2, 1, new Bytes (bytes)), true);
    var directory = DirUtils.make_tmp ("imagekit-png-gain-XXXXXX");
    var target = File.new_for_path (Path.build_filename (directory, "gain.png"));
    try {
        foreach (var mode in new string[] { "gain-map", "gain-map-rgb", "gain-map-hdr-base",
            "gain-map-hdr-base-rgb", "gain-map-hlg-base", "gain-map-hlg-base-rgb" }) {
            var options = new ExportOptions ();
            options.format = "png";
            options.dynamic_range = "hdr";
            options.hdr_representation = mode;
            options.metadata = "remove-all";
            options.bit_depth = 0;
            options.quality = 90;
            options.compression = "deflate";
            options.profile = "source";
            options.alpha_mode = "preserve";
            yield encoder.encode_media_frame (frame, target, options);
            var decoded = yield registry.open (new ImageSource (target));
            assert (decoded.hdr && decoded.width == 2 && decoded.height == 1);
            assert (decoded.decoder == "png-gain-map-native");
            for (var x = 0; x < 2; x++) {
                for (var channel = 0; channel < 4; channel++) {
                    assert (Math.fabs (sample (decoded.preview, x, 0, channel) -
                        values[x * 4 + channel]) < 0.003);
                }
            }
        }
    } finally {
        FileUtils.unlink (target.get_path ());
        DirUtils.remove (directory);
    }
}

/** Assembles independent grayscale pages into a new named-channel EXR. */
private async void verify_named_exr_export (string directory) throws Error {
    var registry = new DecoderRegistry ();
    var input = new ImageSource (File.new_for_path (Path.build_filename (directory,
        "named-planes.tiff")));
    var document = yield registry.open (input);
    assert (document.page_count == 4 && !document.animated);
    var destination = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "imagekit-named-channels.exr"));
    var options = new ExportOptions ();
    options.format = "exr";
    options.compression = "channels:R,G,B,depth.Z";
    options.profile = "linear-srgb";
    options.metadata = "remove-all";
    options.dynamic_range = "hdr";
    options.bit_depth = 32;
    options.lossless = true;
    var encoder = new EncoderRegistry ();
    try {
        yield encoder.encode_multipage (document, destination, 0, 4, options);
        var result = yield registry.open (new ImageSource (destination));
        assert (result.hdr && result.page_count == 1 && result.width == 4 && result.height == 3);
        assert (Math.fabs (sample (result.preview, 0, 0, 0) - 1.0) < 0.01);
        assert (Math.fabs (sample (result.preview, 0, 0, 1)) < 0.01);
        assert (Math.fabs (sample (result.preview, 0, 0, 2) - 1.0) < 0.01);
        try {
            yield encoder.encode_multipage (document, destination, 0, 3, options);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // A channel count mismatch must fail before staging or publication.
        }
        options.compression = "channels:R,G,B,R";
        try {
            options.validate ();
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Duplicate channel names are invalid even before opening a source.
        }
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

async void verify_headless_core_api (string directory, string large_path) throws Error {
    yield verify_named_exr_export (directory);
    yield verify_failed_stream_ownership ();
    yield verify_selected_page_export (new DecoderRegistry (), directory);
    var recipe = RenderOptions.deserialize ("{\"version\":2,\"nearest-neighbour\":true}");
    assert (recipe.nearest_neighbor);
    var saved = recipe.serialize ();
    assert (saved.contains ("\"nearest-neighbour\"") && !saved.contains ("\"nearest-neighbor\""));
    assert (RenderOptions.deserialize (saved).nearest_neighbor);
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
    yield verify_media_interop (registry, document);
    yield verify_gain_map_pair (registry, directory);
    yield verify_ultra_pairs (registry);
    yield verify_png_gain_maps (registry);
    yield verify_source_replacement (registry, source, rgb8.source);
    var pixels = yield document.render_region (0, 0, 1, 1, 1);
    assert (pixels.width == 1 && pixels.height == 1 && pixels.bytes.get_size () == 16);
    // Hold the expired entry open while the actual cache maintenance runs.
    var cache_path = Path.build_filename (Environment.get_user_cache_dir (), "majoris-image",
        "thumbnails-v2");
    assert (DirUtils.create_with_parents (cache_path, 0700) == 0);
    var expired = File.new_for_path (Path.build_filename (cache_path, string.nfill (64, '0') + ".png"));
    var expired_pixels = yield source.file.load_bytes_async (null, null);
    unowned uint8[] original_png = expired_pixels.get_data ();
    expired.replace_contents (original_png, null, false, FileCreateFlags.PRIVATE, null, null);
    uint64 old_time = (uint64) (new DateTime.now_utc ().to_unix () - 31 * 86400);
    expired.set_attribute_uint64 (FileAttribute.TIME_MODIFIED, old_time, FileQueryInfoFlags.NONE, null);
    var active_reader = yield expired.read_async ();
    var output = yield new ThumbnailService ().generate (source, 64);
    int64 eviction_deadline = get_monotonic_time () + 5 * TimeSpan.SECOND;
    while (expired.query_exists () && get_monotonic_time () < eviction_deadline) {
        yield wait_for_eviction ();
    }
    if (expired.query_exists ()) {
        throw new IOError.TIMED_OUT ("Expired thumbnail was not evicted");
    }
    uint8[] saved_pixels = new uint8[original_png.length];
    size_t read;
    assert (active_reader.read_all (saved_pixels, out read, null) && read == original_png.length);
    assert (expired_pixels.compare (new Bytes (saved_pixels)) == 0);
    yield active_reader.close_async ();
    var cached = yield new ThumbnailService ().generate (source, 64);
    assert (cached.compare (output) == 0);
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

    var preloader = new PreloadManager.with_registry (registry);
    var smaller = new DecodeOptions ();
    smaller.preview_size = 8;
    yield preloader.preload ({ corrupt, source, multipart, vector, rgb8.source });
    var prefetched = yield preloader.open (source);
    assert (prefetched.decoder == "pngload" && prefetched == (yield preloader.open (source)));
    var prefetched_exr = yield preloader.open (multipart);
    assert (prefetched_exr.decoder == exr.decoder && prefetched_exr == (yield preloader.open (multipart)));
    yield preloader.preload ({ source, multipart });
    assert (prefetched == (yield preloader.open (source)));
    assert (prefetched_exr == (yield preloader.open (multipart)));
    assert ((yield preloader.open (vector)) != (yield preloader.open (vector)));
    assert ((yield preloader.open (rgb8.source)) != (yield preloader.open (rgb8.source)));
    var reduced = yield preloader.open (source, smaller);
    assert (reduced != prefetched && reduced.preview.width == 8);

    var separate = new PreloadManager ();
    yield separate.preload ({ source }, smaller);
    assert ((yield separate.open (source, smaller)) != reduced);
    assert (prefetched == (yield preloader.open (source)));

    var changing_stream = yield source.file.read_async ();
    var changing = yield ImageSource.from_stream (changing_stream);
    yield changing_stream.close_async ();
    yield preloader.preload ({ changing });
    var cached_source = yield preloader.open (changing);
    assert (cached_source.bit_depth == 16 && cached_source == (yield preloader.open (changing)));
    yield rgb8.source.file.copy_async (changing.file, FileCopyFlags.OVERWRITE, Priority.DEFAULT, null);
    var changed = yield preloader.open (changing);
    assert (changed != cached_source && changed.bit_depth == 8);

    var superseded = false;
    preloader.preload.begin ({ large_source }, null, (obj, reply) => {
        preloader.preload.end (reply);
        superseded = true;
    });
    yield preloader.preload ({ source, multipart });
    assert (superseded);
    assert ((yield preloader.open (large_source)) != (yield preloader.open (large_source)));
    var foreground = yield preloader.open (source);
    assert (foreground == (yield preloader.open (source)));

    var heavy = new DecodeOptions ();
    heavy.preview_size = 3000;
    yield preloader.preload ({ large_source }, heavy);
    var too_large = yield preloader.open (large_source, heavy);
    assert (too_large.preview.bytes.get_size () > 64 * 1024 * 1024);
    assert (too_large != (yield preloader.open (large_source, heavy)));
    preloader.clear ();
    var temp = DirUtils.make_tmp ("majoris-export-test-XXXXXX");
    var target = File.new_for_path (Path.build_filename (temp, "export.png"));
    try {
        var encoder = new EncoderRegistry ();
        var original = yield source.file.load_bytes_async (null, null);
        try {
            yield encoder.encode (source, source.file, new ExportOptions ());
            assert_not_reached ();
        } catch (IOError.INVALID_ARGUMENT error) {
            assert (error.message.contains ("separate destination"));
        }
        yield verify_export_alias (encoder, source, temp);
        var transform = new RenderOptions ();
        transform.turns = 1;
        yield encoder.encode (source, target, new ExportOptions (), transform);
        var exported = yield registry.open (new ImageSource (target));
        assert (exported.mime_type == "image/png");
        assert (exported.width == 16 && exported.height == 24 && exported.bit_depth == 16);

        var tiff = new ExportOptions ();
        tiff.format = "tiff";
        tiff.metadata = "remove-all";
        yield encoder.encode (source, target, tiff, transform);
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
        "if [ -f " + source + " ]; then\n" +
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
    var transform = new RenderOptions ();
    transform.turns = 1;
    var quoted = Shell.quote (file.get_path ());
    var count = "printf x >> " + Shell.quote (launches) + "\n";
    try {
        yield file.replace_contents_bytes_async (original, null, false, FileCreateFlags.NONE,
            null, null);
        var pixels = yield registry.render (source, transform, 64);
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
            FileUtils.set_contents (action, count + mutation + "\n");
            try {
                yield registry.render (source, transform, 64);
                assert_not_reached ();
            } catch (ImageError.SOURCE_CHANGED error) {
                assert (error.message == "Image source changed during rendering");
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
        FileUtils.set_contents (action, count + "printf '{' > \"$job/image.json\"\n");
        try {
            yield registry.render (source, transform, 64);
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
            yield registry.render (source, transform, 64, null, cancel);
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
            yield registry.render (source, transform, 64, null, cancel);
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
            yield registry.render (corrupt, transform, 64);
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED error) {
            // Keep the established corrupt-fixture classification.
        }
        pixels = yield registry.render (source, transform, 64);
        assert (pixels.width == reference.height && pixels.height == reference.width);
        assert (original.compare (yield file.load_bytes_async (null, null)) == 0);
        assert_render_cleanup ();
    } finally {
        foreach (var path in new string[] { file.get_path (), action, launches, ready, gate }) {
            FileUtils.unlink (path);
        }
    }
}

private async void verify_export_source_change (EncoderRegistry encoder, Bytes original,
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
                yield encoder.encode (new ImageSource (file), destination, new ExportOptions ());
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

private async void verify_export_alias (EncoderRegistry encoder, ImageSource source,
                                        string directory) throws Error {
    var alias_path = Path.build_filename (directory, "source-link");
    assert (FileUtils.symlink (source.file.get_path (), alias_path) == 0);
    var alias = File.new_for_path (alias_path);
    var attributes = "unix::device,unix::inode";
    var original = yield source.file.query_info_async (attributes, FileQueryInfoFlags.NONE);
    var before = yield source.file.load_bytes_async (null, null);
    try {
        try {
            yield encoder.encode (source, alias, new ExportOptions ());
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
        var options = new ExportOptions ();
        options.format = "jxl";
        options.dynamic_range = "preserve";
        options.bit_depth = 0;
        options.alpha_mode = "preserve";
        options.lossless = true;
        options.metadata = "remove-all";
        options.jxl_linear_below = 0.25;
        options.jxl_relative_to_max_display = true;
        yield new EncoderRegistry ().encode (source, target, options);
        var decoded = yield registry.open (new ImageSource (target));
        var parser = new Json.Parser ();
        parser.load_from_data (decoded.metadata.json);
        var details = parser.get_root ().get_object ().get_object_member ("image-details");
        assert (Math.fabs (details.get_double_member ("hdr-jxl-linear-below") - 0.25) < 0.001);
        assert (details.get_boolean_member ("hdr-jxl-relative-to-max-display"));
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
        var encoder = new EncoderRegistry ();
        var settings = new ExportOptions ();
        settings.dynamic_range = "sdr";
        settings.bit_depth = 0;
        settings.alpha_mode = "preserve";
        settings.metadata = "remove-all";
        yield encoder.encode (source, png, settings);
        var decoded = yield registry.open (new ImageSource (png));
        assert (!decoded.hdr && decoded.bit_depth == 16 && decoded.has_alpha);
        for (int channel = 0; channel < 4; channel++) {
            assert (Math.fabs (sample (decoded.preview, 16, 8, channel) -
                sample (reference, 16, 8, channel)) < 0.005);
        }

        settings.dynamic_range = "preserve";
        yield encoder.encode (source, hdr_png, settings);
        var direct = yield registry.open (new ImageSource (hdr_png));
        var original_hdr = yield registry.open (source);
        assert (original_hdr.tone_mode == "automatic");
        var bright_options = new DecodeOptions ();
        bright_options.tone_mode = "bright";
        var bright_document = yield registry.open (source, bright_options);
        assert (bright_document.tone_mode == "bright");
        assert (direct.hdr && direct.bit_depth == 16 && direct.has_alpha);
        for (int channel = 0; channel < 4; channel++) {
            assert (Math.fabs (sample (direct.preview, 16, 8, channel) -
                sample (original_hdr.preview, 16, 8, channel)) < 0.005);
        }
        // Exercise the new direct still paths through the public worker API.
        foreach (var format in new string[] { "jxl", "tiff" }) {
            var target = directory.get_child ("direct." + format);
            try {
                settings.format = format;
                settings.hdr_representation = "pq";
                settings.profile = "rec2020";
                settings.bit_depth = 16;
                settings.lossless = true;
                yield encoder.encode (source, target, settings);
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
                    settings.format = format;
                    settings.hdr_representation = "linear";
                    settings.profile = "linear-srgb";
                    settings.bit_depth = depth;
                    settings.compression = "none";
                    settings.lossless = depth == 32;
                    yield encoder.encode (source, target, settings);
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
        // Exercise explicit linear HDR TIFF storage through the public worker API.
        foreach (var layout in new string[] { "planar", "tiled" }) {
            var target = directory.get_child (layout + ".tiff");
            try {
                settings.format = "tiff";
                settings.hdr_representation = "linear";
                settings.profile = "linear-srgb";
                settings.bit_depth = 32;
                settings.compression = layout;
                settings.lossless = true;
                yield encoder.encode (source, target, settings);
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
        settings.compression = "deflate";
        settings.format = "png";
        settings.lossless = false;
        settings.profile = "source";
        settings.bit_depth = 0;
        settings.hdr_representation = "pq";
        settings.mastering_display = "rec2020";
        settings.mastering_min_nits = 0.0005;
        settings.mastering_max_nits = 1000;
        settings.max_cll_nits = 800;
        settings.max_fall_nits = 200;
        yield encoder.encode (source, hdr_png, settings);
        var tagged = yield registry.open (new ImageSource (hdr_png));
        var parser = new Json.Parser ();
        parser.load_from_data (tagged.metadata.json);
        var details = parser.get_root ().get_object ().get_object_member ("image-details");
        assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
        assert (details.get_double_member ("hdr-max-cll-nits") == 800);
        var tagged_tiff = directory.get_child ("tagged-hdr.tiff");
        var restored_png = directory.get_child ("restored-tiff-mastering.png");
        try {
            var tiff_options = new ExportOptions ();
            tiff_options.format = "tiff";
            tiff_options.dynamic_range = "preserve";
            tiff_options.hdr_representation = "pq";
            tiff_options.profile = "rec2020";
            tiff_options.metadata = "remove-all";
            tiff_options.bit_depth = 16;
            tiff_options.mastering_display = "rec2020";
            tiff_options.mastering_min_nits = 0.0005;
            tiff_options.mastering_max_nits = 1000;
            tiff_options.max_cll_nits = 800;
            tiff_options.max_fall_nits = 200;
            tiff_options.compression = "planar";
            yield encoder.encode (source, tagged_tiff, tiff_options);
            var tiff_document = yield registry.open (new ImageSource (tagged_tiff));
            assert (tiff_document.hdr && tiff_document.source_bit_depth == 16);
            parser.load_from_data (tiff_document.metadata.json);
            var tiff_details = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (tiff_details.get_double_member ("hdr-mastering-max-nits") == 1000);
            assert (tiff_details.get_double_member ("hdr-max-cll-nits") == 800);
            assert (tiff_details.get_double_member ("hdr-max-fall-nits") == 200);
            tiff_options.format = "png";
            tiff_options.compression = "deflate";
            tiff_options.mastering_display = "none";
            tiff_options.mastering_min_nits = 0;
            tiff_options.mastering_max_nits = 0;
            tiff_options.max_cll_nits = 0;
            tiff_options.max_fall_nits = 0;
            tiff_options.retain_hdr_mastering = true;
            yield encoder.encode (new ImageSource (tagged_tiff), restored_png, tiff_options);
            var restored = yield registry.open (new ImageSource (restored_png));
            parser.load_from_data (restored.metadata.json);
            var retained_details = parser.get_root ().get_object ()
                .get_object_member ("image-details");
            assert (retained_details.get_double_member ("hdr-mastering-max-nits") == 1000);
            assert (!retained_details.has_member ("hdr-max-cll-nits"));
        } finally {
            FileUtils.unlink (tagged_tiff.get_path ());
            FileUtils.unlink (restored_png.get_path ());
        }
        var measured_png = directory.get_child ("measured.png");
        try {
            settings.max_cll_nits = settings.max_fall_nits = -1;
            yield encoder.encode (new ImageSource (hdr_png), measured_png, settings);
            var measured = yield registry.open (new ImageSource (measured_png));
            parser.load_from_data (measured.metadata.json);
            var light = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (light.get_double_member ("hdr-max-cll-nits") > 0);
            assert (light.get_double_member ("hdr-max-fall-nits") > 0);
            assert (light.get_double_member ("hdr-max-fall-nits") <=
                light.get_double_member ("hdr-max-cll-nits"));
        } finally {
            FileUtils.unlink (measured_png.get_path ());
        }
        settings.mastering_display = "none";
        settings.mastering_min_nits = 0;
        settings.mastering_max_nits = 0;
        settings.max_cll_nits = 0;
        settings.max_fall_nits = 0;
        var retained_png = directory.get_child ("retained.png");
        try {
            settings.retain_hdr_mastering = true;
            yield encoder.encode (new ImageSource (hdr_png), retained_png, settings);
            var retained_hdr = yield registry.open (new ImageSource (retained_png));
            parser.load_from_data (retained_hdr.metadata.json);
            var retained_details = parser.get_root ().get_object ().get_object_member ("image-details");
            assert (retained_details.get_double_member ("hdr-mastering-max-nits") == 1000);
            assert (!retained_details.has_member ("hdr-max-cll-nits"));
        } finally {
            settings.retain_hdr_mastering = false;
            FileUtils.unlink (retained_png.get_path ());
        }
        settings.hdr_representation = "hlg";
        settings.peak_luminance_nits = 100;
        try {
            yield encoder.encode (source, png, settings);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // An incompatible peak must not replace the existing SDR destination.
        }
        settings.hdr_representation = "legacy";
        settings.peak_luminance_nits = 0;
        var unchanged = yield registry.open (new ImageSource (png));
        assert (unchanged.preview.bytes.compare (decoded.preview.bytes) == 0);

        settings.dynamic_range = "sdr";
        settings.format = "jpeg";
        try {
            yield encoder.encode (source, jpeg, settings);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (!jpeg.query_exists ());
        }

        settings.format = "png";
        settings.set_composite_background (0.5, 1.0, 0.0);
        yield encoder.encode (source, opaque, settings);
        var flattened = yield registry.open (new ImageSource (opaque));
        assert (!flattened.has_alpha && !flattened.hdr);
        var background = new double[] { 0.2140411405, 1, 0 };
        var alpha = sample (reference, 16, 8, 3);
        for (int channel = 0; channel < 3; channel++) {
            var expected = sample (reference, 16, 8, channel) * alpha +
                background[channel] * (1 - alpha);
            assert (Math.fabs (sample (flattened.preview, 16, 8, channel) - expected) < 0.005);
        }
        settings.format = "exr";
        settings.dynamic_range = "hdr";
        settings.profile = "linear-srgb";
        yield encoder.encode (new ImageSource (opaque), exr, settings);
        var linear = yield registry.open (new ImageSource (exr));
        assert (linear.bit_depth == 32 && linear.hdr);
        for (int channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample (linear.preview, 16, 8, channel) -
                sample (flattened.preview, 16, 8, channel)) < 0.001);
        }
        settings.reference_white_nits = 100;
        yield encoder.encode (new ImageSource (opaque), exr, settings);
        var calibrated = yield registry.open (new ImageSource (exr));
        for (int channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample (calibrated.preview, 16, 8, channel) -
                sample (linear.preview, 16, 8, channel) * 100 / 203) < 0.002);
        }
        var white_parser = new Json.Parser ();
        white_parser.load_from_data (calibrated.metadata.json);
        assert (white_parser.get_root ().get_object ().get_object_member ("image-details")
            .get_double_member ("hdr-exr-white-luminance-nits") == 100);
        settings.reference_white_nits = 203;
        // PFM retains signed HDR samples. RGBE rejects negatives and keeps positive HDR.
        settings.dynamic_range = "hdr";
        settings.alpha_mode = "discard";
        var original = yield registry.open (source);
        settings.format = "hdr";
        try {
            yield encoder.encode (source, rgbe, settings);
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
        var positive_frame = new MediaFrame (positive_pixels, true, 0, 1);
        foreach (var file in new File[] { rgbe, pfm }) {
            var radiance = file.equal (rgbe);
            settings.format = radiance ? "hdr" : "pfm";
            if (radiance) {
                yield encoder.encode_media_frame (positive_frame, file, settings);
            } else {
                yield encoder.encode (source, file, settings);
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

private async void wait_for_eviction () {
    Timeout.add (10, () => {
        wait_for_eviction.callback ();
        return Source.REMOVE;
    });
    yield;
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
