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
        var envelope = new WorkerRequest ();
        var parser = new Json.Parser ();
        try {
            parser.load_from_data (envelope.serialize ());
        } catch (Error error) {
            assert_not_reached ();
        }
        var root = parser.get_root ().get_object ();
        var request_version = version == 1 ? WorkerRequest.CURRENT_VERSION : version;
        root.set_int_member ("version", request_version);
        root.get_object_member ("options").set_int_member ("page", page);
        var request = Json.to_string (parser.get_root (), false);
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

/** Validates exact APNG delay metadata from the isolated decoder. */
private void verify_rational_probe () {
    try {
        var probe = new ImageProbe ();
        probe.width = 1;
        probe.height = 1;
        probe.depth = 8;
        probe.loader = "apng-native";
        probe.frame_duration_us = 16667;
        probe.delay_numerator = 1;
        probe.delay_denominator = 60;
        var parsed = ImageProbe.deserialize (probe.serialize ());
        assert (parsed.delay_numerator == 1 && parsed.delay_denominator == 60);
        probe.frame_duration_us = 17000;
        try {
            ImageProbe.deserialize (probe.serialize ());
            assert_not_reached ();
        } catch (ImageError.INVALID_RESPONSE error) {
            assert (error.message.length > 0);
        }
    } catch (Error error) {
        assert_not_reached ();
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

/** Checks export settings and defaults in the current wire envelope. */
private void verify_export_policy_round_trip () {
    try {
        var request = WorkerRequest.deserialize (new WorkerRequest ().serialize ());
        assert (request.transform.is_default ());
        assert (request.processing_options.range_mode ().token () == "sdr");
        assert (request.processing_options.get_alpha_policy ().token () == "preserve");
        var options = request.processing_options;
        options.format = "tiff";
        options.set_range_mode (ExportRangeMode.from_token ("sdr"));
        options.set_alpha_policy (ExportAlphaMode.from_token ("composite"));
        options.bit_depth = 0;
        options.background_red = 0.5;
        options.background_green = 0.25;
        options.background_blue = 1;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION);
        var copy = parsed.processing_options;
        copy.validate ();
        assert (copy.range_mode ().token () == "sdr" && copy.get_alpha_policy ().token () == "composite");
        assert (copy.bit_depth == 0 && copy.background_red == 0.5);
        assert (copy.background_green == 0.25 && copy.background_blue == 1);
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks the direct encoder wire parser rejects malformed scalars and retired timing fields. */
private void verify_encoder_wire_validation () {
    foreach (var fields in new string[] {
        "null", "[]", "{\"quality\":\"90\"}", "{\"quality\":2147483648}",
        "{\"quality\":90.5}", "{\"lossless\":1}", "{\"hdr\":false}", "{\"dynamic-range\":\"legacy\"}", "{\"scale\":true}", "{\"scale\":1}",
        "{\"width\":64}", "{\"height\":64}", "{\"maintain-aspect\":true}",
        "{\"format\":null}", "{\"sequence-loop-count\":0}",
        "{\"sequence-timing\":\"nearest\"}", "{\"sequence-duration-ms\":75}",
        "{\"reference-white-nits\":203}", "{\"peak-luminance-nits\":1000}",
        "{\"hdr-gamut-policy\":\"compress\"}", "{\"hdr-gamut-policy\":\"reject\"}",
        "{\"mastering-display\":\"none\"}", "{\"mastering-min-nits\":0}",
        "{\"mastering-max-nits\":0}", "{\"max-cll-nits\":0}", "{\"max-fall-nits\":0}",
        "{\"dynamic-range\":\"preserve\"}", "{\"dynamic-range\":\"request-automatic\"}",
        "{\"dynamic-range\":\"request-sdr\"}", "{\"dynamic-range\":\"request-hdr\"}",
        "{\"alpha-mode\":\"legacy\"}", "{\"alpha-mode\":\"automatic\"}",
        "{\"metadata\":\"compatible\"}", "{\"metadata\":\"remove-gps\"}",
        "{\"metadata\":\"remove-identifying\"}", "{\"hdr-representation\":\"legacy\"}",
        "{\"dynamic-range\":\"hdr\"}", "{\"hdr-representation\":\"pq\"}",
        "{\"measure-hdr-light\":1}", "{\"tone-mode\":\"bright\"}"
    }) {
        try {
            var parser = new Json.Parser ();
            parser.load_from_data (new WorkerRequest ().serialize ());
            var root = parser.get_root ().get_object ();
            var malformed = new Json.Parser ();
            malformed.load_from_data (fields);
            var node = malformed.get_root ();
            if (node.get_node_type () == Json.NodeType.OBJECT) {
                var overrides = node.get_object ();
                var encoding = root.get_object_member ("export-options");
                foreach (var key in overrides.get_members ()) {
                    encoding.set_member (key, overrides.get_member (key).copy ());
                }
            } else {
                root.set_member ("export-options", node.copy ());
            }
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Invalid types and retired options must never reach an encoder.
        } catch (Error error) {
            assert_not_reached ();
        }
    }
}

/** Checks explicit selected-image fields and rejects invalid selections. */
private void verify_selection_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "frame";
        request.options.page = 2;
        request.options.sequence_frames = 3;
        request.processing_options.format = "tiff";
        request.processing_options.set_range_mode (ExportRangeMode.from_token ("sdr"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.export_selection == "frame");
        assert (parsed.options.page == 2 && parsed.options.sequence_frames == 3);
        assert (parsed.processing_options.range_mode ().token () == "sdr");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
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
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.export_selection == "animation");
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().remove_member ("export-selection");
        try {
            WorkerRequest.deserialize (Json.to_string (node, false));
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // The current envelope requires an explicit selection token.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Exercises sequence settings and exact frame timing. */
private void verify_sequence_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "sequence";
        request.processing_options.format = "png";
        request.processing_options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        request.processing_options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        request.processing_options.set_color_profile (EncoderColorProfile.from_token ("rec2020"));
        request.processing_options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.export_selection == "sequence");
        assert (parsed.processing_options.representation_mode ().token () == "pq");
        var gif = EncoderFormat.lookup ("gif");
        assert (gif.sequence_delay (20000) == 20);
        var apng = EncoderFormat.lookup ("png");
        assert (apng.sequence_delay_record (16667, 1, 60) == ((1u << 16) | 60u));
        assert (apng.sequence_delay_record (500) == ((1u << 16) | 2000u));
        assert (gif.sequence_delay_record (20000, 1, 50) == 20);
        foreach (var numerator in new int[] { 0, 1, 65536 }) {
            try {
                gif.sequence_delay_record (16667, numerator, 60);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                assert (error.message.length > 0);
            }
        }
        try {
            apng.sequence_delay_record (1);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (error.message.length > 0);
        }
        try {
            gif.sequence_delay (15000);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Exact timing does not round silently.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Requires an explicit HDR representation for selected images. */
private void verify_hdr_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "frame";
        request.options.page = 1;
        var options = request.processing_options;
        options.format = "avif";
        options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        options.bit_depth = 10;
        options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.options.page == 1);
        assert (parsed.processing_options.representation_mode ().token () == "pq");
        parsed.processing_options.validate ();
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().get_object_member ("export-options")
            .remove_member ("hdr-representation");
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

/** Checks HDR measurement settings and rejects incomplete requests. */
private void verify_extended_hdr_round_trip () {
    try {
        var request = new WorkerRequest ();
        var options = request.processing_options;
        options.format = "png";
        options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        options.set_representation_mode (HdrRepresentation.from_token ("hlg"));
        options.measure_hdr_light = true;
        options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION);
        assert (parsed.processing_options.measure_hdr_light);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().get_object_member ("export-options").remove_member ("measure-hdr-light");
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

/** Checks untimed collection selection and page constraints. */
private void verify_collection_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "collection";
        request.processing_options.format = "heif";
        request.processing_options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        request.processing_options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        request.processing_options.set_color_profile (EncoderColorProfile.from_token ("rec2020"));
        request.processing_options.bit_depth = 10;
        request.processing_options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.export_selection == "collection");
        assert (parsed.processing_options.representation_mode ().token () == "pq");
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

/** Verifies range requests require explicit counts and bounded indices. */
private void verify_apng_range_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "range";
        request.options.page = 2;
        request.options.sequence_frames = 3;
        request.options.source_hdr = 0;
        request.processing_options.format = "png";
        request.processing_options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.export_selection == "range");
        assert (parsed.options.page == 2 && parsed.options.sequence_frames == 3);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
        node.get_object ().get_object_member ("options").remove_member ("sequence-frames");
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

/** Requires explicit policy flags for source metadata retention. */
private void verify_source_metadata_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "page";
        request.options.page = 2;
        request.processing_options.format = "tiff";
        request.processing_options.set_metadata_mode (ExportMetadataMode.from_token ("preserve"));
        request.processing_options.retain_page_metadata = true;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.processing_options.retain_page_metadata);
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var node = parser.get_root ();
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
        request.processing_options.retain_page_metadata = false;
        request.processing_options.format = "png";
        request.processing_options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        request.processing_options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        request.processing_options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        request.processing_options.retain_hdr_mastering = true;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.processing_options.retain_hdr_mastering);
        request.processing_options.format = "tiff";
        request.export_selection = "page";
        request.options.page = 2;
        request.processing_options.measure_hdr_light = true;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.processing_options.retain_hdr_mastering &&
            parsed.processing_options.measure_hdr_light && parsed.options.page == 2);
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
            var options = request.processing_options;
            options.format = format;
            options.set_range_mode (ExportRangeMode.from_token ("hdr"));
            options.set_representation_mode (HdrRepresentation.from_token ("pq"));
            options.set_color_profile (EncoderColorProfile.from_token ("rec2020"));
            options.bit_depth = format == "png" ? 16 : 10;
            options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
            options.retain_hdr_mastering = true;
            var parsed = WorkerRequest.deserialize (request.serialize ());
            assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.export_selection == "sequence");
            assert (parsed.processing_options.retain_hdr_mastering &&
                parsed.processing_options.format == format);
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

