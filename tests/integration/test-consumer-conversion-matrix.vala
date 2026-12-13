using ImageKit;

/** Defines an asymmetric original-resolution pattern with a known cropped result. */
private bool bright_sample (int x, int y) {
    return x >= 64 && x < 96 && y >= 64;
}

/** Creates an opaque eight-bit source without using an encoder under test. */
private Bytes make_sdr_source () {
    var data = new ByteArray ();
    data.append ("P6\n128 128\n255\n".data);
    for (var y = 0; y < 128; y++) {
        for (var x = 0; x < 128; x++) {
            uint8 value = bright_sample (x, y) ? 255 : 0;
            data.append ({ value, value, value });
        }
    }
    return new Bytes (data.data);
}

/** Creates a known HDR source with opaque neutral pixels at 406 or 0 nits. */
private PixelBuffer make_hdr_pixels () throws Error {
    var samples = new float[128 * 128 * 4];
    for (var y = 0; y < 128; y++) {
        for (var x = 0; x < 128; x++) {
            var offset = (y * 128 + x) * 4;
            float value = bright_sample (x, y) ? 2.0f : 0.0f;
            samples[offset] = samples[offset + 1] = samples[offset + 2] = value;
            samples[offset + 3] = 1.0f;
        }
    }
    var bytes = new uint8[samples.length * 4];
    Memory.copy (bytes, samples, bytes.length);
    return new PixelBuffer (128, 128, new Bytes (bytes));
}

/** Reads a canonical linear RGBA sample from the reopened output. */
private float sample (PixelBuffer pixels, int x, int y, int channel) {
    unowned uint8[] data = pixels.bytes.get_data ();
    float value = 0;
    Memory.copy (&value, &data[y * pixels.stride + x * 16 + channel * 4], 4);
    return value;
}

/** Checks the selected source region, dynamic range and opaque alpha numerically. */
private void verify_pixels (ImageDocument document, string id, bool hdr,
                            double bright = -1) throws Error {
    if (document.width != 64 || document.height != 64 || document.animated ||
        document.page_count != 1 || document.hdr != hdr || document.preview.width != 64 ||
        document.preview.height != 64) {
        throw new IOError.FAILED ("%s: unexpected reopened geometry or range".printf (id));
    }
    var pixels = document.preview;
    // Interior samples avoid lossy-codec block boundaries. The source outside
    // this crop is black: exporting the preview or resizing the entire image fails.
    foreach (var y in new int[] { 8, 55 }) {
        foreach (var x in new int[] { 8, 24, 40, 55 }) {
            double expected = x < 32 ? (bright >= 0 ? bright : hdr ? 2.0 : 1.0) : 0.0;
            // JPEG gain maps are quantized reconstructions, unlike float HDR.
            double tolerance = id == "uhdr" ? 0.65 : hdr ? 0.12 : 0.18;
            for (var channel = 0; channel < 4; channel++) {
                float value = sample (pixels, x, y, channel);
                double reference = channel == 3 ? 1.0 : expected;
                double allowed = channel == 3 ? 0.005 : tolerance;
                if (!value.is_finite () || Math.fabs (value - reference) > allowed) {
                    throw new IOError.FAILED (
                        "%s: pixel (%d,%d) channel %d: %.6f, expected %.6f ± %.6f".printf (
                            id, x, y, channel, (double) value, reference, allowed));
                }
            }
        }
    }
}

/** Verifies mutable pixels can be exported and reopened without display-dependent conversion. */
private async void verify_mutable_export (ImageConverter converter, DecoderRegistry decoder,
                                          File directory) throws Error {
    foreach (var hdr in new bool[] { false, true }) {
        var range = hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR;
        var format = hdr ? PixelFormat.RGBA16F : PixelFormat.RGBA8;
        var buffer = new MutablePixelBuffer (8, 6, format, range);
        buffer.fill_region (PixelRegion (0, 0, 8, 6),
            PixelColor (hdr ? 2.0f : 0.25f, 0.125f, 0.0f, 0.5f));
        var snapshot = buffer.snapshot ();
        var output = directory.get_child (hdr ? "mutable-hdr.tiff" : "mutable-sdr.png");
        var settings = new ConversionOptions (hdr ? ImageFormat.TIFF : ImageFormat.PNG);
        try {
            yield converter.convert_pixels (snapshot, buffer.dynamic_range, output, settings);
            var document = yield decoder.open (new ImageSource (output));
            assert (document.width == 8 && document.height == 6 && document.hdr == hdr);
            var crop = new ImageCrop (document, PixelRegion (0, 0, 8, 6));
            var reopened = yield crop.render_pixels ();
            var imported = MutablePixelBuffer.from_pixels (reopened, PixelFormat.RGBA32F, range);
            var actual = imported.get_pixel (4, 3);
            var expected = buffer.get_pixel (4, 3);
            assert (Math.fabs (actual.red - expected.red) < 0.01);
            assert (Math.fabs (actual.green - expected.green) < 0.01);
            assert (Math.fabs (actual.alpha - expected.alpha) < 0.01);
        } finally {
            FileUtils.unlink (output.get_path ());
        }
    }
}

