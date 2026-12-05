namespace ImageKit {
    /** Coordinates encoding, source protection, and safe destination publication. */
    public sealed class EncoderRegistry : Object {
        private const int64 MAX_EXPORT_BYTES = 268435456;
        private const int64 MAX_GAIN_MAP_PAIR_PIXELS = 160 * 1024 * 1024 / 14;

        private WorkerClient worker = new WorkerClient ();

        /** Reports sequence staging and publication on the calling main context.
         * The destination (first destination for a batch) identifies the transaction;
         * completed counts staged images or published stills. Only "complete" means
         * the entire requested range has been published.
         */
        public signal void sequence_progress (File destination, int completed, int total,
                                               string phase);

        /** Pins and verifies a native source before beginning a destination transaction. */
        [CCode (cname = "image_export_prepare_async",
                finish_name = "image_export_prepare_finish",
                cheader_filename = "export-transfer.h")]
        private static extern async void* prepare_export (File source, File destination,
                                                           Cancellable stop) throws Error;

        /** Releases the source descriptor or token retained for export protection. */
        [CCode (cname = "image_export_source_free", cheader_filename = "export-transfer.h")]
        private static extern void release_export_source (void* protected_source);

        /** Returns a staging input referring to the original retained native inode. */
        [CCode (cname = "image_export_source_file", cheader_filename = "export-transfer.h")]
        private static extern File pinned_file (void* protected_source);

        /** Transfers a completed worker export using safe native/remote publication semantics. */
        [CCode (cname = "image_export_transfer_async",
                finish_name = "image_export_transfer_finish", cheader_filename = "export-transfer.h")]
        private static extern async Bytes? transfer_output (string path, File destination,
                                                             void* protected_source,
                                                             int64 limit, Cancellable stop)
            throws Error;

        /**
         * Queries the installed sandboxed worker for supported still-image and animation export modes.
         *
         * Returns a version-1 JSON catalog of format IDs, aliases, MIME types, extensions,
         * SDR/HDR availability and meaningful codec controls. This is a fresh snapshot, not a
         * guarantee that any particular source can be exported. Cancellation and worker errors
         * propagate to the caller; malformed or mismatched catalogs raise INVALID_RESPONSE.
         */
        public async string installed_encoders (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var output = yield worker.run (null, "encoders", null, stop);
            try {
                var response = yield WorkerClient.read_text (output, stop);
                stop.set_error_if_cancelled ();
                return describe_encoders (response);
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Validates installation facts before building the catalog from Core's format policy. */
        private static string describe_encoders (string response) throws Error {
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
            if (!object.has_member ("version") || !object.has_member ("encoders")) {
                throw new ImageError.INVALID_RESPONSE ("Incomplete encoder catalog envelope");
            }
            var version = object.get_member ("version");
            var encoders = object.get_member ("encoders");
            if (version == null || version.get_value_type () != typeof (int64) ||
                version.get_int () != 1 || encoders == null ||
                encoders.get_node_type () != Json.NodeType.ARRAY) {
                throw new ImageError.INVALID_RESPONSE ("Unsupported encoder catalog schema");
            }
            var incremental = object.get_member ("incremental-sequence");
            if (incremental != null && incremental.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid incremental sequence capability");
            }
            var supports_incremental = incremental != null && incremental.get_boolean ();
            var extended_hdr = object.get_member ("extended-hdr");
            if (extended_hdr != null && extended_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid extended HDR capability");
            }
            var supports_extended_hdr = extended_hdr != null && extended_hdr.get_boolean ();
            var extended_sequence = object.get_member ("extended-sequence-hdr");
            if (extended_sequence != null && extended_sequence.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid extended sequence HDR capability");
            }
            var supports_extended_sequence = supports_extended_hdr && extended_sequence != null &&
                extended_sequence.get_boolean ();
            var avif_light = object.get_member ("avif-sequence-content-light");
            if (avif_light != null && avif_light.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid AVIF content-light capability");
            }
            var apng_static = object.get_member ("apng-static-hdr");
            if (apng_static != null && apng_static.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid APNG static HDR capability");
            }
            var apng_mastering = object.get_member ("apng-source-mastering");
            if (apng_mastering != null && apng_mastering.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid APNG mastering capability");
            }
            var heif_collection_hdr = object.get_member ("heif-collection-static-hdr");
            if (heif_collection_hdr != null &&
                heif_collection_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HEIF collection HDR capability");
            }
            var apng_range = object.get_member ("apng-range");
            if (apng_range != null && apng_range.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid APNG range capability");
            }
            var source_metadata = object.get_member ("source-metadata");
            if (source_metadata != null && source_metadata.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid source metadata capability");
            }
            var supports_source_metadata = source_metadata != null && source_metadata.get_boolean ();
            var heif_static_hdr = object.get_member ("heif-static-hdr");
            if (heif_static_hdr != null && heif_static_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HEIF static HDR capability");
            }
            var supports_heif_static_hdr = supports_extended_hdr && heif_static_hdr != null &&
                heif_static_hdr.get_boolean ();
            var jxl_gain_map = object.get_member ("jxl-gain-map");
            if (jxl_gain_map != null && jxl_gain_map.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL gain-map capability");
            }
            var supports_jxl_gain_map = jxl_gain_map != null && jxl_gain_map.get_boolean ();
            var jxl_profiles = object.get_member ("jxl-gain-map-profiles");
            if (jxl_profiles != null && jxl_profiles.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE (
                    "Invalid JPEG XL gain-map profile capability");
            }
            var supports_jxl_profiles = supports_jxl_gain_map && jxl_profiles != null &&
                jxl_profiles.get_boolean ();
            var jxl_hlg = object.get_member ("jxl-gain-map-hlg");
            if (jxl_hlg != null && jxl_hlg.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL HLG gain-map capability");
            }
            var supports_jxl_hlg = supports_jxl_profiles && jxl_hlg != null &&
                jxl_hlg.get_boolean ();
            var jxl_pair = object.get_member ("jxl-gain-map-pair");
            if (jxl_pair != null && jxl_pair.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL rendition pair capability");
            }
            var supports_jxl_pair = supports_jxl_hlg && jxl_pair != null && jxl_pair.get_boolean ();
            var entries = encoders.get_array ();
            var formats = EncoderFormat.all ();
            if (entries.get_length () != formats.length) {
                throw new ImageError.INVALID_RESPONSE ("Incomplete encoder catalog");
            }
            var result = new Json.Array ();
            for (uint index = 0; index < entries.get_length (); index++) {
                var entry = entries.get_element (index);
                if (entry.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog entry");
                }
                var facts = entry.get_object ();
                if (!facts.has_member ("id") || !facts.has_member ("sdr") ||
                    !facts.has_member ("hdr")) {
                    throw new ImageError.INVALID_RESPONSE ("Incomplete encoder availability facts");
                }
                var id = facts.get_member ("id");
                var sdr = facts.get_member ("sdr");
                var hdr = facts.get_member ("hdr");
                var format = formats[index];
                if (id == null || id.get_value_type () != typeof (string) ||
                    id.get_string () != format.id || sdr == null || hdr == null ||
                    sdr.get_value_type () != typeof (bool) ||
                    hdr.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid encoder availability facts");
                }
                if ((sdr.get_boolean () && format.sdr_depths.length == 0) ||
                    (hdr.get_boolean () && !format.supports_hdr ())) {
                    throw new ImageError.INVALID_RESPONSE ("Unimplemented encoder mode advertised");
                }
                // Legacy workers do not advertise the sequence protocol.
                var animation = facts.has_member ("animation") ? facts.get_member ("animation")
                    : null;
                if (animation != null && (animation.get_value_type () != typeof (bool) ||
                    (animation.get_boolean () && (!format.supports_animation () ||
                    !sdr.get_boolean ())))) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid animation availability fact");
                }
                var direct = facts.has_member ("direct-hdr") ? facts.get_member ("direct-hdr")
                    : null;
                if (direct != null && (direct.get_value_type () != typeof (bool) ||
                    (direct.get_boolean () && !format.supports_direct_hdr ()))) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid direct HDR availability fact");
                }
                var multipage = facts.has_member ("multipage") ? facts.get_member ("multipage")
                    : null;
                if (multipage != null && (multipage.get_value_type () != typeof (bool) ||
                    (multipage.get_boolean () && (!format.supports_multipage () ||
                    (!sdr.get_boolean () && !hdr.get_boolean ()))))) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid multipage availability fact");
                }
                var description = format.describe (sdr.get_boolean (), hdr.get_boolean (),
                    animation != null && animation.get_boolean (),
                    direct != null && direct.get_boolean (),
                    multipage != null && multipage.get_boolean (), supports_incremental,
                    supports_extended_hdr, supports_source_metadata, supports_extended_sequence,
                    supports_heif_static_hdr, supports_jxl_gain_map, supports_jxl_profiles,
                    supports_jxl_hlg);
                var collection = description.get_object_member ("multipage");
                var item_metadata = (format.kind == EncoderKind.HEIF ||
                    format.kind == EncoderKind.AVIF) && supports_source_metadata &&
                    supports_extended_sequence && supports_heif_static_hdr &&
                    heif_collection_hdr != null && heif_collection_hdr.get_boolean () &&
                    collection.get_boolean_member_with_default ("hdr-available", false);
                collection.set_boolean_member ("static-hdr-metadata", item_metadata);
                collection.set_boolean_member ("source-mastering-retention", item_metadata);
                if (format.kind == EncoderKind.HEIF || format.kind == EncoderKind.AVIF) {
                    collection.set_boolean_member ("extended-hdr-policies", item_metadata);
                }
                result.add_object_element (description);
            }
            var catalog = new Json.Object ();
            catalog.set_int_member ("version", 1);
            catalog.set_boolean_member ("incremental-sequence", supports_incremental);
            catalog.set_boolean_member ("apng-range", apng_range != null && apng_range.get_boolean ());
            catalog.set_boolean_member ("extended-hdr", supports_extended_hdr);
            catalog.set_boolean_member ("heif-static-hdr", supports_heif_static_hdr);
            catalog.set_boolean_member ("extended-sequence-hdr", supports_extended_sequence);
            catalog.set_boolean_member ("avif-sequence-content-light", supports_extended_sequence &&
                avif_light != null && avif_light.get_boolean ());
            catalog.set_boolean_member ("apng-static-hdr", supports_extended_sequence &&
                apng_static != null && apng_static.get_boolean ());
            catalog.set_boolean_member ("apng-source-mastering", supports_source_metadata &&
                supports_extended_sequence && apng_mastering != null &&
                apng_mastering.get_boolean ());
            catalog.set_boolean_member ("heif-collection-static-hdr", supports_source_metadata &&
                supports_extended_sequence && supports_heif_static_hdr &&
                heif_collection_hdr != null && heif_collection_hdr.get_boolean ());
            catalog.set_boolean_member ("jxl-gain-map", supports_jxl_gain_map);
            catalog.set_boolean_member ("jxl-gain-map-profiles", supports_jxl_profiles);
            catalog.set_boolean_member ("jxl-gain-map-hlg", supports_jxl_hlg);
            catalog.set_boolean_member ("jxl-gain-map-pair", supports_jxl_pair);
            catalog.set_boolean_member ("source-metadata", supports_source_metadata);
            catalog.set_array_member ("encoders", result);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (catalog);
            return Json.to_string (node, false);
        }

        /** Stages the pinned source and encodes full-resolution fallback pixels in isolation. */
        private async string encode_fallback (ImageSource source, void* protected_source,
                                              ExportOptions settings, RenderOptions recipe,
                                              Cancellable stop, Error original,
                                              ImageDocument? selection) throws Error {
#if HAVE_GLYCIN
            // Coefficient transforms must never degrade to pixel re-encoding.
            var capability = EncoderFormat.lookup (settings.format);
            if (recipe.version == 4 || capability.is_coefficient_export (settings) ||
                GlycinFallback.installed ().length == 0) {
                throw original;
            }
            ImageProbe? animation = null;
            if (selection != null && selection.animated) {
                // Glycin exposes verified animation selection only for the known APNG route.
                if (selection.mime_type != "image/apng") {
                    throw original;
                }
                animation = selection.probe;
            } else if (selection != null && (selection.page != 0 || selection.page_count != 1)) {
                throw original;
            }
            var input = protected_source != null ? pinned_file (protected_source) : source.file;
            var identity = yield source.stamp (stop);
            var staged = yield snapshot_source (input, stop);
            var request = selection != null ? selection.export_decode_options ()
                : new DecodeOptions ();
            ImageDocument decoded;
            var output = yield encode_fallback_pixels (staged, request, animation, null,
                settings, recipe, stop, original, out decoded);
            try {
                if (selection != null && (decoded.animated != selection.animated ||
                    decoded.frame != selection.frame || decoded.page != selection.page ||
                    decoded.width != selection.width || decoded.height != selection.height)) {
                    throw new ImageError.INVALID_RESPONSE (
                        "Fallback export did not decode the selected image");
                }
                if (identity != "" && identity != (yield source.stamp (stop))) {
                    throw new ImageError.SOURCE_CHANGED (
                        "Image source changed during fallback export");
                }
                return output;
            } catch (Error error) {
                WorkerClient.cleanup (output);
                throw error;
            }
#else
            throw original;
#endif
        }

        /** Copies a source once into an owned, bounded private snapshot. */
        private static async ImageSource snapshot_source (File input, Cancellable stop)
                                                          throws Error {
            var stream = yield input.read_async (Priority.DEFAULT, stop);
            try {
                return yield ImageSource.from_stream (stream, stop);
            } finally {
                try {
                    yield stream.close_async (Priority.DEFAULT, null);
                } catch (Error error) {
                    debug ("Cannot close export staging input: %s", error.message);
                }
            }
        }

#if HAVE_GLYCIN
        /** Stages one original-resolution frame, optionally advancing an export-owned cursor. */
        private async string encode_fallback_pixels (ImageSource staged, DecodeOptions request,
                                                     ImageProbe? animation,
                                                     GlycinFrameCursor? cursor,
                                                     ExportOptions settings, RenderOptions recipe,
                                                     Cancellable stop, Error original,
                                                     out ImageDocument decoded) throws Error {
            request.preview_size = 0;
            FileIOStream storage;
            var pixels = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-export-pixels-XXXXXX", out storage));
            try {
                decoded = yield GlycinFallback.open (staged, request, stop, original,
                    120, animation, null, false, cursor, storage.output_stream);
                if (settings.profile == "source") {
                    var parser = new Json.Parser ();
                    parser.load_from_data (decoded.metadata.json);
                    var color = parser.get_root ().get_object ()
                        .get_object_member ("colour-probe");
                    if (!color.get_boolean_member_with_default ("header-read", false) &&
                        color.get_int_member_with_default ("qoi-transfer", -1) < 0) {
                        throw new ImageError.COLOR_PROFILE (
                            "Unknown fallback source color; select an explicit output profile");
                    }
                }
                yield storage.close_async (Priority.DEFAULT, stop);
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        yield storage.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close fallback pixel storage: %s", error.message);
                    }
                }
            }
            var buffer_options = new DecodeOptions ();
            buffer_options.source_hdr = decoded.hdr ? 1 : 0;
            return yield worker.run (pixels.file, "export-staged", recipe, stop, 0,
                buffer_options, settings, false, null, "none", staged.file);
        }
