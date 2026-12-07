using ImageKit;

/** Creates a nondefault recipe exercising every legacy and active property. */
private RenderOptions adjusted_recipe () {
    var recipe = new RenderOptions ();
    recipe.version = 4;
    recipe.hlg_display_peak_nits = 600;
    recipe.hlg_system_gamma = 1.1;
    recipe.straighten_crop = true;
    recipe.turns = -3;
    recipe.nearest_neighbor = true;
    recipe.flip_x = true;
    recipe.flip_y = true;
    recipe.angle = -45;
    recipe.exposure = 10;
    recipe.contrast = 4;
    recipe.brightness = -0.125;
    recipe.highlights = 1;
    recipe.shadows = -1;
    recipe.whites = 0.24;
    recipe.blacks = -0.17;
    recipe.saturation = 3;
    recipe.vibrance = -0.23;
    recipe.temperature = 0.47;
    recipe.tint = -0.31;
    recipe.clarity = 0.12;
    recipe.sharpness = 2;
    recipe.vignette = -0.21;
    recipe.filter = "warm";
    recipe.filter_intensity = 0.25;
    recipe.crop_x = 0.25;
    recipe.crop_y = 0.125;
    recipe.crop_width = 0.75;
    recipe.crop_height = 0.875;
    recipe.monochrome = true;
    recipe.sharpen = true;
    return recipe;
}

/** Exercises the GLib property inventory, including compatibility-only fields. */
private void check_properties () {
    var original = adjusted_recipe ();
    var defaults = new RenderOptions ();
    assert (defaults.is_default ());
    assert (defaults.copy ().is_default ());
    assert (defaults.serialize () == defaults.copy ().serialize ());
    var copy = original.copy ();
    foreach (var property in ((ObjectClass) typeof (RenderOptions).class_ref ()).list_properties ()) {
        var value = Value (property.value_type);
        var copied = Value (property.value_type);
        original.get_property (property.name, ref value);
        copy.get_property (property.name, ref copied);
        assert (!property.value_defaults (value));
        assert (property.values_cmp (value, copied) == 0);

        var isolated = new RenderOptions ();
        isolated.set_property (property.name, value);
        assert (!isolated.is_default ());
        assert (isolated.serialize () != defaults.serialize ());
    }
    foreach (int version in new int[] {1, 2, 3, 4}) {
        original.version = version;
        original.straighten_crop = version >= 3;
        original.hlg_display_peak_nits = version == 4 ? 600 : 1000;
        original.hlg_system_gamma = version == 4 ? 1.1 : 1.2;
        var expected = original.serialize ();
        copy = original.copy ().copy ().copy ();
        assert (copy != original);
        assert (copy.version == version);
        assert (copy.serialize () == expected);
        assert (expected.contains ("nearest-neighbour"));
    }
    copy.filter = "";
    copy.crop_x = 0;
    assert (original.filter == "warm");
    assert (original.crop_x == 0.25);
}

/** Checks that each removed photographic effect is rejected rather than silently discarded. */
private void check_scope_rejection () {
    var legacy = adjusted_recipe ();
    var defaults = new RenderOptions ();
    foreach (var name in new string[] { "exposure", "contrast", "brightness", "highlights",
        "shadows", "whites", "blacks", "saturation", "vibrance", "temperature", "tint",
        "clarity", "sharpness", "vignette", "filter", "filter-intensity", "monochrome", "sharpen" }) {
        var property = ((ObjectClass) typeof (RenderOptions).class_ref ()).find_property (name);
        var value = Value (property.value_type);
        legacy.get_property (name, ref value);
        var recipe = new RenderOptions ();
        recipe.set_property (name, value);
        assert (recipe.copy ().serialize () == recipe.serialize ());
        try {
            recipe.validate ();
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED failure) {
            // The compatibility property remains readable but cannot alter pixels.
        } catch (Error failure) {
            error ("Unexpected scope validation failure: %s", failure.message);
        }
        try {
            RenderOptions.deserialize (recipe.serialize ());
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED failure) {
            // Saved legacy effects must fail explicitly as well.
        } catch (Error failure) {
            error ("Unexpected recipe parsing failure: %s", failure.message);
        }
    }
    try {
        var recipe = RenderOptions.deserialize (defaults.serialize ());
        recipe.crop_width = 0.75;
        recipe.turns = 1;
        recipe.validate ();
    } catch (Error failure) {
        error ("Geometry-only recipe failed: %s", failure.message);
    }
}

