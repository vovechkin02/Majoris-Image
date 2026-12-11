using ImageKit;

const uint32 PROTOCOL_SEED = 0xf4a02019u;
const int TRIAL_COUNT = 512;

void check_protocol_round_trips () {
    stderr.printf ("Worker protocol seed %#x\n", PROTOCOL_SEED);
    var random = new Rand.with_seed (PROTOCOL_SEED);
    for (int trial = 0; trial < TRIAL_COUNT; trial++) {
        int width = random.int_range (-1000000, 2000000);
        int page = random.int_range (-50000, 150000);
        int version = random.int_range (0, 3);
        var manifest = ("{\"protocol-version\":%d,\"width\":%d,\"height\":1,"
            + "\"loader\":\"test\"}").printf (version, width);
        var request = "{\"version\":%d,\"options\":{\"page\":%d}}".printf (version, page);
        if (Environment.get_variable ("IMAGEKIT_TEST_TRACE") == "1") {
            stderr.printf ("trial %d: %s / %s\n", trial, manifest, request);
        }
        var valid_manifest = version == 1 && width >= 1 && width <= 1000000;
        try {
            var probe = ImageProbe.deserialize (manifest);
            assert (valid_manifest && probe.width == width && probe.height == 1);
            assert (ImageProbe.deserialize (probe.serialize ()).width == width);
        } catch (Error error) {
            assert (!valid_manifest && error is ImageError.INVALID_RESPONSE);
        }
        var valid_request = version == 1 && page >= 0 && page <= 100000;
        try {
            var parsed = WorkerRequest.deserialize (request);
            assert (valid_request && parsed.options.page == page);
            assert (WorkerRequest.deserialize (parsed.serialize ()).options.page == page);
        } catch (Error error) {
            assert (!valid_request && error is ImageError.DECODE);
        }
    }
}

private void verify_failure_round_trips () {
    Error[] errors = {
        new ImageError.UNSUPPORTED ("Unsupported fixture"),
        new ImageError.CODEC_MISSING ("Missing fixture codec"),
        new ImageError.RAW_UNSUPPORTED ("Unsupported RAW fixture"),
        new ImageError.CORRUPT ("Corrupt fixture"),
        new ImageError.MEMORY ("Fixture budget exceeded"),
        new ImageError.COLOR_PROFILE ("Invalid fixture profile"),
        new ImageError.DECODE ("Fixture failed")
    };
    foreach (var error in errors) {
        var decoded = WorkerFailure.deserialize (WorkerFailure.serialize (error));
        assert (decoded.domain == error.domain && decoded.code == error.code);
        assert (decoded.message == error.message);
        assert (WorkerFailure.classify (decoded) == WorkerFailure.classify (error));
    }
    assert (WorkerFailure.classify (new ImageError.DECODER_CRASH ("Crash")) == DecodeFailure.CRASH);
    assert (WorkerFailure.classify (new IOError.TIMED_OUT ("Timeout")) == DecodeFailure.TIMEOUT);
    assert (WorkerFailure.deserialize ("{") is ImageError.DECODE);
    var policy_failure = new ImageError.EXPORT ("The selected profile is unavailable");
    assert (WorkerFailure.deserialize (WorkerFailure.serialize (policy_failure, true)) is
        ImageError.EXPORT);
    var source_failure = new ExportSourceError.CODEC_MISSING ("Missing source codec");
    assert (WorkerFailure.deserialize (WorkerFailure.serialize (source_failure), true) is
        ExportSourceError.CODEC_MISSING);
    assert (WorkerFailure.deserialize (WorkerFailure.serialize (source_failure)) is
        ImageError.CODEC_MISSING);
    assert (WorkerFailure.deserialize (WorkerFailure.serialize (
        new ExportSourceError.UNSUPPORTED ("Unsupported source")), true) is
        ExportSourceError.UNSUPPORTED);
}

/** Checks additive export settings and legacy defaults in the existing wire envelope. */
private void verify_export_policy_round_trip () {
    try {
        var legacy = WorkerRequest.deserialize ("{\"version\":1}");
        assert (legacy.transform.is_default ());
        assert (legacy.export_options.dynamic_range == "legacy");
        assert (legacy.export_options.alpha_mode == "legacy");
        var options = legacy.export_options;
        options.format = "tiff";
        options.dynamic_range = "preserve";
        options.alpha_mode = "composite";
        options.bit_depth = 0;
        options.background_red = 0.5;
        options.background_green = 0.25;
        options.background_blue = 1;
        var parsed = WorkerRequest.deserialize (legacy.serialize ());
        assert (parsed.version == 2);
        var copy = parsed.export_options;
        copy.validate ();
        assert (copy.dynamic_range == "preserve" && copy.alpha_mode == "composite");
        assert (copy.bit_depth == 0 && copy.background_red == 0.5);
        assert (copy.background_green == 0.25 && copy.background_blue == 1);
        var parser = new Json.Parser ();
        parser.load_from_data (legacy.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 1);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // A downgraded envelope must not ignore explicit policies.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Ensures selected-image requests cannot be silently accepted by legacy workers. */
private void verify_selection_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "frame";
        request.options.page = 2;
        request.sequence_frames = 3;
        request.export_options.format = "tiff";
        request.export_options.dynamic_range = "preserve";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 3 && parsed.export_selection == "frame");
        assert (parsed.options.page == 2 && parsed.sequence_frames == 3);
        assert (parsed.export_options.dynamic_range == "preserve");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 2);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Old request versions cannot carry a selected image.
        }
        node.get_object ().set_int_member ("version", 3);
        node.get_object ().get_object_member ("options").remove_member ("page");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Even frame zero must be selected explicitly.
        }
        node.get_object ().get_object_member ("options").set_int_member ("page", 2);
        node.get_object ().set_string_member ("export-selection", "invalid");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Selection kind must be one of the supported wire tokens.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Validates animation protocol isolation and explicit frame selection. */
