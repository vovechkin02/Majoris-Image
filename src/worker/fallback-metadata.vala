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
        internal static FallbackMetadata read (string path, string policy) throws Error {
            var result = new FallbackMetadata ();
            if (policy == "remove-all") {
                return result;
            }
            try {
                var source = new GExiv2.Metadata ();
                if (!source.open_path (path)) {
                    throw new ImageError.EXPORT ("Cannot read original metadata");
                }
                result.collect (source, source.get_exif_tags (), policy);
                result.collect (source, source.get_xmp_tags (), policy);
                result.collect (source, source.get_iptc_tags (), policy);
                return result;
            } catch (Error error) {
                throw new ImageError.EXPORT ("Fallback metadata: %s", error.message);
            }
        }

        /** Identifies capture settings that do not describe the output pixel layout. */
        private static bool technical (string tag) {
            return tag in new string[] {
                "Exif.Photo.ExposureTime", "Exif.Photo.FNumber", "Exif.Photo.ExposureProgram",
                "Exif.Photo.ISOSpeedRatings", "Exif.Photo.PhotographicSensitivity",
                "Exif.Photo.ExposureBiasValue", "Exif.Photo.FocalLength",
                "Exif.Photo.FocalLengthIn35mmFilm", "Exif.Photo.MeteringMode",
                "Exif.Photo.Flash", "Exif.Photo.WhiteBalance", "Exif.Photo.ExposureMode",
                "Exif.Photo.ApertureValue", "Exif.Photo.ShutterSpeedValue",
                "Exif.Photo.MaxApertureValue", "Exif.Photo.SceneCaptureType"
            };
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
                "Xmp.exif.PixelXDimension", "Xmp.exif.PixelYDimension", "Xmp.exif.ColorSpace"
            };
        }

        /** Lists descriptive tags whose values can be transferred and verified independently. */
        private static bool descriptive (string tag) {
            return tag in new string[] {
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
                "Iptc.Application2.ObjectName", "Iptc.Application2.Headline"
            };
        }

        /** Rejects unknown retention requests instead of silently discarding metadata. */
        private void collect (GExiv2.Metadata source, string[] names, string policy) throws Error {
            foreach (var tag in names) {
                if (++tag_count > MAX_TAGS) {
                    throw new ImageError.EXPORT ("Original metadata has too many tags");
                }
                if (structural (tag)) {
                    continue;
                }
                var gps = tag.has_prefix ("Exif.GPSInfo.") || tag.has_prefix ("Xmp.exif.GPS");
                if (policy == "remove-identifying" && !technical (tag)) {
                    continue;
                }
                if (gps && policy == "remove-gps") {
                    continue;
                }
                if (!technical (tag) && !descriptive (tag) && !gps) {
                    throw new ImageError.EXPORT ("Cannot safely retain metadata tag %s", tag);
                }
                // EXIF strings preserve rational and ASCII fields as represented by Exiv2;
                // IPTC/XMP may contain multiple values and must not be flattened.
                string[] values;
                if (tag.has_prefix ("Exif.")) {
                    var value = source.try_get_tag_string (tag);
                    if (value == null) {
                        throw new ImageError.EXPORT ("Cannot read metadata tag %s", tag);
                    }
                    values = { value };
                } else {
                    values = source.try_get_tag_multiple (tag);
                }
                if (values == null || values.length == 0) {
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

        /** Attaches supported tags to the finished SDR file and verifies them by reopening it. */
        internal void write (string path, ExportOptions settings) throws Error {
            if (settings.metadata == "remove-all" ||
                (settings.metadata == "preserve" && tags.get_size () == 0)) {
                return;
            }
            var capability = EncoderFormat.lookup (settings.format);
            // These are the initial verified metadata-editing candidates. Never post-edit
            // gain maps, direct HDR signaling, or unsupported container structures.
            if (settings.hdr || !(capability.kind in new EncoderKind[] {
                EncoderKind.JPEG, EncoderKind.PNG, EncoderKind.TIFF, EncoderKind.WEBP
            })) {
                throw new ImageError.EXPORT ("Cannot retain source metadata in this output mode");
            }
            try {
                var before = ImageNative.metadata_color_identity (path);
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
                verify (path, settings.metadata);
                if (before != ImageNative.metadata_color_identity (path)) {
                    throw new ImageError.EXPORT ("Metadata edit changed output color or geometry");
                }
            } catch (Error error) {
                throw new ImageError.EXPORT ("Fallback metadata: %s", error.message);
            }
        }

        /** Rejects unexpected nonstructural tags after a privacy-filtered metadata write. */
        private void verify_privacy (string[] names, string policy) throws Error {
            if (policy != "remove-gps" && policy != "remove-identifying") {
                return;
            }
            foreach (var tag in names) {
                if (!structural (tag) && !tags.has_member (tag)) {
                    throw new ImageError.EXPORT ("Output retained unexpected metadata %s", tag);
                }
            }
        }

        /** Checks every retained tag against the reopened output, including multi-valued tags. */
        private void verify (string path, string policy) throws Error {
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
