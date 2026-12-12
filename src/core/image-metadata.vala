namespace ImageKit {
    /** Retains structured image metadata in serialized JSON form. */
    public sealed class ImageMetadata : Object {
        /** Metadata encoded as JSON; an empty object represents no known entries. */
        public string json { get; private set; }
        /** Wraps serialized metadata for read-only use by consumers. */
        internal ImageMetadata (string json) {
            this.json = json;
        }
    }

    /** Private immutable metadata from an imported editable source, not a metadata editor. */
    internal sealed class EditableMetadata : Object {
        /** Bounded metadata envelope emitted by the isolated source reader. */
        internal Bytes payload { get; private set; }
        /** Whether compatible descriptive tags were captured, independent of ICC data. */
        internal bool has_tags { get; private set; }
        /** Whether a verified static HDR source payload or measurement was captured. */
        internal bool has_hdr_metadata { get; private set; }
        /** Compatible source-aware output policy, independent of packed pixel storage. */
        internal EncoderColorProfile profile { get; private set; }

        /** Retains validated worker output without retaining the original source file. */
        internal EditableMetadata (Bytes payload, EncoderColorProfile profile, bool hdr) throws Error {
            unowned uint8[] data = payload.get_data ();
            uint8[] text = new uint8[data.length + 1];
            Memory.copy (text, data, data.length);
            if (!((string) text).validate (data.length)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid editable metadata text");
            }
            var parser = new Json.Parser ();
            parser.load_from_data ((string) text, data.length);
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RESPONSE ("Invalid editable metadata envelope");
            }
            var envelope = root.get_object ();
            var tags = envelope.get_member ("tags");
            var icc = envelope.get_member ("icc");
            if (tags == null || tags.get_node_type () != Json.NodeType.OBJECT ||
                icc == null || icc.get_node_type () != Json.NodeType.VALUE ||
                icc.get_value_type () != typeof (string)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid editable metadata fields");
            }
            var mastering = envelope.get_member ("hdr-mastering");
            var light = envelope.get_member ("hdr-light");
            if (mastering == null || mastering.get_node_type () != Json.NodeType.VALUE ||
                mastering.get_value_type () != typeof (string) || light == null ||
                light.get_node_type () != Json.NodeType.VALUE || light.get_value_type () != typeof (bool) ||
                !(mastering.get_string ().length in new int[] { 0, 32 })) {
                throw new ImageError.INVALID_RESPONSE ("Invalid editable HDR context");
            }
            has_hdr_metadata = mastering.get_string () != "" || light.get_boolean ();
            if (has_hdr_metadata && !hdr) {
                throw new ImageError.INVALID_RESPONSE ("SDR editable snapshot contains HDR metadata");
            }
            this.payload = payload;
            has_tags = tags.get_object ().get_size () != 0;
            this.profile = !hdr && icc.get_string () != "" ? EncoderColorProfile.SOURCE :
                profile == EncoderColorProfile.SOURCE ? EncoderColorProfile.SRGB : profile;
        }
    }
}
