using ImageKit;

private float sample_float_channel (PixelBuffer data, int x, int channel) {
    unowned uint8[] bytes = data.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &bytes[16 * x + 4 * channel], 4);
    return value;
}

/** Compares a selected composited frame with an exported single still image. */
private async void verify_selected_frame_export (DecoderRegistry registry, ImageDocument frame,
                                                 string format = "png") throws Error {
    var settings = new ConversionOptions (format == "webp" ? ImageFormat.WEBP : ImageFormat.PNG);
    settings.sample_depth = format == "webp" ? SampleDepth.BIT_8 : SampleDepth.BIT_16;
    settings.compression = CompressionPolicy.LOSSLESS;
    settings.metadata_policy = MetadataPolicy.REMOVE;
    var destination = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
        "selected-frame." + format));
    try {
        yield new ImageConverter ().convert_document (frame, destination, settings);
        var result = yield registry.open (new ImageSource (destination));
        assert (!result.animated && result.page_count == 1 && result.frame_count == 1);
        assert (result.width == frame.width && result.height == frame.height);
        for (var x = 0; x < int.min (2, frame.width); x++) {
            var alpha = sample_float_channel (frame.preview, x, 3);
            assert (Math.fabs (sample_float_channel (result.preview, x, 3) - alpha) < 0.005);
            if (alpha > 0.01f) {
                for (var channel = 0; channel < 3; channel++) {
                    assert (Math.fabs (sample_float_channel (result.preview, x, channel) -
                        sample_float_channel (frame.preview, x, channel)) < 0.01);
                }
            }
        }
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

/** Exercises selected-frame fallback export with compatible or removed metadata. */
private async void verify_fallback_metadata (DecoderRegistry registry, ImageDocument frame)
                                            throws Error {
    var settings = new ConversionOptions (ImageFormat.PNG);
    settings.color_space = ConversionColorSpace.SRGB;
    var converter = new ImageConverter ();
    var directory = DirUtils.make_tmp ("imagekit-fallback-metadata-XXXXXX");
    var destination = File.new_for_path (Path.build_filename (directory, "frame.png"));
    var original = yield frame.source.file.load_bytes_async (null, null);
    try {
        foreach (var policy in new MetadataPolicy[] { MetadataPolicy.PRESERVE, MetadataPolicy.REMOVE }) {
            settings.metadata_policy = policy;
            yield converter.convert_document (frame, destination, settings);
            var metadata = new GExiv2.Metadata ();
            assert (metadata.open_path (destination.get_path ()));
            var tags = metadata.get_exif_tags ();
            assert (("Exif.Image.Artist" in tags) == (policy == MetadataPolicy.PRESERVE));
            assert (("Exif.GPSInfo.GPSLatitude" in tags) == (policy == MetadataPolicy.PRESERVE));
            if (policy == MetadataPolicy.PRESERVE) {
                assert (metadata.try_get_tag_string ("Exif.Image.Artist") == "ImageKit fixture");
            }
            var decoded = yield registry.open (new ImageSource (destination));
            assert (!decoded.animated && decoded.width == frame.width && decoded.height == frame.height);
            assert (Math.fabs (sample_float_channel (decoded.preview, 0, 0) -
                sample_float_channel (frame.preview, 0, 0)) < 0.01);
        }
        assert ((yield frame.source.file.load_bytes_async (null, null)).compare (original) == 0);
    } finally {
        FileUtils.unlink (destination.get_path ());
        DirUtils.remove (directory);
    }
}

/** Checks complete animation conversion, original timing, cancellation and selected stills. */
private async void verify_animation_export (DecoderRegistry registry, ImageDocument document,
                                            string format, bool extract) throws Error {
    var converter = new ImageConverter ();
    var settings = new ConversionOptions (format == "webp" ? ImageFormat.WEBP : ImageFormat.GIF);
    settings.sample_depth = SampleDepth.BIT_8;
    settings.dynamic_range = DynamicRangePolicy.SDR;
    settings.color_space = ConversionColorSpace.SRGB;
    settings.metadata_policy = MetadataPolicy.REMOVE;
    if (format == "webp") {
        settings.compression = CompressionPolicy.LOSSLESS;
    } else {
        settings.alpha_policy = AlphaPolicy.COMPOSITE;
    }
    var directory = DirUtils.make_tmp ("imagekit-animation-test-XXXXXX");
    var destination = File.new_for_path (Path.build_filename (directory, "sequence." + format));
    try {
        yield converter.convert_document (document, destination, settings, ConversionScope.COMPLETE);
        var result = yield registry.open (new ImageSource (destination));
        assert (result.animated && result.frame_count == document.frame_count);
        assert (result.width == document.width && result.height == document.height);
        assert (result.loop_count == document.loop_count);
        for (var index = 0; index < document.frame_count; index++) {
            var expected = yield document.open_frame (index);
            var actual = yield result.open_frame (index);
            assert (actual.frame_duration_us == expected.frame_duration_us);
            var alpha = sample_float_channel (expected.preview, 0, 3);
            assert (Math.fabs (sample_float_channel (actual.preview, 0, 3) - alpha) < 0.005);
            if (alpha > 0.01f) {
                for (var channel = 0; channel < 3; channel++) {
                    assert (Math.fabs (sample_float_channel (actual.preview, 0, channel) -
                        sample_float_channel (expected.preview, 0, channel)) < 0.025);
                }
            }
            if (extract) {
                yield verify_selected_frame_export (registry, expected);
            }
        }
        var before = yield destination.load_bytes_async (null, null);
        var stop = new Cancellable ();
        stop.cancel ();
        try {
            yield converter.convert_document (document, destination, settings, ConversionScope.COMPLETE, stop);
            assert_not_reached ();
        } catch (IOError.CANCELLED error) {
            // A canceled sequence must not replace its destination.
        }
        assert ((yield destination.load_bytes_async (null, null)).compare (before) == 0);
    } finally {
        FileUtils.unlink (destination.get_path ());
        DirUtils.remove (directory);
    }
}

/** Verifies the new APNG/AVIF timing, HDR and independent-frame round trips. */
private async void verify_extended_animation (DecoderRegistry registry, ImageDocument document,
                                              string format, bool hdr) throws Error {
    var encoder = new ImageConverter ();
    var options = new ConversionOptions (new FormatRegistry ().infer_output (File.new_for_path ("sequence." + format)));
    options.metadata_policy = MetadataPolicy.REMOVE;
    options.dynamic_range = hdr ? DynamicRangePolicy.HDR : DynamicRangePolicy.SDR;
    options.color_space = hdr ? ConversionColorSpace.SOURCE : ConversionColorSpace.SRGB;
    options.sample_depth = format == "avif" || format == "heif" ? SampleDepth.BIT_12 : SampleDepth.BIT_16;
    if (format == "jxl") {
        options.compression = CompressionPolicy.LOSSLESS;
    }
    if (format == "heif") {
        // The independent 64-pixel input respects the minimum coding-block size.

        options.quality = 100;
    }
    var directory = DirUtils.make_tmp ("imagekit-sequence-test-XXXXXX");
    var target = File.new_for_path (Path.build_filename (directory, "sequence." + format));
    try {
        stderr.printf ("Qualifying %s animation (%s, %d-bit)\n",
            format, hdr ? "HDR" : "SDR", (int) options.sample_depth);
        yield encoder.convert_document (document, target, options, ConversionScope.COMPLETE);
        var result = yield registry.open (new ImageSource (target));
        assert (result.animated && result.hdr == hdr && result.frame_count == document.frame_count);
        assert (result.loop_count == document.loop_count && result.source_bit_depth == (int) options.sample_depth);
        var timing = yield result.read_frame_durations ();
        var original_timing = yield document.read_frame_durations ();
        assert (timing.length == original_timing.length);
        int64 timestamp = 0;
        for (var index = 0; index < timing.length; index++) {
            assert (timing[index] == original_timing[index]);
            var frame = yield result.open_frame (index);
            assert (frame.frame_duration_us == timing[index]);
            assert (frame.frame_timestamp_us == timestamp);
            timestamp += timing[index];
            var expected = yield document.open_frame (index);
            for (var channel = 0; channel < 4; channel++) {
                assert (Math.fabs (sample_float_channel (frame.preview, 0, channel) -
                    sample_float_channel (expected.preview, 0, channel)) < 0.10);
            }
        }
        if (format == "png") {
            assert (result.decoder == "apng-native");
        } else if (format == "jxl") {
            assert (result.decoder == "jxl-sequence-native");
        } else if (format == "heif") {
            assert (result.decoder == "libheif-sequence");
        }
        if (hdr) {
            var parser = new Json.Parser ();
            for (var index = 0; index < 2; index++) {
                var frame = yield result.open_frame (index);
                parser.load_from_data (frame.metadata.json);
                var details = parser.get_root ().get_object ().get_object_member ("image-details");
                assert (!details.has_member ("hdr-mastering-max-nits"));
                assert (!details.has_member ("hdr-max-cll-nits"));
            }
        }
    } finally {
        FileUtils.unlink (target.get_path ());
        DirUtils.remove (directory);
    }
}

/** Checks ordinary HDR sequence conversion derives metadata from independent source frames. */
private async void verify_automatic_sequence_metadata (DecoderRegistry registry, string fixture,
                                                      bool heif, bool avif) throws Error {
    var document = yield registry.open (new ImageSource (File.new_for_path (fixture)));
    assert (document.hdr && document.animated && document.frame_count == 2);
    var directory = DirUtils.make_tmp ("imagekit-automatic-sequence-XXXXXX");
    try {
        foreach (var format in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF }) {
            if ((format == ImageFormat.HEIF && !heif) || (format == ImageFormat.AVIF && !avif)) {
                continue;
            }
            var target = File.new_for_path (Path.build_filename (directory, format == ImageFormat.PNG ? "result.png" :
                format == ImageFormat.HEIF ? "result.heic" : "result.avif"));
            try {
                var options = new ConversionOptions (format);
                yield new ImageConverter ().convert_document (document, target, options, ConversionScope.COMPLETE);
                var result = yield registry.open (new ImageSource (target));
                assert (result.hdr && result.animated && result.frame_count == 2);
                for (var index = 0; index < 2; index++) {
                    var frame = yield result.open_frame (index);
                    var parser = new Json.Parser ();
                    parser.load_from_data (frame.metadata.json);
                    var details = parser.get_root ().get_object ().get_object_member ("image-details");
                    assert (details.get_double_member ("hdr-mastering-max-nits") == 1000);
                    assert (details.get_double_member ("hdr-max-cll-nits") > 0);
                    assert (details.get_double_member ("hdr-max-fall-nits") > 0);
                }
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
    } finally {
        DirUtils.remove (directory);
    }
}

private async void verify_srgb16_fallback (DecoderRegistry registry, string directory) throws Error {
    var options = new DecodeOptions ();
    options.required_capabilities |= ImageCapabilities.COLOR_MANAGED;
    string[] layouts = { "rgb", "rgba", "gray", "gray-alpha" };
    for (int i = 0; i < layouts.length; i++) {
        var path = Path.build_filename (directory, "glycin-%s16.png".printf (layouts[i]));
        var source = new ImageSource (File.new_for_path (path));
        var document = yield registry.open (source, options);
        var alpha = i == 1 || i == 3;
        assert (document.decoder == "Glycin" && document.color_managed);
        assert (document.bit_depth == 16 && document.source_bit_depth == 16);
        assert (document.has_alpha == alpha && document.pixel_buffer_bit_depth == 32);
        assert (document.width == 257 && document.height == 129);
        var pixels = document.preview;
        assert (pixels.color_provenance == PixelColorProvenance.CANONICAL);
        assert (pixels.width == 257 && pixels.height == 129);
        assert (pixels.bytes.get_size () == 257 * 129 * 4 * sizeof (float));
        for (int channel = 0; channel < 4; channel++) {
            double expected = 0.21405;
            if (channel == 3) {
                expected = alpha ? 32768.0 / 65535 : 1.0;
            } else if (i < 2 && channel != 0) {
                expected = channel == 1 ? 0.05088 : 0.00516;
            }
            assert (Math.fabs (sample_float_channel (pixels, 0, channel) - expected) < 0.0001);
            float second = channel == 3 && !alpha ? 1.0f : 0.0f;
            assert (sample_float_channel (pixels, 1, channel) == second);
        }
        var crop = yield document.render_region (1, 0, 1, 1, 1);
        assert (crop.width == 1 && crop.height == 1);
        assert (sample_float_channel (crop, 0, 0) == 0);
        var hash = Checksum.compute_for_bytes (ChecksumType.SHA256, pixels.bytes);
        stdout.printf ("%s RGBA32F SHA-256 %s\n", layouts[i], hash);
    }
}

/** Verifies that fallback ICC uncertainty survives crops, mutable imports, and derived snapshots. */
private async void verify_unverified_color (ImageDocument document, string directory) throws Error {
    assert (document.preview.color_provenance == PixelColorProvenance.UNVERIFIED_ICC);
    var crop = new ImageCrop (document, PixelRegion (0, 0, document.width, document.height),
        CropRotation.CLOCKWISE_90, true);
    var pixels = yield crop.render_pixels ();
    assert (pixels.color_provenance == PixelColorProvenance.UNVERIFIED_ICC);
    var buffer = yield MutablePixelBuffer.from_crop (crop, PixelFormat.RGBA16F);
    assert (buffer.color_provenance == PixelColorProvenance.UNVERIFIED_ICC);
    var copied = MutablePixelBuffer.from_pixels (pixels, PixelFormat.RGBA16F, ImageDynamicRange.SDR);
    assert (copied.color_provenance == buffer.color_provenance);
    buffer.set_pixel (0, 0, PixelColor (0, 0, 0, 1));
    assert (buffer.snapshot ().color_provenance == buffer.color_provenance);
    assert (buffer.sample_region (PixelRegion (0, 0, buffer.width, buffer.height), 2, false)
        .color_provenance == buffer.color_provenance);
    var destination = File.new_for_path (Path.build_filename (directory, "unverified-export.png"));
    var converter = new ImageConverter ();
    var options = new ConversionOptions (ImageFormat.PNG);
    FileUtils.set_contents (destination.get_path (), "protected destination");
    var before = yield destination.load_bytes_async (null, null);
    try {
        foreach (var space in new ConversionColorSpace[] { ConversionColorSpace.SOURCE,
            ConversionColorSpace.SRGB }) {
            options.color_space = space;
            try {
                new FormatRegistry ().plan (document, options);
                assert_not_reached ();
            } catch (ImageError.COLOR_PROFILE error) {
                // An explicit profile cannot verify the original decoder output.
            }
            try {
                yield converter.convert_document (document, destination, options);
                assert_not_reached ();
            } catch (ImageError.COLOR_PROFILE error) {
                // Direct selected-document export enforces the same rule.
            }
            try {
                yield converter.convert_mutable (buffer, destination, options);
                assert_not_reached ();
            } catch (ImageError.COLOR_PROFILE error) {
                // A mutable import cannot promote unverified colors to canonical evidence.
            }
            try {
                yield converter.convert_pixels (buffer.snapshot (), ImageDynamicRange.SDR,
                    destination, options);
                assert_not_reached ();
            } catch (ImageError.COLOR_PROFILE error) {
                // Nor can a derived immutable snapshot bypass the same rule.
            }
            assert ((yield destination.load_bytes_async (null, null)).compare (before) == 0);
        }
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

/** Verifies both APNG request orders without relying on a fixed completion order. */
private async void verify_overlapping_apng (ImageDocument animation,
                                            ImageDocument first,
                                            ImageDocument second,
                                            bool reverse) throws Error {
    ImageDocument? earlier = null;
    ImageDocument? later = null;
    string? failure = null;
    int remaining = 2;
    int earlier_index = reverse ? 2 : 1;
    int later_index = reverse ? 1 : 2;
    animation.open_frame.begin (earlier_index, null, (source, result) => {
        try {
            earlier = animation.open_frame.end (result);
        } catch (Error error) {
            failure = error.message;
        }
        remaining--;
    });
    animation.open_frame.begin (later_index, null, (source, result) => {
        try {
            later = animation.open_frame.end (result);
        } catch (Error error) {
            failure = error.message;
        }
        remaining--;
    });
    while (remaining != 0) {
        var idle = new TimeoutSource (5);
        idle.set_callback (() => {
            verify_overlapping_apng.callback ();
            return Source.REMOVE;
        });
        idle.attach (MainContext.get_thread_default ());
        yield;
    }
    if (failure != null) {
        throw new IOError.FAILED ("Overlapping APNG decoding failed: %s", failure);
    }
    assert (earlier != null && later != null);
    var expected_earlier = earlier_index == 1 ? first : second;
    var expected_later = later_index == 1 ? first : second;
    assert (((ImageDocument) earlier).preview.bytes.compare (
        expected_earlier.preview.bytes) == 0);
    assert (((ImageDocument) later).preview.bytes.compare (
        expected_later.preview.bytes) == 0);
}

/** Confirms the installed texture and extended JPEG decoder capabilities. */
private async void verify_texture_catalog () throws Error {
    var entries = yield new FormatRegistry ().installed_inputs ();
    foreach (var mime in new string[] { "image/vnd-ms.dds", "image/ktx", "image/ktx2",
        "image/astc", "image/jpeg" }) {
        var found = false;
        foreach (var entry in entries) {
            if (entry.mime_type == mime) {
                assert ((entry.capabilities & ImageCapabilities.HIGH_DEPTH) != 0);
                if (mime != "image/jpeg") {
                    assert ((entry.capabilities & ImageCapabilities.HDR) != 0);
                    if (mime != "image/astc") {
                        assert ((entry.capabilities & ImageCapabilities.MULTI_IMAGE) != 0);
                    }
                }
                found = true;
            }
        }
        assert (found);
    }
}

/** Probes the forced fallback path for an optional installed source loader. */
private async bool supports_fallback (DecoderRegistry registry, ImageSource source) throws Error {
    try {
        var document = yield registry.open (source);
        return document.decoder == "Glycin";
    } catch (Error error) {
        if (error is ImageError.CODEC_MISSING || error is ImageError.UNSUPPORTED) {
            return false;
        }
        throw error;
    }
}

async void verify_decoder_selection_and_frames (string[] args) throws Error {
    var registry = new DecoderRegistry ();
    yield verify_texture_catalog ();
    var registration = new KeyFile ();
    registration.load_from_file (args[9], KeyFileFlags.NONE);
    var registered = registration.get_string_list ("Thumbnailer Entry", "MimeType");
    var advertised = yield registry.thumbnail_mime_types ();
    foreach (var mime in registered) {
        assert (mime in advertised);
    }

    int[] corner = { 4, 1, 5, 6, 4, 6, 5, 1 };
    for (int i = 0; i < 8; i++) {
        var path = Path.build_filename (Path.get_dirname (args[2]), "orientation-%d.tiff".printf (i + 1));
        var oriented = yield registry.open (new ImageSource (File.new_for_path (path)));
        assert (oriented.width == (i < 4 ? 3 : 2) && oriented.height == (i < 4 ? 2 : 3));
        for (int channel = 0; channel < 3; channel++) {
            assert ((sample_float_channel (oriented.preview, 0,
                channel) > 0.9f) == ((corner[i] & (4 >> channel)) != 0));
        }
    }
    var generated_directory = Path.get_dirname (args[1]);
    foreach (var name in new string[] {
        "navigation.jpg", "still.webp", "jpeg2000.jp2", "animated.gif", "animated.webp"
    }) {
        var file = File.new_for_path (Path.build_filename (generated_directory, name));
        var info = yield file.query_info_async (FileAttribute.STANDARD_SIZE, 0);
        if (name == "jpeg2000.jp2" && info.get_size () == 0) {
            stdout.printf ("Optional JPEG 2000 encoder unavailable for generated fixture\n");
            continue;
        }
        var decoded = yield registry.open (new ImageSource (file));
        assert (decoded.width == 8 && decoded.height == 8);
        // JPEG permits quantization error. The other fixtures are lossless.
        double tolerance = name.has_suffix (".jpg") ? 0.035 : 0.0005;
        assert (Math.fabs (sample_float_channel (decoded.preview, 0, 0) - 1) < tolerance);
        assert (Math.fabs (sample_float_channel (decoded.preview, 0, 1)) < tolerance);
        assert (Math.fabs (sample_float_channel (decoded.preview, 0, 2)) < tolerance);
        assert (sample_float_channel (decoded.preview, 0, 3) == 1);
        if (name.has_prefix ("animated")) {
            assert (decoded.animated && decoded.frame_count == 3);
            var green = yield decoded.open_frame (1);
            assert (sample_float_channel (green.preview, 0, 1) > 0.99f &&
                sample_float_channel (green.preview, 0, 0) < 0.01f);
            yield verify_selected_frame_export (registry, green,
                name.has_suffix (".webp") ? "webp" : "png");
            yield verify_animation_export (registry, decoded,
                name.has_suffix (".webp") ? "gif" : "webp", name.has_suffix (".gif"));
            if (name.has_suffix (".gif")) {
                var conversion_source = yield registry.open (new ImageSource (File.new_for_path (
                    Path.build_filename (Path.get_dirname (args[5]), "sequence-conversion.gif"))));
                yield verify_automatic_sequence_metadata (registry,
                    Path.build_filename (Path.get_dirname (args[5]), "tagged-hdr-animation.png"),
                    args[7] != "", args[6] == "avif");
                yield verify_extended_animation (registry, conversion_source, "png", false);
                yield verify_extended_animation (registry, conversion_source, "png", true);
                yield verify_extended_animation (registry, conversion_source, "jxl", false);
                yield verify_extended_animation (registry, conversion_source, "jxl", true);
                if (args[7] != "") {
                    yield verify_extended_animation (registry, conversion_source, "heif", false);
                    yield verify_extended_animation (registry, conversion_source, "heif", true);
                }
                if (args[6] == "avif") {
                    yield verify_extended_animation (registry, conversion_source, "avif", true);
                }
            }
        }
    }
    var sequence = new ImageSource (File.new_for_path (args[5]));
    try {
        var still = yield registry.open (sequence);
        if (still.animated) {
            assert (still.frame_count == 2 && still.page_count == 1 && still.loop_count == 0);
            assert (still.timed_sequence && still.frame_timestamp_us == 0 && still.frame_duration_us == 70000);
            assert (sample_float_channel (still.preview, 0, 0) > 0.9f);
            var next = yield still.open_frame (1);
            assert (next.frame == 1 && next.frame_timestamp_us == 70000 && next.frame_duration_us == 160000);
            assert (sample_float_channel (next.preview, 0, 1) > 0.9f &&
                sample_float_channel (next.preview, 0, 0) < 0.05f);
            yield verify_selected_frame_export (registry, next);
        } else {
            assert (args[6] != "avif");
            assert (still.timed_sequence && still.page_count == 1);
            assert (still.warning.contains ("still preview"));
            stdout.printf ("AVIF sequence: installed decoder supplies a still preview\n");
        }
    } catch (Error error) {
        if (args[6] == "avif") {
            throw error;
        }
        if (!(error is ImageError.CODEC_MISSING) && !(error is ImageError.UNSUPPORTED)) {
            throw error;
        }
        stdout.printf ("AVIF sequence: no compatible decoder installed\n");
    }
    if (args[6] == "avif") {
        var options = new DecodeOptions ();
        options.required_capabilities |= ImageCapabilities.HDR | ImageCapabilities.HIGH_DEPTH |
            ImageCapabilities.COLOR_MANAGED | ImageCapabilities.ANIMATION;
        var hdr = yield registry.open (new ImageSource (File.new_for_path (args[8])), options);
        assert (hdr.hdr && hdr.bit_depth == 10 && hdr.frame_count == 2);
        assert (sample_float_channel (hdr.preview, 0, 0) > 1.0f);
        var second_hdr = yield hdr.open_frame (1);
        assert (second_hdr.bit_depth == 10 && sample_float_channel (second_hdr.preview, 0, 1) > 1.0f);
        var sdr = yield second_hdr.render_region (0, 0, second_hdr.width, second_hdr.height, 8, true);
        assert (sample_float_channel (sdr, 0, 1) <= 1.001f);
    }
    if (args[7] != "") {
        var heic = yield registry.open (new ImageSource (File.new_for_path (args[7])));
        assert (heic.decoder == "libheif-sequence" && heic.frame_count == 2 && heic.loop_count == 2);
        assert (heic.width == 64 && heic.height == 64 && heic.frame_duration_us == 70000);
        var track_options = new ConversionOptions (ImageFormat.PNG);
        var track_plan = new FormatRegistry ().plan (heic, track_options, ConversionScope.COMPLETE);
        assert (track_plan.image_count == heic.frame_count && track_plan.dynamic_range == ImageDynamicRange.SDR);
        var heic_timing = yield heic.read_frame_durations ();
        assert (heic_timing.length == 2 && heic_timing[0] == 70000 && heic_timing[1] == 160000);
        assert (sample_float_channel (heic.preview, 0, 0) > 0.9f);
        var second_heic = yield heic.open_frame (1);
        assert (second_heic.frame_timestamp_us == 70000 && second_heic.frame_duration_us == 160000);
        assert (sample_float_channel (second_heic.preview, 0, 1) > 0.9f);
        var multi = yield registry.open (new ImageSource (File.new_for_path (
            Path.build_filename (Path.get_dirname (args[7]), "heic-multitrack.heic"))));
        assert (multi.frame_count == 2 && sample_float_channel (multi.preview, 0, 0) > 0.9f);
        var generated = Path.get_dirname (args[1]);
        var infinite = yield registry.open (new ImageSource (File.new_for_path (
            Path.build_filename (generated, "infinite.heic"))));
        assert (infinite.loop_count == 0 && infinite.frame_count == 2);
        assert ((yield infinite.open_frame (1)).frame_timestamp_us == 70000);
        var trimmed = yield registry.open (new ImageSource (File.new_for_path (
            Path.build_filename (generated, "trimmed.heic"))));
        assert (trimmed.frame_count == 3 && trimmed.loop_count == 1);
        assert (trimmed.frame_timestamp_us == 0 && trimmed.frame_duration_us == 20000);
        var trim_timing = yield trimmed.read_frame_durations ();
        assert (trim_timing.length == 3 && trim_timing[0] == 20000 &&
            trim_timing[1] == 35000 && trim_timing[2] == 60000);
        assert (sample_float_channel (trimmed.preview, 0, 3) == 0);
        var trim_red = yield trimmed.open_frame (1);
        assert (trim_red.frame_timestamp_us == 20000 && trim_red.frame_duration_us == 35000);
        assert (sample_float_channel (trim_red.preview, 0, 0) > 0.9f);
        var trim_green = yield trimmed.open_frame (2);
        assert (trim_green.frame_timestamp_us == 55000 && trim_green.frame_duration_us == 60000);
        assert (sample_float_channel (trim_green.preview, 0, 1) > 0.9f);
        var fractional = yield registry.open (new ImageSource (File.new_for_path (
            Path.build_filename (generated, "partial-repeat.heic"))));
        assert (fractional.frame_count == 3 && fractional.loop_count == 1);
        var tail = yield fractional.open_frame (2);
        assert (tail.frame_timestamp_us == 230000 && tail.frame_duration_us == 40000);
        assert (sample_float_channel (tail.preview, 0, 0) > 0.9f);
        foreach (var invalid in new string[] {
            "offset.heic", "invalid-timing.heic", "rate.heic", "composition.heic"
        }) {
            var source = new ImageSource (File.new_for_path (Path.build_filename (generated, invalid)));
            try {
                yield registry.open (source);
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                assert (error.message.contains ("edit list"));
            } catch (ImageError.CORRUPT error) {
                // Corrupt input is an accepted rejection for this fixture.
            }
        }
    }
    // Native high-precision delta composition must work even without Glycin.
    foreach (var name in new string[] { "delta-pq.apng", "delta-hlg.apng" }) {
        var delta_source = new ImageSource (File.new_for_path (
            Path.build_filename (Path.get_dirname (args[2]), name)));
        var first = yield registry.open (delta_source);
        assert (first.decoder == "apng-native" && first.hdr && first.source_bit_depth == 16);
        assert (first.animated && first.frame_count == 4 && first.loop_count == 3);
        assert (first.frame_duration_us == 40000 && first.frame_timestamp_us == 0);
        var durations = yield first.read_frame_durations ();
        assert (durations.length == 4 && durations[0] == 40000 && durations[1] == 70000 &&
                durations[2] == 120000 && durations[3] == 200000);
        durations[0] = 1;
        var retained_timing = yield first.read_frame_durations ();
        assert (retained_timing[0] == 40000);
        var tiny = yield first.open_preview_index (1, 1);
        assert (tiny == (yield first.open_preview_index (1, 1)));
        assert (tiny.preview.width <= 1 && tiny.preview.height <= 1);

        assert (sample_float_channel (first.preview, 2, 3) < 0.001f);
        var blended = yield first.open_frame (1);
        assert (blended.frame_timestamp_us == 40000 && blended.frame_duration_us == 70000);
        assert (blended == (yield first.open_frame (1)) && blended != tiny);
        assert (sample_float_channel (blended.preview, 1, 0) >
            sample_float_channel (first.preview, 1, 0));
        var restored = yield first.open_frame (2);
        assert (Math.fabs (sample_float_channel (restored.preview, 1, 0) -
            sample_float_channel (first.preview, 1, 0)) < 0.001);
        var cleared = yield first.open_frame (3);
        assert (cleared.frame_timestamp_us == 230000 && cleared.frame_duration_us == 200000);
        assert (sample_float_channel (cleared.preview, 0, 3) < 0.001f);
        assert (sample_float_channel (cleared.preview, 2, 3) > 0.999f);
        // Complete conversion visits PREVIOUS and BACKGROUND frames in one worker.
        var settings = new ConversionOptions (ImageFormat.PNG);
        settings.dynamic_range = DynamicRangePolicy.HDR;
        settings.sample_depth = SampleDepth.BIT_16;
        settings.metadata_policy = MetadataPolicy.REMOVE;
        var output_directory = DirUtils.make_tmp ("imagekit-apng-range-XXXXXX");
        var output = File.new_for_path (Path.build_filename (output_directory, "range.png"));
        try {
            yield new ImageConverter ().convert_document (first, output, settings, ConversionScope.COMPLETE);
            var range = yield registry.open (new ImageSource (output));
            assert (range.frame_count == 4 && range.hdr && range.loop_count == 3);
            assert (range.frame_duration_us == 40000);
            var last = yield range.open_frame (3);
            assert (last.frame_timestamp_us == 230000 && last.frame_duration_us == 200000);
            assert (sample_float_channel (last.preview, 0, 3) < 0.001f);
            assert (sample_float_channel (last.preview, 2, 3) > 0.999f);
        } finally {
            FileUtils.unlink (output.get_path ());
            DirUtils.remove (output_directory);
        }

    }
    var apng = new ImageSource (File.new_for_path (args[2]));
    var animation = yield registry.open (apng);
    assert (animation.animated && animation.frame_count == 3 && animation.page_count == 1);
    assert (animation.frame_duration_ms == 40 && animation.loop_count == 1);
    assert (sample_float_channel (animation.preview, 0, 0) > 0.99f);

    // Native color interpretation must not depend on the fallback loader.
    var fixture_directory = Path.get_dirname (args[1]);
    var p3 = yield registry.open (new ImageSource (File.new_for_path (
        Path.build_filename (fixture_directory, "sdr-cicp.png"))));
    assert (!p3.hdr && p3.color_managed);
    assert (sample_float_channel (p3.preview, 0, 0) > 1.20f);
    assert (sample_float_channel (p3.preview, 0, 1) < -0.03f);
    assert (Math.fabs (sample_float_channel (p3.preview, 0, 3) - 128.0 / 255) < 0.002);
    var gamma = yield registry.open (new ImageSource (File.new_for_path (
        Path.build_filename (fixture_directory, "gamma.png"))));
    assert (!gamma.hdr && gamma.color_managed);
    assert (Math.fabs (sample_float_channel (gamma.preview, 0, 0) -
        Math.pow (128.0 / 255, 2)) < 0.005);
    var wide = yield registry.open (new ImageSource (File.new_for_path (
        Path.build_filename (fixture_directory, "wide.apng"))));
    assert (wide.decoder == "apng-native" && wide.color_managed && !wide.hdr);
    var mixed = yield wide.open_frame (1);
    assert (mixed.decoder == "apng-native" && mixed.frame_duration_ms == 170);
    assert (Math.fabs (sample_float_channel (mixed.preview, 0, 0) -
        sample_float_channel (wide.preview, 0, 0) * (127.0 / 255) -
        (-0.2249 * 128.0 / 255)) < 0.02);
    var disposed = yield wide.open_frame (2);
    assert (Math.fabs (sample_float_channel (disposed.preview, 0, 0) -
        sample_float_channel (wide.preview, 0, 0)) < 0.002);

    var wide_directory = DirUtils.make_tmp ("imagekit-wide-sequence-XXXXXX");
    var wide_target = File.new_for_path (Path.build_filename (wide_directory, "wide.png"));
    try {
        var converter = new ImageConverter ();
        var options = new ConversionOptions (ImageFormat.PNG);
        var plan = new FormatRegistry ().plan (wide, options, ConversionScope.COMPLETE);
        assert (plan.image_count == wide.frame_count && plan.scope == ConversionScope.COMPLETE);
        yield converter.convert (wide.source, wide_target, options, ConversionScope.COMPLETE);
        var converted = yield registry.open (new ImageSource (wide_target));
        assert (!converted.hdr && converted.color_managed && converted.frame_count == wide.frame_count);
        assert (converted.loop_count == wide.loop_count);
        var tags = new GExiv2.Metadata ();
        assert (tags.open_path (wide_target.get_path ()));
        assert (tags.try_get_tag_string ("Exif.Image.Artist") == "ImageKit fixture");
        assert ("Exif.GPSInfo.GPSLatitude" in tags.get_exif_tags ());
        for (var index = 0; index < wide.frame_count; index++) {
            var expected = yield wide.open_frame (index);
            var actual = yield converted.open_frame (index);
            assert (actual.frame_duration_us == expected.frame_duration_us);
            for (var channel = 0; channel < 4; channel++) {
                assert (Math.fabs (sample_float_channel (actual.preview, 0, channel) -
                    sample_float_channel (expected.preview, 0, channel)) < 0.01);
            }
        }
        var jxl_target = File.new_for_path (Path.build_filename (wide_directory, "wide.jxl"));
        try {
            var jxl_options = new ConversionOptions (ImageFormat.JPEG_XL);
            jxl_options.compression = CompressionPolicy.LOSSLESS;
            yield new ImageConverter ().convert_document (wide, jxl_target, jxl_options, ConversionScope.COMPLETE);
            var jxl_document = yield registry.open (new ImageSource (jxl_target));
            assert (jxl_document.frame_count == wide.frame_count &&
                jxl_document.loop_count == wide.loop_count);
            yield new ImageConverter ().convert_document (jxl_document, wide_target,
                new ConversionOptions (ImageFormat.PNG), ConversionScope.COMPLETE);
            var round_trip_tags = new GExiv2.Metadata ();
            assert (round_trip_tags.open_path (wide_target.get_path ()));
            assert (round_trip_tags.try_get_tag_string ("Exif.Image.Artist") == "ImageKit fixture");
            assert ("Exif.GPSInfo.GPSLatitude" in round_trip_tags.get_exif_tags ());
        } finally {
            FileUtils.unlink (jxl_target.get_path ());
        }
        var webp_target = File.new_for_path (Path.build_filename (wide_directory, "wide.webp"));
        try {
            var webp_options = new ConversionOptions (ImageFormat.WEBP);
            webp_options.compression = CompressionPolicy.LOSSLESS;
            var planned = new FormatRegistry ().plan (wide, webp_options, ConversionScope.COMPLETE);
            assert (planned.image_count == wide.frame_count);
            assert (webp_options.color_space == ConversionColorSpace.SOURCE);
            yield new ImageConverter ().convert_document (wide, webp_target, webp_options, ConversionScope.COMPLETE);
            var webp_document = yield registry.open (new ImageSource (webp_target));
            assert (webp_document.color_managed && webp_document.frame_count == wide.frame_count &&
                webp_document.loop_count == wide.loop_count);
            yield new ImageConverter ().convert_document (webp_document, wide_target,
                new ConversionOptions (ImageFormat.PNG), ConversionScope.COMPLETE);
            var webp_tags = new GExiv2.Metadata ();
            assert (webp_tags.open_path (wide_target.get_path ()));
            assert (webp_tags.try_get_tag_string ("Exif.Image.Artist") == "ImageKit fixture");
            assert ("Exif.GPSInfo.GPSLatitude" in webp_tags.get_exif_tags ());
            for (var index = 0; index < wide.frame_count; index++) {
                var expected = yield wide.open_frame (index);
                var actual = yield webp_document.open_frame (index);
                assert (actual.frame_duration_us == expected.frame_duration_us);
                for (var channel = 0; channel < 4; channel++) {
                    assert (Math.fabs (sample_float_channel (actual.preview, 0, channel) -
                        sample_float_channel (expected.preview, 0, channel)) < 0.035);
                }
            }
            webp_options.metadata_policy = MetadataPolicy.REMOVE;
            yield new ImageConverter ().convert_document (wide, webp_target, webp_options, ConversionScope.COMPLETE);
            var private_webp = yield registry.open (new ImageSource (webp_target));
            yield new ImageConverter ().convert_document (private_webp, wide_target,
                new ConversionOptions (ImageFormat.PNG), ConversionScope.COMPLETE);
            assert (webp_tags.open_path (wide_target.get_path ()));
            assert (!("Exif.Image.Artist" in webp_tags.get_exif_tags ()));
            assert (!("Exif.GPSInfo.GPSLatitude" in webp_tags.get_exif_tags ()));
        } finally {
            FileUtils.unlink (webp_target.get_path ());
        }
        var private_options = new ConversionOptions (ImageFormat.PNG);
        private_options.metadata_policy = MetadataPolicy.REMOVE;
        yield new ImageConverter ().convert_document (wide, wide_target, private_options, ConversionScope.COMPLETE);
        var private_tags = new GExiv2.Metadata ();
        assert (private_tags.open_path (wide_target.get_path ()));
        assert (!("Exif.Image.Artist" in private_tags.get_exif_tags ()));
        assert (!("Exif.GPSInfo.GPSLatitude" in private_tags.get_exif_tags ()));
        var private_animation = yield registry.open (new ImageSource (wide_target));
        assert (private_animation.frame_count == wide.frame_count &&
            private_animation.loop_count == wide.loop_count);
    } finally {
        FileUtils.unlink (wide_target.get_path ());
        DirUtils.remove (wide_directory);
    }

    var qoi = new ImageSource (File.new_for_path (args[1]));
    Environment.set_variable ("IMAGEKIT_TEST_DECODE_FAULT", args[4], true);
    try {
        var fallback = yield registry.open (qoi);
        assert (fallback.decoder == "Glycin");
    } catch (Error error) {
        if (args[3] == "enabled" || !(error is ImageError.CODEC_MISSING || error is ImageError.UNSUPPORTED)) {
            throw error;
        }
        stdout.printf ("Glycin loader unavailable; native APNG metadata passed\n");
        return;
    } finally {
        Environment.unset_variable ("IMAGEKIT_TEST_DECODE_FAULT");
    }
    var directory = Path.get_dirname (args[1]);
    var color_options = new DecodeOptions ();
    color_options.required_capabilities |= ImageCapabilities.COLOR_MANAGED | ImageCapabilities.HIGH_DEPTH;
    var png_p3 = new ImageSource (File.new_for_path (Path.build_filename (directory, "profiled.png")));
    var tiff_p3 = new ImageSource (File.new_for_path (Path.build_filename (directory, "profiled.tiff")));
    var native_p3 = yield registry.open (png_p3, color_options);
    var native_tiff = yield registry.open (tiff_p3, color_options);
    assert (native_p3.color_managed && native_p3.source_bit_depth == 16);
    float[] reference = { 0.18f, 0.32f, 0.12f };
    for (int channel = 0; channel < 3; channel++) {
        assert (Math.fabs (sample_float_channel (native_p3.preview, 0, channel) - reference[channel]) < 0.005);
        assert (Math.fabs (sample_float_channel (native_tiff.preview, 0,
            channel) - reference[channel]) < 0.005);
    }
    Environment.set_variable ("IMAGEKIT_TEST_DECODE_FAULT", args[4], true);
    if (yield supports_fallback (registry, png_p3)) {
        yield verify_srgb16_fallback (registry, directory);
        var fallback_p3 = yield registry.open (png_p3);
        assert (fallback_p3.decoder == "Glycin" && fallback_p3.bit_depth == 16);
        assert (!fallback_p3.color_managed && fallback_p3.color_diagnostic.contains ("ICC"));
        yield verify_unverified_color (fallback_p3, directory);
        for (int channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample_float_channel (fallback_p3.preview, 0,
                channel) - reference[channel]) < 0.01);
        }
        var adobe = new ImageSource (File.new_for_path (Path.build_filename (directory, "adobe.png")));
        var fallback_adobe = yield registry.open (adobe);
        assert (fallback_adobe.decoder == "Glycin" && fallback_adobe.bit_depth == 16);
        for (int channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample_float_channel (fallback_adobe.preview, 0,
                channel) - reference[channel]) < 0.01);
        }
        var gray = new ImageSource (File.new_for_path (Path.build_filename (directory, "gray-profile.png")));
        var fallback_gray = yield registry.open (gray);
        assert (fallback_gray.decoder == "Glycin" && fallback_gray.bit_depth == 16);
        for (int channel = 0; channel < 3; channel++) {
            assert (Math.fabs (sample_float_channel (fallback_gray.preview, 0, channel) - 0.106) < 0.01);
        }
        assert (Math.fabs (sample_float_channel (fallback_gray.preview, 0, 3) - 0.5) < 0.002);
        assert (sample_float_channel (fallback_gray.preview, 1, 3) == 0 &&
            sample_float_channel (fallback_gray.preview, 1, 0) == 0);
        var srgb = new ImageSource (File.new_for_path (Path.build_filename (directory, "srgb.png")));
        var require_color = new DecodeOptions ();
        require_color.required_capabilities |= ImageCapabilities.COLOR_MANAGED;
        var verified = yield registry.open (srgb, require_color);
        assert (verified.decoder == "Glycin" && verified.color_managed);
        assert (Math.fabs (sample_float_channel (verified.preview, 0, 0) - 0.21586) < 0.002);
        assert (Math.fabs (sample_float_channel (verified.preview, 0, 3) - 128.0 / 255) < 0.002);
        var cicp = new ImageSource (File.new_for_path (Path.build_filename (directory, "cicp.png")));
        try {
            yield registry.open (cicp);
            assert_not_reached ();
        } catch (ImageError.COLOR_PROFILE error) {
            // Strict color handling must reject this profile.
        }
        var broken = new ImageSource (File.new_for_path (Path.build_filename (directory,
            "invalid-profile.png")));
        try {
            yield registry.open (broken);
            assert_not_reached ();
        } catch (ImageError.COLOR_PROFILE error) {
            // Strict color handling must reject this profile.
        }
    }
    string[] names = { "bmp", "ico", "tga", "dds", "pgm" };
    for (int i = 0; i < names.length; i++) {
        var path = Path.build_filename (Path.get_dirname (args[1]), "fallback." + names[i]);
        var fixture = new ImageSource (File.new_for_path (path));
        if (!(yield supports_fallback (registry, fixture))) {
            continue;
        }
        var legacy = yield registry.open (fixture);
        stdout.printf ("%s: %s %dx%d\n", names[i], legacy.decoder, legacy.width, legacy.height);
        assert (legacy.decoder == "Glycin" && legacy.width == (i == 3 ? 4 : 2));
        if (i < 4) {
            assert (sample_float_channel (legacy.preview, 0, 0) > 0.95f &&
                sample_float_channel (legacy.preview, 1, 1) > 0.95f);
        } else {
            assert (Math.fabs (sample_float_channel (legacy.preview, 0, 0) - 0.0513f) < 0.002f);
            assert (sample_float_channel (legacy.preview, 0, 0) == sample_float_channel (legacy.preview, 0, 1));
        }
    }
    var first = yield registry.open (qoi);
    assert (first.decoder == "Glycin" && first.width == 2 && first.height == 1);
    assert (first.bit_depth == 8 && first.has_alpha && first.pixel_buffer_bit_depth == 32);
    assert (sample_float_channel (first.preview, 0, 0) > 0.99f);
    assert (Math.fabs (sample_float_channel (first.preview, 0, 3) - 128.0 / 255) < 0.001);
    var downscaled = yield first.render_region (0, 0, 2, 1, 1);
    assert (downscaled.width == 1 && downscaled.height == 1);
    assert (Math.fabs (sample_float_channel (downscaled, 0, 3) - (128.0 / 255 + 1) / 2) < 0.002);
    assert (Math.fabs (sample_float_channel (downscaled, 0, 0) - 128.0 / 383) < 0.002);
    assert (Math.fabs (sample_float_channel (downscaled, 0, 1) - 255.0 / 383) < 0.002);
    var crop = yield first.render_region (1, 0, 1, 1, 4);
    assert (crop.width == 1 && sample_float_channel (crop, 0, 1) > 0.99f);
    var region = PixelRegion (0, 0, first.width, first.height);
    var rotated = yield new ImageCrop (first, region, CropRotation.CLOCKWISE_90).render_preview (8);
    assert (rotated.width == 1 && rotated.height == 2);
    var mirrored = yield new ImageCrop (first, region, CropRotation.CLOCKWISE_90, false, true)
        .render_preview (8);
    assert (mirrored.width == 1 && mirrored.height == 2);
    for (var channel = 0; channel < 4; channel++) {
        assert (sample_float_channel (mirrored, 0, channel) ==
            sample_float_channel (rotated, 1, channel));
    }
    // The test launcher forces the native-missing path.
    assert ((yield registry.open (qoi)).decoder == "Glycin");
    var strict = new DecodeOptions ();
    strict.required_capabilities |= ImageCapabilities.COLOR_MANAGED;
    assert ((yield registry.open (qoi, strict)).color_managed);
    var linear_qoi = new ImageSource (File.new_for_path (Path.build_filename (directory, "linear.qoi")));
    var linear = yield registry.open (linear_qoi);
    assert (Math.fabs (sample_float_channel (linear.preview, 0, 0) - 128.0 / 255) < 0.002);
    assert (Math.fabs (sample_float_channel (linear.preview, 0, 3) - 128.0 / 255) < 0.002);
    assert (sample_float_channel (linear.preview, 1, 0) == 0);
    try {
        yield registry.open (linear_qoi, strict);
        assert_not_reached ();
    } catch (ImageError.COLOR_PROFILE error) {
        // Strict color handling must reject this profile.
    }
    var probe = yield registry.inspect (qoi);
    assert (probe.loader == first.decoder && probe.depth == first.bit_depth);
    var options = new DecodeOptions ();
    options.required_capabilities = ImageCapabilities.HDR;
    try {
        yield registry.open (qoi, options);
        assert_not_reached ();
    } catch (ImageError.UNSUPPORTED error) {
        // The fixture or requested operation may be unsupported.
    } catch (ImageError.CODEC_MISSING error) {
        // An optional codec may be unavailable.
    }
    var stop = new Cancellable ();
    stop.cancel ();
    try {
        yield registry.open (qoi, null, stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // Cancellation is the expected result for this request.
    }
    var thumbnail = yield new ThumbnailGenerator ().generate (qoi, 16);
    assert (thumbnail.get_size () > 45);
    Environment.unset_variable ("IMAGEKIT_TEST_DECODE_FAULT");

    var second = yield animation.open_frame (1);
    assert (second.frame == 1 && second.frame_duration_ms == 170);
    assert (sample_float_channel (second.preview, 0, 0) > 0.1f &&
        sample_float_channel (second.preview, 0, 1) > 0.1f);
    assert (sample_float_channel (second.preview, 1, 0) > 0.99f);
    var frame_crop = yield new ImageCrop (second, PixelRegion (0, 0, second.width, second.height),
        CropRotation.CLOCKWISE_90, false, true).render_preview (8);
    assert (frame_crop.width == second.height && frame_crop.height == second.width);
    for (var channel = 0; channel < 4; channel++) {
        assert (Math.fabs (sample_float_channel (frame_crop, 0, channel) -
            sample_float_channel (second.preview, 1, channel)) < 0.005);
    }
    yield verify_selected_frame_export (registry, second);
    yield verify_fallback_metadata (registry, second);
    // A forward frame on the same document must reuse the verified cursor.
    var advanced = yield animation.open_frame (2);
    assert (advanced.frame == 2 && advanced.frame_duration_ms == 250);
    assert (sample_float_channel (advanced.preview, 0, 0) > 0.99f &&
        sample_float_channel (advanced.preview, 1, 3) < 0.01f);
    yield verify_selected_frame_export (registry, advanced);
    yield verify_animation_export (registry, animation, "webp", false);
    // Backward seek restarts the decoder instead of reusing an advanced cursor.
    var rewound = yield animation.open_frame (0);
    assert (rewound.frame == 0 && rewound.frame_duration_ms == 40);
    assert (sample_float_channel (rewound.preview, 0, 0) > 0.99f);
    var replayed = yield animation.open_frame (1);
    assert (replayed.frame == second.frame && replayed.preview.bytes.compare (second.preview.bytes) == 0);
    // Child documents can continue forward from the same decoded session.
    var child_next = yield replayed.open_frame (2);
    assert (child_next.frame == advanced.frame &&
        child_next.preview.bytes.compare (advanced.preview.bytes) == 0);
    var canceled_frame = new Cancellable ();
    canceled_frame.cancel ();
    try {
        yield animation.open_frame (2, canceled_frame);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // A canceled request must not corrupt the active decoder cursor.
    }
    var after_cancel = yield animation.open_frame (2);
    assert (after_cancel.preview.bytes.compare (advanced.preview.bytes) == 0);

    // Exercise both initiation orders. Network/process scheduling can complete
    // either request first; pixels and subsequent seeking must remain correct.
    yield verify_overlapping_apng (animation, second, advanced, false);
    yield verify_overlapping_apng (animation, second, advanced, true);
    // A newly initiated rewind must still replace the forward cursor.
    var fresh_rewind = yield animation.open_frame (0);
    var fresh_forward = yield animation.open_frame (1);
    assert (fresh_rewind.preview.bytes.compare (rewound.preview.bytes) == 0);
    assert (fresh_forward.preview.bytes.compare (second.preview.bytes) == 0);

    var frame_options = new DecodeOptions ();
    frame_options.page = 2;
    // Use native routing for this direct APNG open, without the PNG fault backend.
    var third = yield new DecoderRegistry ().open (apng, frame_options);
    assert (third.frame == 2 && third.frame_duration_ms == 250);
    assert (sample_float_channel (third.preview, 0, 0) > 0.99f &&
        sample_float_channel (third.preview, 0, 1) < 0.01f);
    assert (sample_float_channel (third.preview, 1, 3) < 0.01f);
}

int main (string[] args) {
    var loop = new MainLoop ();
    int status = 0;
    verify_decoder_selection_and_frames.begin (args, (obj, result) => {
        try {
            verify_decoder_selection_and_frames.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