/** Reads a classic TIFF unsigned field with the file's declared byte order. */
private uint32 tiff_uint (uint8[] data, int offset, int count, bool little) {
    assert (offset >= 0 && count > 0 && offset <= data.length - count);
    uint32 value = 0;
    for (var index = 0; index < count; index++) {
        value = (value << 8) | data[offset + (little ? count - index - 1 : index)];
    }
    return value;
}

/** Collects the image stream independently of the timestamped generated ICC profile. */
private Bytes png_image_data (Bytes bytes) {
    unowned uint8[] data = bytes.get_data ();
    assert (data.length >= 20 && data[0] == 137 && data[1] == 'P' &&
        data[2] == 'N' && data[3] == 'G');
    var image = new ByteArray ();
    for (var offset = 8; offset <= data.length - 12;) {
        var length = tiff_uint (data, offset, 4, false);
        assert (length <= data.length - offset - 12);
        if (data[offset + 4] == 'I' && data[offset + 5] == 'D' &&
            data[offset + 6] == 'A' && data[offset + 7] == 'T') {
            image.append (data[offset + 8:offset + 8 + (int) length]);
        }
        offset += (int) length + 12;
    }
    assert (image.len > 0);
    return ByteArray.free_to_bytes ((owned) image);
}

/** Reads the compression tag from the first classic TIFF directory. */
private uint32 tiff_compression (Bytes bytes) {
    unowned uint8[] data = bytes.get_data ();
    assert (data.length >= 8);
    var little = data[0] == 73 && data[1] == 73;
    assert (little || (data[0] == 77 && data[1] == 77));
    assert (tiff_uint (data, 2, 2, little) == 42);
    var offset = (int) tiff_uint (data, 4, 4, little);
    var entries = (int) tiff_uint (data, offset, 2, little);
    for (var index = 0; index < entries; index++) {
        var entry = offset + 2 + 12 * index;
        if (tiff_uint (data, entry, 2, little) == 259) {
            assert (tiff_uint (data, entry + 2, 2, little) == 3);
            assert (tiff_uint (data, entry + 4, 4, little) == 1);
            return tiff_uint (data, entry + 8, 2, little);
        }
    }
    assert_not_reached ();
}

