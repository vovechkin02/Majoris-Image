namespace ImageKit {
    /** Decoder preferences and private execution hints, copied before asynchronous use. */
    public sealed class DecodeOptions : Object {
        private const ImageCapabilities SUPPORTED_CAPABILITIES = ImageCapabilities.STILL |
            ImageCapabilities.ANIMATION | ImageCapabilities.MULTI_IMAGE | ImageCapabilities.HIGH_DEPTH |
            ImageCapabilities.HDR | ImageCapabilities.REGION | ImageCapabilities.THUMBNAIL |
            ImageCapabilities.EMBEDDED_PREVIEW | ImageCapabilities.METADATA | ImageCapabilities.ENCODE |
            ImageCapabilities.VECTOR | ImageCapabilities.GAIN_MAP | ImageCapabilities.COLOR_MANAGED;

        /** Zero-based page index requested or represented by this image. */
        public int page { get; set; }
        /** Decoder capability flags required for this request. */
        public ImageCapabilities required_capabilities {
            get; set; default = ImageCapabilities.STILL;
        }
        /** Whether region decoding is acceptable when supported by the backend. */
        public bool allow_regions { get; set; default = true; }
        /** Maximum preview edge in pixels passed to the decoder. */
        public int preview_size { get; set; default = 1600; }
        /** Whether decoding should target an SDR presentation. */
        public bool sdr_presentation { get; set; }

        /** Requested frame count for sequence decoding; internal worker hint. */
        internal int sequence_frames { get; set; }
        /** Internal hint describing HDR state of the source; -1 means unknown. */
        internal int source_hdr { get; set; default = -1; }

        /** Returns a separately mutable options snapshot with identical effective values. */
        public DecodeOptions copy () {
            var result = new DecodeOptions ();
            result.page = page;
            result.required_capabilities = required_capabilities;
            result.allow_regions = allow_regions;
            result.preview_size = preview_size;
            result.sdr_presentation = sdr_presentation;
            result.sequence_frames = sequence_frames;
            result.source_hdr = source_hdr;
            return result;
        }

        /** Checks decoder bounds and the closed capability mask before execution. */
        internal void validate () throws Error {
            if (page < 0 || page > 100000 || preview_size < 0 || preview_size > 4096 ||
                ((uint) required_capabilities & ~(uint) SUPPORTED_CAPABILITIES) != 0 ||
                sequence_frames < 0 || sequence_frames > 10000 || source_hdr < -1 || source_hdr > 1) {
                throw new ImageError.DECODE ("Invalid decoder options");
            }
        }

#if !WORKER_PROCESS
        /** Writes a complete decoder snapshot with explicit integer and Boolean fields. */
        internal Json.Object serialize_fields () {
            var fields = new Json.Object ();
            fields.set_int_member ("page", page);
            fields.set_int_member ("required-capabilities", (uint) required_capabilities);
            fields.set_boolean_member ("allow-regions", allow_regions);
            fields.set_int_member ("preview-size", preview_size);
            fields.set_boolean_member ("sdr-presentation", sdr_presentation);
            fields.set_int_member ("sequence-frames", sequence_frames);
            fields.set_int_member ("source-hdr", source_hdr);
            return fields;
        }
#endif

#if !CORE_WORKER_CLIENT
        /** Reads a required integer within bounds before narrowing its width. */
        private static int read_integer (Json.Object fields, string name, int minimum,
                                         int maximum) throws Error {
            var node = fields.has_member (name) ? fields.get_member (name) : null;
            if (node == null || node.get_node_type () != Json.NodeType.VALUE ||
                node.get_value_type () != typeof (int64) || node.get_int () < minimum ||
                node.get_int () > maximum) {
                throw new ImageError.DECODE ("Invalid decoder integer: %s", name);
            }
            return (int) node.get_int ();
        }

        /** Reads a required Boolean without coercion. */
        private static bool read_boolean (Json.Object fields, string name) throws Error {
            var node = fields.has_member (name) ? fields.get_member (name) : null;
            if (node == null || node.get_node_type () != Json.NodeType.VALUE ||
                node.get_value_type () != typeof (bool)) {
                throw new ImageError.DECODE ("Invalid decoder Boolean: %s", name);
            }
            return node.get_boolean ();
        }

        /** Restores exactly the current decoder contract, rejecting unknown or retired fields. */
        internal static DecodeOptions deserialize_fields (Json.Object fields) throws Error {
            if (fields.get_size () != 7) {
                throw new ImageError.DECODE ("Invalid decoder fields");
            }
            var result = new DecodeOptions ();
            result.page = read_integer (fields, "page", 0, int.MAX);
            result.required_capabilities = (ImageCapabilities) read_integer (fields,
                "required-capabilities", 0, int.MAX);
            result.allow_regions = read_boolean (fields, "allow-regions");
            result.preview_size = read_integer (fields, "preview-size", 0, int.MAX);
            result.sdr_presentation = read_boolean (fields, "sdr-presentation");
            result.sequence_frames = read_integer (fields, "sequence-frames", 0, int.MAX);
            result.source_hdr = read_integer (fields, "source-hdr", -1, 1);
            result.validate ();
            return result;
        }
#endif
    }
}
