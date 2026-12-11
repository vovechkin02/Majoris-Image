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

    /** Versioned request sent to the isolated image worker. */
    internal sealed class WorkerRequest : Object {
        /** Wire versions: legacy 1, policies 2, selection 3, animation 4,
         * HDR 5, crop 6, extended sequence 7, extended HDR 8, collections 9,
         * APNG range 10, source metadata 11, HLG source display 12,
         * extended HEIF/AVIF collections 13, gain-map profiles 14,
         * HLG-base gain maps 15, explicit ICC.2 environments 16,
         * explicit ICC.2 visualization 18, retired authoring versions 17/19/20/21,
         * and native JPEG XL tone metadata 22. */
        public int version { get; set; default = 1; }
        /** Serialized rendering recipe applied by the worker. */
        public RenderOptions transform { get; set; default = new RenderOptions (); }
        /** Decoder options embedded in the worker request. */
        public DecodeOptions options { get; set; default = new DecodeOptions (); }
        /** Export settings embedded in the worker request. */
        public ExportOptions export_options { get; set; default = new ExportOptions (); }
#if !CORE_WORKER_CLIENT
        /** Private processing request populated only after decoding the wire object. */
        internal EncoderSettings processing_options = new EncoderSettings ();
        /** Independent typed decoder settings captured after wire validation. */
        internal DecodeSettings processing_decode = new DecodeSettings ();
#endif
        /** Explicit export selection: none, frame, page, animation, sequence, collection, or range. */
        public string export_selection { get; set; default = "none"; }
        /** Source URI used for thumbnail cache metadata. */
        public string thumbnail_uri { get; set; default = ""; }
        /** Source modification time recorded in thumbnail metadata. */
        public string thumbnail_mtime { get; set; default = ""; }
        // Request-only hint, to skip scanning a floating-point file on each tile.
        /** Internal worker hint indicating how HDR content should be interpreted. */
        public int hdr_hint { get; set; default = -1; }

        /** Requested frame count for sequence decoding; internal worker hint. */
        public int sequence_frames { get; set; }

        /** Returns the typed selection represented by the existing wire property. */
        internal ExportSelection selection_mode () {
            return ExportSelection.from_token (export_selection);
        }

#if !WORKER_PROCESS
        /** Sets a selection without embedding protocol strings in the caller. */
        internal void set_selection_mode (ExportSelection mode) {
            export_selection = mode.token ();
        }
#endif

        /** Identifies collections whose HDR policies cannot be ignored by older workers. */
        private bool uses_extended_collection (EncoderSettings encoding) {
            return selection_mode () == ExportSelection.COLLECTION &&
                (encoding.requires_extended_hdr_protocol () ||
                 encoding.retain_hdr_mastering);
        }

#if !WORKER_PROCESS
        /** Encodes the current request, probe or recipe using its versioned JSON schema. */
        public string serialize () {
            var encoding = EncoderSettings.from_legacy (export_options);
            var node = Json.gobject_serialize (this);
            var object = node.get_object ();
            if (selection_mode () != ExportSelection.NONE) {
                object.set_int_member ("version", selection_mode () == ExportSelection.ANIMATION ? 4 : 3);
                object.set_string_member ("export-selection", export_selection);
                object.get_object_member ("options").set_int_member ("page", options.page);
            } else if (encoding.requires_policy_protocol ()) {
                // Old workers reject version 2 instead of silently ignoring a new policy.
                object.set_int_member ("version", 2);
            }
            if (encoding.requires_hdr_protocol ()) {
                object.set_int_member ("version", 5);
                var fields = object.get_object_member ("export-options");
                fields.set_string_member ("hdr-representation", export_options.hdr_representation);
                fields.set_double_member ("reference-white-nits",
                    export_options.reference_white_nits);
                fields.set_double_member ("peak-luminance-nits",
                    export_options.peak_luminance_nits);
            }
            if (transform.version == 3) {
                object.set_int_member ("version", 6);
                var fields = object.get_object_member ("transform");
                fields.set_int_member ("version", 3);
                fields.set_boolean_member ("straighten-crop", transform.straighten_crop);
            }
            if (selection_mode () == ExportSelection.SEQUENCE) {
                object.set_int_member ("version", 7);
            }
            if (encoding.requires_extended_hdr_protocol ()) {
                object.set_int_member ("version", 8);
                var fields = object.get_object_member ("export-options");
                fields.set_string_member ("hdr-gamut-policy", export_options.hdr_gamut_policy);
                fields.set_string_member ("mastering-display", export_options.mastering_display);
                fields.set_double_member ("mastering-min-nits", export_options.mastering_min_nits);
                fields.set_double_member ("mastering-max-nits", export_options.mastering_max_nits);
                fields.set_int_member ("max-cll-nits", export_options.max_cll_nits);
                fields.set_int_member ("max-fall-nits", export_options.max_fall_nits);
            }
            if (selection_mode () == ExportSelection.COLLECTION) {
                object.set_int_member ("version", 9);
            }
            if (selection_mode () == ExportSelection.RANGE) {
                object.set_int_member ("version", 10);
                object.set_int_member ("sequence-frames", sequence_frames);
            }
            if (export_options.retain_page_metadata || export_options.retain_hdr_mastering ||
                uses_extended_collection (encoding)) {
                object.set_int_member ("version", 11);
                var fields = object.get_object_member ("export-options");
                fields.set_boolean_member ("retain-page-metadata", export_options.retain_page_metadata);
                fields.set_boolean_member ("retain-hdr-mastering", export_options.retain_hdr_mastering);
            }
            if (transform.version == 4) {
                object.set_int_member ("version", 12);
                var fields = object.get_object_member ("transform");
                transform.write_hlg_fields (fields);
                fields.set_boolean_member ("straighten-crop", transform.straighten_crop);
            }
            if (uses_extended_collection (encoding) && transform.version != 4) {
                object.set_int_member ("version", 13);
            }
            if (encoding.uses_hlg_gain_map_profile ()) {
                object.set_int_member ("version", 15);
            } else if (encoding.uses_extended_gain_map_profile ()) {
                object.set_int_member ("version", 14);
            }
            var tone_fields = object.get_object_member ("export-options");
            if (encoding.has_jxl_tone_mapping ()) {
                object.set_int_member ("base-version", object.get_int_member_with_default ("version", 1));
                object.set_int_member ("version", 22);
                tone_fields.set_double_member ("jxl-min-nits", export_options.jxl_min_nits);
                tone_fields.set_double_member ("jxl-linear-below", export_options.jxl_linear_below);
                tone_fields.set_boolean_member ("jxl-relative-to-max-display",
                    export_options.jxl_relative_to_max_display);
            } else {
                tone_fields.remove_member ("jxl-min-nits");
                tone_fields.remove_member ("jxl-linear-below");
                tone_fields.remove_member ("jxl-relative-to-max-display");
            }
            var decoder_fields = object.get_object_member ("options");
            if (options.icc_environment != "") {
                if (options.icc_visualization_profile == "" && !encoding.has_jxl_tone_mapping ()) {
                    object.set_int_member ("base-version", object.get_int_member_with_default ("version", 1));
                    object.set_int_member ("version", 16);
                }
                decoder_fields.set_string_member ("icc-environment", options.icc_environment);
            } else {
                decoder_fields.remove_member ("icc-environment");
            }
            if (options.icc_visualization_profile != "") {
                if (!encoding.has_jxl_tone_mapping ()) {
                    object.set_int_member ("base-version", object.get_int_member_with_default ("version", 1));
                    object.set_int_member ("version", 18);
                }
                decoder_fields.set_string_member ("icc-visualization-profile", options.icc_visualization_profile);
            } else {
                decoder_fields.remove_member ("icc-visualization-profile");
            }
            RenderOptions.translate_recipe (object.get_member ("transform"), true);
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
            // Keep JSON-GLib's original error for an invalid root.
            if (node == null || node.get_node_type () != Json.NodeType.OBJECT) {
                return (WorkerRequest) Json.gobject_from_data (typeof (WorkerRequest), text);
            }
            // Unwrap additive extensions; retain every underlying schema check.
            var envelope = node.get_object ();
            var wire_version = envelope.has_member ("version") ? envelope.get_member ("version") : null;
            var custom_wire = wire_version != null && wire_version.get_value_type () == typeof (int64) ?
                wire_version.get_int () : 0;
            var base_version = envelope.has_member ("base-version") ?
                envelope.get_member ("base-version") : null;
            var decoder_node = envelope.has_member ("options") ? envelope.get_member ("options") : null;
            var decoder_fields = decoder_node != null && decoder_node.get_node_type () ==
                Json.NodeType.OBJECT ? decoder_node.get_object () : null;
            var environment = decoder_fields != null && decoder_fields.has_member ("icc-environment") ?
                decoder_fields.get_member ("icc-environment") : null;
            var visualization = decoder_fields != null && decoder_fields.has_member ("icc-visualization-profile") ?
                decoder_fields.get_member ("icc-visualization-profile") : null;
            if (custom_wire == 17 || custom_wire == 19 || custom_wire == 20 ||
                custom_wire == 21 || envelope.has_member ("pair-primaries") ||
                envelope.has_member ("pair-icc")) {
                throw new ImageError.DECODE ("Independent HDR rendition authoring was retired");
            }
            var tone_node = envelope.has_member ("export-options") ?
                envelope.get_member ("export-options") : null;
            var tone_fields = tone_node != null && tone_node.get_node_type () == Json.NodeType.OBJECT ?
                tone_node.get_object () : null;
            foreach (var key in new string[] { "jxl-min-nits", "jxl-linear-below",
                "jxl-relative-to-max-display" }) {
                var value = tone_fields != null && tone_fields.has_member (key) ?
                    tone_fields.get_member (key) : null;
                if (custom_wire == 22 ? value == null || (key == "jxl-relative-to-max-display" ?
                    value.get_value_type () != typeof (bool) :
                    value.get_value_type () != typeof (double) &&
                    value.get_value_type () != typeof (int64)) : value != null) {
                    throw new ImageError.DECODE ("Invalid or downgraded JPEG XL tone metadata");
                }
            }
            if (custom_wire == 22) {
                if (base_version == null || base_version.get_value_type () != typeof (int64) ||
                    base_version.get_int () < 1 || base_version.get_int () > 15 ||
                    (environment != null && (environment.get_value_type () != typeof (string) ||
                        environment.get_string () == "" || environment.get_string ().length > 1024)) ||
                    (visualization != null && (visualization.get_value_type () != typeof (string) ||
                        visualization.get_string () == "" || visualization.get_string ().length > 1398104))) {
                    throw new ImageError.DECODE ("Invalid JPEG XL tone metadata envelope");
                }
                envelope.set_int_member ("version", base_version.get_int ());
                envelope.remove_member ("base-version");
            } else if (wire_version != null && wire_version.get_value_type () == typeof (int64) &&
                wire_version.get_int () == 18) {
                if (base_version == null || base_version.get_value_type () != typeof (int64) ||
                    base_version.get_int () < 1 || base_version.get_int () > 15 ||
                    visualization == null ||
                    visualization.get_value_type () != typeof (string) ||
                    visualization.get_string () == "" || visualization.get_string ().length > 1398104 ||
                    (environment != null && (environment.get_value_type () != typeof (string) ||
                        environment.get_string () == "" || environment.get_string ().length > 1024))) {
                    throw new ImageError.DECODE ("Invalid ICC visualization envelope");
                }
                envelope.set_int_member ("version", base_version.get_int ());
                envelope.remove_member ("base-version");
            } else if (wire_version != null && wire_version.get_value_type () == typeof (int64) &&
                wire_version.get_int () == 16) {
                if (base_version == null || base_version.get_value_type () != typeof (int64) ||
                    base_version.get_int () < 1 || base_version.get_int () > 15 ||
                    visualization != null || environment == null ||
                    environment.get_value_type () != typeof (string) ||
                    environment.get_string () == "" || environment.get_string ().length > 1024) {
                    throw new ImageError.DECODE ("Invalid ICC environment envelope");
                }
                envelope.set_int_member ("version", base_version.get_int ());
                envelope.remove_member ("base-version");
            } else if (base_version != null || environment != null || visualization != null) {
                throw new ImageError.DECODE ("Extended color policy requires a versioned envelope");
            }
            if (envelope.has_member ("transform")) {
                var recipe = envelope.get_member ("transform");
                RenderOptions.reject_retired_adjustments (recipe);
                RenderOptions.translate_recipe (recipe, false);
            }
            var request = Json.gobject_deserialize (typeof (WorkerRequest), node) as WorkerRequest;
            if (request == null || request.export_options == null) {
                throw new ImageError.DECODE ("Invalid decoder request");
            }
            var encoding = EncoderSettings.from_legacy (request.export_options);
            request.processing_options = encoding;
            if (request.selection_mode () == ExportSelection.INVALID ||
                request.transform == null ||
                request.version != (encoding.uses_hlg_gain_map_profile () ? 15 :
                    encoding.uses_extended_gain_map_profile () ? 14 :
                    request.transform.version == 4 ? 12 :
                    request.uses_extended_collection (encoding) ? 13 :
                    encoding.retain_page_metadata ||
                    encoding.retain_hdr_mastering ? 11 :
                    request.selection_mode () == ExportSelection.RANGE ? 10 :
                    request.selection_mode () == ExportSelection.COLLECTION ? 9 :
                    encoding.requires_extended_hdr_protocol () ? 8 :
                    request.selection_mode () == ExportSelection.SEQUENCE ? 7 :
                    request.transform.version == 3 ? 6 :
                    encoding.requires_hdr_protocol () ? 5 :
                    request.selection_mode () == ExportSelection.ANIMATION ? 4 :
                    request.selection_mode () != ExportSelection.NONE ? 3 :
                    encoding.requires_policy_protocol () ? 2 : 1) ||
                request.options == null ||
                request.options.page < 0 || request.options.page > 100000 ||
                request.options.raw_quality < 0 || request.options.raw_quality > 1 ||
                request.sequence_frames < 0 || request.sequence_frames > 10000 ||
                request.hdr_hint < -1 || request.hdr_hint > 1) {
                throw new ImageError.DECODE ("Invalid decoder request");
            }
            if (custom_wire == 22) {
                if (!encoding.has_jxl_tone_mapping () ||
                    EncoderFormat.lookup (encoding.format).kind != ImageFormat.JPEG_XL ||
                    !(request.selection_mode () in new ExportSelection[] {
                    ExportSelection.NONE,
                    ExportSelection.FRAME,
                    ExportSelection.PAGE,
                    ExportSelection.SEQUENCE
                })) {
                    throw new ImageError.DECODE ("Invalid JPEG XL tone metadata selection");
                }
                encoding.validate ();
            }
            if (request.selection_mode () != ExportSelection.NONE) {
                var root = node.get_object ();
                var selection = root.has_member ("export-selection")
                    ? root.get_member ("export-selection") : null;
                var options_node = root.has_member ("options") ? root.get_member ("options") : null;
                if (selection == null || selection.get_value_type () != typeof (string) ||
                    options_node == null || options_node.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.DECODE ("Missing selected image request fields");
                }
                var fields = options_node.get_object ();
                var index = fields.has_member ("page") ? fields.get_member ("page") : null;
                if (index == null || index.get_value_type () != typeof (int64) ||
                    index.get_int () != request.options.page) {
                    throw new ImageError.DECODE ("Missing or invalid selected image index");
                }
            }
            if ((request.selection_mode () == ExportSelection.ANIMATION ||
                request.selection_mode () == ExportSelection.SEQUENCE ||
                request.selection_mode () == ExportSelection.COLLECTION) &&
                (request.options.page != 0 || request.sequence_frames != 0)) {
                throw new ImageError.DECODE ("Invalid staged animation selection");
            }
            if (request.version == 10) {
                var root = node.get_object ();
                var count = root.has_member ("sequence-frames") ?
                    root.get_member ("sequence-frames") : null;
                if (count == null || count.get_value_type () != typeof (int64) ||
                    count.get_int () != request.sequence_frames || request.sequence_frames < 2 ||
                    request.sequence_frames > EncoderFormat.MAX_INCREMENTAL_IMAGES ||
                    request.options.page >= EncoderFormat.MAX_INCREMENTAL_IMAGES ||
                    request.sequence_frames > EncoderFormat.MAX_INCREMENTAL_IMAGES -
                        request.options.page || encoding.requires_extended_hdr_protocol ()) {
                    throw new ImageError.DECODE ("Invalid APNG range request");
                }
            }
            if (request.version == 13 && (!(encoding.format in
                new string[] { "heif", "avif" }) || encoding.retain_page_metadata)) {
                throw new ImageError.DECODE ("Invalid extended HDR collection settings");
            }
            if (encoding.requires_hdr_protocol ()) {
                // JSON-GLib may default a missing property; require the complete HDR contract.
                var root = node.get_object ();
                var hdr_node = root.has_member ("export-options")
                    ? root.get_member ("export-options") : null;
                if (hdr_node == null || hdr_node.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.DECODE ("Missing HDR export options");
                }
                var fields = hdr_node.get_object ();
                foreach (var key in new string[] { "hdr-representation",
                    "reference-white-nits", "peak-luminance-nits" }) {
                    var value = fields.has_member (key) ? fields.get_member (key) : null;
                    if (value == null || (key == "hdr-representation" ?
                        value.get_value_type () != typeof (string) :
                        (value.get_value_type () != typeof (double) &&
                         value.get_value_type () != typeof (int64)))) {
                        throw new ImageError.DECODE ("Incomplete or invalid HDR export policy");
                    }
                }
            }
            if (request.version == 14 || request.version == 15) {
                if (!(request.selection_mode () in new ExportSelection[] {
                    ExportSelection.NONE,
                    ExportSelection.FRAME,
                    ExportSelection.PAGE
                }) ||
                    request.sequence_frames != 0) {
                    throw new ImageError.DECODE ("Invalid gain-map profile selection");
                }
                encoding.validate ();
            }
            if (request.transform.version == 4) {
                if (!(request.selection_mode () in new ExportSelection[] { ExportSelection.NONE, ExportSelection.PAGE }) ||
                    request.options.page != 0 || request.sequence_frames != 0) {
                    throw new ImageError.DECODE ("HLG reference display requires a still source");
                }
                request.transform.validate_hlg_fields (
                    node.get_object ().get_object_member ("transform"));
            }
            if (request.version == 11 || request.version == 13 ||
                encoding.retain_page_metadata ||
                encoding.retain_hdr_mastering) {
                var fields = node.get_object ().get_object_member ("export-options");
                foreach (var key in new string[] { "retain-page-metadata", "retain-hdr-mastering" }) {
                    var value = fields.has_member (key) ? fields.get_member (key) : null;
                    if (value == null || value.get_value_type () != typeof (bool)) {
                        throw new ImageError.DECODE ("Missing source metadata retention policy");
                    }
                }
                encoding.validate ();
                if (request.selection_mode () == ExportSelection.RANGE || request.selection_mode () == ExportSelection.ANIMATION ||
                    (request.selection_mode () == ExportSelection.COLLECTION && request.version != 13) ||
                    (request.selection_mode () == ExportSelection.SEQUENCE &&
                        !encoding.retain_page_metadata &&
                        !(encoding.retain_hdr_mastering &&
                          EncoderFormat.lookup (encoding.format).kind in
                              new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF,
                                  ImageFormat.AVIF }))) {
                    throw new ImageError.DECODE ("Invalid source metadata selection");
                }
            }
            if (request.version == 8 || encoding.requires_extended_hdr_protocol ()) {
                var fields = node.get_object ().get_object_member ("export-options");
                foreach (var key in new string[] { "hdr-gamut-policy", "mastering-display",
                    "mastering-min-nits", "mastering-max-nits", "max-cll-nits", "max-fall-nits" }) {
                    var value = fields.has_member (key) ? fields.get_member (key) : null;
                    var valid = value != null && (key == "hdr-gamut-policy" ||
                        key == "mastering-display" ? value.get_value_type () == typeof (string) :
                        value.get_value_type () == typeof (int64) ||
                        (key.has_prefix ("mastering-") &&
                         value.get_value_type () == typeof (double)));
                    if (!valid) {
                        throw new ImageError.DECODE ("Incomplete extended HDR export policy");
                    }
                }
                encoding.validate ();
            }
            if (request.transform.version >= 3) {
                var fields = node.get_object ().get_object_member ("transform");
                var trim = fields.has_member ("straighten-crop")
                    ? fields.get_member ("straighten-crop") : null;
                if (trim == null || trim.get_value_type () != typeof (bool)) {
                    throw new ImageError.DECODE ("Missing straightening crop policy");
                }
            }
            request.transform.validate ();
            request.processing_decode = DecodeSettings.from_legacy (request.options);
            return request;
        }
#endif
    }
}
