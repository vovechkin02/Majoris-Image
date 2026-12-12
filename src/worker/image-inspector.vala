namespace ImageKit {
    // Invoked in the worker: no untrusted native parser runs in the GTK process.
    /** Examines source formats and constructs validated image probe information. */
    public class ImageInspector : Object {
        /** Reads a 32-bit big-endian value from checked format-header bytes. */
        private static uint32 read_be32 (uint8[] bytes, int offset) {
            return (uint32) bytes[offset] << 24 | (uint32) bytes[offset + 1] << 16 |
                   (uint32) bytes[offset + 2] << 8 | bytes[offset + 3];
        }

        /** Recognizes the supported raster signatures without trusting a user-provided suffix. */
        private static string? raster_format (uint8[] bytes, string mime) {
            if (bytes.length >= 4) {
                var magic = read_be32 (bytes, 0);
                if (magic == 0x69636e73) {
                    return "icns";
                }
                if (magic == 0x38425053 && bytes.length >= 6 && bytes[4] == 0) {
                    return bytes[5] == 1 ? "psd" : bytes[5] == 2 ? "psb" : null;
                }
                if (magic == 0x66617262 && bytes.length >= 8 &&
                    read_be32 (bytes, 4) == 0x66656c64) {
                    return "farbfeld";
                }
                if (magic == 0xab4b5458 && bytes.length >= 12) {
                    if (read_be32 (bytes, 4) == 0x203131bb &&
                        read_be32 (bytes, 8) == 0x0d0a1a0a) {
                        return "ktx";
                    }
                    if (read_be32 (bytes, 4) == 0x203230bb &&
                        read_be32 (bytes, 8) == 0x0d0a1a0a) {
                        return "ktx2";
                    }
                }
                if (magic == 0x13aba15c) {
                    return "astc";
                }
                if (bytes[0] == 'P' && bytes[1] == '7' &&
                    (bytes[2] == '\n' || bytes[2] == '\r')) {
                    return "pam";
                }
                if (magic == 0x716f6966) {
                    return "qoi";
                }
                if (magic == 0x44445320) {
                    return "dds";
                }
                if (magic == 0x00000100) {
                    return "ico";
                }
                if (bytes[0] == 'B' && bytes[1] == 'M') {
                    return "bmp";
                }
            }
            if (bytes.length >= 9 && read_be32 (bytes, 0) == 0x2f2a2058 &&
                read_be32 (bytes, 4) == 0x504d202a && bytes[8] == '/') {
                return "xpm";
            }
            switch (mime) {
                case "image/x-tga":
                case "image/x-targa":
                    return "tga";
                case "image/x-pcx":
                case "image/vnd.zbrush.pcx":
                    return "pcx";
                case "image/x-xbitmap":
                    return "xbm";
                case "image/x-xpixmap":
                    return "xpm";
                case "image/vnd.wap.wbmp":
                    return "wbmp";
                default:
                    break;
            }
            if (bytes.length >= 128 && bytes[0] == 10 && bytes[2] == 1 &&
                (bytes[3] in new uint8[] { 1, 2, 4, 8 }) &&
                (bytes[1] in new uint8[] { 0, 2, 3, 4, 5 })) {
                return "pcx";
            }
            return null;
        }

        /** Recognizes a plausible TGA header when no stronger file signature was found. */
        private static bool is_tga (uint8[] bytes) {
            if (bytes.length < 18 || bytes[1] > 1 ||
                !(bytes[2] in new uint8[] { 1, 2, 3, 9, 10, 11 }) ||
                !(bytes[16] in new uint8[] { 8, 15, 16, 24, 32 })) {
                return false;
            }
            var width = (uint) bytes[12] | ((uint) bytes[13] << 8);
            var height = (uint) bytes[14] | ((uint) bytes[15] << 8);
            return width > 0 && height > 0 && (uint64) width * height <= 33554432 &&
                (bytes[17] & 0xc0) == 0 &&
                ((bytes[2] == 1 || bytes[2] == 9) == (bytes[1] == 1));
        }

        /** Maps native raster failures to the decoder's existing error categories. */
        private static Vips.Image read_raster (string path, string format, int page) throws Error {
            try {
                return ImageNative.raster_read (path, format, page);
            } catch (IOError.NOT_SUPPORTED error) {
                throw new ImageError.CODEC_MISSING ("%s", error.message);
            } catch (IOError.NO_SPACE error) {
                throw new ImageError.MEMORY ("%s", error.message);
            } catch (IOError.INVALID_DATA error) {
                throw new ImageError.CORRUPT ("%s", error.message);
            }
        }

        /** Detects whether the input container exposes timed sequence semantics. */
        private static bool is_timed_sequence (uint8[] bytes) {
            if (bytes.length < 16 || read_be32 (bytes, 4) != 0x66747970) {
                return false;
            }
            // ftyp
            uint32 end = uint32.min (read_be32 (bytes, 0), bytes.length);
            for (uint32 offset = 8; offset + 4 <= end; offset += 4) {
                if (offset == 12) {
                    continue;
                }
                // minor version
                uint32 brand = read_be32 (bytes, (int) offset);
                if (brand == 0x61766973 || brand == 0x68657673 || brand == 0x6d736631) {
                    return true;
                }
            }
            return false;
        }

        /** Reads bounded PNG animation controls before choosing a decoder. */
        private static void read_apng_control (string path, ImageProbe probe) throws Error {
            int count, loops, transfer;
            int64 duration;
            var status = ImageNative.probe_apng (path, out count, out loops, out transfer,
                out duration);
            if (status < 0) {
                throw new ImageError.CORRUPT ("Invalid PNG animation control framing");
            }
            if (status == 1) {
                probe.pages = count;
                probe.loop_count = loops;
                probe.animated = count > 1;
                probe.timed_sequence = true;
                probe.mime = "image/apng";
                probe.hdr = transfer == 16 || transfer == 18;
                probe.frame_duration_us = duration;
                probe.frame_duration_ms = (int) (duration / 1000);
            }
        }

        /**
         * Inspects a source without opening or materializing the full image. Errors propagate to
         * the caller.
         */
        public static ImageProbe inspect (string path, int hdr_hint = -1, int page = 0) throws Error {
            Vips.Image? prepared;
            return inspect_and_prepare_pixels (path, hdr_hint, page, out prepared);
        }

        /** Inspects an image and prepares the pixels requested by the worker. */
        internal static ImageProbe inspect_and_prepare_pixels (string path, int hdr_hint, int page,
                                                        out Vips.Image? prepared,
                                                            int sequence_frames = 0,
                                                            bool forward_rows = false) throws Error {
            prepared = null;
            var probe = new ImageProbe ();
            probe.color_managed = true;
            var stream = File.new_for_path (path).read ();
            var bytes = stream.read_bytes (65536);
            stream.close ();
            bool uncertain;
            probe.mime = ContentType.get_mime_type (ContentType.guess (null, bytes.get_data (), out uncertain));
            unowned uint8[] prefix = bytes.get_data ();
            if (prefix.length >= 4 && read_be32 (prefix, 0) == 0xff4fff51) {
                probe.mime = "image/x-jp2-codestream";
            }
            if (probe.mime == "application/pdf" || probe.mime == "application/postscript" ||
                probe.mime.has_prefix ("video/") || probe.mime.has_prefix ("application/vnd.openxmlformats")) {
                throw new ImageError.UNSUPPORTED ("This source is not a supported image");
            }
            probe.metadata = ImageNative.raw_info (path);
            var parser = new Json.Parser ();
            parser.load_from_data (probe.metadata);
            var raw = parser.get_root ().get_object ();
            probe.raw = raw.get_boolean_member ("raw");
            if (probe.raw) {
                if (page != 0) {
                    throw new IOError.INVALID_ARGUMENT ("RAW has one developed image");
                }
                probe.width = (int) raw.get_int_member ("width");
                probe.height = (int) raw.get_int_member ("height");
                int orientation = (int)raw.get_int_member ("orientation");
                if (orientation >= 4 && orientation <= 7) {
                    int width = probe.width;
                    probe.width = probe.height;
                    probe.height = width;
                }
                probe.source_bit_depth = (int) raw.get_int_member ("sensor-white-level-bits");
                probe.embedded_preview = raw.get_int_member ("preview-byte-count") > 0;
                probe.depth = 16;
                probe.loader = "LibRaw";
                return probe;
            }
            unowned uint8[] signature = bytes.get_data ();
            if (probe.mime in new string[] {
                "image/avif", "image/heif", "image/heic", "image/avif-sequence",
                                              "image/heif-sequence", "image/heic-sequence"
            }) {
                probe.timed_sequence = is_timed_sequence (signature);
                if (probe.timed_sequence) {
                    Vips.Image? frame = null;
                    try {
                        frame = ImageNative.sequence (path, page,
                            probe.mime.has_prefix ("image/avif"), sequence_frames);
                    } catch (IOError.NOT_SUPPORTED error) {
                        if (page > 0) {
                            throw new ImageError.CODEC_MISSING ("%s", error.message);
                        }
                    } catch (IOError.NO_SPACE error) {
                        throw new ImageError.MEMORY ("%s", error.message);
                    } catch (IOError.INVALID_DATA error) {
                        throw new ImageError.CORRUPT ("%s", error.message);
                    }
                    if (frame != null) {
                        prepared = frame;
                        probe.animated = true;
                        probe.width = frame.width ();
                        probe.height = frame.height ();
                        int depth, pages, loops, hdr;
                        double start, duration;
                        frame.get_int ("majoris-image-bit-depth", out depth);
                        frame.get_int ("n-pages", out pages);
                        frame.get_int ("loop", out loops);
                        frame.get_int ("majoris-image-hdr", out hdr);
                        frame.get_double ("majoris-image-frame-pts", out start);
                        frame.get_double ("majoris-image-frame-seconds", out duration);
                        if (!start.is_finite () || !duration.is_finite () || start < 0 ||
                            duration <= 0 || start > 86400000 || duration > 86400) {
                            throw new ImageError.CORRUPT ("Invalid sequence timeline");
                        }
                        unowned string loader;
                        frame.get_string ("vips-loader", out loader);
                        probe.loader = loader;
                        probe.depth = probe.source_bit_depth = depth;
                        probe.pages = pages;
                        probe.loop_count = loops;
                        probe.hdr = hdr != 0;
                        probe.has_alpha = frame.has_alpha ();
                        probe.frame_timestamp_us = (int64) Math.round (start * 1000000);
                        probe.frame_duration_us = (int64) Math.round (duration * 1000000);
                        probe.frame_duration_ms = int.max (1, (int) Math.round (duration * 1000));
                        frame.get_int ("majoris-image-delay-numerator", out probe.delay_numerator);
                        frame.get_int ("majoris-image-delay-denominator", out probe.delay_denominator);
                        return probe;
                    }
                    if (page > 0) {
                        throw new ImageError.CODEC_MISSING ("No decoder exposes this HEIF/AVIF sequence");
                    }
                }
            }
            var raw_signature = signature.length > 12 &&
                ((signature[0] == 'I' && signature[1] == 'I' && signature[8] == 'C' &&
                signature[9] == 'R') ||
                (signature[0] == 'F' && signature[1] == 'U' && signature[2] == 'J' && signature[3] == 'I'));
            if (raw_signature || probe.mime in new string[] {
                "image/x-adobe-dng", "image/x-canon-cr2", "image/x-canon-cr3", "image/x-nikon-nef",
                    "image/x-sony-arw", "image/x-fuji-raf", "image/x-panasonic-rw2",
                    "image/x-olympus-orf", "image/x-pentax-pef", "image/x-sony-sr2", "image/x-minolta-mrw"
            }) {
                throw new ImageError.RAW_UNSUPPORTED (_("LibRaw cannot develop this RAW variant. The original is unchanged."));
            }
            probe.gain_map = ImageNative.ultra_probe (path);
            if (probe.gain_map && page > 0) {
                throw new ImageError.CODEC_MISSING (_("This gain-map codec cannot select additional images within this HEIF container."));
            }
            if (signature.length >= 8 && read_be32 (signature, 0) == 0x89504e47 &&
                read_be32 (signature, 4) == 0x0d0a1a0a) {
                var png_gain = ImageNative.png_gain_map_read (path);
                if (png_gain != null) {
                    if (page != 0) {
                        throw new IOError.INVALID_ARGUMENT ("PNG gain map has one image");
                    }
                    prepared = png_gain;
                    probe.mime = "image/png";
                    probe.loader = "png-gain-map-native";
                    probe.width = png_gain.width ();
                    probe.height = png_gain.height ();
                    probe.hdr = probe.gain_map = probe.color_managed = true;
                    int depth;
                    png_gain.get_int ("majoris-image-bit-depth", out depth);
                    probe.depth = probe.source_bit_depth = depth;
                    probe.has_alpha = png_gain.has_alpha ();
                    return probe;
                }
                read_apng_control (path, probe);
                if (probe.timed_sequence) {
                    var frame = ImageNative.read_apng (path, page);
                    if (frame != null) {
                        prepared = frame;
                        probe.width = frame.width ();
                        probe.height = frame.height ();
                        int depth, pages, loops, hdr;
                        double start, duration;
                        frame.get_int ("majoris-image-bit-depth", out depth);
                        frame.get_int ("n-pages", out pages);
                        frame.get_int ("loop", out loops);
                        frame.get_int ("majoris-image-hdr", out hdr);
                        frame.get_double ("majoris-image-frame-pts", out start);
                        frame.get_double ("majoris-image-frame-seconds", out duration);
                        probe.loader = "apng-native";
                        probe.depth = probe.source_bit_depth = depth;
                        probe.pages = pages;
                        probe.loop_count = loops;
                        probe.hdr = hdr != 0;
                        probe.has_alpha = true;
                        probe.frame_timestamp_us = (int64) Math.round (start * 1000000);
                        probe.frame_duration_us = (int64) Math.round (duration * 1000000);
                        probe.frame_duration_ms = (int) Math.round (duration * 1000);
                        frame.get_int ("majoris-image-delay-numerator", out probe.delay_numerator);
                        frame.get_int ("majoris-image-delay-denominator", out probe.delay_denominator);
                        return probe;
                    }
                    if (probe.hdr) {
                        throw new ImageError.CORRUPT (
                            "Unsupported or invalid HDR APNG composition");
                    }
                    if (page > 0 || probe.pages == 1) {
                        throw new ImageError.CODEC_MISSING (
                            "This APNG layout requires Glycin frame decoding");
                    }
                }
            }
            var exr = signature.length >= 4 && signature[0] == 0x76 && signature[1] == 0x2f &&
                signature[2] == 0x31 && signature[3] == 0x01;
            string? raster = raster_format (signature, probe.mime);
            var extended_jpeg = signature.length >= 2 && signature[0] == 0xff &&
                signature[1] == 0xd8 && !probe.gain_map &&
                ImageNative.jpeg_extended_depth (path) > 0;
            if (raster == null && signature.length >= 4 && signature[0] == 0 &&
                signature[1] == 0 && ImageNative.wbmp_signature (path)) {
                raster = "wbmp";
            }
            if (raster == null && (probe.mime == "text/plain" ||
                probe.mime == "text/x-csrc") && ImageNative.xbm_signature (path)) {
                raster = "xbm";
            }
            var jxl = signature.length >= 2 && signature[0] == 0xff && signature[1] == 0x0a ||
                signature.length >= 12 && read_be32 (signature, 0) == 12 &&
                read_be32 (signature, 4) == 0x4a584c20 &&
                read_be32 (signature, 8) == 0x0d0a870a;
            if (jxl) {
                Vips.Image? gain;
                try {
                    gain = ImageNative.jxl_gain_map_read (path);
                } catch (Error error) {
                    throw new ImageError.CORRUPT ("%s", error.message);
                }
                if (gain != null) {
                    if (page != 0) {
                        throw new IOError.INVALID_ARGUMENT ("JPEG XL gain map has one image");
                    }
                    prepared = gain;
                    probe.mime = "image/jxl";
                    probe.loader = "jxl-gain-map-native";
                    probe.width = gain.width ();
                    probe.height = gain.height ();
                    probe.hdr = probe.gain_map = probe.color_managed = true;
                    int depth;
                    gain.get_int ("majoris-image-bit-depth", out depth);
                    probe.depth = probe.source_bit_depth = depth;
                    probe.has_alpha = gain.has_alpha ();
                    return probe;
                }
                int status;
                var frame = sequence_frames > 1 ?
                    ImageNative.read_jxl_sequence_known (path, page, sequence_frames, out status) :
                    ImageNative.read_jxl_sequence (path, page, out status);
                if (status < 0) {
                    throw new ImageError.CORRUPT (
                        "Unsupported or invalid JPEG XL animation");
                }
                if (frame != null) {
                    prepared = frame;
                    probe.mime = "image/jxl";
                    probe.loader = "jxl-sequence-native";
                    probe.color_managed = true;
                    probe.animated = probe.timed_sequence = true;
                    probe.width = frame.width ();
                    probe.height = frame.height ();
                    int depth, pages, loops, hdr;
                    double start, duration;
                    frame.get_int ("majoris-image-bit-depth", out depth);
                    frame.get_int ("n-pages", out pages);
                    frame.get_int ("loop", out loops);
                    frame.get_int ("majoris-image-hdr", out hdr);
                    frame.get_double ("majoris-image-frame-pts", out start);
                    frame.get_double ("majoris-image-frame-seconds", out duration);
                    probe.depth = probe.source_bit_depth = depth;
                    probe.pages = pages;
                    probe.loop_count = loops;
                    probe.hdr = hdr != 0;
                    probe.has_alpha = frame.has_alpha ();
                    probe.frame_timestamp_us = (int64) Math.round (start * 1000000);
                    probe.frame_duration_us = (int64) Math.round (duration * 1000000);
                    probe.frame_duration_ms = int.max (1, (int) Math.round (duration * 1000));
                    frame.get_int ("majoris-image-delay-numerator", out probe.delay_numerator);
                    frame.get_int ("majoris-image-delay-denominator", out probe.delay_denominator);
                    return probe;
                }
                if (page != 0) {
                    throw new IOError.INVALID_ARGUMENT ("JPEG XL still has one image");
                }
            }
            Vips.Image? direct_jxl = jxl && page == 0 ? ImageNative.direct_jxl_read (path) : null;
            Vips.Image? collection = null;
            if (!probe.gain_map && !probe.timed_sequence && probe.mime in new string[] {
                "image/heif", "image/heic", "image/avif" }) {
                collection = ImageNative.heif_collection_read (path, page);
            }
            Vips.Image? material_tiff = null;
            var tiff = signature.length >= 4 && (read_be32 (signature, 0) == 0x49492a00 ||
                read_be32 (signature, 0) == 0x4d4d002a ||
                read_be32 (signature, 0) == 0x49492b00 ||
                read_be32 (signature, 0) == 0x4d4d002b);
            if (tiff && !probe.raw) {
                material_tiff = ImageNative.material_tiff_read (path, page);
                if (material_tiff != null) {
                    probe.mime = "image/tiff";
                    prepared = material_tiff;
                }
            }
            Vips.Image? image = collection ?? direct_jxl ?? material_tiff;
            if (image == null) {
                if (raster != null) {
                    image = read_raster (path, raster, page);
                } else if (extended_jpeg) {
                    if (page != 0) {
                        throw new ImageError.CORRUPT ("JPEG has one image");
                    }
                    image = ImageNative.jpeg_precision_read (path);
                    prepared = image;
                    probe.mime = "image/jpeg";
                } else if (exr) {
                    image = ImageNative.exr_image (path, page);
                } else if (page > 0) {
                    image = Vips.Image.from_file (path, "page", page, "n", 1, null);
                } else {
                    image = Vips.Image.from_file (path, null);
                }
            }
            if (collection != null) {
                prepared = collection;
            }
            if (direct_jxl != null) {
                prepared = direct_jxl;
                probe.mime = "image/jxl";
            } else if (jxl) {
                // Source signature identifies this carrier independently of libvips MIME guesses.
                probe.mime = "image/jxl";
            }
            if (raster == null && (image == null || probe.mime == "application/octet-stream") &&
                is_tga (signature)) {
                raster = "tga";
                image = read_raster (path, raster, page);
            }
            if (raster != null) {
                probe.mime = EncoderFormat.lookup (raster).mime;
                prepared = image;
                // Unprofiled legacy files use assumed sRGB; QOI has an explicit transfer flag.
                probe.color_managed = image.type_of ("icc-profile-data") != Type.INVALID ||
                    (raster == "qoi" && signature.length >= 14 && signature[13] == 0) ||
                    raster == "ktx" || raster == "ktx2";
            }
            if (image == null) {
                var detail = Vips.error_buffer ();
                if (detail.contains ("not a known file format")) {
                    if (probe.mime.has_prefix ("image/")) {
                        throw new ImageError.CODEC_MISSING ("%s", detail);
                    }
                    throw new ImageError.UNSUPPORTED ("%s", detail);
                }
                throw new ImageError.CORRUPT ("%s", detail);
            }
            if (signature.length >= 8 && read_be32 (signature, 0) == 0x89504e47 &&
                read_be32 (signature, 4) == 0x0d0a1a0a) {
                // Preserve the streaming loader when attaching PNG color metadata.
                if (forward_rows && page == 0 && !probe.timed_sequence &&
                    (int64) image.width () * image.height () > 16777216) {
                    int orientation = 1;
                    if (image.type_of ("orientation") == Type.INVALID ||
                        (image.get_int ("orientation", out orientation) == 0 && orientation == 1)) {
                        image = Vips.Image.from_file (path, "fail_on", 2,
                            "access", Vips.Access.SEQUENTIAL, null);
                        if (image == null) {
                            throw new ImageError.CORRUPT ("%s", Vips.error_buffer ());
                        }
                        prepared = image;
                    }
                }
                ImageNative.annotate_png_hdr (image, path);
                if (image.type_of ("majoris-image-hdr") != Type.INVALID) {
                    prepared = image;
                }
            }
            if (image.type_of ("vips-loader") != Type.INVALID) {
                unowned string native_loader;
                if (image.get_string ("vips-loader", out native_loader) == 0 &&
                    native_loader.contains ("tiffload")) {
                    ImageNative.annotate_tiff_hdr (image);
                    if (image.type_of ("majoris-image-hdr") != Type.INVALID) {
                        prepared = image;
                    }
                }
                if (image.get_string ("vips-loader", out native_loader) == 0 &&
                    native_loader.contains ("radload")) {
                    image = ImageNative.radiance_unpack (image);
                    prepared = image;
                    probe.mime = "image/vnd.radiance";
                }
            }
            if (signature.length >= 2 && signature[0] == 'P' &&
                (signature[1] == 'F' || signature[1] == 'f')) {
                probe.mime = "image/x-portable-floatmap";
                image = ImageNative.floatmap_normalize (image);
                prepared = image;
            }
            if (signature.length >= 2 && signature[0] == 'P') {
                if (signature[1] == '1' || signature[1] == '4') {
                    probe.mime = "image/x-portable-bitmap";
                    image.set_int ("majoris-image-bit-depth", 1);
                } else if (signature[1] == '2' || signature[1] == '5') {
                    probe.mime = "image/x-portable-graymap";
                } else if (signature[1] == '3' || signature[1] == '6') {
                    probe.mime = "image/x-portable-pixmap";
                }
            }
            if (collection == null && probe.mime in new string[] {
                "image/heif", "image/heic", "image/avif"
            }) {
                // The native item probe already attempted the primary direct HDR path.
                ImageNative.annotate_heif (image, path);
            }
            probe.width = image.width ();
            probe.height = image.height ();
            if (probe.width < 1 || probe.height < 1 || probe.width > 1000000 || probe.height > 1000000) {
                throw new ImageError.MEMORY ("Image dimensions exceed decoder limits");
            }
            int format = image.format ();
            probe.depth = format == 2 || format == 3 ? 16 : format >= 4 ? 32 : 8;
            int source_depth = 0;
            if (image.type_of ("majoris-image-bit-depth") != Type.INVALID &&
                image.get_int ("majoris-image-bit-depth", out source_depth) == 0) {
                probe.depth = source_depth;
            }
            if (probe.mime == "image/jp2" || probe.mime == "image/x-jp2-codestream" ||
                probe.mime == "image/jpx") {
                var precision = ImageNative.jp2_sample_depth (path);
                if (precision > 0 && precision <= 32) {
                    probe.depth = (int) precision;
                }
            }
            unowned string loader = "";
            if (image.type_of ("vips-loader") != Type.INVALID &&
                image.get_string ("vips-loader", out loader) == 0) {
                probe.loader = loader;
            }
            // libvips reports JPEG 2000 resolution levels as pages of one image.
            int pages = 1;
            if (!probe.animated && !probe.loader.has_prefix ("jp2kload") &&
                image.type_of ("n-pages") != Type.INVALID && image.get_int ("n-pages", out pages) == 0) {
                probe.pages = int.max (1, pages);
            }
            if (probe.loader.contains ("magick")) {
                probe.color_managed = false;
            }
            if (!probe.animated) {
                probe.animated = probe.pages > 1 && image.type_of ("delay") != Type.INVALID &&
                    (probe.loader.contains ("gif") || probe.loader.contains ("webp") ||
                    probe.loader.contains ("png"));
            }
            if (probe.animated) {
                probe.timed_sequence = true;
            }
            if (probe.timed_sequence && !probe.animated) {
                probe.pages = 1;
            }
            if (probe.animated && probe.mime != "image/apng") {
                int loops = 0;
                if (image.type_of ("loop") != Type.INVALID) {
                    image.get_int ("loop", out loops);
                }
                probe.loop_count = int.max (0, loops);
                probe.frame_duration_ms = ImageNative.frame_duration (image, page);
            }
            probe.vector = probe.loader.contains ("svg");
            if (exr) {
                probe.mime = "image/x-exr";
            }
            if (probe.vector) {
                probe.mime = signature.length >= 2 && signature[0] == 0x1f &&
                    signature[1] == 0x8b ? "image/svg+xml-compressed" : "image/svg+xml";
            }
            probe.region = !probe.gain_map && material_tiff == null &&
                (probe.vector || probe.loader.contains ("tiff") || probe.loader.contains ("openslide") ||
                 raster == "farbfeld" || exr);
            unowned string labels = "";
            if (image.type_of ("majoris-image-image-names") != Type.INVALID &&
                image.get_string ("majoris-image-image-names", out labels) == 0) {
                probe.image_names = labels;
            }
            int marked_hdr = 0;
            if (image.type_of ("majoris-image-hdr") != Type.INVALID) {
                image.get_int ("majoris-image-hdr", out marked_hdr);
            }
            probe.hdr = exr ||
                (image.type_of ("majoris-image-hdr") != Type.INVALID ? marked_hdr == 1
                : image.type_of ("majoris-image-transfer") != Type.INVALID ||
                image.type_of ("majoris-image-source-transfer") != Type.INVALID);
            if (image.type_of ("majoris-image-hdr") == Type.INVALID && !probe.hdr &&
                (format == 6 || format == 7)) {
                if (hdr_hint >= 0) {
                    probe.hdr = hdr_hint == 1;
                } else {
                    double maximum;
                    ImageProcessor.check (Vips.maximum (ImageNative.to_linear (image), out maximum, null));
                    probe.hdr = maximum > 1.0001;
                }
            }
            if (probe.gain_map) {
                probe.hdr = true;
                probe.depth = 16;
                probe.loader = "libultrahdr";
            }
            probe.source_bit_depth = probe.depth;
            probe.has_alpha = image.has_alpha ();
            return probe;
        }

        /** Opens decoded pixels from the selected native codec path. */
        internal static Vips.Image open_pixels (string source, ImageProbe probe, DecodeSettings options) throws Error {
            if (probe.raw) {
                if (options.raw_preview_only) {
                    ImageNative.raw_preview (source, "/job/embedded-preview.jpg");
                    source = "/job/embedded-preview.jpg";
                } else {
                    ImageNative.develop_raw (source, "/job/developed.tif");
                    source = "/job/developed.tif";
                }
            }
            if (probe.gain_map && probe.loader == "png-gain-map-native") {
                var gain = ImageNative.png_gain_map_read (source);
                if (gain == null) {
                    throw new ImageError.CORRUPT ("PNG gain map disappeared");
                }
                return gain;
            }
            if (probe.gain_map && probe.loader == "jxl-gain-map-native") {
                var gain = ImageNative.jxl_gain_map_read (source);
                if (gain == null) {
                    throw new ImageError.CORRUPT ("JPEG XL gain map disappeared");
                }
                return gain;
            }
            if (probe.gain_map) {
                return ImageNative.ultra_decode (source, false);
            }
            if (probe.loader == "tiff-material-native") {
                var material = ImageNative.material_tiff_read (source, options.page);
                if (material == null) {
                    throw new ImageError.CORRUPT ("Original material TIFF raster disappeared");
                }
                return material;
            }
            if (probe.loader == "jpeg-precision-native") {
                return ImageNative.jpeg_precision_read (source);
            }
            if (WorkerLoaderPolicy.uses_native_exr (probe.loader)) {
                return ImageNative.exr_image (source, options.page);
            }
            var image = options.page == 0 ? Vips.Image.from_file (source, "fail_on", 2, null) :
                Vips.Image.from_file (source, "page", options.page, "n", 1, "fail_on", 2, null);
            if (image == null) {
                throw new ImageError.CORRUPT ("%s", Vips.error_buffer ());
            }
            if (WorkerLoaderPolicy.needs_heif_annotation (probe.loader)) {
                ImageNative.annotate_heif (image, source);
            }
            if (probe.loader.contains ("tiffload")) {
                ImageNative.annotate_tiff_hdr (image);
            }
            if (probe.raw && !options.raw_preview_only) {
                image.set_int ("majoris-image-transfer", 8);
                image.set_int ("majoris-image-primaries", 1);
            }
            return image;
        }
    }
}
