namespace ImageKit {
    /** Installed decoder potential for one external MIME type, not a guarantee about a file. */
    public sealed class InputFormatInfo : Object {
        /** MIME identity; several aliases can identify the same container. */
        public string mime_type { get; construct; }
        /** Union of advertised reader capabilities, not necessarily available in one backend. */
        public ImageCapabilities capabilities { get; construct; }

        /** Creates a read-only aggregate from installed decoder records. */
        internal InputFormatInfo (string mime_type, ImageCapabilities capabilities) {
            Object (mime_type: mime_type, capabilities: capabilities);
        }
    }

    /** Validates decoder discovery records and aggregates MIME capabilities without guessing aliases. */
    internal sealed class DecoderCatalog : Object {
        /** Reads advertised MIME capabilities; generic backend diagnostics are not format claims. */
        internal static InputFormatInfo[] read (string response) throws Error {
            var parser = new Json.Parser ();
            try {
                parser.load_from_data (response);
            } catch (Error error) {
                throw new ImageError.INVALID_RESPONSE ("Invalid decoder catalog JSON");
            }
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.ARRAY) {
                throw new ImageError.INVALID_RESPONSE ("Invalid decoder catalog root");
            }
            var result = new Gee.ArrayList<InputFormatInfo> ();
            var entries = root.get_array ();
            for (uint index = 0; index < entries.get_length (); index++) {
                var node = entries.get_element (index);
                if (node.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid decoder catalog entry");
                }
                var entry = node.get_object ();
                var encoder = entry.get_member ("encoder");
                if (encoder == null || encoder.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid codec role");
                }
                if (encoder.get_boolean ()) {
                    continue;
                }
                var mimes = entry.get_member ("mime-types");
                var flags = entry.get_member ("capability-flags");
                var thumbnail = entry.get_member ("thumbnail");
                if (mimes == null && flags == null && thumbnail == null) {
                    continue;
                }
                if (mimes == null || mimes.get_node_type () != Json.NodeType.ARRAY ||
                    flags == null || flags.get_value_type () != typeof (int64) ||
                    flags.get_int () < 0 || flags.get_int () > int.MAX ||
                    thumbnail == null || thumbnail.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid decoder format capabilities");
                }
                // Unknown future flags do not become promises in this public API.
                var capabilities = (ImageCapabilities) flags.get_int () &
                    (ImageCapabilities.STILL | ImageCapabilities.ANIMATION |
                    ImageCapabilities.MULTI_IMAGE | ImageCapabilities.HIGH_DEPTH |
                    ImageCapabilities.HDR | ImageCapabilities.REGION | ImageCapabilities.THUMBNAIL |
                    ImageCapabilities.EMBEDDED_PREVIEW | ImageCapabilities.METADATA |
                    ImageCapabilities.VECTOR | ImageCapabilities.GAIN_MAP |
                    ImageCapabilities.COLOR_MANAGED);
                if (thumbnail.get_boolean () !=
                    ((capabilities & ImageCapabilities.THUMBNAIL) != 0)) {
                    throw new ImageError.INVALID_RESPONSE ("Inconsistent thumbnail capability");
                }
                var types = mimes.get_array ();
                for (uint mime_index = 0; mime_index < types.get_length (); mime_index++) {
                    var mime_node = types.get_element (mime_index);
                    if (mime_node.get_value_type () != typeof (string)) {
                        throw new ImageError.INVALID_RESPONSE ("Invalid decoder MIME type");
                    }
                    var mime = mime_node.get_string ();
                    if (mime == null || mime.length == 0 || !mime.contains ("/")) {
                        throw new ImageError.INVALID_RESPONSE ("Invalid decoder MIME type");
                    }
                    merge (result, mime, capabilities);
                }
            }
            return result.to_array ();
        }

        /** Unions advertised capabilities across installed backends for one external MIME identity. */
        private static void merge (Gee.ArrayList<InputFormatInfo> result, string mime,
                                   ImageCapabilities capabilities) {
            for (var index = 0; index < result.size; index++) {
                var previous = result[index];
                if (previous.mime_type == mime) {
                    result[index] = new InputFormatInfo (mime, previous.capabilities | capabilities);
                    return;
                }
            }
            result.add (new InputFormatInfo (mime, capabilities));
        }
    }
}