private void verify_animation_round_trip () {
    try {
        var gif = EncoderFormat.lookup ("gif");
        var webp = EncoderFormat.lookup ("webp");
        gif.validate_delay (100);
        webp.validate_delay (15);
        try {
            gif.validate_delay (15);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // The GIF timebase cannot represent a fractional centisecond.
        }
        var request = new WorkerRequest ();
        request.export_selection = "animation";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 4 && parsed.export_selection == "animation");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 3);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // A selected-still worker cannot silently accept animation output.
        }
        node.get_object ().set_int_member ("version", 4);
        node.get_object ().remove_member ("export-selection");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Version 4 requires the explicit animation token.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Exercises sequence-only settings and rejects protocol downgrade. */
private void verify_sequence_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "sequence";
        request.export_options.format = "png";
        request.export_options.dynamic_range = "hdr";
        request.export_options.hdr_representation = "pq";
        request.export_options.profile = "rec2020";
        request.export_options.metadata = "remove-all";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 7 && parsed.export_selection == "sequence");
        assert (parsed.export_options.hdr_representation == "pq");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 5);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // An older HDR worker must not interpret a sequence as a still.
        }
        var gif = EncoderFormat.lookup ("gif");
        var options = new EncoderSettings ();
        options.set_timing_mode (SequenceTiming.NEAREST);
        assert (gif.sequence_delay (15000, options) == 20);
        assert (gif.sequence_delay (1000, options) == 10);
        options.set_timing_mode (SequenceTiming.CONSTANT);
        options.sequence_duration_ms = 40;
        assert (gif.sequence_delay (15000, options) == 40);
        options.set_timing_mode (SequenceTiming.EXACT);
        try {
            gif.sequence_delay (15000, options);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Exact timing does not round silently.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Ensures explicit luminance and representation cannot be ignored by older workers. */
private void verify_hdr_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "frame";
        request.options.page = 1;
        var options = request.export_options;
        options.format = "avif";
        options.dynamic_range = "hdr";
        options.hdr_representation = "pq";
        options.reference_white_nits = 250;
        options.peak_luminance_nits = 2000;
        options.bit_depth = 10;
        options.metadata = "remove-all";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 5 && parsed.options.page == 1);
        assert (parsed.export_options.hdr_representation == "pq");
        assert (parsed.export_options.reference_white_nits == 250);
        assert (parsed.export_options.peak_luminance_nits == 2000);
        parsed.export_options.validate ();
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 3);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // HDR requests must not be accepted as legacy selected-image requests.
        }
        node.get_object ().set_int_member ("version", 5);
        node.get_object ().get_object_member ("export-options")
            .remove_member ("reference-white-nits");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Required policy fields cannot be silently omitted.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks extended HDR settings and rejects older or incomplete wire requests. */
private void verify_extended_hdr_round_trip () {
    try {
        var request = new WorkerRequest ();
        var options = request.export_options;
        options.format = "png";
        options.dynamic_range = "hdr";
        options.hdr_representation = "hlg";
        options.peak_luminance_nits = 600;
        options.hdr_gamut_policy = "compress";
        options.mastering_display = "display-p3";
        options.mastering_min_nits = 0.0005;
        options.mastering_max_nits = 1000;
        options.max_cll_nits = 500;
        options.max_fall_nits = 150;
        options.metadata = "remove-all";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 8 && parsed.export_options.peak_luminance_nits == 600);
        assert (parsed.export_options.hdr_gamut_policy == "compress");
        assert (parsed.export_options.mastering_display == "display-p3");
        assert (parsed.export_options.max_fall_nits == 150);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 5);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Extended policies must fail closed on old versions.
        }
        node.get_object ().set_int_member ("version", 8);
        node.get_object ().get_object_member ("export-options").remove_member ("max-fall-nits");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Required metadata fields cannot be silently defaulted.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Ensures untimed collections cannot be interpreted as old timed sequence requests. */
