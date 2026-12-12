using ImageKit;

/** Reads a canonical snapshot channel without assuming aligned byte storage. */
private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] data = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &data[y * pixels.stride + x * 16 + channel * 4], 4);
    return value;
}

/** Exercises all six storage layouts, sRGB transfer, precision and snapshot independence. */
private void verify_formats () throws Error {
    foreach (var format in new PixelFormat[] { PixelFormat.RGB8, PixelFormat.RGBA8,
        PixelFormat.RGB16, PixelFormat.RGBA16, PixelFormat.RGBA16F, PixelFormat.RGBA32F }) {
        var range = format.is_floating_point () ? ImageDynamicRange.HDR : ImageDynamicRange.SDR;
        var buffer = new MutablePixelBuffer (5, 3, format, range);
        var initial = buffer.get_pixel (0, 0);
        assert (initial.alpha == (format.has_alpha () ? 0 : 1));
        assert (buffer.stride == 5 * format.bytes_per_pixel ());
        float alpha = format.has_alpha () ? 0.5f : 1.0f;
        float red = format.is_floating_point () ? 2.0f : 0.2158605f;
        var color = PixelColor (red, 0.125f, 0.0f, alpha);
        buffer.fill_region (PixelRegion (1, 1, 3, 2), color);
        var pixel = buffer.get_pixel (2, 2);
        double tolerance = format == PixelFormat.RGB8 || format == PixelFormat.RGBA8 ?
            0.004 : 0.0005;
        assert (Math.fabs (pixel.red - color.red) < tolerance);
        assert (Math.fabs (pixel.green - color.green) < tolerance);
        assert (Math.fabs (pixel.alpha - alpha) < tolerance);
        var bytes = buffer.read_region (PixelRegion (1, 1, 3, 2));
        assert (bytes.get_size () == (size_t) (6 * format.bytes_per_pixel ()));
        if (format == PixelFormat.RGBA8 || format == PixelFormat.RGB8) {
            unowned uint8[] packed = bytes.get_data ();
            assert (packed[0] == 128);
        }
        var snapshot = buffer.snapshot ();
        assert (snapshot.color_provenance == PixelColorProvenance.CANONICAL);
        assert (buffer.color_provenance == PixelColorProvenance.CANONICAL);
        assert (snapshot.get_pixel (2, 2).red == pixel.red);
        var tile = buffer.snapshot_region (PixelRegion (1, 1, 3, 2));
        assert (tile.width == 3 && tile.height == 2 && sample (tile, 1, 1, 0) == pixel.red);
        var imported = MutablePixelBuffer.from_pixels (snapshot, format, range);
        assert (imported.read_region (PixelRegion (1, 1, 3, 2)).compare (bytes) == 0);
        buffer.clear_region (PixelRegion (1, 1, 3, 2));
        assert (sample (snapshot, 2, 2, 0) == pixel.red && buffer.get_pixel (2, 2).red == 0);
        assert (buffer.revision == 2 && imported.revision == 0);
    }
}

/** Verifies padded rows, dirty notification ordering, rollback and reentrant-write rejection. */
private void verify_regions () throws Error {
    var buffer = new MutablePixelBuffer (4, 4);
    var region = PixelRegion (1, 1, 2, 2);
    var count = 0;
    var reentrant_rejected = false;
    buffer.changed.connect ((dirty) => {
        count++;
        assert (dirty.x == 1 && dirty.y == 1 && dirty.width == 2 && dirty.height == 2);
        assert (buffer.revision == (uint64) count);
        try {
            buffer.set_pixel (0, 0, PixelColor (1, 1, 1));
        } catch (IOError.BUSY error) {
            reentrant_rejected = true;
        } catch (Error error) {
            assert_not_reached ();
        }
    });
    var payload = new Bytes (new uint8[] { 255, 0, 0, 255, 0, 255, 0, 128, 9, 9,
        0, 0, 255, 255, 255, 255, 255, 0, 9, 9 });
    buffer.write_region (region, payload, 10);
    assert (count == 1 && reentrant_rejected);
    assert (buffer.get_pixel (1, 1).red == 1 && buffer.get_pixel (2, 1).green == 1);
    assert (buffer.get_pixel (1, 2).blue == 1 && buffer.get_pixel (2, 2).alpha == 0);
    assert (buffer.get_pixel (0, 0).alpha == 0);
    var before = buffer.snapshot ();
    try {
        buffer.write_region (region, payload, 8);
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (buffer.revision == 1);
    }
    try {
        buffer.fill_region (PixelRegion (int.MAX, 0, 2, 2), PixelColor (1, 1, 1));
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (count == 1);
    }
    try {
        buffer.write_region_if_current (region, payload, 0, 10);
        assert_not_reached ();
    } catch (IOError.BUSY error) {
        assert (buffer.revision == 1 && count == 1);
    }
    buffer.write_region_if_current (region, payload, 1, 10);
    assert (count == 2 && buffer.revision == 2);
    assert (buffer.snapshot ().bytes.compare (before.bytes) == 0);
}