/** Checks that standard public controls change encoded output, not only the plan. */
private async void verify_standard_encoding (ImageConverter converter, DecoderRegistry decoder,
                                             File directory, bool require_gain_map) throws Error {
    var data = new ByteArray ();
    data.append ("P6\n128 128\n255\n".data);
    for (var y = 0; y < 128; y++) {
        for (var x = 0; x < 128; x++) {
            data.append ({ (uint8) ((x * 13 + y * 7) % 256),
                (uint8) ((x * 3 + y * 19) % 256), (uint8) ((x * y) % 256) });
        }
    }
    var source = yield ImageSource.from_bytes (new Bytes (data.data));
    var jpeg = directory.get_child ("quality.jpg");
    var png = directory.get_child ("compression.png");
    var tiff = directory.get_child ("compression.tiff");
    try {
        var options = new ConversionOptions (ImageFormat.JPEG);
        options.quality = 20;
        yield converter.convert (source, jpeg, options);
        var low = yield jpeg.load_bytes_async (null, null);
        options.quality = 95;
        yield converter.convert (source, jpeg, options);
        var high = yield jpeg.load_bytes_async (null, null);
        assert (high.get_size () > low.get_size ());
        var reopened = yield decoder.open (new ImageSource (jpeg));
        assert (reopened.width == 128 && reopened.height == 128);
        foreach (var format in new ImageFormat[] { ImageFormat.WEBP, ImageFormat.AVIF,
            ImageFormat.HEIF, ImageFormat.JPEG_XL, ImageFormat.JPEG_2000,
            ImageFormat.JPEG_2000_CODESTREAM }) {
            var quality_options = new ConversionOptions (format);
            quality_options.sample_depth = SampleDepth.BIT_8;
            quality_options.compression = CompressionPolicy.LOSSY;
            var suffix = format == ImageFormat.WEBP ? "webp" : format == ImageFormat.AVIF ? "avif" :
                format == ImageFormat.HEIF ? "heif" : format == ImageFormat.JPEG_XL ? "jxl" :
                format == ImageFormat.JPEG_2000 ? "jp2" : "j2k";
            var target = directory.get_child ("quality-" + suffix + "." + suffix);
            try {
                quality_options.quality = 20;
                yield converter.convert (source, target, quality_options);
                var low_bytes = yield target.load_bytes_async (null, null);
                var low_pixels = (yield decoder.open (new ImageSource (target))).preview.bytes;
                quality_options.quality = 95;
                yield converter.convert (source, target, quality_options);
                var high_bytes = yield target.load_bytes_async (null, null);
                var high_document = yield decoder.open (new ImageSource (target));
                assert (high_document.width == 128 && high_document.height == 128);
                assert (high_bytes.compare (low_bytes) != 0);
                assert (high_document.preview.bytes.compare (low_pixels) != 0);
            } finally {
                FileUtils.unlink (target.get_path ());
            }
        }
        if (require_gain_map) {
            var hdr_options = new ConversionOptions (ImageFormat.ULTRA_HDR_JPEG);
            var samples = new float[128 * 128 * 4];
            for (var index = 0; index < 128 * 128; index++) {
                samples[index * 4] = (float) (index % 127) / 32.0f;
                samples[index * 4 + 1] = (float) ((index * 3) % 113) / 40.0f;
                samples[index * 4 + 2] = (float) ((index * 7) % 107) / 40.0f;
                samples[index * 4 + 3] = 1.0f;
            }
            var payload = new uint8[samples.length * 4];
            Memory.copy (payload, samples, payload.length);
            var hdr_pixels = new PixelBuffer (128, 128, new Bytes (payload));
            hdr_options.quality = 20;
            yield converter.convert_pixels (hdr_pixels, ImageDynamicRange.HDR, jpeg, hdr_options);
            var low_gainmap = yield jpeg.load_bytes_async (null, null);
            hdr_options.quality = 95;
            yield converter.convert_pixels (hdr_pixels, ImageDynamicRange.HDR, jpeg, hdr_options);
            var high_gainmap = yield jpeg.load_bytes_async (null, null);
            assert (high_gainmap.compare (low_gainmap) != 0);
            var hdr_document = yield decoder.open (new ImageSource (jpeg));
            assert (hdr_document.hdr && hdr_document.width == 128 && hdr_document.height == 128);
        }
        options = new ConversionOptions (ImageFormat.PNG);
        options.compression_method = CompressionMethod.NONE;
        yield converter.convert (source, png, options);
        var plain = yield png.load_bytes_async (null, null);
        var plain_pixels = (yield decoder.open (new ImageSource (png))).preview.bytes;
        options.compression_method = CompressionMethod.DEFLATE;
        yield converter.convert (source, png, options);
        var compressed = yield png.load_bytes_async (null, null);
        assert (plain.get_size () > compressed.get_size ());
        reopened = yield decoder.open (new ImageSource (png));
        assert (reopened.width == 128 && reopened.height == 128);
        assert (reopened.preview.bytes.compare (plain_pixels) == 0);
        options.compression_method = CompressionMethod.AUTOMATIC;
        foreach (var level in new int[] { 0, 1, 3, 6, 9 }) {
            options.compression_level = level;
            yield converter.convert (source, png, options);
            var result = yield png.load_bytes_async (null, null);
            if (level == 0) {
                assert (png_image_data (result).compare (png_image_data (plain)) == 0);
            } else {
                assert (result.get_size () < plain.get_size ());
            }
            assert ((yield decoder.open (new ImageSource (png))).preview.bytes.compare (plain_pixels) == 0);
        }
        options = new ConversionOptions (ImageFormat.TIFF);
        var methods = new CompressionMethod[] { CompressionMethod.NONE,
            CompressionMethod.DEFLATE, CompressionMethod.LZW, CompressionMethod.PACKBITS,
            CompressionMethod.ZSTD };
        var tags = new uint32[] { 1, 8, 5, 32773, 50000 };
        Bytes? first_pixels = null;
        for (var index = 0; index < methods.length; index++) {
            options.compression_method = methods[index];
            yield converter.convert (source, tiff, options);
            var encoded = yield tiff.load_bytes_async (null, null);
            var tag = tiff_compression (encoded);
            assert (tag == tags[index] || (methods[index] == CompressionMethod.DEFLATE && tag == 32946));
            reopened = yield decoder.open (new ImageSource (tiff));
            assert (reopened.width == 128 && reopened.height == 128);
            if (first_pixels == null) {
                first_pixels = reopened.preview.bytes;
            } else {
                assert (reopened.preview.bytes.compare (first_pixels) == 0);
            }
        }
        stdout.printf ("Standard encoding controls: JPEG quality, PNG and TIFF compression\n");
    } finally {
        FileUtils.unlink (jpeg.get_path ());
        FileUtils.unlink (png.get_path ());
        FileUtils.unlink (tiff.get_path ());
    }
}

/** Reads a big-endian flattened PSD/PSB composite compression field. */
private uint16 adobe_compression (Bytes bytes, bool large) {
    unowned uint8[] data = bytes.get_data ();
    assert (data.length >= 28 && data[0] == '8' && data[1] == 'B' && data[2] == 'P' && data[3] == 'S');
    uint64 offset = 26;
    for (var index = 0; index < 3; index++) {
        var count = large && index == 2 ? 8 : 4;
        assert (offset + count <= data.length);
        uint64 size = 0;
        for (var byte_index = 0; byte_index < count; byte_index++) {
            size = (size << 8) | data[(int) offset + byte_index];
        }
        assert (size <= data.length - offset - count);
        offset += count + size;
    }
    assert (offset + 2 <= data.length);
    return (uint16) (((uint16) data[(int) offset] << 8) | data[(int) offset + 1]);
}

/** Reads the ordinary OpenEXR compression attribute without interpreting pixel payloads. */
private int exr_compression (Bytes bytes) {
    unowned uint8[] data = bytes.get_data ();
    // The standard attribute has a NUL-terminated name/type and a four-byte LE length.
    unowned uint8[] name = "compression".data;
    for (var index = 8; index + 29 < data.length; index++) {
        var matches = true;
        for (var letter = 0; letter < name.length; letter++) {
            if (data[index + letter] != name[letter] || data[index + 12 + letter] != name[letter]) {
                matches = false;
                break;
            }
        }
        if (matches && data[index + 11] == 0 && data[index + 23] == 0 &&
            data[index + 24] == 1 && data[index + 25] == 0 && data[index + 26] == 0 && data[index + 27] == 0) {
            return data[index + 28];
        }
    }
    return -1;
}