private void verify_collection_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "collection";
        request.export_options.format = "heif";
        request.export_options.dynamic_range = "hdr";
        request.export_options.hdr_representation = "pq";
        request.export_options.profile = "rec2020";
        request.export_options.bit_depth = 10;
        request.export_options.metadata = "remove-all";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 9 && parsed.export_selection == "collection");
        assert (parsed.export_options.hdr_representation == "pq");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 7);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // A timed sequence worker must fail closed.
        }
        request.options.page = 1;
        try {
            WorkerRequest.deserialize (request.serialize ());
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Collection assembly must not select a staged page.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Verifies range requests fail closed when a version or count is removed. */
private void verify_apng_range_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "range";
        request.options.page = 2;
        request.sequence_frames = 3;
        request.hdr_hint = 0;
        request.export_options.format = "png";
        request.export_options.metadata = "remove-all";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 10 && parsed.export_selection == "range");
        assert (parsed.options.page == 2 && parsed.sequence_frames == 3);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 3);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Legacy selection cannot reinterpret a range.
        }
        node.get_object ().set_int_member ("version", 10);
        node.get_object ().remove_member ("sequence-frames");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Missing counts cannot be defaulted.
        }
        request.options.page = 1023;
        try {
            WorkerRequest.deserialize (request.serialize ());
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // The range crosses the bounded native canvas index.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Requires version 11 and explicit policy flags for source metadata retention. */
private void verify_source_metadata_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "page";
        request.options.page = 2;
        request.export_options.format = "tiff";
        request.export_options.metadata = "preserve";
        request.export_options.retain_page_metadata = true;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 11 && parsed.export_options.retain_page_metadata);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 3);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Old workers cannot silently omit page metadata.
        }
        node.get_object ().set_int_member ("version", 11);
        node.get_object ().get_object_member ("export-options")
            .remove_member ("retain-hdr-mastering");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Both explicit policy fields are mandatory.
        }
        request.export_selection = "none";
        request.options.page = 0;
        request.export_options.retain_page_metadata = false;
        request.export_options.format = "png";
        request.export_options.metadata = "remove-all";
        request.export_options.dynamic_range = "hdr";
        request.export_options.hdr_representation = "pq";
        request.export_options.retain_hdr_mastering = true;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 11 && parsed.export_options.retain_hdr_mastering);
        request.export_options.format = "tiff";
        request.export_selection = "page";
        request.options.page = 2;
        request.export_options.max_cll_nits = -1;
        request.export_options.max_fall_nits = -1;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 11 && parsed.export_options.retain_hdr_mastering &&
            parsed.processing_options.measures_hdr_light () && parsed.options.page == 2);
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Round-trips native HDR sequence retention without accepting staged index overrides. */
private void verify_hdr_sequence_retention () {
    try {
        foreach (var format in new string[] { "png", "heif", "avif" }) {
            var request = new WorkerRequest ();
            request.export_selection = "sequence";
            var options = request.export_options;
            options.format = format;
            options.dynamic_range = "hdr";
            options.hdr_representation = "pq";
            options.profile = "rec2020";
            options.bit_depth = format == "png" ? 16 : 10;
            options.metadata = "remove-all";
            options.retain_hdr_mastering = true;
            var parsed = WorkerRequest.deserialize (request.serialize ());
            assert (parsed.version == 11 && parsed.export_selection == "sequence");
            assert (parsed.export_options.retain_hdr_mastering &&
                parsed.export_options.format == format);
            var parser = new Json.Parser ();
            parser.load_from_data (request.serialize ());
            parser.get_root ().get_object ().get_object_member ("export-options")
                .remove_member ("retain-hdr-mastering");
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // The retention policy must be explicit on the wire.
            }
            request.options.page = 1;
            try {
                WorkerRequest.deserialize (request.serialize ());
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // Staged sequences must not select a source page.
            }
            request.options.page = 0;
            request.export_selection = "animation";
            try {
                WorkerRequest.deserialize (request.serialize ());
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // The legacy animation route cannot retain mastering metadata.
            }
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Ensures static item metadata and retention require the explicit collection wire version. */
private void verify_hdr_collection_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "collection";
        var options = request.export_options;
        options.format = "avif";
        options.dynamic_range = "hdr";
        options.hdr_representation = "pq";
        options.profile = "rec2020";
        options.bit_depth = 10;
        options.metadata = "remove-all";
        options.mastering_display = "display-p3";
        options.mastering_min_nits = 0.005;
        options.mastering_max_nits = 1000;
        options.max_cll_nits = 800;
        options.max_fall_nits = 200;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 13 && parsed.export_options.max_cll_nits == 800);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var root = parser.get_root ().get_object ();
        root.set_int_member ("version", 9);
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Old collection requests cannot drop the item metadata policy.
        }
        options.mastering_display = "none";
        options.mastering_min_nits = 0;
        options.mastering_max_nits = 0;
        options.retain_hdr_mastering = true;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 13 && parsed.export_options.retain_hdr_mastering);
        parser.load_from_data (request.serialize ());
        parser.get_root ().get_object ().get_object_member ("export-options")
            .remove_member ("retain-hdr-mastering");
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Retention cannot default to false while preserving the other metadata fields.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Ensures automatic trimming is versioned even when combined with selected HDR export. */
private void verify_crop_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.transform.version = 3;
        request.transform.straighten_crop = true;
        request.transform.angle = -12;
        request.export_selection = "frame";
        request.options.page = 1;
        request.export_options.format = "avif";
        request.export_options.dynamic_range = "hdr";
        request.export_options.hdr_representation = "pq";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 6 && parsed.options.page == 1);
        assert (parsed.transform.straighten_crop && parsed.transform.angle == -12);
        assert (parsed.export_options.hdr_representation == "pq");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().set_int_member ("version", 5);
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Older workers must not silently drop the trim policy.
        }
        node.get_object ().set_int_member ("version", 6);
        node.get_object ().get_object_member ("transform").remove_member ("straighten-crop");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Explicit version six requires an explicit trim field.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Requires explicit version-twelve HLG parameters and rejects unsafe selection. */
