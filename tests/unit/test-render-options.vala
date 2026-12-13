using ImageKit;

/** Verifies full-source defaults and independently copied exact selections. */
private void check_copy () {
    try {
        var geometry = new RenderOptions ();
        assert (geometry.is_default ());
        var full = geometry.resolve_region (16385, 7);
        assert (full.x == 0 && full.y == 0 && full.width == 16385 && full.height == 7);
        geometry.region = PixelRegion (16384, 6, 1, 1);
        geometry.rotation = CropRotation.CLOCKWISE_270;
        geometry.flip_x = true;
        var copy = geometry.copy ();
        var selected = copy.resolve_region (16385, 7);
        assert (selected.x == 16384 && selected.y == 6 && selected.width == 1 && selected.height == 1);
        assert (copy.rotation == CropRotation.CLOCKWISE_270 && copy.flip_x && !copy.flip_y);
        copy.region = null;
        copy.rotation = CropRotation.NONE;
        copy.flip_x = false;
        assert (copy.is_default () && !geometry.is_default ());
        assert (geometry.resolve_region (16385, 7).x == 16384);
    } catch (Error failure) {
        error ("Geometry copy failed: %s", failure.message);
    }
}

/** Encodes and parses the exact wire fields without GObject property coercion. */
private RenderOptions round_trip (RenderOptions geometry) throws Error {
    var node = new Json.Node (Json.NodeType.OBJECT);
    node.set_object (geometry.serialize_fields ());
    var parser = new Json.Parser ();
    parser.load_from_data (Json.to_string (node, false));
    return RenderOptions.deserialize_fields (parser.get_root ());
}

/** Checks integer coordinate and orthogonal orientation round trips. */
private void check_round_trip () {
    try {
        assert (round_trip (new RenderOptions ()).is_default ());
        for (var turn = 0; turn < 4; turn++) {
            for (var mirror = 0; mirror < 4; mirror++) {
                var geometry = new RenderOptions ();
                geometry.region = PixelRegion (1000001, 1000002, 3, 5);
                geometry.rotation = (CropRotation) turn;
                geometry.flip_x = (mirror & 1) != 0;
                geometry.flip_y = (mirror & 2) != 0;
                var parsed = round_trip (geometry);
                var bounds = parsed.resolve_region (1000010, 1000010);
                assert (bounds.x == 1000001 && bounds.y == 1000002 && bounds.width == 3 && bounds.height == 5);
                assert (parsed.rotation == geometry.rotation && parsed.flip_x == geometry.flip_x &&
                    parsed.flip_y == geometry.flip_y);
            }
        }
    } catch (Error failure) {
        error ("Geometry round trip failed: %s", failure.message);
    }
}

/** Rejects invalid coordinates rather than silently clamping or rounding. */
private void check_bounds () {
    var geometry = new RenderOptions ();
    foreach (var bounds in new PixelRegion[] { PixelRegion (-1, 0, 1, 1), PixelRegion (0, 0, 0, 1),
        PixelRegion (int.MAX, 0, 1, 1), PixelRegion (10, 0, 1, 1), PixelRegion (0, 9, 1, 2) }) {
        geometry.region = bounds;
        try {
            geometry.resolve_region (10, 10);
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            assert_not_reached ();
        }
    }
}

/** Rejects malformed and retired schemas including neutral legacy adjustments. */
private void check_schema () {
    foreach (var input in new string[] {
        "null", "[]", "{}", "{\"version\":2,\"crop-width\":1}",
        "{\"region\":null,\"rotation\":-1,\"flip-x\":false,\"flip-y\":false}",
        "{\"region\":null,\"rotation\":4,\"flip-x\":false,\"flip-y\":false}",
        "{\"region\":null,\"rotation\":1.0,\"flip-x\":false,\"flip-y\":false}",
        "{\"region\":null,\"rotation\":0,\"flip-x\":0,\"flip-y\":false}",
        "{\"region\":null,\"rotation\":0,\"flip-x\":false,\"flip-y\":false,\"exposure\":0}",
        "{\"region\":{\"x\":2147483648,\"y\":0,\"width\":1,\"height\":1},\"rotation\":0,\"flip-x\":false,\"flip-y\":false}",
        "{\"region\":{\"x\":0,\"y\":0,\"width\":0,\"height\":1},\"rotation\":0,\"flip-x\":false,\"flip-y\":false}",
        "{\"region\":{\"x\":0,\"y\":0,\"width\":1,\"height\":1,\"extra\":0},\"rotation\":0,\"flip-x\":false,\"flip-y\":false}"
    }) {
        try {
            var parser = new Json.Parser ();
            parser.load_from_data (input);
            RenderOptions.deserialize_fields (parser.get_root ());
            assert_not_reached ();
        } catch (ImageError.INVALID_RECIPE failure) {
            assert (failure.message.length > 0);
        } catch (Error failure) {
            error ("Unexpected geometry rejection: %s", failure.message);
        }
    }
}

/** Runs the focused private geometry contract tests. */
int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/render-options/copy", check_copy);
    Test.add_func ("/render-options/round-trip", check_round_trip);
    Test.add_func ("/render-options/bounds", check_bounds);
    Test.add_func ("/render-options/schema", check_schema);
    return Test.run ();
}
