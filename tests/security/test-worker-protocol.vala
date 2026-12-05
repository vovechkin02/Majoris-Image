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
        var options = new ExportOptions ();
        options.sequence_timing = "nearest";
        assert (gif.sequence_delay (15000, options) == 20);
        assert (gif.sequence_delay (1000, options) == 10);
        options.sequence_timing = "constant";
        options.sequence_duration_ms = 40;
        assert (gif.sequence_delay (15000, options) == 40);
        options.sequence_timing = "exact";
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
            assert (EncoderFormat.lookup ("jxl").resolve (parsed.export_options, true)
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

int main () {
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
    verify_hdr_round_trip ();
    verify_extended_hdr_round_trip ();
    verify_crop_round_trip ();
    verify_hlg_reference_display ();
    verify_extended_gain_map_profiles ();
    return 0;
}