/** Checks static item metadata and retention on complete collections. */
private void verify_hdr_collection_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.export_selection = "collection";
        var options = request.processing_options;
        options.format = "avif";
        options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        options.set_color_profile (EncoderColorProfile.from_token ("rec2020"));
        options.bit_depth = 10;
        options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        options.measure_hdr_light = true;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.processing_options.measure_hdr_light);
        var parser = new Json.Parser ();
        options.measure_hdr_light = false;
        options.retain_hdr_mastering = true;
        parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.processing_options.retain_hdr_mastering);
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

/** Ensures a selected HDR crop still round trips through the ordinary worker protocol. */
private void verify_crop_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.transform.rotation = CropRotation.CLOCKWISE_90;
        request.transform.region = PixelRegion (7, 11, 13, 17);
        request.export_selection = "frame";
        request.options.page = 1;
        request.processing_options.format = "avif";
        request.processing_options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        request.processing_options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.version == WorkerRequest.CURRENT_VERSION && parsed.options.page == 1);
        var region = parsed.transform.resolve_region (40, 40);
        assert (parsed.transform.rotation == CropRotation.CLOCKWISE_90 &&
            region.x == 7 && region.y == 11 && region.width == 13 && region.height == 17);
        assert (parsed.processing_options.representation_mode ().token () == "pq");
    } catch (Error failure) {
        error ("Ordinary geometry round trip failed: %s", failure.message);
    }
}