#endif

        /**
         * Encodes a decoded media frame using the same isolated still-image pipeline.
         * Media supplies canonical linear pixels, not an encoded video or source metadata.
         * Requires explicit metadata removal and the 203-nit working reference-white contract.
         * Video timing is not written to the still; the caller retains the frame descriptor.
         */
        public async void encode_media_frame (MediaFrame frame, File destination,
                                             ExportOptions options, RenderOptions? transform = null,
                                             Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            var recipe = validate_media_export (settings, transform);
            var stop = cancel ?? new Cancellable ();
            yield require_gain_map_profile (settings, stop);
            var input = yield WorkerClient.stage_pixels (frame.pixels, stop);
            yield encode_media_input (input, frame.hdr, destination, settings, recipe, stop, false);
        }

        /**
         * Authors a JPEG XL RGB gain map from independently supplied, aligned SDR and HDR
         * linear RGBA buffers. Samples use the 203-nit working-white convention; dimensions
         * and alpha must match. Base transfer is srgb, pq, or hlg (1000-nit reference display).
         * No resizing, tone mapping or source metadata is applied. The worker rejects invalid
         * samples and publishes only a successfully reopened staged result.
         */
        public async void encode_gain_map_pair (PixelBuffer sdr, PixelBuffer hdr,
                                               File destination, string base_transfer = "srgb",
                                               Cancellable? cancel = null) throws Error {
            if (sdr.width != hdr.width || sdr.height != hdr.height ||
                (int64) sdr.width * sdr.height > MAX_GAIN_MAP_PAIR_PIXELS ||
                !(base_transfer in new string[] { "srgb", "pq", "hlg" })) {
                throw new ImageError.EXPORT ("Invalid gain-map rendition geometry or base transfer");
            }
            // Both input buffers are immutable and staged before binding into the sandbox.
            var stop = cancel ?? new Cancellable ();
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            if (!parser.get_root ().get_object ().get_boolean_member_with_default (
                "jxl-gain-map-pair", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for JPEG XL rendition pairs");
            }
            var settings = new ExportOptions ();
            settings.format = "jxl";
            settings.hdr = true;
            settings.bit_depth = 0;
            settings.metadata = "remove-all";
            settings.hdr_representation = base_transfer == "srgb" ? "gain-map-rgb" :
                base_transfer == "pq" ? "gain-map-hdr-base-rgb" : "gain-map-hlg-base-rgb";
            settings.validate ();
            var low = yield WorkerClient.stage_pixels (sdr, stop);
            var high = yield WorkerClient.stage_pixels (hdr, stop);
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield prepare_export (low.file, destination, stop);
                output = yield worker.run (low.file, "export-jxl-pair", null, stop, 0,
                    null, settings, false, protected_source, "none", high.file);
                var payload = yield transfer_output (output + ".jxl", destination,
                    protected_source, MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield publish_non_native_async (destination, payload, stop);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                release_export_source (protected_source);
            }
        }

        /** Encodes a file-backed canonical frame without an intermediate PixelBuffer. */
        public async void encode_media_source (MediaFrameSource frame, File destination,
                                               ExportOptions options, RenderOptions? transform = null,
                                               Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            var recipe = validate_media_export (settings, transform);
            var stop = cancel ?? new Cancellable ();
            yield require_gain_map_profile (settings, stop);
            yield encode_media_input (frame.source, frame.hdr, destination, settings, recipe,
                stop, true);
        }

        /** Freezes and validates the common media still-export policy before staging. */
        private static RenderOptions validate_media_export (ExportOptions settings,
                                                            RenderOptions? transform) throws Error {
            settings.validate ();
            var capability = EncoderFormat.lookup (settings.format);
            if (settings.metadata != "remove-all" || settings.has_sequence_policy () ||
                capability.is_coefficient_export (settings) || settings.reference_white_nits != 203) {
                throw new ImageError.EXPORT (
                    "Media-frame export requires removed metadata and 203-nit reference white");
            }
            transform?.validate ();
            return (transform ?? new RenderOptions ()).copy ();
        }

        /** Publishes a validated in-memory or file-backed media transport through the worker. */
        private async void encode_media_input (ImageSource input, bool hdr, File destination,
                                                ExportOptions settings, RenderOptions recipe,
                                                Cancellable stop, bool staged) throws Error {
            var request = new DecodeOptions ();
            request.source_hdr = hdr ? 1 : 0;
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield prepare_export (input.file, destination, stop);
                output = yield worker.run (input.file, staged ? "export-media-source" :
                    "export-media-frame", recipe, stop, 0,
                    request, settings, false, protected_source);
                var extension = settings.format == "uhdr" ? "jpg" : settings.format;
                var payload = yield transfer_output (output + "." + extension, destination,
                    protected_source, MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield publish_non_native_async (destination, payload, stop);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                release_export_source (protected_source);
            }
        }

        /** Encode a separate file and publish the completed result to its destination. */
        public async void encode (ImageSource source, File destination, ExportOptions options,
                                  RenderOptions? transform = null, Cancellable? cancel = null)
                                  throws Error {
            yield encode_selected (source, destination, options, transform, cancel, null);
        }

        /**
         * Exports the selected document page or fully composited animation frame as a still.
         * Re-decodes original-resolution pixels, not the document's preview. The source must
         * still match the opened document. Unsupported selections fail without publishing.
         */
        public async void encode_document (ImageDocument document, File destination,
                                           ExportOptions options, RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            yield encode_selected (document.source, destination, options, transform, cancel,
                document);
        }

        /**
         * Exports a consecutive frame or page range to caller-provided destinations.
         * Each still is independently published; cancellation or failure leaves earlier
         * successful outputs intact. No animation timing is embedded in the still files.
         */
        public async void encode_sequence (ImageDocument document, int first_index,
                                           File[] destinations, ExportOptions options,
                                           RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            var total = document.animated ? document.frame_count : document.page_count;
            validate_range (first_index, destinations.length, total, 1,
                EncoderFormat.MAX_INCREMENTAL_IMAGES);
            var indices = new int[destinations.length];
            for (var index = 0; index < indices.length; index++) {
                indices[index] = first_index + index;
            }
            yield encode_indexed_sequence (document, indices, destinations, options, transform,
                cancel);
        }

        /** Exports distinct selected indices in caller order to separate still destinations. */
        public async void encode_indexed_sequence (ImageDocument document, int[] indices,
            File[] destinations, ExportOptions options, RenderOptions? transform = null,
            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            settings.validate ();
            if (settings.has_sequence_policy ()) {
                throw new ImageError.EXPORT ("Timing policies require animation export");
            }
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            var total = document.animated ? document.frame_count : document.page_count;
            if (indices.length != destinations.length || indices.length < 1 ||
                indices.length > EncoderFormat.MAX_INCREMENTAL_IMAGES) {
                throw new IOError.INVALID_ARGUMENT ("Invalid indexed export length");
            }
            var selected = new int[indices.length];
            var seen = new Gee.HashSet<int> ();
            for (var index = 0; index < selected.length; index++) {
                var value = indices[index];
                if (value < 0 || value >= total || !seen.add (value)) {
                    throw new IOError.INVALID_ARGUMENT ("Invalid or duplicate selected index");
                }
                selected[index] = value;
            }
            var targets = new File[destinations.length];
            for (var index = 0; index < targets.length; index++) {
                targets[index] = destinations[index];
                if (targets[index].equal (document.source.file)) {
                    throw new IOError.INVALID_ARGUMENT ("Choose separate sequence destinations");
                }
                for (var previous = 0; previous < index; previous++) {
                    if (targets[index].equal (targets[previous])) {
                        throw new IOError.INVALID_ARGUMENT ("Duplicate sequence destination");
                    }
                }
            }
            var stop = cancel ?? new Cancellable ();
            yield document.verify_export_source (stop);
            sequence_progress (targets[0], 0, targets.length, "staging");
            for (var index = 0; index < targets.length; index++) {
                stop.set_error_if_cancelled ();
                yield encode_selected (document.source, targets[index], settings, recipe, stop,
                    document, selected[index]);
                sequence_progress (targets[0], index + 1, targets.length,
                    index + 1 == targets.length ? "complete" : "publishing");
            }
        }

        /** Converts a timed range to GIF, WebP, APNG, AVIF, JPEG XL or HEIF. */
        public async void encode_animation (ImageDocument document, File destination,
                                            int first_frame, int frame_count,
                                            ExportOptions options, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            if (settings.format == "apng") {
                settings.format = "png";
            }
            if (!document.animated ||
                !EncoderFormat.lookup (settings.format).supports_animation ()) {
                throw new ImageError.EXPORT ("Animation requires a timed source and encoder");
            }
            yield encode_container (document, destination, first_frame, frame_count, settings,
                transform, cancel);
        }

        /** Combines consecutive pages or frames into one untimed image collection. */
        public async void encode_multipage (ImageDocument document, File destination,
                                            int first_index, int page_count,
                                            ExportOptions options, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            if (!EncoderFormat.lookup (settings.format).supports_multipage ()) {
                throw new ImageError.EXPORT ("The format does not support image collections");
            }
            yield encode_container (document, destination, first_index, page_count, settings,
                transform, cancel, true);
        }

        /** Owns the full sequence transaction, including the original source pin. */
        private async void encode_container (ImageDocument document, File destination,
                                             int first, int count, ExportOptions settings,
                                             RenderOptions? transform, Cancellable? cancel,
                                             bool pages = false) throws Error {
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            var capability = EncoderFormat.lookup (settings.format);
            if (pages) {
                capability.validate_collection (settings, document.hdr);
            } else {
                capability.validate_animation (settings, document.hdr);
            }
            if (settings.retain_page_metadata && (!pages || document.animated ||
                document.mime_type != "image/tiff")) {
                throw new ImageError.EXPORT ("Page metadata retention requires a TIFF page source");
            }
            var heif_items = pages && (capability.kind == EncoderKind.HEIF ||
                capability.kind == EncoderKind.AVIF);
            var apng_mastering = document.animated && document.mime_type == "image/apng" &&
                document.decoder == "apng-native";
            var item_mastering = heif_items && !document.animated &&
                document.decoder == "libheif-collection";
            if (settings.retain_hdr_mastering && (!document.hdr ||
                (pages && !heif_items) || (!apng_mastering && !item_mastering))) {
                throw new ImageError.EXPORT ("Mastering retention requires native HDR APNG or items");
            }
            var collection = pages && capability.uses_collection_writer ();
            var linear_pages = pages && (capability.kind == EncoderKind.TIFF ||
                capability.kind == EncoderKind.EXR) && !capability.is_direct_hdr (settings);
            var resolved = capability.resolve (settings, document.hdr);
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            var loops = pages ? 0 : settings.sequence_loop_count >= 0 ?
                settings.sequence_loop_count : document.loop_count;
            if (loops < 0 || loops > 65535) {
                throw new ImageError.EXPORT ("Invalid animation loop count");
            }
            validate_range (first, count, document.animated ? document.frame_count :
                document.page_count, 2, capability.kind == EncoderKind.ICNS ? 7 :
                    capability.sequence_image_limit ());
            if (!pages && ((int64) document.width * document.height >
                capability.animation_frame_pixel_limit () ||
                (int64) document.width * document.height * count >
                capability.sequence_pixel_limit ())) {
                throw new ImageError.MEMORY ("Animation source exceeds the total pixel budget");
            }
            if (destination.equal (document.source.file)) {
                throw new IOError.INVALID_ARGUMENT ("Choose a separate sequence destination");
            }
            var stop = cancel ?? new Cancellable ();
            yield document.verify_export_source (stop);
            void* protected_source = null;
            string? staging = null;
            string? output = null;
            try {
                if (document.source.file.is_native ()) {
                    protected_source = yield prepare_export (document.source.file,
                        destination, stop);
                }
                yield document.verify_export_source (stop);
                var range_available = yield require_animation_encoder (capability.id, pages,
                    resolved.hdr, settings, stop);
                sequence_progress (destination, 0, count, "staging");
                stop.set_error_if_cancelled ();
                if (!pages && range_available && !settings.requires_extended_hdr_protocol () &&
                    !settings.retain_hdr_mastering &&
                    document.animated &&
                    document.decoder == "apng-native") {
                    staging = yield stage_apng_range (document, first, count, settings, recipe,
                        protected_source, stop);
                    sequence_progress (destination, count, count, "staging");
                } else {
                    var directory = DirUtils.make_tmp ("majoris-image-animation-XXXXXX");
                    staging = Path.build_filename (directory, "sequence");
                    yield stage_animation (document, first, count, staging,
                        settings, resolved, recipe, capability, loops, protected_source,
                        destination, stop, pages);
                }
                var normalized = new ExportOptions ();
                normalized.format = capability.id;
                normalized.bit_depth = resolved.bit_depth;
                normalized.dynamic_range = resolved.hdr ? "hdr" : "sdr";
                normalized.profile = resolved.hdr ?
                    (linear_pages ? "linear-srgb" : "rec2020") : "srgb";
                normalized.metadata = settings.retain_page_metadata ? settings.metadata : "remove-all";
                normalized.retain_page_metadata = settings.retain_page_metadata;
                normalized.retain_hdr_mastering = settings.retain_hdr_mastering;
                normalized.quality = settings.quality;
                normalized.lossless = settings.lossless;
                normalized.compression = settings.compression;
                if (resolved.hdr && !linear_pages) {
                    normalized.hdr_representation = capability.representation (settings);
                    normalized.reference_white_nits = settings.reference_white_nits;
                    normalized.peak_luminance_nits = settings.peak_luminance_nits;
                    normalized.hdr_gamut_policy = settings.hdr_gamut_policy;
                    normalized.mastering_display = settings.mastering_display;
                    normalized.mastering_min_nits = settings.mastering_min_nits;
                    normalized.mastering_max_nits = settings.mastering_max_nits;
                    normalized.max_cll_nits = settings.max_cll_nits;
                    normalized.max_fall_nits = settings.max_fall_nits;
                }
                sequence_progress (destination, count, count, "encoding");
                stop.set_error_if_cancelled ();
                output = yield worker.run (File.new_for_path (staging), "export-animation",
                    null, stop, 0, null, normalized, false, null,
                    collection ? "collection" :
                        capability.uses_sequence_writer () ? "sequence" : "animation");
                yield document.verify_export_source (stop);
                sequence_progress (destination, count, count, "publishing");
                yield document.verify_export_source (stop);
                var payload = yield transfer_output (output + "." + capability.id, destination,
                    protected_source, MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield document.verify_export_source (stop);
                    yield publish_non_native_async (destination, payload, stop);
                }
                sequence_progress (destination, count, count, "complete");
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                if (staging != null) {
                    WorkerClient.cleanup (staging);
                }
                release_export_source (protected_source);
            }
        }

        /** Rejects invalid or excessive ranges before any destination is modified. */
        private static void validate_range (int first, int count, int total, int minimum,
                                            int maximum = EncoderFormat.MAX_SEQUENCE_IMAGES)
                                            throws Error {
            if (first < 0 || count < minimum || count > maximum ||
                first >= total || count > total - first) {
                throw new IOError.INVALID_ARGUMENT ("Image sequence range is outside its limits");
            }
        }

        /** Opens an actual frame or page, including compositing through the APNG decoder. */
        private static async ImageDocument select_index (ImageDocument document, int index,
                                                         Cancellable stop) throws Error {
            yield document.verify_export_source (stop);
            return yield document.open_preview_index (index, 1, stop);
        }

        /** Rejects new gain-map profiles before staging when the worker cannot author them. */
        private async void require_gain_map_profile (ExportOptions settings, Cancellable stop)
                                                    throws Error {
            if (!settings.uses_extended_gain_map_profile ()) {
                return;
            }
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            if (!parser.get_root ().get_object ().get_boolean_member_with_default (
                settings.uses_hlg_gain_map_profile () ? "jxl-gain-map-hlg" :
                    "jxl-gain-map-profiles", false)) {
                throw new ImageError.CODEC_MISSING (
                    "Update the worker for JPEG XL gain-map profiles");
            }
        }

        /** Confirms that the installed worker advertises the selected container operation. */
        private async bool require_animation_encoder (string id, bool pages, bool hdr,
                                                      ExportOptions settings, Cancellable stop) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            var root = parser.get_root ().get_object ();
            if (!root.get_boolean_member_with_default ("incremental-sequence", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for incremental export");
            }
            if (settings.requires_extended_hdr_protocol () &&
                !root.get_boolean_member_with_default ("extended-sequence-hdr", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for extended sequence HDR");
            }
            var heif_items = pages && (id == "heif" || id == "avif");
            if (heif_items && (settings.requires_extended_hdr_protocol () ||
                settings.retain_hdr_mastering)) {
                if (!root.get_boolean_member_with_default ("heif-collection-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for HEIF item HDR metadata");
                }
            } else {
                if (settings.has_hdr_metadata () &&
                    !root.get_boolean_member_with_default (id == "avif" ?
                        "avif-sequence-content-light" : "apng-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for sequence HDR metadata");
                }
                if (settings.retain_hdr_mastering &&
                    !root.get_boolean_member_with_default ("apng-source-mastering", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for APNG mastering retention");
                }
            }
            var entries = root.get_array_member ("encoders");
            for (uint index = 0; index < entries.get_length (); index++) {
                var entry = entries.get_object_element (index);
                var mode = entry.get_object_member (pages ? "multipage" : "animation");
                var hdr_available = pages ? mode.get_boolean_member_with_default ("hdr-available",
                    id == "tiff" && entry.get_object_member ("hdr")
                        .get_boolean_member ("available")) :
                    mode.get_boolean_member_with_default ("direct-hdr-available", false);
                if (pages && hdr && EncoderFormat.lookup (id).is_direct_hdr (settings)) {
                    hdr_available = mode.get_boolean_member_with_default ("direct-hdr-available", false);
                }
                if (entry.get_string_member ("id") == id &&
                    mode.get_boolean_member ("available") && (hdr ? hdr_available :
                    !pages || mode.get_boolean_member_with_default ("sdr-available", true))) {
                    return root.get_boolean_member_with_default ("apng-range", false);
                }
            }
            throw new ImageError.CODEC_MISSING ("The selected container encoder is unavailable");
        }

        /** Stages a native APNG range in one worker and checks its source identity manifest. */
        private async string stage_apng_range (ImageDocument document, int first, int count,
                                               ExportOptions settings, RenderOptions recipe,
                                               void* protected_source, Cancellable stop)
                                               throws Error {
            var request = document.export_decode_options ();
            request.page = first;
            request.sequence_frames = count;
            request.source_hdr = document.hdr ? 1 : 0;
            var path = yield worker.run (document.source.file, "export-apng-range", recipe,
                stop, 0, request, settings, false, protected_source, "range");
            try {
                var parser = new Json.Parser ();
                parser.load_from_data (yield WorkerClient.read_text (path + ".json", stop));
                var root = parser.get_root ();
                if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid APNG range manifest");
                }
                var manifest = root.get_object ();
                foreach (var key in new string[] { "staged-count", "source-count", "source-loops",
                    "source-hdr" }) {
                    var value = manifest.get_member (key);
                    if (value == null || value.get_value_type () !=
                        (key == "source-hdr" ? typeof (bool) : typeof (int64))) {
                        throw new ImageError.INVALID_RESPONSE ("Incomplete APNG range manifest");
                    }
                }
                if (manifest.get_int_member ("staged-count") != count ||
                    manifest.get_int_member ("source-count") != document.frame_count ||
                    manifest.get_int_member ("source-loops") != document.loop_count ||
                    manifest.get_boolean_member ("source-hdr") != document.hdr) {
                    throw new ImageError.INVALID_RESPONSE ("APNG range source changed");
                }
                yield document.verify_export_source (stop);
                return path;
            } catch (Error error) {
                WorkerClient.cleanup (path);
                throw error;
            }
        }

        /** Writes a bounded IAS1 stream of normalized PNG, TIFF, or OpenEXR images. */
        private async void stage_animation (ImageDocument document, int first, int count,
                                            string path, ExportOptions settings,
                                            ExportOptions resolved, RenderOptions recipe,
                                            EncoderFormat capability, int loops,
                                            void* protected_source,
                                            File destination, Cancellable stop, bool pages)
                                            throws Error {
            var file = File.new_for_path (path);
            var storage = yield file.create_async (FileCreateFlags.PRIVATE, Priority.DEFAULT, stop);
            var stream = new DataOutputStream (storage);
            var still = capability.sequence_still_settings (settings, resolved, pages);
            int64 total_bytes = 12;
            int64 total_pixels = 0;
            ImageSource? staged = null;
#if HAVE_GLYCIN
            GlycinFrameCursor? cursor = null;
#endif
            var fallback = document.animated && document.mime_type == "image/apng" &&
                document.decoder != "apng-native";
            try {
                // Non-native inputs and composited APNG share one private snapshot for
                // the complete range. Native worker requests bind the original pinned inode.
                if (fallback || protected_source == null) {
                    var input = protected_source != null ? pinned_file (protected_source)
                        : document.source.file;
                    staged = yield snapshot_source (input, stop);
                    yield document.verify_export_source (stop);
                }
                stream.put_uint32 (EncoderFormat.ANIMATION_MAGIC, stop);
                stream.put_uint32 ((uint32) count, stop);
                stream.put_uint32 ((uint32) loops, stop);
                for (var offset = 0; offset < count; offset++) {
                    yield document.verify_export_source (stop);
                    var request = document.export_decode_options ();
                    request.page = first + offset;
                    string? frame_output = null;
                    ImageProbe probe;
                    try {
                        if (fallback) {
#if HAVE_GLYCIN
                            ImageDocument decoded;
                            frame_output = yield encode_fallback_pixels (staged, request,
                                document.probe, cursor, still, recipe, stop,
                                new ImageError.CODEC_MISSING ("APNG requires Glycin"), out decoded);
                            cursor = decoded.glycin_cursor;
                            probe = decoded.probe;
                            if (decoded.frame != request.page) {
                                throw new ImageError.INVALID_RESPONSE ("Wrong fallback frame");
                            }
#else
                            throw new ImageError.CODEC_MISSING ("APNG requires Glycin");
#endif
                        } else {
                            var input = staged != null ? staged.file : document.source.file;
                            frame_output = yield worker.run (input, "export-sequence-frame", recipe,
                                stop, 0, request, still, false, protected_source,
                                document.animated ? "frame" : "page");
                            probe = ImageProbe.deserialize (yield WorkerClient.read_text (
                                frame_output, stop));
                        }
                        if (probe.animated != document.animated ||
                            probe.pages != (document.animated ? document.frame_count :
                                document.page_count) ||
                            settings.output_hdr (probe.hdr) != resolved.hdr ||
                            (!pages && settings.sequence_loop_count == -1 &&
                             probe.loop_count != document.loop_count)) {
                            throw new ImageError.EXPORT ("Inconsistent source range or loop count");
                        }
                        int64 duration_us = probe.frame_duration_us > 0 ? probe.frame_duration_us :
                            (int64) probe.frame_duration_ms * 1000;
                        int64 duration_ms = pages ? 0 :
                            capability.sequence_delay (duration_us, settings);
                        int64 frame_pixels = (int64) probe.width * probe.height;
                        total_pixels += frame_pixels;
                        if (frame_pixels > (pages ? EncoderFormat.MAX_ANIMATION_PIXELS :
                            capability.animation_frame_pixel_limit ()) ||
                            total_pixels > capability.sequence_pixel_limit ()) {
                            throw new ImageError.MEMORY ("Sequence source exceeds the pixel budget");
                        }
                        // The native transfer pins and validates the worker output. No second
                        // complete encoded frame buffer or intermediate publication is needed.
                        var limit = int64.min (EncoderFormat.MAX_FRAME_BYTES,
                            capability.sequence_byte_limit () - total_bytes - 8);
                        total_bytes += 8 + (yield WorkerClient.append_sequence_frame (
                            frame_output + "." + still.format, stream, limit,
                            (uint32) duration_ms, stop));
                    } finally {
                        if (frame_output != null) {
                            WorkerClient.cleanup (frame_output);
                        }
                    }
                    sequence_progress (destination, offset + 1, count, "staging");
                    stop.set_error_if_cancelled ();
                }
                yield stream.close_async (Priority.DEFAULT, stop);
            } finally {
                if (!stream.is_closed ()) {
                    try {
                        yield stream.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close animation staging stream: %s", error.message);
                    }
                }
            }
        }

        /** Owns one export transaction for the default image or a verified document index. */
        private async void encode_selected (ImageSource source, File destination,
                                            ExportOptions options, RenderOptions? transform,
                                            Cancellable? cancel, ImageDocument? selection,
                                            int selected_index = -1) throws Error {
            // Freeze the validated options before yielding to source preflight. The worker
            // request and publication suffix must refer to the same settings.
            var settings = options.snapshot ();
            settings.validate ();
            if (settings.has_sequence_policy ()) {
                throw new ImageError.EXPORT ("Timing policies require animation export");
            }
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            if (source.file.equal (destination)) {
                throw new IOError.INVALID_ARGUMENT ("Choose a separate destination for image export");
            }
            var stop = cancel ?? new Cancellable ();
            yield require_gain_map_profile (settings, stop);
            DecodeOptions? request = selection != null ? selection.export_decode_options () : null;
            if (selected_index >= 0) {
                if (request == null || selection == null || selected_index >=
                    (selection.animated ? selection.frame_count : selection.page_count)) {
                    throw new IOError.INVALID_ARGUMENT ("Image index is outside the document");
                }
                request.page = selected_index;
            }
            var selection_kind = selection == null ? "none" : selection.animated ? "frame" : "page";
            if (selection != null) {
                if (selection.timed_sequence && !selection.animated) {
                    throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
                }
                if (EncoderFormat.lookup (settings.format).is_coefficient_export (settings) &&
                    (selection.animated || selection.page_count != 1 || selection.page != 0)) {
                    throw new ImageError.EXPORT (
                        "JPEG coefficient export requires a single original JPEG image");
                }
                yield selection.verify_export_source (stop);
            }
            // Own the pin until worker execution, transfer, and publication have finished.
            void* protected_source = null;
            string? output = null;
            try {
                if (source.file.is_native ()) {
                    int64 started = OperationProfile.begin ();
                    try {
                        protected_source = yield prepare_export (source.file, destination, stop);
                    } finally {
                        OperationProfile.record ("export-preflight", started);
                    }
                }
                stop.set_error_if_cancelled ();
                if (selection != null) {
                    yield selection.verify_export_source (stop);
                }
                try {
                    output = yield worker.run (source.file, "export", recipe, stop, 0, request,
                        settings, false, protected_source, selection_kind);
                } catch (Error error) {
                    if (!(error is ExportSourceError.CODEC_MISSING) &&
                        !(error is ExportSourceError.UNSUPPORTED)) {
                        throw error;
                    }
                    Error original = (error is ExportSourceError.CODEC_MISSING)
                        ? (Error) new ImageError.CODEC_MISSING ("%s", error.message)
                        : new ImageError.UNSUPPORTED ("%s", error.message);
                    // Only the fallback path needs a selected document for its provenance.
                    var fallback_selection = selection;
                    if (selected_index >= 0 && selection != null) {
                        fallback_selection = yield select_index (selection, selected_index, stop);
                    }
                    output = yield encode_fallback (source, protected_source, settings,
                        recipe, stop, original, fallback_selection);
                }
                if (selection != null) {
                    yield selection.verify_export_source (stop);
                }
                var extension = settings.format == "uhdr" ? "jpg" : settings.format;
                int64 started = OperationProfile.begin ();
                try {
                    var payload = yield transfer_output (output + "." + extension, destination,
                        protected_source, MAX_EXPORT_BYTES, stop);
                    // Null means native publication completed. Bytes are validated for GIO.
                    if (payload != null) {
                        if (selection != null) {
                            yield selection.verify_export_source (stop);
                        }
                        yield publish_non_native_async (destination, payload, stop);
                    }
                } finally {
                    OperationProfile.record ("export-transfer", started);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                release_export_source (protected_source);
            }
        }
    }
}
