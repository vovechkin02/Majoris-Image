using ImageKit;

/** Creates a nondefault recipe exercising the active geometry properties. */
private RenderOptions adjusted_recipe () {
    var recipe = new RenderOptions ();
    recipe.version = 1;
    recipe.turns = -3;
    recipe.nearest_neighbor = true;
    recipe.flip_x = true;
    recipe.flip_y = true;
    recipe.crop_x = 0.25;
    recipe.crop_y = 0.125;
    recipe.crop_width = 0.75;
    recipe.crop_height = 0.875;
    return recipe;
}

/** Exercises the GLib property inventory, for active image geometry. */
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
    foreach (int version in new int[] {1, 2}) {
        original.version = version;
        var expected = original.serialize ();
        copy = original.copy ().copy ().copy ();
        assert (copy != original);
        assert (copy.version == version);
        assert (copy.serialize () == expected);
        assert (expected.contains ("nearest-neighbour"));
    }
    copy.crop_x = 0;
    assert (original.crop_x == 0.25);
}

/** Checks that each removed photographic effect is rejected rather than silently discarded. */
private void check_scope_rejection () {
    var defaults = new RenderOptions ();
    foreach (var name in new string[] { "exposure", "contrast", "brightness", "highlights",
        "shadows", "whites", "blacks", "saturation", "vibrance", "temperature", "tint",
        "clarity", "sharpness", "vignette", "filter", "filter-intensity", "monochrome", "sharpen" }) {
        var value = name == "filter" ? "\"warm\"" :
            (name == "monochrome" || name == "sharpen" ? "true" : "0.5");
        try {
            RenderOptions.deserialize ("{\"version\":2,\"%s\":%s}".printf (name, value));
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            error ("Unexpected recipe parsing failure: %s", failure.message);
        }
    }
    try {
        var neutral = RenderOptions.deserialize ("{\"version\":2,\"exposure\":0,\"contrast\":1,\"filter\":\"original\"}");
        assert (neutral.is_default ());
    } catch (Error failure) {
        error ("Neutral legacy recipe failed: %s", failure.message);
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
    candidate.crop_x = -0.0;
    candidate.crop_y = 1e-90;
    var copy = candidate.copy ();
    assert (Math.copysign (1.0, copy.crop_x) == 1.0);
    assert (copy.crop_y == 0);
    assert (copy.is_default ());
    assert (copy.serialize () == defaults.serialize ());
    candidate.crop_y = double.NAN;
    candidate.crop_width = double.NAN;
    assert (candidate.copy ().is_default ());
    try {
        candidate.validate ();
        assert_not_reached ();
    } catch (Error failure) {
        assert (failure is ImageError.INVALID_RECIPE);
    }
    candidate.crop_y = 1e-89;
    candidate.crop_width = 1;
    copy = candidate.copy ();
    assert (copy.crop_y == candidate.crop_y);
    assert (!copy.is_default ());
}

private void check_normalized_preview () {
    var edits = new RenderOptions () {
        crop_x = 0.25,
        crop_width = 0.75,
        nearest_neighbor = true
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

/** Verifies retired geometry keys cannot be silently accepted in a private recipe. */
private void check_retired_geometry () {
    foreach (var name in new string[] { "angle", "straighten-crop", "hlg-display-peak-nits",
        "hlg-system-gamma" }) {
        try {
            RenderOptions.deserialize ("{\"version\":2,\"%s\":1}".printf (name));
            assert_not_reached ();
        } catch (ImageError.UNSUPPORTED failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            error ("Unexpected geometry rejection: %s", failure.message);
        }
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

/** Verifies old specialist recipe versions are rejected even without extra fields. */
private void check_retired_recipe_versions () {
    foreach (var version in new int[] { 3, 4 }) {
        try {
            RenderOptions.deserialize ("{\"version\":%d}".printf (version));
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            error ("Unexpected geometry version rejection: %s", failure.message);
        }
    }
}

/** Normalizes signed legacy quarter turns without changing the serialized recipe. */
private void check_typed_rotation () {
    var recipe = new RenderOptions ();
    foreach (var turns in new int[] { int.MIN, -9, -8, -7, -6, -5, -4, -3, -2, -1,
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, int.MAX }) {
        recipe.turns = turns;
        var expected = (CropRotation) (((turns % 4) + 4) % 4);
        assert (recipe.rotation () == expected);
        assert (recipe.copy ().turns == turns);
        try {
            var parsed = RenderOptions.deserialize (recipe.serialize ());
            assert (parsed.turns == turns && parsed.rotation () == expected);
        } catch (Error failure) {
            error ("Rotation compatibility failed: %s", failure.message);
        }
    }
}

int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/render-options/property-inventory", check_properties);
    Test.add_func ("/render-options/typed-rotation", check_typed_rotation);
    Test.add_func ("/render-options/legacy-defaults", check_legacy_defaults);
    Test.add_func ("/render-options/scope-rejection", check_scope_rejection);
    Test.add_func ("/render-options/normalized-preview", check_normalized_preview);
    Test.add_func ("/render-options/invalid-copy", check_invalid_copy);
    Test.add_func ("/render-options/retired-geometry", check_retired_geometry);
    Test.add_func ("/render-options/retired-versions", check_retired_recipe_versions);
    return Test.run ();
}