/** Checks legacy neutral recipe normalization and copy behavior. */
private void check_legacy_defaults () {
    try {
        var recipe = RenderOptions.deserialize ("{\"version\":1,\"nearest-neighbour\":true}");
        assert (recipe.copy ().version == 1);
        assert (recipe.copy ().nearest_neighbor);
        assert (!recipe.is_default ());
    } catch (Error failure) {
        error ("Legacy recipe failed: %s", failure.message);
    }
    var defaults = new RenderOptions ();
    var candidate = new RenderOptions ();
    candidate.exposure = -0.0;
    candidate.crop_x = -0.0;
    candidate.angle = -1e-90;
    candidate.filter = null;
    var copy = candidate.copy ();
    assert (Math.copysign (1.0, copy.exposure) == 1.0);
    assert (Math.copysign (1.0, copy.crop_x) == 1.0);
    assert (copy.angle == 0);
    assert (copy.filter == "original");
    assert (copy.is_default ());
    assert (copy.serialize () == defaults.serialize ());
    candidate.angle = double.NAN;
    candidate.crop_width = double.NAN;
    assert (candidate.copy ().is_default ());
    try {
        candidate.validate ();
        assert_not_reached ();
    } catch (Error failure) {
        assert (failure is ImageError.INVALID_RECIPE);
    }
    candidate.angle = -1e-89;
    candidate.crop_width = 1;
    candidate.contrast = -0.0;
    candidate.filter = "";
    copy = candidate.copy ();
    assert (copy.angle == candidate.angle);
    assert (copy.filter == "");
    assert (Math.copysign (1.0, copy.contrast) == -1.0);
    assert (!copy.is_default ());
}

private void check_normalized_preview () {
    var edits = new RenderOptions () {
        crop_x = 0.25,
        crop_width = 0.75,
        nearest_neighbor = true,
        exposure = -0.0
    };
    var default_json = new RenderOptions ().serialize ();
    foreach (int version in new int[] {1, 2}) {
        edits.version = version;
        var normalized = edits.copy ();
        normalized.crop_x = 0;
        normalized.crop_width = 1;
        normalized.nearest_neighbor = false;
        assert (normalized.is_default () == (normalized.serialize () == default_json));
        assert (normalized.is_default () == (version == 2));
    }
}

/** Tests conservative ratio-preserving trim geometry and recipe compatibility. */
private void check_straightened_size () {
    try {
        int width, height;
        RenderOptions.straightened_size (1600, 1200, 0, out width, out height);
        assert (width == 1600 && height == 1200);
        foreach (var angle in new double[] { -45, -30, 15, 45 }) {
            RenderOptions.straightened_size (1600, 1200, angle, out width, out height);
            var radians = Math.fabs (angle) * Math.PI / 180;
            assert (width > 0 && height > 0);
            assert (Math.fabs (width - height * 4.0 / 3.0) < 2);
            assert (width * Math.cos (radians) + height * Math.sin (radians) <= 1596);
            assert (width * Math.sin (radians) + height * Math.cos (radians) <= 1196);
        }
        var recipe = new RenderOptions () { version = 3, angle = 15, straighten_crop = true };
        var decoded = RenderOptions.deserialize (recipe.serialize ());
        assert (decoded.copy ().straighten_crop && decoded.version == 3);
        decoded.version = 2;
        try {
            decoded.validate ();
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE error) {
            // Version two cannot carry an automatic rotation trim.
        }
        try {
            RenderOptions.straightened_size (2, 2, 15, out width, out height);
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE error) {
            // A too-small crop must not claim to have a safe interior.
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

private void check_invalid_copy () {
    if (Test.subprocess ()) {
        var invalid = new RenderOptions ();
        invalid.crop_width = 0;
        invalid.copy ();
        return;
    }
    Test.trap_subprocess (null, 5 * TimeSpan.SECOND, 0);
    Test.trap_assert_failed ();
    Test.trap_assert_stderr ("*code should not be reached*");
}

/** Checks explicit HLG recipe settings and rejects absent or downgraded parameters. */
private void check_hlg_reference_display () {
    try {
        var recipe = new RenderOptions () { version = 4, hlg_display_peak_nits = 600,
            hlg_system_gamma = 1.1 };
        var parsed = RenderOptions.deserialize (recipe.serialize ());
        assert (parsed.version == 4 && parsed.hlg_display_peak_nits == 600);
        assert (parsed.hlg_system_gamma == 1.1);
        recipe.hlg_system_gamma = 0;
        parsed = RenderOptions.deserialize (recipe.serialize ());
        assert (parsed.hlg_system_gamma == 0 && parsed.copy ().hlg_system_gamma == 0);
        foreach (var text in new string[] {
            "{\"version\":4}",
            "{\"version\":4,\"hlg-display-peak-nits\":600}",
            "{\"version\":3,\"hlg-display-peak-nits\":600}",
            "{\"version\":4,\"hlg-display-peak-nits\":0,\"hlg-system-gamma\":1.2}",
            "{\"version\":4,\"hlg-display-peak-nits\":100,\"hlg-system-gamma\":0}"
        }) {
            try {
                RenderOptions.deserialize (text);
                assert_not_reached ();
            } catch (ImageError.INVALID_RECIPE error) {
                // Missing, downgraded and out-of-range settings must not be applied.
            }
        }
    } catch (Error error) {
        assert_not_reached ();
    }
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/render-options/property-inventory", check_properties);
    Test.add_func ("/render-options/legacy-defaults", check_legacy_defaults);
    Test.add_func ("/render-options/scope-rejection", check_scope_rejection);
    Test.add_func ("/render-options/normalized-preview", check_normalized_preview);
    Test.add_func ("/render-options/invalid-copy", check_invalid_copy);
    Test.add_func ("/render-options/straightened-size", check_straightened_size);
    Test.add_func ("/render-options/hlg-reference-display", check_hlg_reference_display);
    return Test.run ();
}