/** Rejects retired specialist geometry fields in the current request. */
private void verify_retired_geometry () {
    foreach (var key in new string[] { "angle", "straighten-crop", "hlg-display-peak-nits",
        "hlg-system-gamma" }) {
        try {
            var request = new WorkerRequest ();
            var parser = new Json.Parser ();
            parser.load_from_data (request.serialize ());
            var root = parser.get_root ().get_object ();
            var fields = root.get_object_member ("transform");
            fields.set_int_member (key, 1);
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            error ("Unexpected retired geometry rejection: %s", failure.message);
        }
    }
}

/** Rejects retired gain-map encoding profiles while preserving ordinary JPEG gain maps. */
private void verify_extended_gain_map_profiles () {
    foreach (var format in new string[] { "png", "jxl", "heif", "avif" }) {
        foreach (var mode in new string[] { "gain-map", "gain-map-hdr-base", "gain-map-rgb",
            "gain-map-hdr-base-rgb", "gain-map-hlg-base", "gain-map-hlg-base-rgb" }) {
            var options = new EncoderSettings ();
            options.format = format;
            options.set_range_mode (ExportRangeMode.from_token ("hdr"));
            options.set_representation_mode (HdrRepresentation.from_token (mode));
            options.bit_depth = 0;
            options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
            try {
                options.validate ();
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                // Only direct HDR or linear HDR output is supported by these writers.
            } catch (Error error) {
                assert_not_reached ();
            }
        }
    }
}

/** Rejects unsupported versions and former extension envelopes at the version boundary. */
private void verify_protocol_version () {
    try {
        var request = new WorkerRequest ();
        var parser = new Json.Parser ();
        for (var version = 0; version <= WorkerRequest.CURRENT_VERSION + 1; version++) {
            if (version == WorkerRequest.CURRENT_VERSION) {
                continue;
            }
            parser.load_from_data (request.serialize ());
            parser.get_root ().get_object ().set_int_member ("version", version);
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE failure) {
                assert (failure.message.length > 0);
            }
        }
        parser.load_from_data (request.serialize ());
        parser.get_root ().get_object ().set_int_member ("base-version", 8);
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.DECODE failure) {
            assert (failure.message.length > 0);
        }
    } catch (Error failure) {
        error ("Protocol version validation failed: %s", failure.message);
    }
}

/** Rejects retired decoder and rendition fields in the current request schema. */
private void verify_retired_authoring_fields () {
    try {
        var request = new WorkerRequest ();
        var parser = new Json.Parser ();
        foreach (var key in new string[] { "icc-environment", "icc-visualization-profile",
            "tone-mode", "tone-policy", "raw-preview-first", "raw-preview-only",
            "pair-primaries", "pair-icc" }) {
            parser.load_from_data (request.serialize ());
            var root = parser.get_root ().get_object ();
            var fields = key.has_prefix ("pair-") ? root : root.get_object_member ("options");
            fields.set_string_member (key, "AA==");
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE failure) {
                assert (failure.message.length > 0);
            }
        }
    } catch (Error failure) {
        error ("Retired authoring validation failed: %s", failure.message);
    }
}