private void verify_hlg_reference_display () {
    try {
        var request = new WorkerRequest ();
        request.transform.version = 4;
        request.transform.hlg_display_peak_nits = 600;
        request.transform.hlg_system_gamma = 1.1;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 12 && parsed.transform.hlg_display_peak_nits == 600);
        assert (parsed.transform.hlg_system_gamma == 1.1);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var root = parser.get_root ().get_object ();
        root.set_int_member ("version", 11);
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Older protocol versions cannot reinterpret HLG display parameters.
        }
        root.set_int_member ("version", 12);
        root.get_object_member ("transform").remove_member ("hlg-system-gamma");
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE error) {
            // Missing gamma is not an implicit default in version four.
        }
        request.export_selection = "frame";
        request.options.page = 1;
        try {
            WorkerRequest.deserialize (request.serialize ());
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // A non-still selection cannot use the explicit display transform.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Requires the matching gain-map protocol and rejects downgrade and invalid selection. */
private void verify_extended_gain_map_profiles () {
    try {
        foreach (var mode in new string[] { "gain-map-hdr-base", "gain-map-rgb",
            "gain-map-hdr-base-rgb", "gain-map-hlg-base", "gain-map-hlg-base-rgb" }) {
            var request = new WorkerRequest ();
            var hlg = mode == "gain-map-hlg-base" || mode == "gain-map-hlg-base-rgb";
            var version = hlg ? 15 : 14;
            request.export_options.format = "jxl";
            request.export_options.dynamic_range = "hdr";
            request.export_options.hdr_representation = mode;
            request.export_options.bit_depth = 0;
            request.export_options.metadata = "remove-all";
            request.export_options.profile = hlg ? "rec2020" : "srgb";
            var parsed = WorkerRequest.deserialize (request.serialize ());
            assert (parsed.version == version && parsed.export_options.hdr_representation == mode);
            assert (EncoderFormat.lookup ("jxl").resolve (parsed.processing_options, true)
                .bit_depth == 0);
            var parser = new Json.Parser ();
            parser.load_from_data (request.serialize ());
            var root = parser.get_root ().get_object ();
            root.set_int_member ("version", version - 1);
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // An older worker must not ignore a newly selected gain-map profile.
            }
            request.export_selection = "animation";
            try {
                WorkerRequest.deserialize (request.serialize ());
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // Extended authoring profiles are still-image operations.
            }
            request.export_selection = "none";
            request.transform.version = 4;
            request.transform.hlg_display_peak_nits = 600;
            request.transform.hlg_system_gamma = 1.1;
            parsed = WorkerRequest.deserialize (request.serialize ());
            assert (parsed.version == version && parsed.transform.hlg_display_peak_nits == 600);
            parser.load_from_data (request.serialize ());
            parser.get_root ().get_object ().get_object_member ("transform")
                .remove_member ("hlg-system-gamma");
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.INVALID_RECIPE error) {
                // Gain-map requests with an HLG recipe retain all version-four checks.
            }
            request.export_options.format = "exr";
            try {
                request.export_options.validate ();
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                // No other codec may silently reinterpret the JPEG XL profile.
            }
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks the environment envelope without bypassing the selected base protocol. */
private void verify_icc_environment_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.options.icc_environment = "6c65766c=0.5;61626364=-2";
        assert (request.options.copy ().icc_environment == request.options.icc_environment);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var root = parser.get_root ().get_object ();
        assert (root.get_int_member ("version") == 16 && root.get_int_member ("base-version") == 1);
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 1 && parsed.options.icc_environment == request.options.icc_environment);
        request.export_selection = "page";
        request.options.page = 2;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 3 && parsed.options.page == 2);
        assert (parsed.options.icc_environment == request.options.icc_environment);
        foreach (var invalid in new string[] {
            "{\"version\":1,\"options\":{\"icc-environment\":\"6c65766c=1\"}}",
            "{\"version\":16,\"options\":{\"icc-environment\":\"6c65766c=1\"}}",
            "{\"version\":16,\"base-version\":16,\"options\":{\"icc-environment\":\"6c65766c=1\"}}",
            "{\"version\":16,\"base-version\":1,\"options\":{\"icc-environment\":3}}",
            "{\"version\":16,\"base-version\":1,\"options\":{\"icc-environment\":\"\"}}",
            "{\"version\":16,\"base-version\":3,\"options\":{\"icc-environment\":\"6c65766c=1\"}}"
        }) {
            try {
                WorkerRequest.deserialize (invalid);
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // Reject incomplete, downgraded, or mismatched envelopes.
            }
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Preserves the material visualization envelope and rejects ambiguous policy versions. */
private void verify_icc_visualization_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.options.icc_visualization_profile = "AA==";
        request.options.icc_environment = "6c65766c=0.5";
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var root = parser.get_root ().get_object ();
        assert (root.get_int_member ("version") == 18);
        assert (root.get_int_member ("base-version") == 1);
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.options.icc_visualization_profile == "AA==");
        assert (parsed.options.copy ().icc_visualization_profile == "AA==");
        assert (parsed.options.icc_environment == request.options.icc_environment);
        request.export_selection = "page";
        request.options.page = 2;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == 3 && parsed.options.page == 2);
        foreach (var invalid in new string[] {
            "{\"version\":1,\"options\":{\"icc-visualization-profile\":\"AA==\"}}",
            "{\"version\":18,\"options\":{\"icc-visualization-profile\":\"AA==\"}}",
            "{\"version\":18,\"base-version\":1,\"options\":{\"icc-visualization-profile\":3}}",
            "{\"version\":18,\"base-version\":1,\"options\":{\"icc-visualization-profile\":\"\"}}",
            "{\"version\":18,\"base-version\":1,\"pair-primaries\":9,\"options\":{\"icc-visualization-profile\":\"AA==\"}}"
        }) {
            try {
                WorkerRequest.deserialize (invalid);
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // Reject incomplete, downgraded, or conflicting envelopes.
            }
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Rejects retired authoring envelopes and downgraded requests with legacy fields. */
private void verify_retired_pair_envelopes () {
    try {
        var request = new WorkerRequest ();
        var parser = new Json.Parser ();
        foreach (var version in new int[] { 17, 19, 20, 21, 1, 14, 15 }) {
            foreach (var field in new string[] { "pair-primaries", "pair-icc", "" }) {
                if (field == "" && version in new int[] { 1, 14, 15 }) {
                    continue;
                }
                parser.load_from_data (request.serialize ());
                var root = parser.get_root ().get_object ();
                root.set_int_member ("version", version);
                if (field == "pair-primaries") {
                    root.set_int_member (field, 12);
                } else if (field == "pair-icc") {
                    root.set_string_member (field, "AA==");
                }
                try {
                    WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                    assert_not_reached ();
                } catch (ImageError.DECODE error) {
                    assert (error.message.contains ("retired"));
                }
            }
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Rejects nonneutral retired effects before deserializing the worker recipe. */
private void verify_retired_adjustment_envelopes () {
    try {
        var parser = new Json.Parser ();
        var request = new WorkerRequest ();
        parser.load_from_data (request.serialize ());
        var root = parser.get_root ().get_object ();
        var transform = root.get_object_member ("transform");
        transform.set_double_member ("exposure", 0);
        WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
        transform.set_double_member ("exposure", 1);
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED error) {
            assert (error.message.length > 0);
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Preserves JPEG XL tone metadata without permitting old workers to ignore it. */
private void verify_jxl_tone_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_options.format = "jxl";
        request.export_options.hdr = true;
        request.export_options.hdr_representation = "pq";
        request.export_options.metadata = "remove-all";
        request.export_options.bit_depth = 16;
        request.export_options.lossless = true;
        request.export_options.jxl_min_nits = 0.5;
        request.export_options.jxl_linear_below = 0.25;
        request.export_options.jxl_relative_to_max_display = true;
        foreach (var selection in new string[] { "none", "sequence" }) {
            request.export_selection = selection;
            var serialized = request.serialize ();
            var parser = new Json.Parser ();
            parser.load_from_data (serialized);
            var root = parser.get_root ().get_object ();
            assert (root.get_int_member ("version") == 22);
            // Explicit PQ JPEG XL selects extended HDR protocol 8 before wrapping.
            assert (root.get_int_member ("base-version") == 8);
            var parsed = WorkerRequest.deserialize (serialized);
            assert (parsed.export_options.jxl_min_nits == 0.5);
            assert (parsed.export_options.jxl_linear_below == 0.25);
            assert (parsed.export_options.jxl_relative_to_max_display);
            root.set_int_member ("version", root.get_int_member ("base-version"));
            root.remove_member ("base-version");
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // A downgraded envelope must never discard explicit tone metadata.
            }
        }
        request.export_options.jxl_linear_below = 1.5;
        try {
            WorkerRequest.deserialize (request.serialize ());
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // A relative threshold must be a fraction.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Protects all supported encoder families and aliases across scope refactoring. */
private void verify_format_inventory () {
    try {
        string[] ids = { "jpeg", "png", "tiff", "webp", "avif", "heif", "jxl", "exr",
            "uhdr", "gif", "jp2", "bmp", "ico", "qoi", "tga", "dds", "pbm", "pgm", "ppm",
            "hdr", "pfm", "pam", "pcx", "xbm", "xpm", "icns", "wbmp", "farbfeld", "psd",
            "psb", "ktx", "ktx2", "astc", "j2k" };
        var formats = EncoderFormat.all ();
        assert (formats.length == ids.length);
        for (var index = 0; index < formats.length; index++) {
            assert (formats[index].id == ids[index]);
            var descriptor = EncoderFormat.lookup (ids[index]);
            assert (descriptor.kind == formats[index].kind && descriptor != formats[index]);
            assert (descriptor.extension == formats[index].extension &&
                descriptor.mime == formats[index].mime);
            assert (descriptor.sdr_depths.length == formats[index].sdr_depths.length &&
                descriptor.hdr_depths.length == formats[index].hdr_depths.length);
            foreach (var alias in descriptor.aliases) {
                assert (EncoderFormat.lookup (alias).id == descriptor.id);
            }
            assert (formats[index].sdr_depths.length > 0 || formats[index].supports_hdr ());
        }
        assert (EncoderFormat.lookup ("jpg").id == "jpeg");
        assert (EncoderFormat.lookup ("tif").id == "tiff");
        assert (EncoderFormat.lookup ("heic").id == "heif");
        assert (EncoderFormat.lookup ("pnm").id == "ppm");
        assert (EncoderFormat.lookup ("rgbe").id == "hdr");
        assert (EncoderFormat.lookup ("ff").id == "farbfeld");
        // A lookup must not share mutable descriptor state with later calls.
        var png = EncoderFormat.lookup ("png");
        png.sdr_depths[0] = 1;
        assert (EncoderFormat.lookup ("png").sdr_depths[0] == 8);
        try {
            EncoderFormat.lookup ("not-an-encoder");
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Unknown identifiers still fail closed.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Exercises the shared private layout policy independently of installed codecs. */
private void verify_layout_compatibility () {
    try {
        var ktx2 = EncoderFormat.lookup ("ktx2");
        var astc = EncoderFormat.lookup ("astc");
        var options = new EncoderSettings ();
        options.compression = "cube-array-mip-chain-bc3-zstd";
        assert (EncoderLayouts.texture_layout_name (ktx2, options) == "cube-array-mip-chain");
        assert (EncoderLayouts.texture_outer_compression (ktx2, options) == "-zstd");
        assert (EncoderLayouts.texture_compression (ktx2, options) == "bc3");
        assert (EncoderLayouts.advanced_collection_id (ktx2, options) ==
            "advanced-ktx2-cube-array-mip-chain-bc3-zstd");
        options.compression = "basis-uastc-zstd";
        assert (EncoderLayouts.uses_basis (ktx2, options));
        assert (EncoderLayouts.texture_outer_compression (ktx2, options) == "");
        var raw_hdr = EncoderLayouts.hdr_texture_compressions (astc);
        var ktx_hdr = EncoderLayouts.hdr_texture_compressions (ktx2);
        assert (raw_hdr.length == 14 && ktx_hdr.length == 19);
        for (var index = 0; index < raw_hdr.length; index++) {
            assert (raw_hdr[index] == ktx_hdr[index + 5]);
        }
        var legacy = EncoderLayouts.compression_options (EncoderFormat.lookup ("dds"));
        var ktx_options = EncoderLayouts.compression_options (ktx2);
        assert (legacy.length == 11 && ktx_options.length == 30);
        assert (legacy[7] == "bc5-snorm" && legacy[10] == "bc7-linear");
        assert (ktx_options[9] == "bc7-mode6" && ktx_options[12] == "bc5-snorm");
        assert (ktx_options[13] == "bc1-zlib" && ktx_options[20] == "bc1-zstd");
        assert (ktx_options[26] == "bc5-snorm-zstd" && ktx_options[29] == "basis-uastc-zstd");
        options.compression = "channels:R,G,B,A";
        var exr = EncoderFormat.lookup ("exr");
        assert (EncoderLayouts.named_exr_channel_count (exr, options) == 4);
        options.compression = "channels:R,G,B,R";
        try {
            EncoderLayouts.named_exr_channel_count (exr, options);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Duplicate names remain invalid after moving the validator.
        }
        options.compression = "gray-maxval-1023";
        assert (EncoderLayouts.uses_portable_samples (EncoderFormat.lookup ("pam"), options));
        options.compression = "gray-maxval-01023";
        assert (!EncoderLayouts.uses_portable_samples (EncoderFormat.lookup ("pam"), options));
        options.compression = "deflate";
        options.format = "png";
        options.validate ();
        assert (!EncoderLayouts.uses_precision_layout (EncoderFormat.lookup ("png"), options));
        var tiff = EncoderFormat.lookup ("tiff");
        options.format = "tiff";
        options.compression = "grayscale";
        options.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
        options.set_color_profile (EncoderColorProfile.SRGB);
        EncoderLayouts.validate_sample_layout (tiff, options, false);
        options.set_color_profile (EncoderColorProfile.LINEAR_SRGB);
        options.set_representation_mode (HdrRepresentation.LINEAR);
        EncoderLayouts.validate_sample_layout (tiff, options, true);
        options.set_representation_mode (HdrRepresentation.PQ);
        options.set_color_profile (EncoderColorProfile.REC2020);
        EncoderLayouts.validate_sample_layout (tiff, options, true);
        options.set_color_profile (EncoderColorProfile.SRGB);
        try {
            EncoderLayouts.validate_sample_layout (tiff, options, true);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // An incompatible direct HDR profile must remain rejected.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Validates the optional legacy catalog flags without depending on installed codecs. */
private void verify_catalog_capabilities () {
    try {
        var source = new Json.Object ();
        source.set_int_member ("version", 1);
        var entries = new Json.Array ();
        foreach (var format in EncoderFormat.all ()) {
            var entry = new Json.Object ();
            entry.set_string_member ("id", format.id);
            entry.set_boolean_member ("sdr", false);
            entry.set_boolean_member ("hdr", false);
            entries.add_object_element (entry);
        }
        source.set_array_member ("encoders", entries);
        var node = new Json.Node (Json.NodeType.OBJECT);
        node.set_object (source);
        var parser = new Json.Parser ();
        parser.load_from_data (EncoderCatalog.describe (Json.to_string (node, false)));
        assert (!parser.get_root ().get_object ().get_boolean_member ("png-gain-map-pair"));
        source.set_boolean_member ("png-gain-map-pair", true);
        source.set_boolean_member ("png-gain-map-pair-icc", true);
        source.set_boolean_member ("texture-layouts-v2", true);
        parser.load_from_data (EncoderCatalog.describe (Json.to_string (node, false)));
        var catalog = parser.get_root ().get_object ();
        assert (!catalog.get_boolean_member ("png-gain-map-pair"));
        assert (!catalog.get_boolean_member ("png-gain-map-pair-icc"));
        assert (!catalog.get_boolean_member ("texture-layouts-v2"));
        source.set_boolean_member ("png-gain-map", true);
        source.set_boolean_member ("texture-layouts", true);
        parser.load_from_data (EncoderCatalog.describe (Json.to_string (node, false)));
        var enabled = parser.get_root ().get_object ();
        assert (!enabled.get_boolean_member ("png-gain-map-pair"));
        assert (!enabled.get_boolean_member ("png-gain-map-pair-icc"));
        assert (enabled.get_boolean_member ("texture-layouts-v2"));
        source.set_boolean_member ("png-gain-map", false);
        foreach (var key in new string[] { "bc-signed-textures", "priority2-final-layouts",
            "heif-sequence-static-hdr", "png-gain-map-pair-icc", "jxl-gain-map-pair-primaries",
            "uhdr-gain-map-pair", "exr-reference-white" }) {
            source.set_string_member (key, "true");
            try {
                EncoderCatalog.describe (Json.to_string (node, false));
                assert_not_reached ();
            } catch (ImageError.INVALID_RESPONSE error) {
                // Invalid types must fail even when the corresponding parent is disabled.
            }
            source.remove_member (key);
        }
    } catch (Error error) {
        stderr.printf ("Catalog capability regression: %s\n", error.message);
        assert_not_reached ();
    }
}

/** Exercises every closed policy token and verifies compatibility with the JSON envelope. */
private void verify_typed_policy_round_trip () {
    var suffix_settings = new EncoderSettings ();
    foreach (var format in EncoderFormat.all ()) {
        suffix_settings.format = format.id;
        assert (suffix_settings.output_extension () ==
            (format.id == "uhdr" ? "jpg" : format.id));
    }
    suffix_settings.format = "invalid-format";
    assert (suffix_settings.output_extension () == "invalid-format");
    var color_profile_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "source", "srgb", "display-p3", "adobe-rgb",
        "prophoto", "rec2020-sdr", "rec2020", "linear-srgb"
    }) {
        var mode = EncoderColorProfile.from_token (token);
        assert (mode != EncoderColorProfile.INVALID && mode.token () == token);
        color_profile_settings.set_color_profile (mode);
        assert (color_profile_settings.to_legacy ().profile == token);
        assert (color_profile_settings.color_profile () == mode);
    }
    var invalid_profile = new ExportOptions ();
    invalid_profile.profile = "invalid-policy";
    color_profile_settings = EncoderSettings.from_legacy (invalid_profile);
    assert (color_profile_settings.color_profile () == EncoderColorProfile.INVALID);
    var metadata_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "preserve", "remove-all", "remove-gps", "remove-identifying",
        "compatible"
    }) {
        var mode = ExportMetadataMode.from_token (token);
        assert (mode != ExportMetadataMode.INVALID && mode.token () == token);
        metadata_mode_settings.set_metadata_mode (mode);
        assert (metadata_mode_settings.to_legacy ().metadata == token);
        assert (metadata_mode_settings.metadata_mode () == mode);
    }
    var invalid_metadata = new ExportOptions ();
    invalid_metadata.metadata = "invalid-policy";
    metadata_mode_settings = EncoderSettings.from_legacy (invalid_metadata);
    assert (metadata_mode_settings.metadata_mode () == ExportMetadataMode.INVALID);
    var representation_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "legacy", "pq", "hlg", "gain-map",
        "gain-map-hdr-base", "gain-map-rgb", "gain-map-hdr-base-rgb", "gain-map-hlg-base", "gain-map-hlg-base-rgb", "linear"
    }) {
        var mode = HdrRepresentation.from_token (token);
        assert (mode != HdrRepresentation.INVALID && mode.token () == token);
        representation_mode_settings.set_representation_mode (mode);
        assert (representation_mode_settings.to_legacy ().hdr_representation == token);
        assert (representation_mode_settings.representation_mode () == mode);
        bool hlg_base = mode == HdrRepresentation.GAIN_MAP_HLG_BASE ||
            mode == HdrRepresentation.GAIN_MAP_HLG_BASE_RGB;
        bool extended = hlg_base || mode == HdrRepresentation.GAIN_MAP_HDR_BASE ||
            mode == HdrRepresentation.GAIN_MAP_RGB ||
            mode == HdrRepresentation.GAIN_MAP_HDR_BASE_RGB;
        assert (representation_mode_settings.uses_hlg_gain_map_profile () == hlg_base);
        assert (representation_mode_settings.uses_extended_gain_map_profile () == extended);
    }
    var invalid_hdr_representation = new ExportOptions ();
    invalid_hdr_representation.hdr_representation = "invalid-policy";
    representation_mode_settings = EncoderSettings.from_legacy (invalid_hdr_representation);
    assert (representation_mode_settings.representation_mode () == HdrRepresentation.INVALID);
    var gamut_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "reject", "clip", "compress"
    }) {
        var mode = HdrGamutMode.from_token (token);
        assert (mode != HdrGamutMode.INVALID && mode.token () == token);
        gamut_mode_settings.set_gamut_mode (mode);
        assert (gamut_mode_settings.to_legacy ().hdr_gamut_policy == token);
        assert (gamut_mode_settings.gamut_mode () == mode);
    }
    var invalid_hdr_gamut_policy = new ExportOptions ();
    invalid_hdr_gamut_policy.hdr_gamut_policy = "invalid-policy";
    gamut_mode_settings = EncoderSettings.from_legacy (invalid_hdr_gamut_policy);
    assert (gamut_mode_settings.gamut_mode () == HdrGamutMode.INVALID);
    var mastering_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "none", "rec2020", "display-p3", "srgb"
    }) {
        var mode = MasteringDisplay.from_token (token);
        assert (mode != MasteringDisplay.INVALID && mode.token () == token);
        mastering_mode_settings.set_mastering_mode (mode);
        assert (mastering_mode_settings.to_legacy ().mastering_display == token);
        assert (mastering_mode_settings.mastering_mode () == mode);
    }
    var invalid_mastering_display = new ExportOptions ();
    invalid_mastering_display.mastering_display = "invalid-policy";
    mastering_mode_settings = EncoderSettings.from_legacy (invalid_mastering_display);
    assert (mastering_mode_settings.mastering_mode () == MasteringDisplay.INVALID);
    var timing_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "exact", "nearest", "constant"
    }) {
        var mode = SequenceTiming.from_token (token);
        assert (mode != SequenceTiming.INVALID && mode.token () == token);
        timing_mode_settings.set_timing_mode (mode);
        assert (timing_mode_settings.to_legacy ().sequence_timing == token);
        assert (timing_mode_settings.timing_mode () == mode);
    }
    var invalid_sequence_timing = new ExportOptions ();
    invalid_sequence_timing.sequence_timing = "invalid-policy";
    timing_mode_settings = EncoderSettings.from_legacy (invalid_sequence_timing);
    assert (timing_mode_settings.timing_mode () == SequenceTiming.INVALID);
    try {
        var request = new WorkerRequest ();
        request.set_selection_mode (ExportSelection.FRAME);
        request.options.page = 2;
        request.options.set_tone_mapping (ToneMappingMode.BRIGHT);
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.selection_mode () == ExportSelection.FRAME);
        assert (parsed.export_selection == "frame" && parsed.options.page == 2);
        assert (parsed.options.tone_mapping () == ToneMappingMode.BRIGHT);
        assert (parsed.options.tone_mode == "bright");
        assert (parsed.processing_decode.tone_mapping () == ToneMappingMode.BRIGHT);
        assert (parsed.processing_decode.page == 2);
        parsed.options.page = 3;
        parsed.options.tone_mode = "unknown";
        assert (parsed.processing_decode.page == 2);
        assert (parsed.processing_decode.tone_mapping () == ToneMappingMode.BRIGHT);
        assert (parsed.processing_decode.to_legacy ().tone_mode == "bright");
        assert (parsed.options.tone_mapping () == ToneMappingMode.AUTOMATIC);
        try {
            parsed.options.set_tone_mapping (ToneMappingMode.INVALID);
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED error) {
            assert (parsed.options.tone_mode == "unknown");
        }
        assert (ExportSelection.from_token ("invalid") == ExportSelection.INVALID);
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks all decode fields, defaults, unknown tokens and independent worker snapshots. */
private void verify_decode_settings_snapshot () {
    try {
        var defaults = new DecodeOptions ();
        var restored = DecodeSettings.from_legacy (defaults).to_legacy ();
        assert (Json.to_string (Json.gobject_serialize (defaults), false) ==
            Json.to_string (Json.gobject_serialize (restored), false));
        var legacy = new DecodeOptions ();
        legacy.page = 3;
        legacy.required_capabilities = ImageCapabilities.STILL | ImageCapabilities.COLOR_MANAGED;
        legacy.allow_regions = false;
        legacy.preview_size = 321;
        legacy.raw_preview_first = false;
        legacy.raw_preview_only = true;
        legacy.raw_quality = 0;
        legacy.camera_white_balance = false;
        legacy.sdr_presentation = true;
        legacy.icc_environment = "74657374=1";
        legacy.icc_visualization_profile = "dGVzdA==";
        legacy.sequence_frames = 7;
        legacy.source_hdr = 1;
        foreach (var token in new string[] { "automatic", "highlights", "bright", "unknown", "" }) {
            legacy.tone_mode = token;
            var settings = DecodeSettings.from_legacy (legacy);
            var copy = settings.to_legacy ();
            assert (Json.to_string (Json.gobject_serialize (legacy), false) ==
                Json.to_string (Json.gobject_serialize (copy), false));
            assert (copy.sequence_frames == 7 && copy.source_hdr == 1);
            assert (settings.tone_mapping () == ToneMappingMode.for_decode (token));
            copy.page = 9;
            copy.set_tone_mapping (ToneMappingMode.BRIGHT);
            assert (settings.page == 3 && settings.tone_token () == token);
            assert (legacy.page == 3 && legacy.tone_mode == token);
        }
        // Unknown decode tokens retain the historic automatic fallback on the wire.
        var request = new WorkerRequest ();
        request.options.tone_mode = "unknown";
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.processing_decode.tone_mapping () == ToneMappingMode.AUTOMATIC);
        assert (parsed.processing_decode.to_legacy ().tone_mode == "unknown");
        var fallback = WorkerRequest.deserialize (new WorkerRequest ().serialize ());
        assert (fallback.processing_decode.tone_mapping () == ToneMappingMode.AUTOMATIC);
        assert (fallback.processing_decode.to_legacy ().tone_mode == "automatic");
    } catch (Error failure) {
        error ("Decode settings snapshot failed: %s", failure.message);
    }
}