/** Verifies ordinary compression identifiers and unchanged decoded raster pixels. */
private async void verify_other_compression (ImageConverter converter, DecoderRegistry decoder,
                                             File directory) throws Error {
    var source = yield ImageSource.from_bytes (make_sdr_source ());
    var original_document = yield decoder.open (source);
    foreach (var format in new ImageFormat[] { ImageFormat.BMP, ImageFormat.TGA, ImageFormat.PSD,
        ImageFormat.PSB, ImageFormat.KTX2, ImageFormat.OPEN_EXR }) {
        var options = new ConversionOptions (format);
        options.metadata_policy = MetadataPolicy.REMOVE;
        var extension = format == ImageFormat.BMP ? "bmp" : format == ImageFormat.TGA ? "tga" :
            format == ImageFormat.PSD ? "psd" : format == ImageFormat.PSB ? "psb" :
            format == ImageFormat.KTX2 ? "ktx2" : "exr";
        var target = directory.get_child ("standard-compression." + extension);
        Bytes? original = null;
        try {
            foreach (var method in new FormatRegistry ().supported_compression_methods (
                original_document, options)) {
                if (method == CompressionMethod.AUTOMATIC) {
                    continue;
                }
                options.compression_method = method;
                yield converter.convert (source, target, options);
                var bytes = yield target.load_bytes_async (null, null);
                unowned uint8[] data = bytes.get_data ();
                if (format == ImageFormat.TGA) {
                    assert (data[2] == (method == CompressionMethod.RLE ? 10 : 2) ||
                        data[2] == (method == CompressionMethod.RLE ? 11 : 3));
                } else if (format == ImageFormat.BMP) {
                    assert (data.length > 34 && data[30] == 1 && data[31] == 0 && data[32] == 0 && data[33] == 0);
                } else if (format == ImageFormat.KTX2) {
                    assert (data.length > 48 && data[44] == (method == CompressionMethod.ZSTD ? 2 :
                        method == CompressionMethod.ZLIB ? 3 : 0));
                } else if (format == ImageFormat.OPEN_EXR) {
                    assert (exr_compression (bytes) == (method == CompressionMethod.NONE ? 0 :
                        method == CompressionMethod.RLE ? 1 : method == CompressionMethod.DEFLATE ? 3 : 4));
                } else {
                    assert (adobe_compression (bytes, format == ImageFormat.PSB) ==
                        (method == CompressionMethod.NONE ? 0 : method == CompressionMethod.RLE ? 1 : 2));
                }
                var document = yield decoder.open (new ImageSource (target));
                assert (document.width == 128 && document.height == 128);
                if (original == null) {
                    original = document.preview.bytes;
                } else {
                    assert (document.preview.bytes.compare (original) == 0);
                }
            }
        } finally {
            FileUtils.unlink (target.get_path ());
        }
    }
}

/** Extracts an exact frame delay from the output's APNG control records. */
private uint32 apng_delay_record (Bytes bytes, int frame) {
    unowned uint8[] data = bytes.get_data ();
    var index = 0;
    for (var offset = 8; offset <= data.length - 12;) {
        var length = tiff_uint (data, offset, 4, false);
        assert (length <= data.length - offset - 12);
        if (data[offset + 4] == 'f' && data[offset + 5] == 'c' &&
            data[offset + 6] == 'T' && data[offset + 7] == 'L') {
            assert (length == 26);
            if (index == frame) {
                return tiff_uint (data, offset + 28, 4, false);
            }
            index++;
        }
        offset += (int) length + 12;
    }
    assert_not_reached ();
}

