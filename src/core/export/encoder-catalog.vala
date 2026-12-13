namespace ImageKit {
    /** Validated installation facts for one format; encoding policy belongs to EncoderFormat. */
    internal sealed class EncoderAvailability : Object {
        /** Authoritative format descriptor in stable catalog order. */
        internal EncoderFormat format { get; private set; }
        /** Installed SDR still encoder. */
        internal bool sdr { get; private set; }
        /** Installed ordinary HDR still encoder. */
        internal bool hdr { get; private set; }
        /** Installed direct PQ/HLG still encoder. */
        internal bool direct_hdr { get; private set; }
        /** Installed timed sequence encoder. */
        internal bool animation { get; private set; }
        /** Installed independent collection encoder. */
        internal bool multipage { get; private set; }
        /** Installed TIFF PackBits compression. */
        internal bool packbits { get; private set; }
        /** Installed TIFF or KTX2 Zstandard compression. */
        internal bool zstd { get; private set; }
        /** Installed BMP RLE8 compression. */
        internal bool rle { get; private set; }
        /** Installed BMP alpha-bearing layout. */
        internal bool alpha_layout { get; private set; }
        /** Installed BMP RGB555 layout. */
        internal bool rgb555 { get; private set; }
        /** Installed BMP RLE4 compression. */
        internal bool rle4 { get; private set; }
        /** Installed PAM grayscale layouts. */
        internal bool gray_layout { get; private set; }
        /** Installed timed HDR metadata writer. */
        internal bool animation_hdr_metadata { get; private set; }

        /** Reads a complete record and rejects claims inconsistent with the format contract. */
        internal EncoderAvailability (EncoderFormat format, Json.Object facts) throws Error {
            this.format = format;
            var id = facts.has_member ("id") ? facts.get_member ("id") : null;
            if (id == null || id.get_node_type () != Json.NodeType.VALUE || id.get_value_type () != typeof (string) ||
                id.get_string () != format.id) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder identity or order");
            }
            sdr = read_flag (facts, "sdr");
            hdr = read_flag (facts, "hdr");
            direct_hdr = read_flag (facts, "direct-hdr");
            animation = read_flag (facts, "animation");
            multipage = read_flag (facts, "multipage");
            packbits = read_flag (facts, "packbits");
            zstd = read_flag (facts, "zstd");
            rle = read_flag (facts, "rle");
            alpha_layout = read_flag (facts, "alpha-layout");
            rgb555 = read_flag (facts, "rgb555");
            rle4 = read_flag (facts, "rle4");
            gray_layout = read_flag (facts, "gray-layout");
            animation_hdr_metadata = read_flag (facts, "animation-hdr-metadata");
            if ((sdr && format.sdr_depths.length == 0) || (hdr && !format.supports_hdr ()) ||
                (direct_hdr && !format.supports_direct_hdr ()) ||
                (animation && (!sdr || !format.supports_animation ())) ||
                (multipage && ((!sdr && !hdr) || !format.supports_multipage ())) ||
                (packbits && (!sdr || format.kind != ImageFormat.TIFF)) ||
                (zstd && !((format.kind == ImageFormat.TIFF && (sdr || hdr)) ||
                    (format.kind == ImageFormat.KTX2 && sdr))) ||
                ((rle || alpha_layout || rgb555 || rle4) && (!sdr || format.kind != ImageFormat.BMP)) ||
                (gray_layout && (!sdr || format.kind != ImageFormat.PAM)) ||
                (animation_hdr_metadata && (!animation || !(format.kind in new ImageFormat[] {
                    ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF })))) {
                throw new ImageError.INVALID_RESPONSE ("Inconsistent installed encoder facts: %s", format.id);
            }
        }

        /** Returns whether a complete timed or independent-image conversion mode is installed. */
        internal bool supports_container (bool pages, bool output_hdr, bool direct = false) {
            if (!pages) {
                return animation && (!output_hdr || direct_hdr);
            }
            return multipage && (output_hdr ?
                (format.kind == ImageFormat.TIFF && !direct ? hdr : direct_hdr) : sdr);
        }

        /** Checks only installation-dependent compression or layout choices. */
        internal bool supports_compression (string token) {
            switch (format.kind) {
                case ImageFormat.TIFF:
                    return token == "packbits" ? packbits : token == "zstd" ? zstd : true;
                case ImageFormat.KTX2:
                    return token != "zstd" || zstd;
                case ImageFormat.BMP:
                    switch (token) {
                        case "rgb555":
                            return rgb555;
                        case "bgra":
                            return alpha_layout;
                        case "rle4":
                            return rle4;
                        case "rle8":
                            return rle;
                        default:
                            return true;
                    }
                case ImageFormat.PAM:
                    return !(token in new string[] { "grayscale", "grayscale-alpha" }) || gray_layout;
                default:
                    return true;
            }
        }

        /** Reads a required Boolean without accepting numeric, string or missing values. */
        private static bool read_flag (Json.Object object, string key) throws Error {
            var node = object.has_member (key) ? object.get_member (key) : null;
            if (node == null || node.get_node_type () != Json.NodeType.VALUE ||
                node.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder capability: %s", key);
            }
            return node.get_boolean ();
        }
    }

    /** Single validated snapshot of the private worker's installed encoder facts. */
    internal sealed class EncoderCatalog : Object {
        /** Records indexed by the stable ImageFormat identity. */
        private EncoderAvailability[] records;

        /** Parses the current envelope without rebuilding or reserializing format policy. */
        internal EncoderCatalog (string response) throws Error {
            var parser = new Json.Parser ();
            try {
                parser.load_from_data (response);
            } catch (Error error) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog JSON");
            }
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog root");
            }
            var object = root.get_object ();
            var version = object.has_member ("version") ? object.get_member ("version") : null;
            var encoders = object.has_member ("encoders") ? object.get_member ("encoders") : null;
            if (version == null || version.get_node_type () != Json.NodeType.VALUE ||
                version.get_value_type () != typeof (int64) ||
                version.get_int () != EncoderFormat.AVAILABILITY_VERSION || encoders == null ||
                encoders.get_node_type () != Json.NodeType.ARRAY) {
                throw new ImageError.INVALID_RESPONSE ("Unsupported encoder catalog schema");
            }
            var entries = encoders.get_array ();
            var formats = EncoderFormat.all ();
            if (entries.get_length () != formats.length) {
                throw new ImageError.INVALID_RESPONSE ("Incomplete encoder catalog");
            }
            records = new EncoderAvailability[formats.length];
            for (var index = 0; index < formats.length; index++) {
                var entry = entries.get_element (index);
                if (entry.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog entry");
                }
                records[index] = new EncoderAvailability (formats[index], entry.get_object ());
            }
        }

#if CORE_WORKER_CLIENT
        /** Returns a copy of the ordered record array without repeating descriptor discovery. */
        internal EncoderAvailability[] entries () {
            return records;
        }
#endif

        /** Returns the installed facts for an already validated format descriptor. */
        internal EncoderAvailability lookup (EncoderFormat format) {
            return records[(int) format.kind];
        }
    }
}