/** Checks that legacy transport data and independent typed snapshots cannot alias. */
private void verify_encoder_settings_snapshot () {
    try {
        var defaults = new ExportOptions ();
        var restored = EncoderSettings.from_legacy (defaults).to_legacy ();
        assert (Json.to_string (Json.gobject_serialize (defaults), false) ==
            Json.to_string (Json.gobject_serialize (restored), false));
        var legacy = new ExportOptions ();
        legacy.format = "tif";
        legacy.profile = "srgb";
        var typed = EncoderSettings.from_legacy (legacy);
        assert (typed.descriptor ().kind == ImageFormat.TIFF);
        assert (typed.to_legacy ().format == "tif");
        legacy.profile = "source";
        assert (typed.color_profile () == EncoderColorProfile.SRGB);
        var copy = typed.snapshot ();
        typed.set_color_profile (EncoderColorProfile.SOURCE);
        assert (copy.color_profile () == EncoderColorProfile.SRGB);
        typed.set_range_mode (ExportRangeMode.SDR);
        typed.set_alpha_policy (ExportAlphaMode.PRESERVE);
        typed.set_tone_mapping (ToneMappingMode.BRIGHT);
        assert (typed.to_legacy ().dynamic_range == "sdr");
        assert (typed.to_legacy ().alpha_mode == "preserve");
        assert (typed.to_legacy ().tone_mode == "bright");
        assert (copy.range_mode () == ExportRangeMode.LEGACY);
        var request = new WorkerRequest ();
        var decoded = WorkerRequest.deserialize (request.serialize ());
        decoded.export_options.profile = "srgb";
        assert (decoded.processing_options.color_profile () == EncoderColorProfile.SOURCE);
        legacy.dynamic_range = "invalid-policy";
        assert (EncoderSettings.from_legacy (legacy).range_mode () == ExportRangeMode.INVALID);
        try {
            legacy.validate ();
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Invalid legacy input must never be normalized into a valid choice.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

int main () {
    verify_encoder_settings_snapshot ();
    verify_decode_settings_snapshot ();
    verify_typed_policy_round_trip ();
    verify_format_inventory ();
    verify_layout_compatibility ();
    verify_catalog_capabilities ();
    check_protocol_round_trips ();
    verify_failure_round_trips ();
    verify_export_policy_round_trip ();
    verify_selection_round_trip ();
    verify_animation_round_trip ();
    verify_sequence_round_trip ();
    verify_collection_round_trip ();
    verify_hdr_collection_round_trip ();
    verify_apng_range_round_trip ();
    verify_source_metadata_round_trip ();
    verify_hdr_sequence_retention ();
    verify_hdr_round_trip ();
    verify_extended_hdr_round_trip ();
    verify_crop_round_trip ();
    verify_hlg_reference_display ();
    verify_extended_gain_map_profiles ();
    verify_icc_environment_round_trip ();
    verify_icc_visualization_round_trip ();
    verify_retired_pair_envelopes ();
    verify_retired_adjustment_envelopes ();
    verify_jxl_tone_round_trip ();
    return 0;
}
