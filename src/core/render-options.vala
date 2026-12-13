namespace ImageKit {
    /** Clockwise quarter-turn applied after selecting original-image pixels. */
    public enum CropRotation {
        /** Keep the EXIF-oriented source axes. */
        NONE = 0,
        /** Rotate clockwise by 90 degrees. */
        CLOCKWISE_90 = 1,
        /** Rotate clockwise by 180 degrees. */
        CLOCKWISE_180 = 2,
        /** Rotate clockwise by 270 degrees. */
        CLOCKWISE_270 = 3
    }

    /** Exact source-pixel geometry shared by Core and the worker. */
    internal sealed class RenderOptions : Object {
        /** Optional original-pixel rectangle; null selects the entire source. */
        internal PixelRegion? region;
        /** Clockwise rotation applied after selecting source pixels. */
        internal CropRotation rotation = CropRotation.NONE;
        /** Mirror across the horizontal output axis after rotation. */
        internal bool flip_x;
        /** Mirror across the vertical output axis after rotation. */
        internal bool flip_y;

        /** Rejects invalid geometry before it reaches a decoder. */
        internal void validate () throws Error {
            if ((int) rotation < 0 || (int) rotation > 3 ||
                (region != null && !((PixelRegion) region).is_within (int.MAX, int.MAX))) {
                throw new ImageError.INVALID_RECIPE ("Invalid image geometry");
            }
        }

        /** Resolves the full-source selection or checks exact bounds against the decoded raster. */
        internal PixelRegion resolve_region (int width, int height) throws Error {
            validate ();
            var selected = region != null ? (PixelRegion) region : PixelRegion (0, 0, width, height);
            if (!selected.is_within (width, height)) {
                throw new ImageError.INVALID_RECIPE ("Image region exceeds the source dimensions");
            }
            return selected;
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS || RENDER_OPTIONS_TEST
        /** Copies geometry without sharing a mutable selection. */
        internal RenderOptions copy () {
            var result = new RenderOptions ();
            result.region = region;
            result.rotation = rotation;
            result.flip_x = flip_x;
            result.flip_y = flip_y;
            return result;
        }
#endif

#if !CORE_WORKER_CLIENT
        /** Tests whether the whole source is selected without orientation changes. */
        internal bool is_default () {
            return region == null && rotation == CropRotation.NONE && !flip_x && !flip_y;
        }
#endif

#if !WORKER_PROCESS
        /** Writes the single current worker geometry schema without floating-point coordinates. */
        internal Json.Object serialize_fields () {
            var fields = new Json.Object ();
            if (region == null) {
                fields.set_null_member ("region");
            } else {
                var selected = (PixelRegion) region;
                var bounds = new Json.Object ();
                bounds.set_int_member ("x", selected.x);
                bounds.set_int_member ("y", selected.y);
                bounds.set_int_member ("width", selected.width);
                bounds.set_int_member ("height", selected.height);
                fields.set_object_member ("region", bounds);
            }
            fields.set_int_member ("rotation", (int) rotation);
            fields.set_boolean_member ("flip-x", flip_x);
            fields.set_boolean_member ("flip-y", flip_y);
            return fields;
        }
#endif

#if !CORE_WORKER_CLIENT
        /** Reads a required integer without coercion or truncation. */
        private static int read_integer (Json.Object fields, string name) throws Error {
            var node = fields.has_member (name) ? fields.get_member (name) : null;
            if (node == null || node.get_node_type () != Json.NodeType.VALUE ||
                node.get_value_type () != typeof (int64) || node.get_int () < 0 ||
                node.get_int () > int.MAX) {
                throw new ImageError.INVALID_RECIPE ("Invalid geometry integer: %s", name);
            }
            return (int) node.get_int ();
        }

        /** Reads a required Boolean without accepting numeric or string substitutes. */
        private static bool read_boolean (Json.Object fields, string name) throws Error {
            var node = fields.has_member (name) ? fields.get_member (name) : null;
            if (node == null || node.get_node_type () != Json.NodeType.VALUE ||
                node.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RECIPE ("Invalid geometry Boolean: %s", name);
            }
            return node.get_boolean ();
        }

        /** Rejects missing, unknown, malformed, or retired geometry fields. */
        internal static RenderOptions deserialize_fields (Json.Node? node) throws Error {
            if (node == null || node.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RECIPE ("Invalid image geometry object");
            }
            var fields = node.get_object ();
            if (fields.get_size () != 4 || !fields.has_member ("region")) {
                throw new ImageError.INVALID_RECIPE ("Invalid image geometry fields");
            }
            var result = new RenderOptions ();
            var rotation = read_integer (fields, "rotation");
            if (rotation > 3) {
                throw new ImageError.INVALID_RECIPE ("Invalid image rotation");
            }
            result.rotation = (CropRotation) rotation;
            result.flip_x = read_boolean (fields, "flip-x");
            result.flip_y = read_boolean (fields, "flip-y");
            var selection = fields.get_member ("region");
            if (selection.get_node_type () != Json.NodeType.NULL) {
                if (selection.get_node_type () != Json.NodeType.OBJECT ||
                    selection.get_object ().get_size () != 4) {
                    throw new ImageError.INVALID_RECIPE ("Invalid pixel region fields");
                }
                var bounds = selection.get_object ();
                result.region = PixelRegion (read_integer (bounds, "x"), read_integer (bounds, "y"),
                    read_integer (bounds, "width"), read_integer (bounds, "height"));
            }
            result.validate ();
            return result;
        }
#endif
    }
}
