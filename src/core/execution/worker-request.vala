namespace ImageKit {
    /** Closed selection kinds understood by the worker protocol. */
    internal enum ExportSelection {
        /** Invalid or unknown wire selection. */
        INVALID,
        /** Existing none selection. */
        NONE,
        /** Existing frame selection. */
        FRAME,
        /** Existing page selection. */
        PAGE,
        /** Existing animation selection. */
        ANIMATION,
        /** Existing sequence selection. */
        SEQUENCE,
        /** Existing collection selection. */
        COLLECTION,
        /** Existing range selection. */
        RANGE;

        /** Parses the selection token without silently accepting invalid requests. */
        internal static ExportSelection from_token (string token) {
            switch (token) {
                case "none":
                    return NONE;
                case "frame":
                    return FRAME;
                case "page":
                    return PAGE;
                case "animation":
                    return ANIMATION;
                case "sequence":
                    return SEQUENCE;
                case "collection":
                    return COLLECTION;
                case "range":
                    return RANGE;
                default:
                    return INVALID;
            }
        }

#if !WORKER_PROCESS
        /** Encodes the original selection token for serialization. */
        internal string token () {
            switch (this) {
                case NONE:
                    return "none";
                case FRAME:
                    return "frame";
                case PAGE:
                    return "page";
                case ANIMATION:
                    return "animation";
                case SEQUENCE:
                    return "sequence";
                case COLLECTION:
                    return "collection";
                case RANGE:
                    return "range";
                default:
                    return "";
            }
        }
#endif
    }

    /** Input transport for conversion; non-export operations use the source default. */
    internal enum WorkerInput {
        /** Invalid transport token. */
        INVALID,
        /** Original image or private complete-document stream. */
        SOURCE,
        /** Canonical raster without retained descriptive metadata. */
        RASTER,
        /** Canonical raster with a sanitized editable metadata snapshot. */
        EDITABLE_RASTER,
        /** Fallback raster with the original source bound for metadata validation. */
        FALLBACK_RASTER;

        /** Parses the closed input transport token. */
        internal static WorkerInput from_token (string token) {
            switch (token) {
                case "source":
                    return SOURCE;
                case "raster":
                    return RASTER;
                case "editable-raster":
                    return EDITABLE_RASTER;
                case "fallback-raster":
                    return FALLBACK_RASTER;
                default:
                    return INVALID;
            }
        }

#if !WORKER_PROCESS
        /** Encodes the input transport for the request envelope. */
        internal string token () {
            switch (this) {
                case SOURCE:
                    return "source";
                case RASTER:
                    return "raster";
                case EDITABLE_RASTER:
                    return "editable-raster";
                case FALLBACK_RASTER:
                    return "fallback-raster";
                default:
                    return "";
            }
        }
#endif
    }

    /** Versioned request sent to the isolated image worker. */
    internal sealed class WorkerRequest : Object {
        /** One current request schema shared by the exact-version Core and worker. */
        internal const int CURRENT_VERSION = 32;
        /** Current wire version; older and future envelopes are rejected. */
        public int version { get; set; default = CURRENT_VERSION; }
        /** Exact source geometry encoded explicitly in the worker request. */
        internal RenderOptions transform = new RenderOptions ();
        /** Owned decoder snapshot, shared by serialization and execution. */
        internal DecodeOptions options = new DecodeOptions ();
        /** Typed processing request populated by the client or the wire decoder. */
        internal EncoderSettings processing_options = new EncoderSettings ();
        /** Explicit export selection: none, frame, page, animation, sequence, collection, or range. */
        public string export_selection { get; set; default = "none"; }
        /** Conversion input transport, independent of the worker operation. */
        public string input_kind { get; set; default = "source"; }
        /** Requests the private selected-image manifest used by sequence staging. */
        public bool stage_frame { get; set; default = false; }
        /** Selects the HEIF container timing adapter rather than the generic adapter. */
        public bool heif_timing { get; set; default = false; }

        /** Source URI used for thumbnail cache metadata. */
        public string thumbnail_uri { get; set; default = ""; }
        /** Source modification time recorded in thumbnail metadata. */
        public string thumbnail_mtime { get; set; default = ""; }

        /** Returns the typed selection represented by the existing wire property. */
        internal ExportSelection selection_mode () {
            return ExportSelection.from_token (export_selection);
        }

        /** Returns the validated conversion input transport. */
        internal WorkerInput input_mode () {
            return WorkerInput.from_token (input_kind);
        }

        /** Identifies complete staged documents that require assembly rather than decoding. */
        internal bool is_complete_document () {
            var selection = selection_mode ();
            return selection == ExportSelection.ANIMATION || selection == ExportSelection.SEQUENCE ||
                selection == ExportSelection.COLLECTION;
        }

        /** Identifies original-source conversions eligible for the decoder fallback path. */
        internal bool allows_source_fallback (WorkerOperation operation) {
            return operation.is_export () && input_mode () == WorkerInput.SOURCE &&
                !is_complete_document () && selection_mode () != ExportSelection.RANGE && !stage_frame;
        }

        /** Checks operation, selection, transport and attachment compatibility before dispatch. */
        internal void validate_route (WorkerOperation operation, bool metadata_bound) throws Error {
            var input = input_mode ();
            var selection = selection_mode ();
            if (input == WorkerInput.INVALID || selection == ExportSelection.INVALID ||
                operation == WorkerOperation.UNKNOWN) {
                throw new IOError.INVALID_ARGUMENT ("Invalid worker route");
            }
            if (!operation.is_export ()) {
                if (input != WorkerInput.SOURCE || selection != ExportSelection.NONE ||
                    stage_frame || metadata_bound || (heif_timing && operation != WorkerOperation.FRAME_TIMING)) {
                    throw new IOError.INVALID_ARGUMENT ("Conversion fields require an export operation");
                }
                return;
            }
            if (heif_timing || (input != WorkerInput.SOURCE && selection != ExportSelection.NONE) ||
                (stage_frame && (input != WorkerInput.SOURCE ||
                    (selection != ExportSelection.FRAME && selection != ExportSelection.PAGE)))) {
                throw new ImageError.EXPORT ("Invalid conversion route");
            }
            var requires_metadata = input == WorkerInput.EDITABLE_RASTER || input == WorkerInput.FALLBACK_RASTER;
            var accepts_staging = selection == ExportSelection.ANIMATION || selection == ExportSelection.SEQUENCE;
            if ((requires_metadata && !metadata_bound) ||
                (metadata_bound && !requires_metadata && !accepts_staging)) {
                throw new ImageError.EXPORT ("Invalid conversion metadata attachment");
            }
        }

#if !WORKER_PROCESS
        /** Sets a selection without embedding protocol strings in the caller. */
        internal void set_selection_mode (ExportSelection mode) {
            export_selection = mode.token ();
        }
#endif

#if !CORE_WORKER_CLIENT
        /** Identifies collections that carry independent static HDR metadata. */
        private bool uses_extended_collection (EncoderSettings encoding) {
            return selection_mode () == ExportSelection.COLLECTION &&
                (encoding.requires_extended_hdr_protocol () || encoding.retain_hdr_mastering);
        }
#endif

#if !WORKER_PROCESS
        /** Encodes the current request using its versioned JSON schema. */
        public string serialize () {
            var node = Json.gobject_serialize (this);
            var object = node.get_object ();
            object.set_object_member ("export-options", processing_options.serialize_fields ());
            object.set_int_member ("version", CURRENT_VERSION);
            object.set_string_member ("export-selection", export_selection);
            object.set_string_member ("input-kind", input_kind);
            object.set_boolean_member ("stage-frame", stage_frame);
            object.set_boolean_member ("heif-timing", heif_timing);
            object.set_object_member ("options", options.serialize_fields ());
            object.set_object_member ("transform", transform.serialize_fields ());
            return Json.to_string (node, false);
        }
#endif

#if !CORE_WORKER_CLIENT
        /**
         * Parses and validates a versioned JSON representation, rejecting malformed fields.
         * Errors propagate to the caller.
         */
        public static WorkerRequest deserialize (string text) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (text);
            var node = parser.get_root ();
            // Reject non-object request roots.
            if (node == null || node.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.DECODE ("Invalid decoder request root");
            }
            // Validate retired extensions and the versioned envelope.
            var envelope = node.get_object ();
            var wire_version = envelope.has_member ("version") ? envelope.get_member ("version") : null;
            if (wire_version == null || wire_version.get_value_type () != typeof (int64) ||
                wire_version.get_int () != CURRENT_VERSION || envelope.has_member ("base-version")) {
                throw new ImageError.DECODE ("Unsupported or retired worker request version");
            }
            var input_field = envelope.has_member ("input-kind") ? envelope.get_member ("input-kind") : null;
            if (input_field == null || input_field.get_value_type () != typeof (string) ||
                WorkerInput.from_token (input_field.get_string ()) == WorkerInput.INVALID) {
                throw new ImageError.DECODE ("Invalid worker input transport");
            }
            foreach (var key in new string[] { "stage-frame", "heif-timing" }) {
                var field = envelope.has_member (key) ? envelope.get_member (key) : null;
                if (field == null || field.get_value_type () != typeof (bool)) {
                    throw new ImageError.DECODE ("Invalid worker route flag: %s", key);
                }
            }
            var decoder_node = envelope.has_member ("options") ? envelope.get_member ("options") : null;
            var decoder_fields = decoder_node != null && decoder_node.get_node_type () ==
                Json.NodeType.OBJECT ? decoder_node.get_object () : null;
            if (envelope.has_member ("pair-primaries") ||
                envelope.has_member ("pair-icc")) {
                throw new ImageError.DECODE ("Independent HDR rendition authoring was retired");
            }
            var encoder_node = envelope.has_member ("export-options") ?
                envelope.get_member ("export-options") : null;
            var encoder_fields = encoder_node != null && encoder_node.get_node_type () == Json.NodeType.OBJECT ?
                encoder_node.get_object () : null;
            if (envelope.has_member ("hdr-hint") || envelope.has_member ("sequence-frames") ||
                (encoder_fields != null && encoder_fields.has_member ("tone-mode"))) {
                throw new ImageError.DECODE ("Retired worker request fields");
            }
            var geometry = RenderOptions.deserialize_fields (envelope.has_member ("transform") ?
                envelope.get_member ("transform") : null);
            var selection_field = envelope.has_member ("export-selection") ?
                envelope.get_member ("export-selection") : null;
            if (encoder_fields == null || decoder_fields == null ||
                selection_field == null || selection_field.get_value_type () != typeof (string)) {
                throw new ImageError.DECODE ("Incomplete worker request envelope");
            }
            var decoding = DecodeOptions.deserialize_fields (decoder_fields);
            var encoding = EncoderSettings.deserialize_fields (encoder_fields);
            if (encoding.uses_conversion_policy () || encoding.range_mode () == ExportRangeMode.INVALID) {
                throw new ImageError.DECODE ("Unresolved Core conversion policy");
            }
            // The outer GObject owns the envelope; decoder, encoder and geometry are typed separately.
            var outer = new Json.Object ();
            foreach (var key in envelope.get_members ()) {
                if (key != "export-options" && key != "transform" && key != "options") {
                    outer.set_member (key, envelope.get_member (key).copy ());
                }
            }
            var outer_node = new Json.Node (Json.NodeType.OBJECT);
            outer_node.set_object (outer);
            var request = Json.gobject_deserialize (typeof (WorkerRequest), outer_node) as WorkerRequest;
            if (request == null) {
                throw new ImageError.DECODE ("Invalid decoder request");
            }
            request.processing_options = encoding;
            request.transform = geometry;
            request.options = decoding;
            if (request.selection_mode () == ExportSelection.INVALID) {
                throw new ImageError.DECODE ("Invalid decoder request");
            }
            if ((request.selection_mode () == ExportSelection.ANIMATION ||
                request.selection_mode () == ExportSelection.SEQUENCE ||
                request.selection_mode () == ExportSelection.COLLECTION) &&
                (request.options.page != 0 || request.options.sequence_frames != 0)) {
                throw new ImageError.DECODE ("Invalid staged animation selection");
            }
            if (request.selection_mode () == ExportSelection.RANGE) {
                if (request.options.sequence_frames < 2 ||
                    request.options.sequence_frames > EncoderFormat.MAX_INCREMENTAL_IMAGES ||
                    request.options.page >= EncoderFormat.MAX_INCREMENTAL_IMAGES ||
                    request.options.sequence_frames > EncoderFormat.MAX_INCREMENTAL_IMAGES -
                        request.options.page || encoding.requires_extended_hdr_protocol ()) {
                    throw new ImageError.DECODE ("Invalid APNG range request");
                }
            }
            if (request.uses_extended_collection (encoding) && (!(encoding.format in
                new string[] { "heif", "avif" }) || encoding.retain_page_metadata)) {
                throw new ImageError.DECODE ("Invalid extended HDR collection settings");
            }
            if (request.uses_extended_collection (encoding) || encoding.retain_page_metadata ||
                encoding.retain_hdr_mastering) {
                encoding.validate ();
                if (request.selection_mode () == ExportSelection.RANGE || request.selection_mode () == ExportSelection.ANIMATION ||
                    (request.selection_mode () == ExportSelection.COLLECTION && !request.uses_extended_collection (encoding)) ||
                    (request.selection_mode () == ExportSelection.SEQUENCE &&
                        !encoding.retain_page_metadata &&
                        !(encoding.retain_hdr_mastering &&
                          EncoderFormat.lookup (encoding.format).kind in
                              new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF,
                                  ImageFormat.AVIF }))) {
                    throw new ImageError.DECODE ("Invalid source metadata selection");
                }
            }
            if (encoding.requires_extended_hdr_protocol ()) {
                encoding.validate ();
            }
            return request;
        }
#endif
    }
}