/** Checks binary16 reference values, nonfinite input rollback and explicit loss rejection. */
private void verify_precision () throws Error {
    var buffer = new MutablePixelBuffer (2, 1, PixelFormat.RGBA16F, ImageDynamicRange.HDR);
    buffer.set_pixel (0, 0, PixelColor (2, -0.5f, 0.000000059604644775390625f, 1));
    var raw = buffer.read_region (PixelRegion (0, 0, 1, 1));
    uint16[] expected = { 0x4000, 0xb800, 1, 0x3c00 };
    var expected_bytes = new uint8[8];
    Memory.copy (expected_bytes, expected, 8);
    assert (raw.compare (new Bytes (expected_bytes)) == 0);
    assert (buffer.get_pixel (0, 0).blue == 0.000000059604644775390625f);
    buffer.set_pixel (1, 0, PixelColor (1.00048828125f, 1.00146484375f, 65504.0f));
    var rounded = buffer.get_pixel (1, 0);
    assert (rounded.red == 1.0f && rounded.green == 1.001953125f && rounded.blue == 65504.0f);
    var before = buffer.snapshot ();
    uint16[] bad = { 0, 0, 0, 0x3c00, 0x7e00, 0, 0, 0x3c00 };
    var bytes = new uint8[16];
    Memory.copy (bytes, bad, 16);
    try {
        buffer.write_region (PixelRegion (0, 0, 2, 1), new Bytes (bytes));
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (buffer.revision == 2 && buffer.snapshot ().bytes.compare (before.bytes) == 0);
    }
    try {
        new MutablePixelBuffer (1, 1, PixelFormat.RGBA8, ImageDynamicRange.HDR);
        assert_not_reached ();
    } catch (ImageError.UNSUPPORTED error) {
        // Integer storage is explicitly SDR-only.
    }
    try {
        new MutablePixelBuffer (16384, 16384);
        assert_not_reached ();
    } catch (ImageError.MEMORY error) {
        // Reject beyond the packed storage budget before allocating.
    }
    var opaque = new MutablePixelBuffer (1, 1, PixelFormat.RGB8);
    try {
        opaque.set_pixel (0, 0, PixelColor (0, 0, 0, 0));
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (opaque.revision == 0);
    }
    var cancel = new Cancellable ();
    cancel.cancel ();
    try {
        buffer.snapshot (cancel);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (buffer.revision == 2);
    }
}

/** Verifies the format-dependent packed budget independently of the canonical limit. */
private void verify_storage_limits () throws Error {
    assert (MutablePixelBuffer.supports_storage (6000, 4000, PixelFormat.RGBA8));
    assert (MutablePixelBuffer.supports_storage (7680, 4320, PixelFormat.RGBA16F));
    assert (!MutablePixelBuffer.supports_storage (6000, 4000, PixelFormat.RGBA32F));
    assert (!MutablePixelBuffer.supports_storage (8192, 8192, PixelFormat.RGBA8));
    assert (!MutablePixelBuffer.supports_storage (16385, 1, PixelFormat.RGB8));
    assert (!MutablePixelBuffer.supports_storage (int.MAX, int.MAX, PixelFormat.RGBA8));
    assert (!MutablePixelBuffer.supports_storage (1, 1, (PixelFormat) 99));
    var buffer = new MutablePixelBuffer (4097, 4096, PixelFormat.RGBA8);
    try {
        buffer.snapshot ();
        assert_not_reached ();
    } catch (ImageError.MEMORY error) {
        assert (buffer.revision == 0);
    }
    buffer.set_pixel (4096, 4095, PixelColor (1, 0, 0, 1));
    var region = buffer.snapshot_region (PixelRegion (4096, 4095, 1, 1));
    assert (region.get_pixel (0, 0).red == 1);
}