/** Verifies that the final APNG writer applies the requested level and preserves frame timing. */
private async void verify_apng_compression (ImageConverter converter, DecoderRegistry decoder,
                                            File directory) throws Error {
    // Independently encoded delays are 1/60 and 1/2000 second, not whole milliseconds.
    // The x265 sequence plugin pads frames below 64 pixels without signaling a crop.
    var bytes = new Bytes (Base64.decode (
        "iVBORw0KGgoAAAANSUhEUgAAAEAAAABACAYAAACqaXHeAAAACGFjVEwAAAACAAAAA2qEwsoAAAAa" +
        "ZmNUTAAAAAAAAABAAAAAQAAAAAAAAAAAAAEAPAAAk3NlFwAAAJdJREFUeJzt0LENwEAQwzDvv/Rl" +
        "DD4QFeoJ7bb7c9MAXQM0QNcADdA1QAN0DdAAXQM0QNcADdA1QAN0DdAAXQM0QNcADdA1QAN0DdAA" +
        "XQM0QNcADdA1QAN0DdAAXQM0QNcADdA1QAN0DdAAXQM0QNcADdA1QAN0DdAAXQM0QNcADdA1QAN0" +
        "DdAAXQM0QNcADdA14B5AyAEfQ4jh0lM1ORMAAAAaZmNUTAAAAAEAAABAAAAAQAAAAAAAAAAAAAEH" +
        "0AAANS+evgAAAKxmZEFUAAAAAnic5c4xEQAADAOh9286lcHQwwC153hA4wGNBzQe0HhA4wGNBzQe" +
        "0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA" +
        "4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGNBzQe0HhA4wGN" +
        "BzQe0HhA4wEtHcAOUpjh0hVDxbUAAAAASUVORK5CYII="));
    var source = yield decoder.open (yield ImageSource.from_bytes (bytes));
    assert (source.animated && source.frame_count == 2);
    var target = directory.get_child ("standard-compression.apng");
    var options = new ConversionOptions (ImageFormat.PNG);
    options.metadata_policy = MetadataPolicy.REMOVE;
    try {
        size_t plain_size = 0;
        foreach (var level in new int[] { 0, 9 }) {
            options.compression_level = level;
            yield converter.convert_document (source, target, options, ConversionScope.COMPLETE);
            var encoded = yield target.load_bytes_async (null, null);
            assert (apng_delay_record (encoded, 0) == ((1u << 16) | 60u));
            assert (apng_delay_record (encoded, 1) == ((1u << 16) | 2000u));
            if (level == 0) {
                plain_size = encoded.get_size ();
            } else {
                assert (encoded.get_size () < plain_size);
            }
            var result = yield decoder.open (new ImageSource (target));
            assert (result.animated && result.frame_count == 2 && result.loop_count == source.loop_count);
            for (var index = 0; index < 2; index++) {
                var expected = yield source.open_frame (index);
                var actual = yield result.open_frame (index);
                assert (expected.frame_duration_us == actual.frame_duration_us);
                assert (expected.preview.bytes.compare (actual.preview.bytes) == 0);
            }
        }
        var installed = yield new FormatRegistry ().installed_outputs ();
        foreach (var output in installed) {
            if (!(output.format in new ImageFormat[] { ImageFormat.JPEG_XL,
                ImageFormat.HEIF, ImageFormat.AVIF }) ||
                (output.capabilities & OutputCapability.ANIMATION) == 0) {
                continue;
            }
            var intermediate = directory.get_child ("fractional-delay." + output.extension);
            var roundtrip = directory.get_child ("fractional-roundtrip.png");
            try {
                var timed = new ConversionOptions (output.format);
                timed.metadata_policy = MetadataPolicy.REMOVE;
                yield converter.convert_document (source, intermediate, timed, ConversionScope.COMPLETE);
                var reopened = yield decoder.open (new ImageSource (intermediate));
                assert (reopened.animated && reopened.frame_count == 2 &&
                    reopened.loop_count == source.loop_count);
                yield converter.convert_document (reopened, roundtrip, options, ConversionScope.COMPLETE);
                var encoded = yield roundtrip.load_bytes_async (null, null);
                assert (apng_delay_record (encoded, 0) == ((1u << 16) | 60u));
                assert (apng_delay_record (encoded, 1) == ((1u << 16) | 2000u));
            } finally {
                FileUtils.unlink (intermediate.get_path ());
                FileUtils.unlink (roundtrip.get_path ());
            }
        }
        var incompatible = directory.get_child ("fractional-delay.webp");
        var before = yield target.load_bytes_async (null, null);
        try {
            yield converter.convert_document (source, incompatible, new ConversionOptions (ImageFormat.WEBP),
                ConversionScope.COMPLETE);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            assert (error.message.length > 0);
        }
        assert (!incompatible.query_exists ());
        var after = yield target.load_bytes_async (null, null);
        assert (before.compare (after) == 0);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Reuses a decoded output as an original-resolution input to the PNG encoder. */
private async void verify_source_conversion (ImageConverter converter, DecoderRegistry decoder,
                                            ImageDocument source, File directory) throws Error {
    var destination = directory.get_child ("source-roundtrip.png");
    var original = yield source.source.file.load_bytes_async (null, null);
    var settings = new ConversionOptions (ImageFormat.PNG);
    try {
        yield converter.convert (source.source, destination, settings);
        var result = yield decoder.open (new ImageSource (destination));
        assert (result.width == source.width && result.height == source.height &&
            result.hdr == source.hdr);
        foreach (var x in new int[] { 8, 40 }) {
            for (var channel = 0; channel < 4; channel++) {
                float expected = sample (source.preview, x, 8, channel);
                float actual = sample (result.preview, x, 8, channel);
                assert (actual.is_finite () && Math.fabs (actual - expected) < 0.08);
            }
        }
        assert ((yield source.source.file.load_bytes_async (null, null)).compare (original) == 0);
    } finally {
        FileUtils.unlink (destination.get_path ());
    }
}

/** Verifies explicit HDR signaling without increasing original SDR luminance. */
private async void verify_explicit_hdr (ImageConverter converter, DecoderRegistry decoder,
                                        ImageDocument sdr, File directory, PixelRegion region) throws Error {
    var options = new ConversionOptions (ImageFormat.PNG);
    options.dynamic_range = DynamicRangePolicy.HDR;
    var plan = new FormatRegistry ().plan (sdr, options);
    assert (plan.dynamic_range == ImageDynamicRange.HDR);
    var target = directory.get_child ("explicit-hdr.png");
    try {
        yield converter.convert_crop (new ImageCrop (sdr, region), target, options);
        var reopened = yield decoder.open (new ImageSource (target));
        verify_pixels (reopened, "png", true, 1.0);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
    var unsupported = new ConversionOptions (ImageFormat.WEBP);
    unsupported.dynamic_range = DynamicRangePolicy.HDR;
    var rejected = false;
    try {
        new FormatRegistry ().plan (sdr, unsupported);
    } catch (ImageError.EXPORT error) {
        rejected = true;
    }
    assert (rejected);
}

/** Exercises HDR preservation and explicit SDR conversion for all advertised modes. */
private async void verify_range_modes (ImageConverter converter, DecoderRegistry decoder,
                                       ImageDocument hdr, OutputFormatInfo output,
                                       File directory, PixelRegion region,
                                       bool already_hdr) throws Error {
    var target = directory.get_child ("range-mode." + output.extension);
    var settings = new ConversionOptions (output.format);
    try {
        if (!already_hdr && (output.capabilities & OutputCapability.HDR) != 0) {
            stdout.printf ("HDR preservation: %s\n", output.format.to_string ());
            var plan = new FormatRegistry ().plan (hdr, settings);
            assert (plan.format == output.format && plan.dynamic_range == ImageDynamicRange.HDR);
            yield converter.convert_crop (new ImageCrop (hdr, region), target, settings);
            var reopened = yield decoder.open (new ImageSource (target));
            verify_pixels (reopened, output.extension, true);
            yield verify_source_conversion (converter, decoder, reopened, directory);
        }
        if ((output.capabilities & OutputCapability.SDR) != 0) {
            stdout.printf ("HDR to SDR: %s\n", output.format.to_string ());
            settings.dynamic_range = DynamicRangePolicy.SDR;
            var plan = new FormatRegistry ().plan (hdr, settings);
            assert (plan.format == output.format && plan.dynamic_range == ImageDynamicRange.SDR);
            yield converter.convert_crop (new ImageCrop (hdr, region), target, settings);
            var reopened = yield decoder.open (new ImageSource (target));
            // Binary monochrome destinations quantize the mapped bright neutral to white.
            double expected = output.format in new ImageFormat[] { ImageFormat.PBM,
                ImageFormat.XBM, ImageFormat.WBMP } ? 1.0 : 3.2 / 4.2;
            verify_pixels (reopened, output.extension, false, expected);
        }
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Verifies the ordinary SDR alpha policy on the advertised alpha-bearing modes. */
private async void verify_alpha_mode (ImageConverter converter, DecoderRegistry decoder,
                                     OutputFormatInfo output, File directory) throws Error {
    if ((output.capabilities & OutputCapability.SDR_ALPHA) == 0 &&
        !(output.format in new ImageFormat[] { ImageFormat.BMP, ImageFormat.JPEG_2000 })) {
        return;
    }
    var buffer = new MutablePixelBuffer (64, 64, PixelFormat.RGBA32F, ImageDynamicRange.SDR);
    buffer.fill_region (PixelRegion (0, 0, 64, 64), PixelColor (0.25f, 0.25f, 0.25f, 0.5f));
    var settings = new ConversionOptions (output.format);
    var target = directory.get_child ("alpha-mode." + output.extension);
    try {
        stdout.printf ("SDR alpha: %s\n", output.format.to_string ());
        yield converter.convert_pixels (buffer.snapshot (), buffer.dynamic_range, target, settings);
        var reopened = yield decoder.open (new ImageSource (target));
        assert (reopened.has_alpha && !reopened.hdr && reopened.width == 64 && reopened.height == 64);
        var color = reopened.preview.get_pixel (24, 24);
        assert (Math.fabs (color.alpha - 0.5) < 0.06);
        assert (Math.fabs (color.red - 0.25) < 0.12);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Checks that SDR output can preserve wide-gamut colors and full 16-bit precision. */
private async void verify_color_and_precision (ImageConverter converter, DecoderRegistry decoder,
                                               File directory) throws Error {
    var buffer = new MutablePixelBuffer (64, 64, PixelFormat.RGBA32F, ImageDynamicRange.HDR);
    // Two units of Display P3 green expressed in canonical linear sRGB.
    buffer.fill_region (PixelRegion (0, 0, 64, 64), PixelColor (-0.44988f, 2.08411f,
        -0.15731f, 0.5f));
    var target = directory.get_child ("wide-sdr.png");
    var options = new ConversionOptions (ImageFormat.PNG);
    options.dynamic_range = DynamicRangePolicy.SDR;
    options.sample_depth = SampleDepth.BIT_16;
    try {
        foreach (var profile in new ConversionColorSpace[] { ConversionColorSpace.SRGB }) {
            options.color_space = profile;
            yield converter.convert_pixels (buffer.snapshot (), buffer.dynamic_range, target, options);
            var reopened = yield decoder.open (new ImageSource (target));
            var pixel = reopened.preview.get_pixel (32, 32);
            assert (!reopened.hdr && reopened.bit_depth == 16 && reopened.color_managed);
            assert (Math.fabs (pixel.alpha - 0.5) < 0.001);
            assert (pixel.red >= -0.005f);
        }
        var precision = new MutablePixelBuffer (64, 64, PixelFormat.RGBA32F);
        precision.fill_region (PixelRegion (0, 0, 64, 64), PixelColor (0.25f, 0.25f, 0.25f, 0.5f));
        precision.fill_region (PixelRegion (32, 0, 32, 64), PixelColor (0.2503f, 0.25f, 0.25f, 0.5f));
        foreach (var format in new ImageFormat[] { ImageFormat.PNG, ImageFormat.TIFF,
            ImageFormat.JPEG_XL }) {
            var high = new ConversionOptions (format);
            high.sample_depth = SampleDepth.BIT_16;
            high.compression = CompressionPolicy.LOSSLESS;
            var precision_target = directory.get_child ("precision." +
                (format == ImageFormat.PNG ? "png" : format == ImageFormat.TIFF ? "tiff" : "jxl"));
            try {
                yield converter.convert_pixels (precision.snapshot (), precision.dynamic_range,
                    precision_target, high);
                var reopened = yield decoder.open (new ImageSource (precision_target));
                var left = reopened.preview.get_pixel (16, 32);
                var right = reopened.preview.get_pixel (48, 32);
                assert (reopened.bit_depth == 16 && !reopened.hdr);
                assert (Math.fabs (left.red - 0.25) < 0.001);
                assert (Math.fabs (right.red - left.red - 0.0003) < 0.00015);
            } finally {
                FileUtils.unlink (precision_target.get_path ());
            }
        }
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Verifies incompatible requests cannot modify an existing destination. */
private async void verify_rejected_conversion (ImageConverter converter, ImageDocument hdr,
                                               File directory) throws Error {
    var target = directory.get_child ("rejected.webp");
    var original = new Bytes ("keep existing destination".data);
    FileUtils.set_contents (target.get_path (), "keep existing destination");
    var options = new ConversionOptions (ImageFormat.WEBP);
    try {
        try {
            yield converter.convert_document (hdr, target, options);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // The caller did not authorize losing HDR.
        }
        assert ((yield target.load_bytes_async (null, null)).compare (original) == 0);
        var buffer = new MutablePixelBuffer (64, 64, PixelFormat.RGBA8);
        buffer.fill_region (PixelRegion (0, 0, 64, 64), PixelColor (0.25f, 0.25f, 0.25f, 0.5f));
        options = new ConversionOptions (ImageFormat.JPEG);
        try {
            yield converter.convert_pixels (buffer.snapshot (), buffer.dynamic_range, target, options);
            assert_not_reached ();
        } catch (ImageError.EXPORT error) {
            // The caller did not authorize losing transparency.
        }
        assert ((yield target.load_bytes_async (null, null)).compare (original) == 0);
    } finally {
        FileUtils.unlink (target.get_path ());
    }
}

/** Opens independently authored portable images with nonstandard sample maxima. */
private async void verify_portable_sources (DecoderRegistry decoder) throws Error {
    var gray = new ByteArray ();
    gray.append ("P5\n2 1\n31\n".data);
    gray.append ({ 0, 31 });
    var rgb = new ByteArray ();
    rgb.append ("P6\n2 1\n1023\n".data);
    rgb.append ({ 0, 0, 0, 0, 0, 0, 3, 255, 3, 255, 3, 255 });
    foreach (var input in new Bytes[] { new Bytes (gray.data), new Bytes (rgb.data) }) {
        var source = yield ImageSource.from_bytes (input);
        var document = yield decoder.open (source);
        assert (document.width == 2 && document.height == 1 && !document.hdr);
        for (var channel = 0; channel < 3; channel++) {
            float black = sample (document.preview, 0, 0, channel);
            float bright = sample (document.preview, 1, 0, channel);
            assert (black == 0.0f && bright.is_finite () && bright > black);
        }
    }
}

/** Exercises each advertised still encoder through the destination-based consumer API. */
private async void verify_matrix (bool require_gain_map) throws Error {
    var decoder = new DecoderRegistry ();
    var converter = new ImageConverter ();
    var source = yield ImageSource.from_bytes (make_sdr_source ());
    var decode = new DecodeOptions ();
    decode.preview_size = 16;
    var sdr = yield decoder.open (source, decode);
    assert (sdr.width == 128 && sdr.height == 128 && !sdr.hdr && sdr.preview.width < 128);
    var region = PixelRegion (64, 64, 64, 64);
    var directory = File.new_for_path (DirUtils.make_tmp ("majoris-matrix-XXXXXX"));
    var hdr_file = directory.get_child ("matrix-source-hdr.png");
    try {
        yield verify_portable_sources (decoder);
        yield verify_standard_encoding (converter, decoder, directory, require_gain_map);
        yield verify_other_compression (converter, decoder, directory);
        yield verify_apng_compression (converter, decoder, directory);
        yield verify_mutable_export (converter, decoder, directory);
        yield verify_color_and_precision (converter, decoder, directory);
        var hdr_settings = new ConversionOptions (ImageFormat.PNG);
        var pixels = make_hdr_pixels ();
        yield converter.convert_pixels (pixels, ImageDynamicRange.HDR, hdr_file, hdr_settings);
        var hdr_source = new ImageSource (hdr_file);
        var hdr = yield decoder.open (hdr_source, decode);
        assert (hdr.width == 128 && hdr.height == 128 && hdr.hdr && hdr.preview.width < 128);
        var jxl = new ConversionOptions (ImageFormat.JPEG_XL);
        var depths = new FormatRegistry ().supported_sample_depths (hdr, jxl);
        assert (SampleDepth.BIT_16 in depths && !(SampleDepth.BIT_32 in depths));
        assert (jxl.sample_depth == SampleDepth.AUTOMATIC);
        assert (new FormatRegistry ().supports_quality (hdr, jxl));
        assert (!(ConversionColorSpace.SRGB in new FormatRegistry ().supported_color_spaces (hdr, jxl)));
        var sdr_jxl = new ConversionOptions (ImageFormat.JPEG_XL);
        sdr_jxl.compression = CompressionPolicy.LOSSLESS;
        assert (!new FormatRegistry ().supports_quality (sdr, sdr_jxl));
        assert (CompressionPolicy.LOSSLESS in new FormatRegistry ().supported_compression_policies (sdr, sdr_jxl));
        var hdr_before = yield hdr_file.load_bytes_async (null, null);
        yield verify_rejected_conversion (converter, hdr, directory);
        yield verify_explicit_hdr (converter, decoder, sdr, directory, region);
        var outputs = yield new FormatRegistry ().installed_outputs ();
        assert (outputs.length == 34);
        var completed = 0;
        foreach (var output in outputs) {
            var id = output.format == ImageFormat.ULTRA_HDR_JPEG ? "uhdr" : output.extension;
            var use_hdr = output.format in new ImageFormat[] { ImageFormat.OPEN_EXR,
                ImageFormat.RADIANCE_HDR, ImageFormat.PFM, ImageFormat.ULTRA_HDR_JPEG };
            var expected_hdr = output.format in new ImageFormat[] { ImageFormat.PNG,
                ImageFormat.TIFF, ImageFormat.AVIF, ImageFormat.HEIF, ImageFormat.JPEG_XL,
                ImageFormat.OPEN_EXR, ImageFormat.ULTRA_HDR_JPEG, ImageFormat.DDS,
                ImageFormat.RADIANCE_HDR, ImageFormat.PFM, ImageFormat.KTX, ImageFormat.KTX2,
                ImageFormat.ASTC };
            if (expected_hdr && (require_gain_map || output.format != ImageFormat.ULTRA_HDR_JPEG)) {
                assert ((output.capabilities & OutputCapability.HDR) != 0);
            }
            var required = use_hdr ? OutputCapability.HDR : OutputCapability.SDR;
            var available = (output.capabilities & required) != 0;
            if (id == "uhdr" && !require_gain_map) {
                assert (!available);
                stdout.printf ("Conversion matrix: uhdr unavailable in reduced build\n");
                continue;
            }
            if (!available) {
                throw new IOError.FAILED ("Required conversion matrix encoder unavailable: " + id);
            }
            var destination = directory.get_child ("matrix-" + id + "." +
                output.extension);
            var document = use_hdr ? hdr : sdr;
            var settings = new ConversionOptions (output.format);
            if (output.format == ImageFormat.ULTRA_HDR_JPEG) {
                settings = new ConversionOptions (ImageFormat.JPEG);
            }
            var plan = new FormatRegistry ().plan (document, settings);
            assert (plan.format == output.format && plan.image_count == 1);
            assert (plan.dynamic_range == (use_hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR));
            stdout.printf ("Conversion matrix: %s (%d-bit)\n", id, (int) plan.sample_depth);
            try {
                yield converter.convert_crop (new ImageCrop (document, region), destination, settings);
                var reopened = yield decoder.open (new ImageSource (destination));
                verify_pixels (reopened, id, use_hdr);
                var expected_mime = output.mime_type;
                if (reopened.mime_type != expected_mime &&
                    !(id == "heif" && reopened.mime_type == "image/heic")) {
                    throw new IOError.FAILED ("%s: reopened as %s instead of %s".printf (
                        id, reopened.mime_type, expected_mime));
                }
                if (output.format in new ImageFormat[] { ImageFormat.PBM, ImageFormat.XBM,
                    ImageFormat.WBMP, ImageFormat.FARBFELD }) {
                    assert (reopened.bit_depth == (output.format == ImageFormat.FARBFELD ? 16 : 1));
                }
                if (id in new string[] { "exr", "pfm", "hdr" }) {
                    assert (reopened.bit_depth == 32);
                }
                if (id == "uhdr") {
                    assert ((reopened.capabilities & ImageCapabilities.GAIN_MAP) != 0);
                }
                yield verify_source_conversion (converter, decoder, reopened, directory);
                completed++;
            } finally {
                FileUtils.unlink (destination.get_path ());
            }
            yield verify_range_modes (converter, decoder, hdr, output, directory, region, use_hdr);
            yield verify_alpha_mode (converter, decoder, output, directory);
        }
        assert (completed == (require_gain_map ? 34 : 33));
        var sdr_after = yield source.file.load_bytes_async (null, null);
        var hdr_after = yield hdr_file.load_bytes_async (null, null);
        assert (sdr_after.compare (make_sdr_source ()) == 0 && hdr_after.compare (hdr_before) == 0);
        stdout.printf ("Conversion matrix completed: %d encoders\n", completed);
    } finally {
        FileUtils.unlink (hdr_file.get_path ());
        DirUtils.remove (directory.get_path ());
    }
}

/** Runs the representative conversion matrix in one isolated consumer process. */
int main (string[] args) {
    if (args.length != 2 || !(args[1] in new string[] { "enabled", "disabled" })) {
        return 2;
    }
    var loop = new MainLoop ();
    var status = 0;
    verify_matrix.begin (args[1] == "enabled", (obj, result) => {
        try {
            verify_matrix.end (result);
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            status = 1;
        }
        loop.quit ();
    });
    loop.run ();
    return status;
}
