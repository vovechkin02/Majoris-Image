namespace ImageKit {
    /** Transfers bounded descriptive metadata for native privacy and fallback exports. */
    internal sealed class FallbackMetadata : Object {
        private const int MAX_TAGS = 1024;
        private const int MAX_BYTES = 1048576;

        // Only selected, independently verifiable text values cross the metadata boundary.
        private Json.Object tags = new Json.Object ();
        private int byte_count;
        private int tag_count;

        /** Reads source metadata independently of the fallback pixel decoder. */
        internal static FallbackMetadata read (string path, ExportMetadataMode policy) throws Error {
            var result = new FallbackMetadata ();
            if (policy == ExportMetadataMode.REMOVE_ALL) {
                return result;
            }
            var source = new GExiv2.Metadata ();
            try {
                if (!source.open_path (path)) {
                    throw new ImageError.EXPORT ("Cannot read original metadata");
                }
            } catch (Error error) {
                // Some supported raster sources have no GExiv2 reader. The compatible
                // policy permits omission of unreadable descriptive metadata, not color.
                if (policy == ExportMetadataMode.COMPATIBLE) {
                    return result;
                }
                throw new ImageError.EXPORT ("Fallback metadata: %s", error.message);
            }
            try {
                var exif = source.get_exif_tags ();
                if (policy == ExportMetadataMode.COMPATIBLE && exif.length > MAX_TAGS) {
                    // Some RAW MakerNotes expand into thousands of vendor fields.
                    // Read only supported EXIF keys directly within the same budget.
                    result.collect_known_exif (source, TECHNICAL_TAGS, policy);
                    result.collect_known_exif (source, DESCRIPTIVE_TAGS, policy);
                    result.collect_known_exif (source, GPS_EXIF_TAGS, policy);
                } else {
                    result.collect (source, exif, policy);
                }
                result.collect (source, source.get_xmp_tags (), policy);
                result.collect (source, source.get_iptc_tags (), policy);
                return result;
            } catch (Error error) {
                throw new ImageError.EXPORT ("Fallback metadata: %s", error.message);
            }
        }

        /** Reads only descriptive tags from the selected TIFF directory, never the first page. */
        internal static FallbackMetadata read_tiff_page (string path, int page,
                                                         ExportMetadataMode policy) throws Error {
            var result = new FallbackMetadata ();
            if (policy in new ExportMetadataMode[] { ExportMetadataMode.REMOVE_ALL, ExportMetadataMode.REMOVE_IDENTIFYING }) {
                return result;
            }
            var parser = new Json.Parser ();
            parser.load_from_data (ImageNative.tiff_page_details (path, page));
            var details = parser.get_root ().get_object ();
            string[] mappings = {
                "document-name", "Exif.Image.DocumentName", "description", "Exif.Image.ImageDescription",
                "camera-make", "Exif.Image.Make", "camera-model", "Exif.Image.Model",
                "software", "Exif.Image.Software", "date-time", "Exif.Image.DateTime",
                "creator", "Exif.Image.Artist", "host-computer", "Exif.Image.HostComputer",
                "copyright", "Exif.Image.Copyright", "page-name", "Exif.Image.PageName"
            };
            for (var index = 0; index < mappings.length; index += 2) {
                if (details.has_member (mappings[index])) {
                    var value = details.get_string_member (mappings[index]);
                    if (!value.validate () || value.length > MAX_BYTES - result.byte_count) {
                        throw new ImageError.EXPORT ("Page metadata exceeds safe text limits");
                    }
                    result.byte_count += value.length;
                    var array = new Json.Array ();
                    array.add_string_element (value);
                    result.tags.set_array_member (mappings[index + 1], array);
                }
            }
            return result;
        }

        /** Reads only the selected native HEIF item through a metadata-only surrogate. */
        internal static FallbackMetadata read_heif_item (string source, int page, string output,
                                                         ExportMetadataMode policy) throws Error {
            var path = output + ".source-tags.png";
            try {
                ImageNative.heif_metadata_surrogate (source, page, path);
                return read (path, policy);
            } catch (Error error) {
                if (policy == ExportMetadataMode.COMPATIBLE) {
                    return new FallbackMetadata ();
                }
                throw error;
            } finally {
                FileUtils.unlink (path);
            }
        }

        /** Reads standard JPEG XL boxes independently of installed metadata reader support. */
        internal static FallbackMetadata read_jxl (string source, string output,
                                                   ExportMetadataMode policy) throws Error {
            var path = output + ".source-tags.png";
            try {
                ImageNative.jxl_metadata_surrogate (source, path);
                return read (path, policy);
            } catch (Error error) {
                return read (source, policy);
            } finally {
                FileUtils.unlink (path);
            }
        }

        /** Selects a bounded global animation reader without borrowing item-local tags. */
        internal static FallbackMetadata read_animation (string source, string output,
                                                         ExportMetadataMode policy) throws Error {
            var input = File.new_for_path (source).read ();
            var prefix = input.read_bytes (12);
            input.close ();
            unowned uint8[] bytes = prefix.get_data ();
            if (bytes.length == 12 && bytes[4] == 'f' && bytes[5] == 't' &&
                bytes[6] == 'y' && bytes[7] == 'p') {
                if (policy == ExportMetadataMode.COMPATIBLE) {
                    return new FallbackMetadata ();
                }
                throw new ImageError.EXPORT ("Timed item metadata association is not verified");
            }
            if (bytes.length != 12 || bytes[0] != 'R' || bytes[1] != 'I' ||
                bytes[2] != 'F' || bytes[3] != 'F' || bytes[8] != 'W' ||
                bytes[9] != 'E' || bytes[10] != 'B' || bytes[11] != 'P') {
                return read_jxl (source, output, policy);
            }
            var path = output + ".source-tags.png";
            try {
                ImageNative.webp_animation_metadata_surrogate (source, path);
                return read (path, policy);
            } catch (Error error) {
                if (policy == ExportMetadataMode.COMPATIBLE) {
                    return new FallbackMetadata ();
                }
                throw error;
            } finally {
                FileUtils.unlink (path);
            }
        }

        /** Captures a verified single still without requiring native pixel decoding. */
        internal static FallbackMetadata read_fallback_still (string source, string output)
                                                               throws Error {
            var stream = File.new_for_path (source).read ();
            var prefix = stream.read_bytes (65536);
            stream.close ();
            bool uncertain;
            var mime = ContentType.get_mime_type (ContentType.guess (null, prefix.get_data (),
                out uncertain));
            var policy = ExportMetadataMode.COMPATIBLE;
            if (!uncertain && mime in new string[] { "image/heif", "image/heic", "image/avif" }) {
                return read_heif_item (source, 0, output, policy);
            }
            if (!uncertain && mime == "image/jxl") {
                return read_jxl (source, output, policy);
            }
            return read (source, policy);
        }

        /** Captures only tags associated with the selected original still or page. */
        internal static FallbackMetadata read_selected (string source, string output,
                                                         ImageProbe probe, int page,
                                                         ExportMetadataMode policy = ExportMetadataMode.COMPATIBLE) throws Error {
            if (policy == ExportMetadataMode.REMOVE_ALL) {
                return new FallbackMetadata ();
            }
            if ((probe.timed_sequence || probe.animated) &&
                probe.mime in new string[] { "image/heif", "image/heic", "image/avif" }) {
                if (policy != ExportMetadataMode.COMPATIBLE) {
                    throw new ImageError.EXPORT ("Timed item metadata is not independently attested");
                }
                return new FallbackMetadata ();
            }
            if (!probe.animated && !probe.timed_sequence &&
                probe.mime in new string[] { "image/heif", "image/heic", "image/avif" }) {
                return read_heif_item (source, page, output, policy);
            }
            if (!probe.animated && probe.pages > 1) {
                if (probe.mime == "image/tiff" && policy == ExportMetadataMode.COMPATIBLE) {
                    return read_tiff_page (source, page, policy);
                }
                if (policy != ExportMetadataMode.COMPATIBLE) {
                    throw new ImageError.EXPORT ("Select page-local TIFF metadata explicitly");
                }
                return new FallbackMetadata ();
            }
            if (probe.animated && probe.mime in new string[] { "image/webp", "image/jxl" }) {
                return read_animation (source, output, policy);
            }
            if (probe.mime == "image/jxl") {
                return read_jxl (source, output, policy);
            }
            return read (source, policy);
        }

        /** Serializes allowlisted tags, compatible ICC, and immutable HDR context. */
        internal void save_editable (string path, string icc, string mastering = "",
                                     bool light = false) throws Error {
            var envelope = new Json.Object ();
            envelope.set_object_member ("tags", tags);
            envelope.set_string_member ("icc", icc);
            envelope.set_string_member ("hdr-mastering", mastering);
            // The old measurements are not retained, only the fact that they existed.
            envelope.set_boolean_member ("hdr-light", light);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (envelope);
            var generator = new Json.Generator ();
            generator.set_root (node);
            var text = generator.to_data (null);
            if (text.length > 12 * 1024 * 1024) {
                throw new ImageError.MEMORY ("Editable metadata exceeds its snapshot budget");
            }
            FileUtils.set_contents (path, text);
        }

        /** Revalidates a private snapshot before any tag or ICC bytes reach an encoder. */
        internal static FallbackMetadata load_editable (string path, out string icc,
                                                        out string mastering, out bool light) throws Error {
            icc = "";
            mastering = "";
            light = false;
            var info = File.new_for_path (path).query_info ("standard::type,standard::size", FileQueryInfoFlags.NOFOLLOW_SYMLINKS);
            if (info.get_file_type () != FileType.REGULAR || info.get_size () > 12 * 1024 * 1024) {
                throw new ImageError.EXPORT ("Invalid editable metadata file");
            }
            string text;
            size_t length;
            FileUtils.get_contents (path, out text, out length);
            if (length > 12 * 1024 * 1024 || length != text.length || !text.validate ()) {
                throw new ImageError.EXPORT ("Invalid editable metadata text");
            }
            var parser = new Json.Parser ();
            parser.load_from_data (text);
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.EXPORT ("Invalid editable metadata envelope");
            }
            var envelope = root.get_object ();
            var tag_node = envelope.get_member ("tags");
            var icc_node = envelope.get_member ("icc");
            if (tag_node == null || tag_node.get_node_type () != Json.NodeType.OBJECT ||
                icc_node == null || icc_node.get_node_type () != Json.NodeType.VALUE ||
                icc_node.get_value_type () != typeof (string)) {
                throw new ImageError.EXPORT ("Invalid editable metadata fields");
            }
            var mastering_node = envelope.get_member ("hdr-mastering");
            var light_node = envelope.get_member ("hdr-light");
            if (mastering_node == null || mastering_node.get_node_type () != Json.NodeType.VALUE ||
                mastering_node.get_value_type () != typeof (string) || light_node == null ||
                light_node.get_node_type () != Json.NodeType.VALUE || light_node.get_value_type () != typeof (bool) ||
                !(mastering_node.get_string ().length in new int[] { 0, 32 })) {
                throw new ImageError.EXPORT ("Invalid editable HDR metadata fields");
            }
            mastering = mastering_node.get_string ();
            light = light_node.get_boolean ();
            icc = icc_node.get_string ();
            if (icc.length > ((4 * 1024 * 1024 + 2) / 3) * 4) {
                throw new ImageError.EXPORT ("Editable ICC exceeds its snapshot budget");
            }
            var result = new FallbackMetadata ();
            var source = tag_node.get_object ();
            foreach (var tag in source.get_members ()) {
                bool gps = tag.has_prefix ("Exif.GPSInfo.") || tag.has_prefix ("Xmp.exif.GPS");
                var value = source.get_member (tag);
                if (++result.tag_count > MAX_TAGS || structural (tag) ||
                    (!technical (tag) && !descriptive (tag) && !gps) ||
                    value.get_node_type () != Json.NodeType.ARRAY) {
                    throw new ImageError.EXPORT ("Invalid editable metadata tag");
                }
                var values = value.get_array ();
                if (values.get_length () == 0 || values.get_length () > MAX_TAGS ||
                    (tag.has_prefix ("Exif.") && values.get_length () != 1)) {
                    throw new ImageError.EXPORT ("Invalid editable metadata value count");
                }
                for (uint index = 0; index < values.get_length (); index++) {
                    var item = values.get_element (index);
                    if (item.get_node_type () != Json.NodeType.VALUE || item.get_value_type () != typeof (string)) {
                        throw new ImageError.EXPORT ("Invalid editable metadata value");
                    }
                    var content = item.get_string ();
                    if (!content.validate () || content.length > MAX_BYTES - result.byte_count) {
                        throw new ImageError.EXPORT ("Editable metadata exceeds safe text limits");
                    }
                    result.byte_count += content.length;
                }
                result.tags.set_array_member (tag, values);
            }
            return result;
        }

        /** Checks whether a policy has any selected descriptive metadata. */
        internal bool empty () {
            return tags.get_size () == 0;
        }

        /** Lists transferable technical EXIF tags. */
        private const string[] TECHNICAL_TAGS = {
            "Exif.Photo.ExposureTime", "Exif.Photo.FNumber", "Exif.Photo.ExposureProgram",
            "Exif.Photo.ISOSpeedRatings", "Exif.Photo.PhotographicSensitivity",
            "Exif.Photo.ExposureBiasValue", "Exif.Photo.FocalLength",
            "Exif.Photo.FocalLengthIn35mmFilm", "Exif.Photo.MeteringMode",
            "Exif.Photo.Flash", "Exif.Photo.WhiteBalance", "Exif.Photo.ExposureMode",
            "Exif.Photo.ApertureValue", "Exif.Photo.ShutterSpeedValue",
            "Exif.Photo.MaxApertureValue", "Exif.Photo.SceneCaptureType"
        };

        /** Identifies capture settings that do not describe the output pixel layout. */
        private static bool technical (string tag) {
            return tag in TECHNICAL_TAGS;
        }

        /** Lists metadata regenerated or deliberately omitted for transformed pixels. */
        private static bool structural (string tag) {
            return tag.has_prefix ("Exif.Thumbnail.") || tag in new string[] {
                "Exif.Image.ImageWidth", "Exif.Image.ImageLength", "Exif.Image.BitsPerSample",
                "Exif.Image.Compression", "Exif.Image.PhotometricInterpretation",
                "Exif.Image.StripOffsets", "Exif.Image.StripByteCounts", "Exif.Image.RowsPerStrip",
                "Exif.Image.SamplesPerPixel", "Exif.Image.PlanarConfiguration",
                "Exif.Image.Orientation", "Exif.Image.ExifTag", "Exif.Image.GPSTag",
                "Exif.Photo.InteroperabilityTag", "Exif.Photo.PixelXDimension",
                "Exif.Photo.PixelYDimension", "Exif.Photo.ColorSpace",
                "Exif.Photo.ExifVersion", "Exif.Photo.FlashpixVersion",
                "Exif.Photo.ComponentsConfiguration",
                "Exif.Image.JPEGInterchangeFormat", "Exif.Image.JPEGInterchangeFormatLength",
                "Exif.Image.XResolution", "Exif.Image.YResolution", "Exif.Image.ResolutionUnit",
                "Exif.Image.YCbCrPositioning", "Exif.Image.YCbCrSubSampling",
                "Xmp.tiff.Orientation", "Xmp.tiff.ImageWidth", "Xmp.tiff.ImageLength",
                "Xmp.exif.PixelXDimension", "Xmp.exif.PixelYDimension", "Xmp.exif.ColorSpace",
                "Exif.Image.TileWidth", "Exif.Image.TileLength", "Exif.Image.TileOffsets",
                "Exif.Image.TileByteCounts", "Exif.Image.SampleFormat", "Exif.Image.ExtraSamples",
                "Exif.Image.Predictor", "Exif.Image.NewSubfileType", "Exif.Image.SubfileType",
                "Exif.Image.PageNumber", "Exif.Image.InterColorProfile",
                "Xmp.tiff.BitsPerSample", "Xmp.tiff.Compression", "Xmp.tiff.PhotometricInterpretation",
                "Xmp.tiff.SamplesPerPixel", "Xmp.tiff.PlanarConfiguration",
                "Xmp.tiff.XResolution", "Xmp.tiff.YResolution", "Xmp.tiff.ResolutionUnit"
            };
        }

        /** Lists transferable descriptive metadata tags. */
        private const string[] DESCRIPTIVE_TAGS = {
            "Exif.Image.Make", "Exif.Image.Model", "Exif.Image.Artist",
            "Exif.Image.Copyright", "Exif.Image.ImageDescription", "Exif.Image.DateTime",
            "Exif.Image.Software", "Exif.Photo.DateTimeOriginal", "Exif.Photo.DateTimeDigitized",
            "Exif.Photo.OffsetTime", "Exif.Photo.OffsetTimeOriginal",
            "Exif.Photo.OffsetTimeDigitized",
            "Exif.Photo.SubSecTime", "Exif.Photo.SubSecTimeOriginal",
            "Exif.Photo.SubSecTimeDigitized",
            "Exif.Photo.LensMake", "Exif.Photo.LensModel", "Exif.Photo.UserComment",
            "Xmp.dc.title", "Xmp.dc.description", "Xmp.dc.creator", "Xmp.dc.rights",
            "Xmp.dc.subject", "Xmp.xmp.CreateDate", "Xmp.xmp.Rating",
            "Xmp.xmp.ModifyDate", "Xmp.xmp.MetadataDate", "Xmp.dc.language",
            "Exif.Image.DocumentName", "Exif.Image.PageName", "Exif.Image.HostComputer",
            "Iptc.Application2.DateCreated", "Iptc.Application2.TimeCreated",
            "Iptc.Application2.Caption", "Iptc.Application2.Byline",
            "Iptc.Application2.Copyright", "Iptc.Application2.Keywords",
            "Iptc.Application2.ObjectName", "Iptc.Application2.Headline",
            "Iptc.Application2.Credit", "Iptc.Application2.Source", "Iptc.Application2.Writer",
            "Iptc.Application2.City", "Iptc.Application2.ProvinceState",
            "Iptc.Application2.CountryName", "Iptc.Application2.CountryCode",
            "Xmp.photoshop.Headline", "Xmp.photoshop.Credit", "Xmp.photoshop.Source",
            "Xmp.photoshop.DateCreated", "Xmp.photoshop.City", "Xmp.photoshop.State",
            "Xmp.photoshop.Country", "Xmp.xmp.Label"
        };

        /** Lists descriptive tags whose values can be transferred and verified independently. */
        private static bool descriptive (string tag) {
            return tag in DESCRIPTIVE_TAGS;
        }

        /** Lists standard EXIF GPS fields supported by compatible retention. */
        private const string[] GPS_EXIF_TAGS = {
            "Exif.GPSInfo.GPSVersionID", "Exif.GPSInfo.GPSLatitudeRef", "Exif.GPSInfo.GPSLatitude",
            "Exif.GPSInfo.GPSLongitudeRef", "Exif.GPSInfo.GPSLongitude", "Exif.GPSInfo.GPSAltitudeRef",
            "Exif.GPSInfo.GPSAltitude", "Exif.GPSInfo.GPSTimeStamp", "Exif.GPSInfo.GPSSatellites",
            "Exif.GPSInfo.GPSStatus", "Exif.GPSInfo.GPSMeasureMode", "Exif.GPSInfo.GPSDOP",
            "Exif.GPSInfo.GPSSpeedRef", "Exif.GPSInfo.GPSSpeed", "Exif.GPSInfo.GPSTrackRef",
            "Exif.GPSInfo.GPSTrack", "Exif.GPSInfo.GPSImgDirectionRef", "Exif.GPSInfo.GPSImgDirection",
            "Exif.GPSInfo.GPSMapDatum", "Exif.GPSInfo.GPSDestLatitudeRef",
            "Exif.GPSInfo.GPSDestLatitude", "Exif.GPSInfo.GPSDestLongitudeRef",
            "Exif.GPSInfo.GPSDestLongitude", "Exif.GPSInfo.GPSDestBearingRef",
            "Exif.GPSInfo.GPSDestBearing", "Exif.GPSInfo.GPSDestDistanceRef",
            "Exif.GPSInfo.GPSDestDistance", "Exif.GPSInfo.GPSProcessingMethod",
            "Exif.GPSInfo.GPSAreaInformation", "Exif.GPSInfo.GPSDateStamp",
            "Exif.GPSInfo.GPSDifferential", "Exif.GPSInfo.GPSHPositioningError"
        };

        /** Reads present EXIF allowlist entries without traversing vendor tags. */
        private void collect_known_exif (GExiv2.Metadata source, string[] names,
                                         ExportMetadataMode policy) throws Error {
            foreach (var tag in names) {
                if (tag.has_prefix ("Exif.") && source.try_has_tag (tag)) {
                    collect (source, { tag }, policy);
                }
            }
        }

        /** Rejects unknown retention requests instead of silently discarding metadata. */
        private void collect (GExiv2.Metadata source, string[] names, ExportMetadataMode policy) throws Error {
            foreach (var tag in names) {
                if (++tag_count > MAX_TAGS) {
                    throw new ImageError.EXPORT ("Original metadata has too many tags");
                }
                if (structural (tag)) {
                    continue;
                }
                var gps = tag.has_prefix ("Exif.GPSInfo.") || tag.has_prefix ("Xmp.exif.GPS");
                if (policy == ExportMetadataMode.REMOVE_IDENTIFYING && !technical (tag)) {
                    continue;
                }
                if (gps && policy == ExportMetadataMode.REMOVE_GPS) {
                    continue;
                }
                if (!technical (tag) && !descriptive (tag) && !gps) {
                    if (policy == ExportMetadataMode.COMPATIBLE) {
                        continue;
                    }
                    throw new ImageError.EXPORT ("Cannot safely retain metadata tag %s", tag);
                }
                // EXIF strings preserve rational and ASCII fields as represented by Exiv2;
                // IPTC/XMP may contain multiple values and must not be flattened.
                string[] values;
                if (tag.has_prefix ("Exif.")) {
                    var value = source.try_get_tag_string (tag);
                    // Exiv2 reports unsupported UserComment encodings with a diagnostic
                    // prefix. The diagnostic is not a transferable comment.
                    if (value == null || (tag == "Exif.Photo.UserComment" &&
                        value.has_prefix ("charset=InvalidCharsetId"))) {
                        if (policy == ExportMetadataMode.COMPATIBLE) {
                            continue;
                        }
                        throw new ImageError.EXPORT ("Cannot read metadata tag %s", tag);
                    }
                    values = { value };
                } else {
                    values = source.try_get_tag_multiple (tag);
                }
                if (values == null || values.length == 0) {
                    if (policy == ExportMetadataMode.COMPATIBLE) {
                        continue;
                    }
                    throw new ImageError.EXPORT ("Cannot read metadata tag %s", tag);
                }
                var array = new Json.Array ();
                foreach (var value in values) {
                    if (!value.validate () || value.length > MAX_BYTES - byte_count) {
                        throw new ImageError.EXPORT ("Original metadata exceeds safe text limits");
                    }
                    byte_count += value.length;
                    array.add_string_element (value);
                }
                tags.set_array_member (tag, array);
            }
        }

        /** Limits the donor to metadata families actually supported by the destination. */
        private void filter_carrier (string format, ExportMetadataMode policy) throws Error {
            if (!(format in new string[] { "jxl", "heif", "avif", "uhdr", "webp-animation" })) {
                return;
            }
            // Collect names before mutating the JSON object.
            var omitted = new GLib.List<string> ();
            foreach (var tag in tags.get_members ()) {
                if (tag.has_prefix ("Iptc.") || (format == "uhdr" && !tag.has_prefix ("Exif."))) {
                    if (policy != ExportMetadataMode.COMPATIBLE) {
                        throw new ImageError.EXPORT ("Destination cannot retain metadata tag %s", tag);
                    }
                    omitted.append (tag);
                }
            }
            foreach (var tag in omitted) {
                tags.remove_member (tag);
            }
        }

        /** Serializes and verifies only the selected tags on a freshly encoded file. */
        private void write_tags (string path, ExportMetadataMode policy) throws Error {
            var target = new GExiv2.Metadata ();
            if (!target.open_path (path)) {
                throw new ImageError.EXPORT ("Cannot open output metadata");
            }
            foreach (var tag in tags.get_members ()) {
                var values = tags.get_array_member (tag);
                if (tag.has_prefix ("Exif.")) {
                    if (!target.try_set_tag_string (tag, values.get_string_element (0))) {
                        throw new ImageError.EXPORT ("Cannot retain metadata tag %s", tag);
                    }
                } else {
                    var items = new string[values.get_length ()];
                    for (uint index = 0; index < values.get_length (); index++) {
                        items[index] = values.get_string_element (index);
                    }
                    if (!target.try_set_tag_multiple (tag, items)) {
                        throw new ImageError.EXPORT ("Cannot retain metadata tag %s", tag);
                    }
                }
            }
            if (!target.save_file (path)) {
                throw new ImageError.EXPORT ("Cannot write retained metadata");
            }
            verify (path, policy);
        }

        /** Creates a verified metadata-only donor for a native container writer. */
        internal string? prepare_donor (string output, EncoderSettings settings) throws Error {
            filter_carrier (settings.format, settings.metadata_mode ());
            if (empty ()) {
                return null;
            }
            var path = output + (settings.format == "png" ? ".tags.png" : ".tags.jpg");
            Vips.Image blank;
            ImageProcessor.check (Vips.black (out blank, 1, 1, null));
            ImageProcessor.check (blank.write_to_file (path, null));
            write_tags (path, settings.metadata_mode ());
            var metadata = new GExiv2.Metadata ();
            if (!metadata.open_path (path)) {
                throw new ImageError.EXPORT ("Cannot verify metadata donor geometry");
            }
            foreach (var tag in metadata.get_exif_tags ()) {
                if (tag.has_prefix ("Exif.Thumbnail.") || tag in new string[] {
                    "Exif.Image.ImageWidth", "Exif.Image.ImageLength", "Exif.Photo.PixelXDimension",
                    "Exif.Photo.PixelYDimension", "Exif.Image.Orientation" }) {
                    // Exiv2 can synthesize dimensions for the one-pixel carrier even
                    // when no source geometry was selected. Native carrier writers
                    // remove these entries before transferring the EXIF payload.
                    if (!tag.has_prefix ("Exif.Thumbnail.") &&
                        metadata.try_get_tag_string (tag) == "1") {
                        continue;
                    }
                    throw new ImageError.EXPORT ("Metadata donor contains stale geometry %s", tag);
                }
            }
            return path;
        }

        /** Attaches selected metadata after encoding without replacing color or geometry. */
        internal void write (string path, EncoderSettings settings, string? donor = null,
                             bool animation = false) throws Error {
            if (animation && settings.format == "webp") {
                filter_carrier ("webp-animation", settings.metadata_mode ());
            }
            if (settings.metadata_mode () == ExportMetadataMode.REMOVE_ALL) {
                return;
            }
            if (empty ()) {
                if (animation && settings.format == "webp") {
                    verify_webp_animation (path, settings.metadata_mode ());
                } else if (settings.metadata_mode () != ExportMetadataMode.COMPATIBLE && settings.format in new string[] {
                    "jpeg", "tiff", "webp", "png" }) {
                    verify (path, settings.metadata_mode ());
                }
                return;
            }
            try {
                if (settings.format in new string[] { "heif", "avif", "uhdr" }) {
                    if (donor == null) {
                        throw new ImageError.EXPORT ("Missing native metadata donor");
                    }
                    // The direct HDR encoder already checked exact item payloads. The
                    // SDR saver may normalize EXIF, so verify its semantic tag values.
                    if (!settings.hdr) {
                        var surrogate = path + ".verified-tags.png";
                        try {
                            ImageNative.heif_metadata_surrogate (path, 0, surrogate);
                            verify (surrogate, settings.metadata_mode ());
                        } finally {
                            FileUtils.unlink (surrogate);
                        }
                    }
                    return;
                }
                if (settings.format in new string[] { "png", "jxl" } ||
                    (animation && settings.format == "webp")) {
                    var prepared = donor ?? prepare_donor (path, settings);
                    if (prepared != null) {
                        ImageNative.attach_descriptive_metadata (prepared, path,
                            animation && settings.format == "webp" ? "webp-animation" : settings.format);
                        // PNG readers expose the same tag families as the donor. JPEG XL
                        // framing preserves exact donor bytes even without an Exiv2 reader.
                        if (animation && settings.format == "webp") {
                            verify_webp_animation (path, settings.metadata_mode ());
                        } else if (settings.format == "png") {
                            verify (path, settings.metadata_mode ());
                        }
                    }
                    return;
                }
                var before = ImageNative.metadata_color_identity (path);
                write_tags (path, settings.metadata_mode ());
                if (before != ImageNative.metadata_color_identity (path)) {
                    throw new ImageError.EXPORT ("Metadata edit changed output color or geometry");
                }
            } catch (Error error) {
                throw new ImageError.EXPORT ("Fallback metadata: %s", error.message);
            }
        }

        /** Verifies the actual WebP container's global tags through a private PNG surrogate. */
        private void verify_webp_animation (string path, ExportMetadataMode policy) throws Error {
            var surrogate = path + ".verified-tags.png";
            try {
                ImageNative.webp_animation_metadata_surrogate (path, surrogate);
                verify (surrogate, policy);
            } finally {
                FileUtils.unlink (surrogate);
            }
        }

        /** Rejects unexpected nonstructural tags after a privacy-filtered metadata write. */
        private void verify_privacy (string[] names, ExportMetadataMode policy) throws Error {
            if (!(policy in new ExportMetadataMode[] { ExportMetadataMode.REMOVE_GPS, ExportMetadataMode.REMOVE_IDENTIFYING, ExportMetadataMode.COMPATIBLE })) {
                return;
            }
            foreach (var tag in names) {
                if (!structural (tag) && !tags.has_member (tag)) {
                    throw new ImageError.EXPORT ("Output retained unexpected metadata %s", tag);
                }
            }
        }

        /** Checks every retained tag against the reopened output, including multi-valued tags. */
        private void verify (string path, ExportMetadataMode policy) throws Error {
            var result = new GExiv2.Metadata ();
            if (!result.open_path (path)) {
                throw new ImageError.EXPORT ("Cannot reopen output metadata");
            }
            verify_privacy (result.get_exif_tags (), policy);
            verify_privacy (result.get_xmp_tags (), policy);
            verify_privacy (result.get_iptc_tags (), policy);
            foreach (var tag in tags.get_members ()) {
                var expected = tags.get_array_member (tag);
                string[] actual;
                if (tag.has_prefix ("Exif.")) {
                    var value = result.try_get_tag_string (tag);
                    if (value == null) {
                        throw new ImageError.EXPORT ("Output lost metadata tag %s", tag);
                    }
                    actual = { value };
                } else {
                    actual = result.try_get_tag_multiple (tag);
                }
                if (actual == null || actual.length != expected.get_length ()) {
                    throw new ImageError.EXPORT ("Output changed metadata tag %s", tag);
                }
                for (uint index = 0; index < expected.get_length (); index++) {
                    if (actual[index] != expected.get_string_element (index)) {
                        throw new ImageError.EXPORT ("Output changed metadata tag %s", tag);
                    }
                }
            }
        }
    }
}