/** Checks reduced snapshot geometry, alpha-weighted linear filtering and exact nearest samples. */
private void verify_sampling () throws Error {
    var buffer = new MutablePixelBuffer (5, 3, PixelFormat.RGBA32F, ImageDynamicRange.HDR);
    buffer.fill_region (PixelRegion (0, 0, 5, 3), PixelColor (0, 0, 4, 0));
    buffer.set_pixel (0, 0, PixelColor (2, 0, 0, 1));
    buffer.set_pixel (1, 1, PixelColor (0, 2, 0, 0.5f));
    buffer.set_pixel (4, 2, PixelColor (-0.25f, 1, 3, 1));
    var revision = buffer.revision;
    var region = PixelRegion (0, 0, 5, 3);
    var nearest = buffer.sample_region (region, 2, true);
    assert (nearest.width == 3 && nearest.height == 2);
    assert (nearest.get_pixel (0, 0).green == 2 && nearest.get_pixel (0, 0).alpha == 0.5f);
    assert (nearest.get_pixel (2, 1).red == -0.25f);
    var filtered = buffer.sample_region (region, 2, false);
    var mixed = filtered.get_pixel (0, 0);
    assert (Math.fabs (mixed.red - 4.0 / 3) < 0.00001);
    assert (Math.fabs (mixed.green - 2.0 / 3) < 0.00001);
    assert (mixed.blue == 0 && mixed.alpha == 0.375f);
    assert (filtered.get_pixel (2, 1).blue == 3);
    assert (filtered.get_pixel (1, 0).alpha == 0 && filtered.get_pixel (1, 0).blue == 0);
    assert (buffer.sample_region (region, 1, false).bytes.compare (buffer.snapshot ().bytes) == 0);
    var offset = buffer.sample_region (PixelRegion (1, 1, 4, 2), 2, false);
    assert (offset.width == 2 && offset.height == 1 && offset.get_pixel (0, 0).green == 2);
    var stop = new Cancellable ();
    stop.cancel ();
    try {
        buffer.sample_region (region, 2, false, stop);
        assert_not_reached ();
    } catch (IOError.CANCELLED error) {
        assert (buffer.revision == revision);
    }
    try {
        buffer.sample_region (region, 0, false);
        assert_not_reached ();
    } catch (IOError.INVALID_ARGUMENT error) {
        assert (buffer.revision == revision);
    }
}

/** Checks large lookup-based snapshots and nearest sampling against direct packed reads. */
private void verify_integer_snapshots () throws Error {
    foreach (var format in new PixelFormat[] { PixelFormat.RGB8, PixelFormat.RGBA8 }) {
        var buffer = new MutablePixelBuffer (67, 35, format);
        int pixel_bytes = format.bytes_per_pixel ();
        var data = new uint8[buffer.width * buffer.height * pixel_bytes];
        for (var index = 0; index < data.length; index++) {
            data[index] = (uint8) (index % 256);
        }
        buffer.write_region (PixelRegion (0, 0, buffer.width, buffer.height),
            new Bytes (data), buffer.stride);
        var region = PixelRegion (1, 2, 65, 33);
        foreach (var step in new int[] { 1, 2, 8 }) {
            var snapshot = buffer.sample_region (region, step, true);
            for (var y = 0; y < snapshot.height; y++) {
                for (var x = 0; x < snapshot.width; x++) {
                    int left = x * step;
                    int top = y * step;
                    int source_x = region.x + left + int.min (step, region.width - left) / 2;
                    int source_y = region.y + top + int.min (step, region.height - top) / 2;
                    var expected = buffer.get_pixel (source_x, source_y);
                    var actual = snapshot.get_pixel (x, y);
                    assert (actual.red == expected.red && actual.green == expected.green &&
                        actual.blue == expected.blue && actual.alpha == expected.alpha);
                }
            }
        }
    }
}

/** Compares the packed sRGB8 filter with its original canonical float32 reference. */
private void verify_integer_sampling () throws Error {
    foreach (var format in new PixelFormat[] { PixelFormat.RGB8, PixelFormat.RGBA8 }) {
        var buffer = new MutablePixelBuffer (19, 17, format);
        int bytes_per_pixel = format.bytes_per_pixel ();
        var data = new uint8[19 * 17 * bytes_per_pixel];
        for (var i = 0; i < data.length; i++) {
            data[i] = (uint8) (i % 256);
        }
        var region = PixelRegion (0, 0, 19, 17);
        buffer.write_region (region, new Bytes (data), 19 * bytes_per_pixel);
        var reference = MutablePixelBuffer.from_pixels (buffer.snapshot (), PixelFormat.RGBA32F,
            ImageDynamicRange.SDR);
        foreach (var step in new int[] { 2, 3, 8, 32 }) {
            var actual = buffer.sample_region (region, step, false);
            var expected = reference.sample_region (region, step, false);
            assert (actual.bytes.compare (expected.bytes) == 0);
        }
    }
}

/** Runs the focused public Vala binding tests without requiring GTK or a worker. */
int main (string[] args) {
    try {
        verify_formats ();
        verify_regions ();
        verify_precision ();
        verify_storage_limits ();
        verify_sampling ();
        verify_integer_sampling ();
        verify_integer_snapshots ();
    } catch (Error error) {
        stderr.printf ("%s\n", error.message);
        return 1;
    }
    return 0;
}