/** Rejects all retired effects and missing geometry before dispatch. */
private void verify_retired_adjustment_envelopes () {
    foreach (var value in new int[] { 0, 1 }) {
        try {
            var parser = new Json.Parser ();
            parser.load_from_data (new WorkerRequest ().serialize ());
            var root = parser.get_root ().get_object ();
            root.get_object_member ("transform").set_int_member ("exposure", value);
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            assert_not_reached ();
        }
    }
    try {
        var parser = new Json.Parser ();
        parser.load_from_data (new WorkerRequest ().serialize ());
        parser.get_root ().get_object ().remove_member ("transform");
        WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
        assert_not_reached ();
    } catch (ImageError.INVALID_RECIPE failure) {
        assert (failure.message.length > 0);
    } catch (Error failure) {
        assert_not_reached ();
    }
}

/** Rejects former native JPEG XL tone authoring without changing ordinary HDR export. */
private void verify_jxl_tone_round_trip () {
    try {
        var request = new WorkerRequest ();
        request.processing_options.format = "jxl";
        request.processing_options.set_range_mode (ExportRangeMode.from_token ("hdr"));
        request.processing_options.set_representation_mode (HdrRepresentation.from_token ("pq"));
        request.processing_options.set_metadata_mode (ExportMetadataMode.from_token ("remove-all"));
        request.processing_options.bit_depth = 16;
        request.processing_options.lossless = true;
        var parser = new Json.Parser ();
        parser.load_from_data (request.serialize ());
        var root = parser.get_root ().get_object ();
        assert (root.get_int_member ("version") == WorkerRequest.CURRENT_VERSION);
        assert (WorkerRequest.deserialize (request.serialize ()).processing_options.format == "jxl");
        foreach (var key in new string[] { "jxl-min-nits", "jxl-linear-below",
            "jxl-relative-to-max-display" }) {
            parser.load_from_data (request.serialize ());
            root = parser.get_root ().get_object ();
            root.get_object_member ("export-options").set_double_member (key, 0.25);
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE error) {
                // Retired fields must not be silently ignored.
            }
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
        foreach (var retired in new string[] { "cubemap", "mip-chain", "cube-array-bc3",
            "mip-array-basis-uastc", "cube-array-mip-chain-bc3-zstd" }) {
            options.compression = retired;
            try {
                ktx2.validate_compression (options, false);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                // Collection geometry cannot be authored through conversion settings.
            }
        }
        foreach (var retired in new string[] { "bc3-zstd", "basis-uastc-zstd", "bc7-linear", "astc-8x8" }) {
            options.compression = retired;
            try {
                ktx2.validate_compression (options, false);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                // Specialist texture output is no longer available.
            }
        }
        assert (!ktx2.supports_multipage ());
        var dds_options = EncoderFormat.lookup ("dds").compression_options ();
        var ktx_options = ktx2.compression_options ();
        assert (dds_options.length == 1 && dds_options[0] == "none");
        assert (ktx_options.length == 3 && ktx_options[1] == "zlib" && ktx_options[2] == "zstd");
        options.compression = "none";
        options.lossless = false;
        options.bit_depth = 0;
        astc.validate_compression (options, false);
        var exr = EncoderFormat.lookup ("exr");
        foreach (var retired in new string[] { "channels:R,G,B,A", "channels:R,G,B,R",
            "tiled-mipmaps", "tiled-ripmaps", "source-channels", "tiled-source-window",
            "tiled", "grayscale", "grayscale-alpha", "tiled-grayscale", "tiled-grayscale-alpha" }) {
            options.compression = retired;
            try {
                exr.validate_compression (options, true);
                assert_not_reached ();
            } catch (ImageError.EXPORT error) {
                // Retired authoring cannot enter the encoder.
            }
        }
        foreach (var id in new string[] { "jp2", "j2k" }) {
            foreach (var retired in new string[] { "signed-rgb", "signed-gray", "ycbcr422", "ycbcr420" }) {
                options.compression = retired;
                try {
                    EncoderFormat.lookup (id).validate_compression (options, false);
                    assert_not_reached ();
                } catch (ImageError.EXPORT error) {
                    // Retired component authoring cannot enter the encoder.
                }
            }
        }
        options.compression = "grayscale";
        try {
            EncoderFormat.lookup ("pfm").validate_compression (options, true);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // PFM channel selection is no longer configurable.
        }
        foreach (var id in new string[] { "pgm", "ppm", "pam" }) {
            foreach (var retired in new string[] { "maxval-31", "maxval-1023",
                "gray-maxval-1023", "gray-alpha-maxval-1023", "blackandwhite-alpha" }) {
                options.compression = retired;
                try {
                    EncoderFormat.lookup (id).validate_compression (options, false);
                    assert_not_reached ();
                } catch (ImageError.EXPORT error) {
                    // Retired storage authoring cannot enter the encoder.
                }
            }
        }
        options.compression = "deflate";
        options.format = "png";
        options.validate ();
        assert (!EncoderFormat.lookup ("png").uses_precision_layout (options));
        var tiff = EncoderFormat.lookup ("tiff");
        options.format = "tiff";
        options.compression = "grayscale";
        try {
            tiff.validate_compression (options, false);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // TIFF no longer exposes channel or storage layouts.
        }
        options.compression = "deflate";
        tiff.validate_compression (options, false);
        tiff.validate_compression (options, true);
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Rejects an invalid installed-capability envelope without launching native codecs. */
private void assert_invalid_catalog (Json.Node node) {
    try {
        new EncoderCatalog (Json.to_string (node, false));
        assert_not_reached ();
    } catch (ImageError.INVALID_RESPONSE error) {
        // Invalid installation facts must never become public capability claims.
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Validates current installation facts and independent optional codec dependencies. */
private void verify_catalog_capabilities () {
    try {
        var source = new Json.Object ();
        source.set_int_member ("version", EncoderFormat.AVAILABILITY_VERSION);
        var entries = new Json.Array ();
        foreach (var format in EncoderFormat.all ()) {
            var entry = new Json.Object ();
            entry.set_string_member ("id", format.id);
            foreach (var key in new string[] { "sdr", "hdr", "direct-hdr", "animation", "multipage",
                "packbits", "zstd", "rle", "alpha-layout", "rgb555", "rle4", "gray-layout",
                "animation-hdr-metadata" }) {
                entry.set_boolean_member (key, false);
            }
            entries.add_object_element (entry);
        }
        source.set_array_member ("encoders", entries);
        var node = new Json.Node (Json.NodeType.OBJECT);
        node.set_object (source);
        var tiff = EncoderFormat.lookup ("tiff");
        var png = EncoderFormat.lookup ("png");
        var bmp = EncoderFormat.lookup ("bmp");
        var avif = EncoderFormat.lookup ("avif");
        var catalog = new EncoderCatalog (Json.to_string (node, false));
        assert (!catalog.lookup (tiff).sdr && !catalog.lookup (tiff).supports_compression ("zstd"));
        var tiff_entry = entries.get_object_element ((uint) tiff.kind);
        tiff_entry.set_boolean_member ("sdr", true);
        tiff_entry.set_boolean_member ("hdr", true);
        tiff_entry.set_boolean_member ("multipage", true);
        tiff_entry.set_boolean_member ("packbits", true);
        var bmp_entry = entries.get_object_element ((uint) bmp.kind);
        bmp_entry.set_boolean_member ("sdr", true);
        bmp_entry.set_boolean_member ("rle", true);
        var avif_entry = entries.get_object_element ((uint) avif.kind);
        avif_entry.set_boolean_member ("sdr", true);
        avif_entry.set_boolean_member ("hdr", true);
        avif_entry.set_boolean_member ("direct-hdr", true);
        avif_entry.set_boolean_member ("animation", true);
        catalog = new EncoderCatalog (Json.to_string (node, false));
        var tiff_facts = catalog.lookup (tiff);
        assert (tiff_facts.supports_compression ("packbits") && !tiff_facts.supports_compression ("zstd"));
        assert (tiff_facts.supports_container (true, false) && tiff_facts.supports_container (true, true));
        assert (!tiff_facts.supports_container (true, true, true));
        assert (catalog.lookup (bmp).supports_compression ("rle8") &&
            !catalog.lookup (bmp).supports_compression ("rle4"));
        assert (catalog.lookup (avif).supports_container (false, true) &&
            !catalog.lookup (avif).animation_hdr_metadata);
        // Each snapshot retains its original facts after the worker envelope changes.
        tiff_entry.set_boolean_member ("zstd", true);
        avif_entry.set_boolean_member ("animation-hdr-metadata", true);
        catalog = new EncoderCatalog (Json.to_string (node, false));
        assert (catalog.lookup (tiff).supports_compression ("zstd") && !tiff_facts.zstd);
        assert (catalog.lookup (avif).animation_hdr_metadata);
        var png_entry = entries.get_object_element ((uint) png.kind);
        png_entry.set_boolean_member ("packbits", true);
        assert_invalid_catalog (node);
        png_entry.set_boolean_member ("packbits", false);
        png_entry.set_boolean_member ("animation", true);
        assert_invalid_catalog (node);
        png_entry.set_boolean_member ("animation", false);
        foreach (var key in new string[] { "sdr", "direct-hdr", "zstd", "animation-hdr-metadata" }) {
            png_entry.set_string_member (key, "true");
            assert_invalid_catalog (node);
            png_entry.remove_member (key);
            assert_invalid_catalog (node);
            png_entry.set_boolean_member (key, false);
        }
        png_entry.set_string_member ("id", "jpeg");
        assert_invalid_catalog (node);
        png_entry.set_string_member ("id", "png");
        source.set_int_member ("version", EncoderFormat.AVAILABILITY_VERSION - 1);
        assert_invalid_catalog (node);
        source.set_int_member ("version", EncoderFormat.AVAILABILITY_VERSION);
        entries.remove_element (entries.get_length () - 1);
        assert_invalid_catalog (node);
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
        assert (color_profile_settings.color_profile ().token () == token);
        assert (color_profile_settings.color_profile () == mode);
    }
    var invalid_profile = new EncoderSettings ();
    invalid_profile.set_color_profile (EncoderColorProfile.from_token ("invalid-policy"));
    color_profile_settings = invalid_profile;
    assert (color_profile_settings.color_profile () == EncoderColorProfile.INVALID);
    foreach (var token in new string[] { "preserve", "composite", "discard" }) {
        var mode = ExportAlphaMode.from_token (token);
        assert (mode != ExportAlphaMode.INVALID && mode.token () == token);
    }
    foreach (var token in new string[] { "sdr", "hdr" }) {
        var mode = ExportRangeMode.from_token (token);
        assert (mode != ExportRangeMode.INVALID && mode.token () == token);
    }
    var metadata_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "preserve", "remove-all", "native-preserve"
    }) {
        var mode = ExportMetadataMode.from_token (token);
        assert (mode != ExportMetadataMode.INVALID && mode.token () == token);
        metadata_mode_settings.set_metadata_mode (mode);
        assert (metadata_mode_settings.metadata_mode ().token () == token);
        assert (metadata_mode_settings.metadata_mode () == mode);
    }
    var invalid_metadata = new EncoderSettings ();
    invalid_metadata.set_metadata_mode (ExportMetadataMode.from_token ("invalid-policy"));
    metadata_mode_settings = invalid_metadata;
    assert (metadata_mode_settings.metadata_mode () == ExportMetadataMode.INVALID);
    var representation_mode_settings = new EncoderSettings ();
    foreach (var token in new string[] {
        "none", "pq", "hlg", "gain-map", "linear"
    }) {
        var mode = HdrRepresentation.from_token (token);
        assert (mode != HdrRepresentation.INVALID && mode.token () == token);
        representation_mode_settings.set_representation_mode (mode);
        assert (representation_mode_settings.representation_mode ().token () == token);
        assert (representation_mode_settings.representation_mode () == mode);
    }
    var invalid_hdr_representation = new EncoderSettings ();
    invalid_hdr_representation.set_representation_mode (HdrRepresentation.from_token ("invalid-policy"));
    representation_mode_settings = invalid_hdr_representation;
    assert (representation_mode_settings.representation_mode () == HdrRepresentation.INVALID);
    try {
        var request = new WorkerRequest ();
        request.set_selection_mode (ExportSelection.FRAME);
        request.options.page = 2;
        var parsed = WorkerRequest.deserialize (request.serialize ());
        assert (parsed.selection_mode () == ExportSelection.FRAME);
        assert (parsed.export_selection == "frame" && parsed.options.page == 2);
        parsed.options.page = 3;
        assert (request.options.page == 2);
        assert (ExportSelection.from_token ("invalid") == ExportSelection.INVALID);
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks all decode fields, defaults and independent worker snapshots. */
private void verify_decode_options_snapshot () {
    try {
        var defaults = WorkerRequest.deserialize (new WorkerRequest ().serialize ()).options;
        assert (defaults.page == 0 && defaults.preview_size == 1600 && defaults.allow_regions);
        assert (defaults.required_capabilities == ImageCapabilities.STILL && !defaults.sdr_presentation);
        assert (defaults.source_hdr == -1 && defaults.sequence_frames == 0);
        var original = new DecodeOptions ();
        original.page = 3;
        original.required_capabilities = ImageCapabilities.STILL | ImageCapabilities.COLOR_MANAGED;
        original.allow_regions = false;
        original.preview_size = 321;
        original.sdr_presentation = true;
        original.sequence_frames = 7;
        original.source_hdr = 1;
        var request = new WorkerRequest ();
        request.options = original.copy ();
        original.page = 9;
        original.source_hdr = 0;
        var restored = WorkerRequest.deserialize (request.serialize ()).options;
        assert (restored.page == 3 && restored.preview_size == 321 && !restored.allow_regions);
        assert (restored.required_capabilities == (ImageCapabilities.STILL | ImageCapabilities.COLOR_MANAGED));
        assert (restored.sdr_presentation && restored.sequence_frames == 7 && restored.source_hdr == 1);
        restored.page = 10;
        assert (request.options.page == 3 && original.page == 9);
        assert (request.options.source_hdr == 1);
        // Zero preview size remains valid for original-resolution conversion.
        request.options.preview_size = 0;
        assert (WorkerRequest.deserialize (request.serialize ()).options.preview_size == 0);
    } catch (Error failure) {
        error ("Decode options snapshot failed: %s", failure.message);
    }
}

/** Rejects missing, malformed, out-of-range and duplicate decoder fields. */
private void verify_decode_wire_validation () {
    var request = new WorkerRequest ();
    var parser = new Json.Parser ();
    try {
        foreach (var key in new string[] { "page", "required-capabilities", "allow-regions",
            "preview-size", "sdr-presentation", "sequence-frames", "source-hdr" }) {
            foreach (var missing in new bool[] { true, false }) {
                parser.load_from_data (request.serialize ());
                var fields = parser.get_root ().get_object ().get_object_member ("options");
                if (missing) {
                    fields.remove_member (key);
                } else {
                    fields.set_string_member (key, "0");
                }
                try {
                    WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                    assert_not_reached ();
                } catch (ImageError.DECODE failure) {
                    // Decoder fields must be present and have their exact wire types.
                }
            }
        }
        string[] integers = { "page", "required-capabilities", "preview-size", "sequence-frames", "source-hdr" };
        int64[] limits = { 100000, 8191, 4096, 10000, 1 };
        for (var i = 0; i < integers.length; i++) {
            foreach (var invalid in new int64[] { -2, limits[i] + 1, int64.MAX }) {
                parser.load_from_data (request.serialize ());
                parser.get_root ().get_object ().get_object_member ("options")
                    .set_int_member (integers[i], invalid);
                try {
                    WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                    assert_not_reached ();
                } catch (ImageError.DECODE failure) {
                    // Integer bounds are checked before narrowing.
                }
            }
        }
        foreach (var key in new string[] { "hdr-hint", "sequence-frames" }) {
            parser.load_from_data (request.serialize ());
            parser.get_root ().get_object ().set_int_member (key, 0);
            try {
                WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                assert_not_reached ();
            } catch (ImageError.DECODE failure) {
                // The decoder object is the only authoritative hint storage.
            }
        }
        parser.load_from_data (request.serialize ());
        parser.get_root ().get_object ().get_object_member ("options").set_int_member ("unknown", 0);
        try {
            WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
            assert_not_reached ();
        } catch (ImageError.DECODE failure) {
            // Unrecognized options cannot be silently accepted.
        }
    } catch (Error failure) {
        error ("Decode wire validation failed: %s", failure.message);
    }
}

/** Checks that independent typed snapshots and deserialized requests cannot alias. */
private void verify_encoder_settings_snapshot () {
    try {
        var original = new EncoderSettings ();
        original.format = "tif";
        original.set_color_profile (EncoderColorProfile.SRGB);
        var restored = EncoderSettings.deserialize_fields (original.serialize_fields ());
        assert (restored.descriptor ().kind == ImageFormat.TIFF);
        assert (restored.format == "tif");
        var copy = restored.snapshot ();
        restored.set_color_profile (EncoderColorProfile.SOURCE);
        restored.set_range_mode (ExportRangeMode.HDR);
        restored.set_representation_mode (HdrRepresentation.LINEAR);
        restored.set_alpha_policy (ExportAlphaMode.PRESERVE);
        assert (copy.color_profile () == EncoderColorProfile.SRGB);
        assert (copy.range_mode () == ExportRangeMode.SDR);
        assert (restored.range_mode () == ExportRangeMode.HDR);
        assert (restored.get_alpha_policy () == ExportAlphaMode.PRESERVE);
        var request = new WorkerRequest ();
        var decoded = WorkerRequest.deserialize (request.serialize ());
        decoded.processing_options.set_color_profile (EncoderColorProfile.SRGB);
        assert (request.processing_options.color_profile () == EncoderColorProfile.SOURCE);
        original.set_range_mode (ExportRangeMode.INVALID);
        try {
            original.validate ();
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // Invalid input must never be normalized into a valid choice.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks that routing accepts only the expected operation, transport and attachment combinations. */
private void assert_route (WorkerOperation operation, WorkerInput input, ExportSelection selection,
                           bool stage_frame, bool heif_timing, bool metadata_bound, bool valid,
                           bool fallback = false) {
    var request = new WorkerRequest ();
    request.input_kind = input.token ();
    request.set_selection_mode (selection);
    request.stage_frame = stage_frame;
    request.heif_timing = heif_timing;
    try {
        request.validate_route (operation, metadata_bound);
        assert (valid);
        assert (request.allows_source_fallback (operation) == fallback);
    } catch (Error error) {
        assert (!valid);
    }
}

/** Covers each consolidated export route and rejects conflicting private routing fields. */
private void verify_worker_routes () {
    assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, ExportSelection.NONE,
        false, false, false, true, true);
    foreach (var selection in new ExportSelection[] { ExportSelection.FRAME, ExportSelection.PAGE }) {
        assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, selection,
            false, false, false, true, true);
        assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, selection,
            true, false, false, true);
    }
    foreach (var selection in new ExportSelection[] { ExportSelection.ANIMATION, ExportSelection.SEQUENCE,
        ExportSelection.COLLECTION, ExportSelection.RANGE }) {
        assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, selection,
            false, false, false, true);
        assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, selection,
            true, false, false, false);
        assert_route (WorkerOperation.EXPORT, WorkerInput.RASTER, selection,
            false, false, false, false);
    }
    foreach (var input in new WorkerInput[] { WorkerInput.EDITABLE_RASTER, WorkerInput.FALLBACK_RASTER }) {
        assert_route (WorkerOperation.EXPORT, input, ExportSelection.NONE,
            false, false, true, true);
        assert_route (WorkerOperation.EXPORT, input, ExportSelection.NONE,
            false, false, false, false);
    }
    assert_route (WorkerOperation.EXPORT, WorkerInput.RASTER, ExportSelection.NONE,
        false, false, false, true);
    assert_route (WorkerOperation.EXPORT, WorkerInput.RASTER, ExportSelection.NONE,
        false, false, true, false);
    assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, ExportSelection.SEQUENCE,
        false, false, true, true);
    assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, ExportSelection.ANIMATION,
        false, false, true, true);
    assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, ExportSelection.COLLECTION,
        false, false, true, false);
    assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, ExportSelection.NONE,
        false, false, true, false);
    assert_route (WorkerOperation.EXPORT, WorkerInput.SOURCE, ExportSelection.NONE,
        false, true, false, false);
    assert_route (WorkerOperation.FRAME_TIMING, WorkerInput.SOURCE, ExportSelection.NONE,
        false, true, false, true);
    assert_route (WorkerOperation.FRAME_TIMING, WorkerInput.SOURCE, ExportSelection.NONE,
        false, false, false, true);
    assert_route (WorkerOperation.DECODE, WorkerInput.SOURCE, ExportSelection.NONE,
        false, true, false, false);
    assert_route (WorkerOperation.PROBE, WorkerInput.SOURCE, ExportSelection.PAGE,
        false, false, false, false);
    assert_route (WorkerOperation.RENDER_BUFFER, WorkerInput.EDITABLE_RASTER, ExportSelection.NONE,
        false, false, true, false);
    assert_route (WorkerOperation.UNKNOWN, WorkerInput.SOURCE, ExportSelection.NONE,
        false, false, false, false);
}

