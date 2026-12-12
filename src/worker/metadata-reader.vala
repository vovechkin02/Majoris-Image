namespace ImageKit {
    /** Extracts and normalizes metadata from decoded source images. */
    public class MetadataReader : Object {
        /** Reports detected color-space information and conversion diagnostics. */
        internal static string color_probe (string path) throws Error {
            var output = new Json.Object ();
            var input = File.new_for_path (path).read ();
            var signature = input.read_bytes (8);
            unowned uint8[] bytes = signature.get_data ();
            var color_known = false;
            var reached_pixels = false;
            var explicit_transfer = false;
            var have_cicp = false;
            var have_icc = false;
            if (bytes.length == 8 && bytes[0] == 137 && bytes[1] == 'P' &&
                bytes[2] == 'N' && bytes[3] == 'G') {
                // Examine PNG color declaration chunks without decoding pixel data.
                var chunks = new DataInputStream (input);
                chunks.set_byte_order (DataStreamByteOrder.BIG_ENDIAN);
                int metadata_count = 0;
                while (++metadata_count <= 4096) {
                    uint32 length = chunks.read_uint32 ();
                    uint32 kind = chunks.read_uint32 ();
                    if (kind == 0x49444154) {
                        reached_pixels = true;
                        break;
                    }
                    // IDAT
                    if (kind == 0x63494350) {
                        have_cicp = true;
                    }
                    if (kind == 0x69434350) {
                        have_icc = true;
                    }
                    if (kind == 0x67414d41 || kind == 0x6348524d) {
                        explicit_transfer = true;
                    }
                    // gAMA, cHRM
                    if (kind == 0x73524742) {
                        if (length != 1) {
                            throw new IOError.INVALID_DATA ("Invalid PNG sRGB declaration");
                        }
                        uint8 intent = chunks.read_byte ();
                        uint32[] checksums = { 0xaece1ce9u, 0xd9c92c7fu, 0x40c07dc5u, 0x37c74d53u };
                        if (intent >= checksums.length || chunks.read_uint32 () != checksums[intent]) {
                            throw new IOError.INVALID_DATA ("Invalid PNG sRGB declaration");
                        }
                        if (color_known) {
                            throw new IOError.INVALID_DATA ("Duplicate PNG sRGB declaration");
                        }
                        color_known = true;
                        continue;
                    }
                    if (!chunks.seek ((int64)length + 4, SeekType.CUR)) {
                        throw new IOError.INVALID_DATA ("Invalid PNG color chunks");
                    }
                }
            }
            if (bytes.length == 8 && bytes[0] == 'R' && bytes[1] == 'I' &&
                bytes[2] == 'F' && bytes[3] == 'F') {
                var extended = input.read_bytes (22);
                unowned uint8[] fields = extended.get_data ();
                if (fields.length == 22 && fields[0] == 'W' && fields[1] == 'E' &&
                    fields[2] == 'B' && fields[3] == 'P' && fields[4] == 'V' &&
                    fields[5] == 'P' && fields[6] == '8' && fields[7] == 'X' &&
                    fields[8] == 10 && fields[9] == 0 && fields[10] == 0 && fields[11] == 0) {
                    // An unavailable native decoder must not conceal an advertised ICC profile.
                    have_icc = (fields[12] & 0x20) != 0;
                }
            }
            if (bytes.length == 8 && bytes[0] == 'q' && bytes[1] == 'o' &&
                bytes[2] == 'i' && bytes[3] == 'f') {
                var tail = input.read_bytes (6);
                unowned uint8[] fields = tail.get_data ();
                if (fields.length != 6 || (fields[4] != 3 && fields[4] != 4) || fields[5] > 1) {
                    output.set_boolean_member ("invalid-qoi-colour", true);
                } else {
                    output.set_int_member ("qoi-transfer", fields[5]);
                }
            }
            input.close ();
            var image = Vips.Image.from_file (path, null);
            output.set_boolean_member ("header-read", image != null ||
                (color_known && reached_pixels && !have_icc && !have_cicp));
            if (image != null) {
                int format = image.format ();
                output.set_int_member ("source-bit-depth", format == 2 ||
                    format == 3 ? 16 : format >= 4 ? 32 : 8);
                if (bytes.length == 8 && bytes[4] == 'f' && bytes[5] == 't' && bytes[6] == 'y' &&
                    bytes[7] == 'p') {
                    ImageNative.annotate_heif (image, path);
                    have_cicp = image.type_of ("majoris-image-transfer") != Type.INVALID;
                }
                var details = new Json.Parser ();
                details.load_from_data (ImageNative.image_details (image));
                output.set_object_member ("source-colour", details.get_root ().get_object ());
                var color = details.get_root ().get_object ();
                output.set_boolean_member ("icc", color.has_member ("profile"));
                output.set_boolean_member ("icc-invalid", color.has_member ("profile-error") ||
                    (have_icc && !color.has_member ("profile")));
                output.set_boolean_member ("gray-icc", color.has_member ("colour-space") &&
                    color.get_string_member ("colour-space") == "Gray");
            }
            if (have_icc && !output.get_boolean_member_with_default ("icc", false)) {
                output.set_boolean_member ("icc-invalid", true);
            }
            output.set_boolean_member ("explicit-srgb", color_known && reached_pixels &&
                !have_cicp && !have_icc && !output.get_boolean_member_with_default ("icc", false));
            output.set_boolean_member ("unverified-transfer", have_cicp || (explicit_transfer && !color_known &&
                !output.get_boolean_member_with_default ("icc", false)));
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (output);
            var generator = new Json.Generator ();
            generator.set_root (node);
            return generator.to_data (null);
        }

        // Only called in the isolated worker. Missing optional tags are omitted.
        /**
         * Extracts metadata from decoded image content under the worker trust boundary. Errors
         * propagate to the caller.
         */
        public static Json.Object read (string path, int page = 0, int hdr_hint = -1,
            ImageProbe? inspected = null, Vips.Image? prepared = null) throws Error {
            var probe = inspected ?? ImageInspector.inspect (path, hdr_hint, page);
            var output = new Json.Object ();
            output.set_string_member ("format", probe.mime);
            output.set_int_member ("width", probe.width);
            output.set_int_member ("height", probe.height);
            output.set_int_member ("bit-depth", probe.depth);
            output.set_boolean_member ("raw", probe.raw);
            output.set_boolean_member ("hdr", probe.hdr);
            output.set_boolean_member ("gain-map", probe.gain_map);
            output.set_string_member ("backend", probe.loader);
            output.set_int_member ("pages", probe.pages);
            output.set_boolean_member ("animated", probe.animated);
            if (probe.animated) {
                output.set_int_member ("frame-index", page);
                output.set_int_member ("frame-timestamp-us", probe.frame_timestamp_us);
                output.set_int_member ("frame-duration-us", probe.frame_duration_us > 0 ?
                                       probe.frame_duration_us : (int64) probe.frame_duration_ms * 1000);
                output.set_int_member ("loop-count", probe.loop_count);
            }
            var raw_parser = new Json.Parser ();
            raw_parser.load_from_data (probe.metadata);
            output.set_member ("raw-details", raw_parser.get_root ().copy ());
            var page_local = probe.mime == "image/tiff" && probe.pages > 1;
            if (page_local) {
                output.set_int_member ("page-index", page);
                var parser = new Json.Parser ();
                parser.load_from_data (ImageNative.tiff_page_details (path, page));
                var details = parser.get_root ().get_object ();
                output.set_object_member ("page-descriptive", details);
                foreach (var name in details.get_members ()) {
                    output.set_member (name, details.get_member (name).copy ());
                }
            }
            var independent_item = probe.mime in new string[] { "image/heif", "image/heic", "image/avif" } &&
                (probe.timed_sequence || probe.animated || probe.pages > 1);
            var metadata = new GExiv2.Metadata ();
            try {
                if (!page_local && !independent_item && metadata.open_path (path)) {
                    string[] mappings = {
                        "camera-make", "Exif.Image.Make",
                        "camera-model", "Exif.Image.Model",
                        "lens", "Exif.Photo.LensModel",
                        "focal-length", "Exif.Photo.FocalLength",
                        "aperture", "Exif.Photo.FNumber",
                        "shutter", "Exif.Photo.ExposureTime",
                        "iso", "Exif.Photo.ISOSpeedRatings",
                        "exposure-compensation", "Exif.Photo.ExposureBiasValue",
                        "white-balance", "Exif.Photo.WhiteBalance",
                        "flash", "Exif.Photo.Flash",
                        "software", "Exif.Image.Software",
                        "creator", "Exif.Image.Artist",
                        "copyright", "Exif.Image.Copyright",
                        "capture-date", "Exif.Photo.DateTimeOriginal",
                        "orientation", "Exif.Image.Orientation",
                        "dpi", "Exif.Image.XResolution",
                        "title", "Xmp.dc.title",
                        "description", "Xmp.dc.description",
                        "comments", "Exif.Photo.UserComment",
                    };
                    for (int i = 0; i < mappings.length; i += 2) {
                        try {
                            string value = metadata.try_get_tag_interpreted_string (mappings[i + 1]);
                            if (value != "") {
                                output.set_string_member (mappings[i], value);
                            }
                        } catch (Error error) {
                            // Omit unreadable optional tags while keeping the rest of the metadata.
                        }
                    }
                    try {
                        double longitude;
                        double latitude;
                        double altitude;
                        if (metadata.try_get_gps_info (out longitude, out latitude, out altitude)) {
                            output.set_double_member ("latitude", latitude);
                            output.set_double_member ("longitude", longitude);
                            output.set_double_member ("altitude", altitude);
                        }
                    } catch (Error error) {
                        // GPS parsing is optional even when other EXIF data is readable.
                    }
                }
            } catch (Error e) {
                debug ("Optional EXIF unavailable: %s", e.message);
            }
            if (!probe.raw) {
                Vips.Image? image = prepared;
                if (image == null) {
                    if (WorkerLoaderPolicy.uses_native_exr (probe.loader)) {
                        image = ImageNative.exr_image (path, page);
                    } else if (page > 0) {
                        image = Vips.Image.from_file (path, "page", page, "n", 1, null);
                    } else {
                        image = Vips.Image.from_file (path, null);
                    }
                }
                if (image != null) {
                    if (prepared == null) {
                        ImageNative.annotate_heif (image, path);
                        if (probe.mime == "image/jxl") {
                            ImageNative.annotate_jxl_tone (image, path);
                        }
                    }
                    output.set_boolean_member ("alpha", image.has_alpha ());
                    var parser = new Json.Parser ();
                    parser.load_from_data (ImageNative.image_details (image));
                    output.set_member ("colour", parser.get_root ().copy ());
                    var details = new Json.Object ();
                    foreach (var field in image.fields ()) {
                        if (field.has_prefix ("hdr-mastering-") || field == "hdr-max-cll-nits" ||
                            field == "hdr-max-fall-nits" || field == "hdr-jxl-intensity-target-nits" ||
                            field == "hdr-jxl-minimum-nits" || field == "hdr-jxl-linear-below") {
                            double value;
                            if (image.get_double (field, out value) == 0) {
                                details.set_double_member (field, value);
                            }
                        }
                        if (field == "hdr-jxl-relative-to-max-display") {
                            int value;
                            if (image.get_int (field, out value) == 0) {
                                details.set_boolean_member (field, value != 0);
                            }
                        }
                        if (field == "majoris-image-linear-white-nits") {
                            double value;
                            if (image.get_double (field, out value) == 0) {
                                details.set_double_member ("hdr-exr-white-luminance-nits", value);
                            }
                        }
                        if (field.has_prefix ("exr") || field == "compression" || field == "xres" ||
                            field == "yres") {
                            string value;
                            if (image.get_as_string (field, out value) == 0) {
                                details.set_string_member (field, value);
                            }
                        }
                    }
                    output.set_object_member ("image-details", details);
                }
            }
            return output;
        }

        /** Adds normalized metadata fields to the decoder probe. */
        internal static void update_probe_metadata (string source, DecodeSettings options,
                                                    int hdr_hint, ImageProbe probe,
                                                    Vips.Image? prepared) throws Error {
            var metadata = read (source, options.page, hdr_hint, probe, prepared);
            metadata.set_int_member ("source-bit-depth", probe.source_bit_depth);
            metadata.set_int_member ("effective-bit-depth", probe.depth);
            metadata.set_int_member ("pixel-buffer-bit-depth", 32);
            metadata.set_boolean_member ("alpha", probe.has_alpha);
            metadata.set_boolean_member ("embedded-preview", probe.raw && options.raw_preview_only);
            if (probe.raw && !options.raw_preview_only) {
                metadata.set_int_member ("raw-quality", options.raw_quality);
                metadata.set_boolean_member ("camera-white-balance", options.camera_white_balance);
            }
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (metadata);
            var generator = new Json.Generator ();
            generator.set_root (node);
            probe.metadata = generator.to_data (null);
        }
    }
}
