using ImageKit;

/** Asserts that static validation agrees with the format's advertised contract. */
private void check_options (string format, bool hdr, int depth, bool valid,
                            string compression = "deflate", bool lossless = false) {
    var options = new ExportOptions ();
    options.format = format;
    options.hdr = hdr;
    options.bit_depth = depth;
    options.compression = compression;
    options.lossless = lossless;
    options.metadata = "remove-all";
    try {
        options.validate ();
        assert (valid);
    } catch (ImageError.EXPORT error) {
        assert (!valid);
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Looks up a canonical identifier in the validated catalog. */
private unowned Json.Object find_format (Json.Array entries, string id) {
    for (uint index = 0; index < entries.get_length (); index++) {
        unowned Json.Object entry = entries.get_object_element (index);
        if (entry.get_string_member ("id") == id) {
            return entry;
        }
    }
    assert_not_reached ();
}

/** Checks mode capability flags against the actual worker build configuration. */
private async void verify_catalog (bool gain_map, bool containers, bool avif_sequences,
                                   bool heif_sequences, bool jxl_gain_maps) throws Error {
    var registry = new EncoderRegistry ();
    var parser = new Json.Parser ();
    parser.load_from_data (yield registry.installed_encoders ());
    var root = parser.get_root ().get_object ();
    assert (root.get_int_member ("version") == 1);
    var entries = root.get_array_member ("encoders");
    assert (entries.get_length () == 34);
    // Every catalog identifier and alias remains usable by ordinary Save As.
    for (uint index = 0; index < entries.get_length (); index++) {
        unowned Json.Object entry = entries.get_object_element (index);
        var id = entry.get_string_member ("id");
        var settings = ExportOptions.for_destination (File.new_for_path ("photo." + id.up ()));
        assert (settings.format == id && settings.dynamic_range == "fidelity" &&
            settings.alpha_mode == "preserve" && settings.bit_depth == 0);
        unowned Json.Array aliases = entry.get_array_member ("aliases");
        for (uint alias = 0; alias < aliases.get_length (); alias++) {
            var request = ExportOptions.for_destination (File.new_for_path (
                "photo." + aliases.get_string_element (alias).up ()));
            assert (request.format == id);
        }
    }
    assert (root.get_boolean_member ("incremental-sequence"));
    assert (root.get_boolean_member ("apng-range"));
    assert (root.get_boolean_member ("source-metadata"));
    assert (root.get_boolean_member ("extended-sequence-hdr"));
    assert (root.get_boolean_member ("apng-static-hdr"));
    assert (root.get_boolean_member ("apng-source-mastering"));
    assert (root.get_boolean_member ("jxl-gain-map-pair") == jxl_gain_maps);
    assert (root.get_boolean_member ("png-gain-map-pair"));
    assert (root.get_boolean_member ("png-gain-map-pair-primaries"));
    assert (root.get_boolean_member ("jxl-gain-map-pair-primaries") == jxl_gain_maps);
    assert (root.get_boolean_member ("uhdr-gain-map-pair") == gain_map);
    assert (root.get_boolean_member ("heif-gain-map-pair") == containers);
    assert (root.get_boolean_member ("avif-gain-map-pair") == containers);
    assert (root.get_boolean_member ("uhdr-gain-map-pair-primaries") == gain_map);
    assert (root.get_boolean_member ("heif-gain-map-pair-primaries") == containers);
    assert (root.get_boolean_member ("avif-gain-map-pair-primaries") == containers);
    assert (root.get_boolean_member ("heif-collection-static-hdr"));
    assert (root.get_boolean_member ("measured-hdr-items"));
    assert (root.get_boolean_member ("bc-data-textures"));
    assert (root.get_boolean_member ("advanced-still-textures"));
    assert (root.get_boolean_member ("advanced-texture-collections"));
    assert (root.get_boolean_member ("bptc-all-mode-decode"));
    foreach (var id in new string[] { "dds", "ktx", "ktx2" }) {
        var mode = find_format (entries, id).get_object_member ("hdr");
        assert (mode.get_boolean_member ("available"));
        assert (mode.get_boolean_member ("advanced-still-textures"));
        assert (mode.get_string_member ("bptc-decoder-scope") == "bc6h-all-modes");
        assert (mode.get_int_member ("automatic-bit-depth") == 32);
        assert (mode.get_boolean_member ("hdr-astc") == (id == "ktx2"));
        var collection = find_format (entries, id).get_object_member ("multipage");
        assert (collection.get_boolean_member ("hdr-available"));
        assert (collection.get_boolean_member ("advanced-texture-collections"));
        assert (collection.get_boolean_member ("mip-array"));
        assert (collection.get_boolean_member ("cube-array-mip-chain"));
    }
    foreach (var id in new string[] { "jpeg", "png", "tiff", "webp", "avif", "heif",
        "jxl", "gif", "jp2", "bmp", "ico", "qoi", "tga", "dds", "pbm", "pgm", "ppm",
        "pam", "pcx", "xbm", "xpm", "icns", "wbmp", "farbfeld", "psd", "psb",
        "ktx", "ktx2", "astc", "j2k" }) {
        var mode = find_format (entries, id).get_object_member ("sdr");
        assert (mode.get_boolean_member ("available"));
        assert (mode.get_boolean_member ("required-baseline"));
    }
    foreach (var id in new string[] { "hdr", "pfm" }) {
        var mode = find_format (entries, id).get_object_member ("hdr");
        assert (mode.get_boolean_member ("available"));
        assert (mode.get_int_member ("automatic-bit-depth") == 32);
    }
    var icns = find_format (entries, "icns").get_object_member ("sdr");
    assert (icns.get_array_member ("square-icon-sizes").get_length () == 8);
    assert (find_format (entries, "ktx2").get_object_member ("multipage")
        .get_boolean_member ("zlib-compression"));
    assert (find_format (entries, "ktx2").get_object_member ("multipage")
        .get_boolean_member ("zstd-compression"));
    assert (find_format (entries, "dds").get_object_member ("multipage")
        .get_boolean_member ("block-compression"));
    assert (find_format (entries, "dds").get_object_member ("sdr")
        .get_int_member ("bc2-alpha-bits") == 4);
    assert (icns.get_array_member ("compression-options").get_length () == 5);
    assert (root.get_boolean_member ("icns-indexed"));
    assert (root.get_boolean_member ("texture-layouts-v2"));
    assert (root.get_boolean_member ("priority2-parity-closure"));
    assert (root.get_boolean_member ("priority2-advanced-profiles"));
    assert (root.get_boolean_member ("texture-cube-arrays"));
    assert (root.get_boolean_member ("ktx2-bc-supercompression"));
    assert (find_format (entries, "ktx2").get_object_member ("multipage")
        .get_boolean_member ("bc-supercompression"));
    assert (root.get_boolean_member ("generated-mipmaps"));
    assert (root.get_boolean_member ("generated-bc-mipmaps"));
    assert (root.get_boolean_member ("jp2-precision-layouts"));
    assert (root.get_boolean_member ("tiff-sample-layouts"));
    assert (root.get_boolean_member ("tiff-linear-sample-layouts"));
    assert (root.get_boolean_member ("tiff-linear-gray-layouts"));
    assert (root.get_boolean_member ("tiff-collection-layouts"));
    assert (root.get_boolean_member ("jp2-lossy-precision-layouts"));
    assert (root.get_boolean_member ("bmp-bitfield-variants"));
    assert (root.get_boolean_member ("pam-gray"));
    foreach (var id in new string[] { "dds", "ktx", "ktx2" }) {
        var layout = find_format (entries, id).get_object_member ("multipage");
        assert (layout.get_boolean_member ("cube-mip-chain"));
        assert (layout.get_boolean_member ("cube-array"));
        var layout_compression = layout.get_array_member ("layout-compression-options");
        assert (layout_compression.get_length () == (id == "ktx2" ? 42 : id == "ktx" ? 39 : 11));
        assert (layout_compression.get_string_element (layout_compression.get_length () - 1) ==
            "bc7-linear");
    }
    assert (find_format (entries, "bmp").get_object_member ("sdr")
        .get_array_member ("compression-options").get_length () == 9);
    assert (find_format (entries, "ico").get_object_member ("sdr")
        .get_array_member ("compression-options").get_length () == 5);
    assert (find_format (entries, "ktx2").get_object_member ("multipage")
        .get_boolean_member ("block-compression"));
    assert (find_format (entries, "ktx").get_object_member ("multipage")
        .get_boolean_member ("block-compression"));
    var psd = find_format (entries, "psd").get_object_member ("sdr");
    assert (psd.get_string_member ("document-mode") == "flattened-composite");
    assert (psd.get_boolean_member ("continuous-alpha"));
    assert (find_format (entries, "psb").get_object_member ("sdr")
        .get_boolean_member ("continuous-alpha"));
    var astc = find_format (entries, "astc").get_object_member ("sdr");
    assert (astc.get_string_member ("sample-type") == "block-compressed");
    assert (astc.get_string_member ("lossless") == "unsupported");
    var jpeg = find_format (entries, "jpeg");
    assert (jpeg.get_array_member ("aliases").get_string_element (0) == "jpg");
    assert (jpeg.get_boolean_member ("lossless-jpeg-transform"));
    assert (!jpeg.get_object_member ("hdr").get_boolean_member ("implemented"));
    foreach (var id in new string[] { "gif", "webp", "png", "avif", "jxl", "heif" }) {
        var entry = find_format (entries, id);
        var animation = entry.get_object_member ("animation");
        assert (animation.get_boolean_member ("implemented"));
        assert (animation.get_boolean_member ("available") ==
            (id == "avif" ? avif_sequences : id == "heif" ? heif_sequences : true));
        assert (animation.get_boolean_member ("required-baseline"));
        assert (animation.get_int_member ("delay-quantum-ms") == (id == "gif" ? 10 : 1));
        assert (animation.get_int_member ("max-frames") == (id == "png" ? 1024 : 128));
        assert (animation.get_int_member ("max-frame-pixels") ==
            (id == "heif" ? 16777216 : 33554432));
        assert (animation.get_boolean_member ("incremental-output") == (id == "png"));
        assert (animation.get_int_member ("max-staging-bytes") ==
            (id == "png" ? 536870912 : 134217728));
    }
    assert (!jpeg.get_object_member ("animation").get_boolean_member ("implemented"));
    var multipage = find_format (entries, "tiff").get_object_member ("multipage");
    assert (multipage.get_boolean_member ("available"));
    assert (multipage.get_boolean_member ("incremental-output"));
    assert (multipage.get_boolean_member ("page-metadata-retention"));
    assert (multipage.get_boolean_member ("direct-hdr-available"));
    assert (root.get_boolean_member ("tiff-icc-static-hdr"));
    assert (multipage.get_boolean_member ("static-hdr-metadata"));
    assert (multipage.get_boolean_member ("source-mastering-retention"));
    assert (multipage.get_boolean_member ("measured-hdr-light"));
    assert (multipage.get_boolean_member ("extended-hdr-policies"));
    assert (multipage.get_int_member ("max-pages") == 1024);
    foreach (var id in new string[] { "ico", "icns", "heif", "avif", "exr",
        "dds", "ktx", "ktx2" }) {
        var collection = find_format (entries, id).get_object_member ("multipage");
        assert (collection.get_boolean_member ("implemented"));
        assert (collection.get_boolean_member ("available"));
        assert (collection.get_boolean_member ("required-baseline"));
        assert (collection.get_int_member ("max-pages") == (id == "icns" ? 7 : 128));
        assert (collection.get_boolean_member ("sdr-available") == (id != "exr"));
        assert (collection.get_boolean_member ("hdr-available") ==
            (id == "exr" || id == "heif" || id == "avif" ||
                id == "dds" || id == "ktx" || id == "ktx2"));
        assert (collection.get_boolean_member ("static-hdr-metadata") ==
            (id == "heif" || id == "avif"));
        assert (collection.get_boolean_member ("source-mastering-retention") ==
            (id == "heif" || id == "avif"));
        assert (collection.get_boolean_member ("variable-page-size") ==
            (id == "ico" || id == "icns" || id == "heif" || id == "avif"));
    }

    assert (find_format (entries, "png").get_object_member ("animation")
        .get_boolean_member ("direct-hdr-available"));
    var png = find_format (entries, "png").get_object_member ("sdr");
    assert (png.get_boolean_member ("available"));
    assert (png.get_array_member ("bit-depths").get_int_element (1) == 16);
    assert (png.get_boolean_member ("continuous-alpha"));
    assert (png.get_int_member ("automatic-bit-depth") == 16);
    assert (png.get_string_member ("sample-type") == "unsigned-integer");
    assert (!jpeg.get_object_member ("sdr").get_boolean_member ("continuous-alpha"));
    var tiff = find_format (entries, "tiff").get_object_member ("hdr");
    assert (tiff.get_boolean_member ("available"));
    assert (tiff.get_array_member ("bit-depths").get_int_element (0) == 32);
    assert (tiff.get_string_member ("sample-type") == "float");
    assert (tiff.get_array_member ("profiles").get_string_element (1) == "linear-srgb");
    assert (find_format (entries, "exr").get_object_member ("multipage")
        .get_boolean_member ("named-float-channels"));
    foreach (var id in new string[] { "exr", "jxl" }) {
        var mode = find_format (entries, id).get_object_member ("hdr");
        assert (mode.get_boolean_member ("available"));
        assert (mode.get_array_member ("bit-depths").get_int_element (1) == 32);
    }
    foreach (var id in new string[] { "uhdr", "avif", "heif" }) {
        var mode = find_format (entries, id).get_object_member ("hdr");
        assert (mode.get_boolean_member ("available") == (id == "uhdr" ? gain_map : containers));
        assert (mode.get_boolean_member ("gain-map"));
        assert (mode.get_boolean_member ("required-baseline"));
        assert (!mode.get_boolean_member ("continuous-alpha"));
        assert (mode.get_string_member ("sample-type") == "codec-defined");
        assert (mode.get_int_member ("automatic-bit-depth") == 0);
        assert (mode.get_array_member ("bit-depths").get_length () == 0);
    }
    foreach (var id in new string[] { "png", "avif", "heif", "jxl", "tiff" }) {
        var representations = find_format (entries, id).get_object_member ("hdr-representations");
        foreach (var transfer in new string[] { "pq", "hlg" }) {
            var mode = representations.get_object_member (transfer);
            assert (mode.get_boolean_member ("available"));
            assert (mode.get_boolean_member ("required-baseline"));
            assert (mode.get_boolean_member ("continuous-alpha"));
            assert (mode.get_array_member ("bit-depths").get_int_element (0) ==
                (id == "png" || id == "jxl" || id == "tiff" ? 16 : 10));
            var static_metadata = id in new string[] { "png", "heif", "avif", "tiff" };
            assert (mode.get_boolean_member ("static-hdr-metadata") == static_metadata);
            assert (mode.get_boolean_member ("source-mastering-retention") == static_metadata);
            assert (mode.get_boolean_member ("lossless-selectable") == (id == "jxl"));
            assert (mode.get_array_member ("gamut-policies").get_length () == 3);
        }
    }
    var jxl_gain = find_format (entries, "jxl").get_object_member ("hdr-representations")
        .get_object_member ("gain-map");
    assert (jxl_gain.get_boolean_member ("available") == root.get_boolean_member ("jxl-gain-map"));
    assert (jxl_gain.get_boolean_member ("required-baseline"));
    assert (jxl_gain.get_boolean_member ("available") == jxl_gain_maps);
    assert (jxl_gain.get_boolean_member ("continuous-alpha"));
    assert (jxl_gain.get_array_member ("bit-depths").get_length () == 0);
    var profiles = find_format (entries, "jxl").get_object_member ("hdr-representations");
    foreach (var mode in new string[] { "gain-map-hdr-base", "gain-map-rgb",
        "gain-map-hdr-base-rgb" }) {
        var details = profiles.get_object_member (mode);
        var backward = mode == "gain-map-hdr-base" || mode == "gain-map-hdr-base-rgb";
        var rgb = mode == "gain-map-rgb" || mode == "gain-map-hdr-base-rgb";
        assert (details.get_boolean_member ("available") == jxl_gain_maps);
        assert (details.get_boolean_member ("available") ==
            root.get_boolean_member ("jxl-gain-map-profiles"));
        assert (details.get_string_member ("base-transfer") == (backward ? "pq" : "srgb"));
        assert (details.get_int_member ("gain-map-channels") == (rgb ? 3 : 1));
        assert (details.get_boolean_member ("continuous-alpha"));
        assert (details.get_array_member ("bit-depths").get_length () == 0);
    }
    foreach (var mode in new string[] { "gain-map-hlg-base", "gain-map-hlg-base-rgb" }) {
        var details = profiles.get_object_member (mode);
        assert (details.get_boolean_member ("available") == jxl_gain_maps);
        assert (details.get_boolean_member ("available") ==
            root.get_boolean_member ("jxl-gain-map-hlg"));
        assert (details.get_string_member ("base-transfer") == "hlg");
        assert (details.get_string_member ("profile") == "rec2020");
        assert (details.get_int_member ("gain-map-channels") ==
            (mode == "gain-map-hlg-base-rgb" ? 3 : 1));
        assert (details.get_boolean_member ("continuous-alpha"));
    }
    assert (!find_format (entries, "uhdr").get_object_member ("sdr")
        .get_boolean_member ("available"));

    if (!gain_map) {
        // A missing encoder must fail before decoding an otherwise invalid source.
        var input = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
            "encoder-unavailable-source"));
        var destination = File.new_for_path (Path.build_filename (Environment.get_tmp_dir (),
            "encoder-unavailable-output.jpg"));
        FileUtils.set_contents (input.get_path (), "not an image");
        var options = new ExportOptions ();
        options.format = "uhdr";
        options.hdr = true;
        try {
            yield registry.encode (new ImageSource (input), destination, options);
            assert_not_reached ();
        } catch (ImageError.CODEC_MISSING error) {
            assert (!destination.query_exists ());
        } finally {
            FileUtils.unlink (input.get_path ());
        }
    }

    var cancel = new Cancellable ();
    cancel.cancel ();
    try {
        yield registry.installed_encoders (cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        // Cancellation must not be reported as an empty or successful catalog.
    }
}

/** Rejects invalid explicit policies without launching a worker. */
private void verify_policy_validation () {
    var options = new ExportOptions ();
    options.format = "jpeg";
    options.bit_depth = 0;
    options.dynamic_range = "sdr";
    options.alpha_mode = "composite";
    options.background_red = 0.5;
    try {
        options.validate ();
    } catch (Error error) {
        assert_not_reached ();
    }
    options.dynamic_range = "hdr";
    assert_invalid (options);
    options.format = "jxl";
    options.profile = "display-p3";
    assert_invalid (options);
    options.profile = "linear-srgb";
    options.background_green = 2;
    assert_invalid (options);
    options.background_green = 1;
    options.tone_mode = "unknown";
    assert_invalid (options);
    options.tone_mode = "automatic";
    options.format = "uhdr";
    options.profile = "rec2020";
    options.bit_depth = 16;
    assert_invalid (options);
    options.bit_depth = 0;
    try {
        options.validate ();
    } catch (Error error) {
        assert_not_reached ();
    }
    options.format = "avif";
    options.hdr_representation = "hlg";
    options.metadata = "remove-all";
    options.peak_luminance_nits = 2000;
    assert_invalid (options);
    options.peak_luminance_nits = 1000;
    options.reference_white_nits = 1200;
    assert_invalid (options);
    options.reference_white_nits = 203;
    options.bit_depth = 10;
    try {
        options.validate ();
    } catch (Error error) {
        assert_not_reached ();
    }

}

/** Requires a policy error from public validation. */
private void assert_invalid (ExportOptions options) {
    try {
        options.validate ();
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        // Invalid caller settings must fail before worker execution.
    } catch (Error error) {
        assert_not_reached ();
    }
}

/** Checks destination inference and explicit fidelity-reduction controls without a worker. */
private void verify_consumer_options () throws Error {
    var apng = ExportOptions.for_destination (File.new_for_path ("photo.final.APNG"));
    assert (apng.format == "png" && apng.lossless && apng.dynamic_range == "fidelity");
    var tiff = ExportOptions.for_destination (File.new_for_uri ("https://example.invalid/photo.TIF"));
    assert (tiff.format == "tiff" && tiff.lossless);
    var jpeg = ExportOptions.for_destination (File.new_for_path ("photo.JPG"), true);
    assert (jpeg.format == "jpeg" && jpeg.dynamic_range == "fidelity-sdr" && !jpeg.lossless);
    jpeg.set_composite_background (0.25, 0.5, 1.0);
    assert (jpeg.alpha_mode == "composite" && jpeg.background_red == 0.25 &&
        jpeg.background_green == 0.5 && jpeg.background_blue == 1.0);
    try {
        jpeg.set_composite_background (1.0, -0.1, 0.0);
        assert_not_reached ();
    } catch (ImageError.EXPORT error) {
        assert (jpeg.background_red == 0.25 && jpeg.background_green == 0.5 &&
            jpeg.background_blue == 1.0 && jpeg.alpha_mode == "composite");
    }
    foreach (var name in new string[] { "photo", "photo.", ".png", "photo.unknown" }) {
        try {
            ExportOptions.for_destination (File.new_for_path (name));
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // No guessing from a missing or unsupported extension.
        }
    }
    var legacy = new ExportOptions ();
    assert (legacy.dynamic_range == "legacy" && legacy.alpha_mode == "legacy" && legacy.bit_depth == 16);
}

/** Runs static format checks and one asynchronous worker-discovery test. */
int main (string[] args) {
    if (args.length != 6) {
        return 2;
    }
    try {
        verify_consumer_options ();
    } catch (Error error) {
        stderr.printf ("%s\n", error.message);
        return 1;
    }
    check_options ("png", false, 16, true);
    check_options ("png", true, 16, true);
    check_options ("png", true, 8, false);
    check_options ("png", false, 16, false, "lzw");
    check_options ("jpeg", false, 16, false);
    check_options ("jpeg", false, 12, true);
    check_options ("jpeg", false, 8, true, "predictive", true);
    check_options ("jpeg", false, 12, true, "predictive", true);
    check_options ("jpeg", false, 16, true, "predictive", true);
    check_options ("jpeg", false, 12, false, "predictive");
    check_options ("ktx2", false, 8, true, "basis-etc1s");
    check_options ("ktx2", false, 8, true, "basis-uastc-zstd");
    check_options ("exr", true, 32, true, "tiled");
    check_options ("exr", true, 32, true, "tiled-grayscale-alpha");
    check_options ("jpg", false, 8, true);
    check_options ("jpeg", false, 16, true, "deflate", true);
    check_options ("tif", true, 32, true);
    check_options ("tiff", true, 16, false);
    check_options ("heic", false, 12, true);
    check_options ("heif", false, 16, false);
    check_options ("jxl", true, 32, true);
    check_options ("exr", true, 8, false);
    check_options ("exr", true, 16, true);
    check_options ("uhdr", false, 8, false);
    check_options ("uhdr", true, 16, true);
    check_options ("gif", false, 8, true);
    check_options ("gif", false, 16, false);
    check_options ("gif", false, 8, false, "deflate", true);
    check_options ("jp2", false, 16, true);
    check_options ("j2k", false, 16, true);
    foreach (var depth in new int[] { 10, 12 }) {
        check_options ("jp2", false, depth, true, "deflate", true);
        check_options ("j2k", false, depth, true, "grayscale", true);
        check_options ("jp2", false, depth, true, "rgba", true);
        check_options ("jp2", false, depth, true, "deflate", false);
        check_options ("j2k", false, depth, true, "grayscale", false);
        check_options ("jp2", false, depth, false, "rgba", false);
        check_options ("j2k", false, depth, false, "grayscale-alpha", true);
    }
    foreach (var layout in new string[] { "grayscale", "grayscale-alpha", "planar", "tiled" }) {
        check_options ("tiff", false, 8, true, layout, true);
        check_options ("tiff", false, 16, true, layout, true);
        check_options ("tiff", true, 32, true, layout);
    }
    check_options ("bmp", false, 8, true);
    check_options ("bmp", false, 16, false);
    check_options ("ico", false, 8, true);
    check_options ("qoi", false, 8, true);
    check_options ("tga", false, 8, true);
    foreach (var id in new string[] { "dds", "ktx", "ktx2" }) {
        check_options (id, true, 32, true, "none", true);
        check_options (id, true, 16, true, "none");
        check_options (id, true, 16, false, "none", true);
        check_options (id, true, 16, true, "bc6h-ufloat-mode11");
        check_options (id, true, 16, true, "bc6h-sfloat-mode11");
        check_options (id, true, 32, false, "bc6h-sfloat-mode11");
        check_options (id, false, 8, true, "bc7-balanced");
        check_options (id, false, 8, true, "bc7-linear");
        check_options (id, false, 8, false, "bc7-linear", true);
        check_options (id, false, 8, true, "generate-mipmaps-bc7-linear");
        check_options (id, false, 8, false, "bc7-balanced", true);
        check_options (id, true, 16, true, "bc6h-sfloat-balanced");
        check_options (id, false, 8, true, "bc7-mode6");
        check_options (id, false, 8, false, "bc7-mode6", true);
    }
    check_options ("astc", true, 16, true, "astc-hdr-4x4");
    check_options ("astc", true, 16, false, "astc-hdr-4x4", true);
    check_options ("astc", false, 8, true, "astc-srgb-12x12");
    check_options ("astc", false, 8, false, "astc-linear-4x4");
    check_options ("ktx", false, 8, true, "astc-linear-5x4");
    check_options ("ktx2", false, 8, true, "astc-srgb-12x10");
    check_options ("ktx", true, 16, false, "astc-hdr-4x4");
    check_options ("exr", true, 32, true, "tiled-mipmaps", true);
    check_options ("exr", true, 32, true, "tiled-ripmaps", true);
    check_options ("ktx2", true, 16, true, "astc-hdr-4x4");
    check_options ("ktx2", true, 16, true, "astc-hdr-12x12");
    check_options ("dds", true, 16, false, "astc-hdr-4x4");
    check_options ("ktx2", false, 8, false, "astc-hdr-4x4");
    check_options ("dds", false, 8, true);
    check_options ("dds", false, 8, true, "bc1");
    check_options ("dds", false, 8, true, "bc2");
    check_options ("dds", false, 8, true, "bc3");
    check_options ("dds", false, 8, false, "bc1", true);
    check_options ("dds", false, 8, false, "bc2", true);
    check_options ("dds", false, 8, false, "bc3", true);
    check_options ("pbm", false, 1, true);
    check_options ("pbm", false, 8, false);
    check_options ("pgm", false, 16, true);
    check_options ("ppm", false, 16, true);
    check_options ("pnm", false, 8, true);
    check_options ("hdr", true, 32, true);
    check_options ("hdr", true, 32, false, "deflate", true);
    check_options ("pfm", true, 32, true);
    check_options ("pam", false, 16, true);
    check_options ("pcx", false, 8, true);
    check_options ("xbm", false, 1, true);
    check_options ("xbm", false, 8, false);
    check_options ("xpm", false, 8, false, "deflate", true);
    check_options ("icns", false, 8, true);
    check_options ("icns", false, 8, true, "mono", true);
    check_options ("icns", false, 8, true, "jp2", true);
    check_options ("icns", false, 8, true, "indexed4", true);
    check_options ("icns", false, 8, true, "indexed8", true);
    check_options ("ico", false, 8, true, "dib", true);
    check_options ("bmp", false, 8, true, "rgb555");
    check_options ("bmp", false, 8, false, "rgb555", true);
    check_options ("bmp", false, 8, true, "bgra", true);
    check_options ("pam", false, 8, true, "grayscale", true);
    check_options ("pam", false, 16, true, "grayscale-alpha", true);
    check_options ("png", false, 8, false, "generate-mipmaps");
    foreach (var id in new string[] { "dds", "ktx", "ktx2" }) {
        check_options (id, false, 8, true, "generate-mipmaps", true);
        foreach (var profile in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
            "bc4-snorm", "bc5-snorm" }) {
            check_options (id, false, 8, true, "generate-mipmaps-" + profile);
            check_options (id, false, 8, false, "generate-mipmaps-" + profile, true);
        }
    }
    check_options ("bmp", false, 8, true, "rgb565");
    check_options ("bmp", false, 8, false, "rgb565", true);
    foreach (var compression in new string[] { "indexed1", "indexed4", "indexed8" }) {
        check_options ("bmp", false, 8, true, compression, true);
        check_options ("ico", false, 8, true, compression, true);
        check_options ("png", false, 8, false, compression);
    }
    foreach (var compression in new string[] { "bc1", "bc2", "bc3" }) {
        check_options ("ktx", false, 8, true, compression);
        check_options ("ktx", false, 8, false, compression, true);
        check_options ("ktx2", false, 8, true, compression);
        check_options ("ktx2", false, 8, false, compression, true);
    }
    foreach (var compression in new string[] { "bc4", "bc5", "bc4-snorm", "bc5-snorm" }) {
        foreach (var format in new string[] { "dds", "ktx", "ktx2" }) {
            check_options (format, false, 8, true, compression);
            check_options (format, false, 8, false, compression, true);
        }
        check_options ("png", false, 8, false, compression);
    }
    foreach (var compression in new string[] { "packbits", "zstd" }) {
        check_options ("tiff", false, 16, true, compression, true);
        check_options ("tiff", true, 32, true, compression, true);
        check_options ("png", false, 8, false, compression);
    }
    foreach (var compression in new string[] { "rle4", "rle8" }) {
        check_options ("bmp", false, 8, true, compression, true);
        check_options ("ico", false, 8, false, compression);
    }
    check_options ("png", false, 8, false, "dib");
    check_options ("wbmp", false, 1, true);
    check_options ("wbmp", false, 1, false, "deflate", true);
    check_options ("ff", false, 16, true);
    check_options ("farbfeld", false, 8, false);
    check_options ("psd", false, 16, true);
    check_options ("psb", false, 16, true);
    check_options ("ktx", false, 8, true);
    check_options ("ktx2", false, 8, true);
    check_options ("ktx2", false, 8, true, "zlib", true);
    check_options ("ktx2", false, 8, true, "zstd", true);
    check_options ("ktx", false, 8, false, "zstd");
    check_options ("ktx", false, 8, false, "zlib");
    check_options ("png", false, 8, false, "bc3");
    check_options ("astc", false, 8, true);
    check_options ("astc", false, 8, false, "deflate", true);
    verify_policy_validation ();
    var loop = new MainLoop ();
    var status = 0;
    verify_catalog.begin (args[1] == "enabled", args[2] == "enabled",
        args[3] == "enabled", args[4] == "enabled", args[5] == "enabled", (obj, result) => {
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