/** Verifies that transport and route flags survive serialization without permissive defaults. */
private void verify_worker_route_envelope () {
    try {
        var request = new WorkerRequest ();
        foreach (var input in new WorkerInput[] { WorkerInput.SOURCE, WorkerInput.RASTER,
            WorkerInput.EDITABLE_RASTER, WorkerInput.FALLBACK_RASTER }) {
            request.input_kind = input.token ();
            var restored = WorkerRequest.deserialize (request.serialize ());
            assert (restored.input_mode () == input);
        }
        request.input_kind = WorkerInput.SOURCE.token ();
        request.set_selection_mode (ExportSelection.PAGE);
        request.stage_frame = true;
        var restored = WorkerRequest.deserialize (request.serialize ());
        assert (restored.stage_frame && restored.selection_mode () == ExportSelection.PAGE);
        request.stage_frame = false;
        request.set_selection_mode (ExportSelection.NONE);
        request.heif_timing = true;
        restored = WorkerRequest.deserialize (request.serialize ());
        assert (restored.heif_timing);
        foreach (var key in new string[] { "input-kind", "stage-frame", "heif-timing" }) {
            foreach (var missing in new bool[] { false, true }) {
                var parser = new Json.Parser ();
                parser.load_from_data (request.serialize ());
                var root = parser.get_root ().get_object ();
                if (missing) {
                    root.remove_member (key);
                } else {
                    root.set_int_member (key, 1);
                }
                try {
                    WorkerRequest.deserialize (Json.to_string (parser.get_root (), false));
                    assert_not_reached ();
                } catch (ImageError.DECODE error) {
                    // Every route field is required and strictly typed.
                }
            }
        }
        request.input_kind = "unknown";
        try {
            WorkerRequest.deserialize (request.serialize ());
            assert_not_reached ();
        } catch (ImageError.DECODE error) {
            // Unknown input transports are never interpreted as original images.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Runs the worker request, conversion and response protocol regressions. */
int main () {
    verify_worker_routes ();
    verify_worker_route_envelope ();
    verify_encoder_settings_snapshot ();
    verify_decode_options_snapshot ();
    verify_decode_wire_validation ();
    verify_typed_policy_round_trip ();
    verify_format_inventory ();
    verify_layout_compatibility ();
    verify_catalog_capabilities ();
    check_protocol_round_trips ();
    verify_failure_round_trips ();
    verify_rational_probe ();
    verify_export_policy_round_trip ();
    verify_encoder_wire_validation ();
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
    verify_retired_geometry ();
    verify_extended_gain_map_profiles ();
    verify_protocol_version ();
    verify_retired_authoring_fields ();
    verify_retired_adjustment_envelopes ();
    verify_jxl_tone_round_trip ();
    return 0;
}
