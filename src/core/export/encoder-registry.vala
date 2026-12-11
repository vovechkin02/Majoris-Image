namespace ImageKit {
#if PRIVATE_CODEC_TESTS
    /** Coordinates encoding, source protection, and safe destination publication. */
    public sealed class EncoderRegistry : Object {
#else
    /** Coordinates encoding, source protection, and safe destination publication. */
    internal sealed class EncoderRegistry : Object {
#endif
        private WorkerClient worker = new WorkerClient ();

        /** Reports sequence staging and publication on the calling main context.
         * The destination (first destination for a batch) identifies the transaction;
         * completed counts staged images or published stills. Only "complete" means
         * the entire requested range has been published.
         */
        public signal void sequence_progress (File destination, int completed, int total,
                                               string phase);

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
                return EncoderCatalog.describe (response);
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Stages the pinned source and encodes full-resolution fallback pixels in isolation. */
        private async string encode_fallback (ImageSource source, void* protected_source,
                                              EncoderSettings settings, RenderOptions recipe,
                                              Cancellable stop, Error original,
                                              ImageDocument? selection) throws Error {
#if HAVE_GLYCIN
            // Coefficient transforms must never degrade to pixel re-encoding.
            var capability = settings.descriptor ();
            if (capability.is_coefficient_export (settings) ||
                (settings.format == "exr" && settings.compression == "source-channels") ||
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
            var input = protected_source != null ? ExportTransaction.pinned_file (protected_source) : source.file;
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
                                                     EncoderSettings settings, RenderOptions recipe,
                                                     Cancellable stop, Error original,
                                                     out ImageDocument decoded) throws Error {
            decoded = null;
            request.preview_size = 0;
            recipe.validate ();
            var remaining = recipe.copy ();
            remaining.crop_x = remaining.crop_y = 0;
            remaining.crop_width = remaining.crop_height = 1;
            FileIOStream storage;
            var pixels = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-export-pixels-XXXXXX", out storage));
            try {
                var document = yield GlycinFallback.open (staged, request, stop, original,
                    120, animation, recipe, false, cursor, storage.output_stream);
                verify_source_color_policy (document, settings);
                yield storage.close_async (Priority.DEFAULT, stop);
                var buffer_options = new DecodeOptions ();
                buffer_options.source_hdr = document.hdr ? 1 : 0;
                var output = yield worker.run (pixels.file, "export-staged", remaining, stop, 0,
                    buffer_options, settings, false, null, ExportSelection.NONE, staged.file);
                decoded = document;
                return output;
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        yield storage.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close fallback pixel storage: %s", error.message);
                    }
                }
            }
        }
#endif

#if PRIVATE_CODEC_TESTS
        /**
         * Encodes a decoded media frame using the same isolated still-image pipeline.
         * Media supplies canonical linear pixels, not an encoded video or source metadata.
         * Requires explicit metadata removal and the 203-nit working reference-white contract.
         * Video timing is not written to the still; the caller retains the frame descriptor.
         * Omitted options infer a fidelity-first format from the destination basename.
         */
        public async void encode_media_frame (MediaFrame frame, File destination,
                                             ExportOptions? options = null, RenderOptions? transform = null,
                                             Cancellable? cancel = null) throws Error {
            yield encode_pixels (frame.pixels, frame.hdr, destination,
                options != null ? EncoderSettings.from_legacy (options) :
                    EncoderSettings.for_destination (destination), transform, cancel);
        }
#endif

        /** Shares the existing isolated canonical-pixel export path with ordinary image buffers. */
        internal async void encode_pixels (PixelBuffer pixels, bool hdr, File destination,
                                           EncoderSettings options, RenderOptions? transform,
                                           Cancellable? cancel, bool editable = false) throws Error {
            var settings = options.snapshot ();
            var metadata = editable ? pixels.editable_metadata : null;
            pixels.color_provenance.require_export (
                settings.color_profile () == EncoderColorProfile.SOURCE);
            if (editable) {
                settings = plan_editable (settings, hdr, metadata);
            } else if (settings.uses_conversion_policy ()) {
                settings.validate ();
                settings = settings.descriptor ().plan_conversion (settings,
                    hdr, false, false, EncoderColorProfile.SRGB, true, true);
            }
            var recipe = validate_media_export (settings, transform, metadata != null);
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            yield require_export_profile (settings, stop);
            var input = yield WorkerClient.stage_pixels (pixels, stop);
            yield encode_media_input (input, hdr, destination, settings, recipe, stop, false, metadata);
        }

        /** Encodes a bounded file-backed snapshot of a mutable raster or rectangle. */
        internal async void encode_mutable (MutablePixelBuffer buffer, PixelRegion region,
                                            File destination, EncoderSettings options,
                                            Cancellable? cancel) throws Error {
            var settings = options.snapshot ();
            bool hdr = buffer.dynamic_range == ImageDynamicRange.HDR;
            buffer.color_provenance.require_export (
                settings.color_profile () == EncoderColorProfile.SOURCE);
            var metadata = buffer.editable_metadata;
            settings = plan_editable (settings, hdr, metadata);
            var recipe = validate_media_export (settings, null, metadata != null);
            var stop = cancel ?? new Cancellable ();
            var input = yield WorkerClient.stage_mutable_pixels (buffer, region, stop);
            yield require_export_profile (settings, stop);
            yield encode_media_input (input, hdr, destination, settings, recipe, stop, true, metadata);
        }

        /** Resolves ordinary editable conversion without claiming metadata on fresh pixels. */
        private static EncoderSettings plan_editable (owned EncoderSettings settings, bool hdr,
                                                       EditableMetadata? metadata) throws Error {
            settings.validate ();
            if (metadata == null) {
                settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            if (settings.uses_conversion_policy ()) {
                settings = settings.descriptor ().plan_conversion (settings, hdr, false, false,
                    metadata != null ? metadata.profile : EncoderColorProfile.SRGB, metadata == null, true);
            }
            // Only the existing verified descriptive adapters may receive imported tags.
            if (settings.metadata_mode () != ExportMetadataMode.COMPATIBLE ||
                !settings.descriptor ().supports_descriptive_metadata (settings, settings.output_hdr (hdr))) {
                settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            return settings;
        }

#if PRIVATE_CODEC_TESTS
        /** Encodes a file-backed canonical frame; omitted options infer a fidelity-first format. */
        public async void encode_media_source (MediaFrameSource frame, File destination,
                                               ExportOptions? options = null, RenderOptions? transform = null,
                                               Cancellable? cancel = null) throws Error {
            yield encode_media_source_typed (frame, destination,
                options != null ? EncoderSettings.from_legacy (options) : null, transform, cancel);
        }
#endif

        /** Executes the encode media source operation using typed processing settings. */
        internal async void encode_media_source_typed (MediaFrameSource frame, File destination,
                                               EncoderSettings? options = null, RenderOptions? transform = null,
                                               Cancellable? cancel = null) throws Error {
            var settings = (options ?? EncoderSettings.for_destination (destination)).snapshot ();
            if (settings.uses_conversion_policy ()) {
                settings.validate ();
                settings = settings.descriptor ().plan_conversion (settings,
                    frame.hdr, false, false, EncoderColorProfile.SRGB, true, true);
            }
            var recipe = validate_media_export (settings, transform);
            var stop = cancel ?? new Cancellable ();
            yield require_export_profile (settings, stop);
            yield encode_media_input (frame.source, frame.hdr, destination, settings, recipe,
                stop, true);
        }

        /** Freezes and validates the common media still-export policy before staging. */
        private static RenderOptions validate_media_export (EncoderSettings settings,
                                                            RenderOptions? transform, bool editable = false) throws Error {
            settings.validate ();
            var capability = settings.descriptor ();
            if ((settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                !(editable && settings.metadata_mode () == ExportMetadataMode.COMPATIBLE)) || settings.has_sequence_policy () ||
                capability.is_coefficient_export (settings) || settings.reference_white_nits != WorkingColor.REFERENCE_WHITE_NITS) {
                throw new ImageError.EXPORT (
                    "Media-frame export requires removed metadata and 203-nit reference white");
            }
            transform?.validate ();
            return (transform ?? new RenderOptions ()).copy ();
        }

        /** Publishes a validated in-memory or file-backed media transport through the worker. */
        private async void encode_media_input (ImageSource input, bool hdr, File destination,
                                                EncoderSettings settings, RenderOptions recipe,
                                                Cancellable stop, bool staged,
                                                EditableMetadata? metadata = null) throws Error {
            var request = new DecodeOptions ();
            request.source_hdr = hdr ? 1 : 0;
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield ExportTransaction.prepare_export (input.file, destination, stop);
                ImageSource? metadata_source = null;
                if (metadata != null) {
                    metadata_source = yield ImageSource.from_bytes (metadata.payload, stop);
                }
                output = yield worker.run (input.file, metadata_source != null ? "export-editable" :
                    staged ? "export-media-source" : "export-media-frame", recipe, stop, 0,
                    request, settings, false, protected_source, ExportSelection.NONE,
                    metadata_source != null ? metadata_source.file : null);
                var extension = settings.output_extension ();
                var payload = yield ExportTransaction.transfer_output (output + "." + extension, destination,
                    protected_source, ExportTransaction.MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield publish_non_native_async (destination, payload, stop);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                ExportTransaction.release_export_source (protected_source);
            }
        }

#if PRIVATE_CODEC_TESTS
        /**
         * Returns the concrete still-export settings for a fidelity conversion of a document.
         * Applications can inspect the encoder, range, precision, profile and metadata
         * policy before saving. The original request is not modified. This is a policy plan,
         * not a promise that a particular codec, profile or set of pixels can be encoded.
         */
        public ExportOptions plan_conversion (ImageDocument document, ExportOptions options) throws Error {
            return plan_conversion_typed (document, EncoderSettings.from_legacy (options)).to_legacy ();
        }
#endif

        /** Executes the plan conversion operation using typed processing settings. */
        internal EncoderSettings plan_conversion_typed (ImageDocument document, EncoderSettings options)
                                             throws Error {
            var settings = options.snapshot ();
            settings.validate ();
            if (!settings.uses_conversion_policy ()) {
                throw new ImageError.EXPORT ("A fidelity conversion policy is required");
            }
            verify_source_color_policy (document, settings);
            return settings.descriptor ().plan_conversion (settings,
                document.hdr, false, false, conversion_profile (document), false, document.has_alpha,
                !document.animated && document.page_count > 1, document.source_bit_depth,
                has_signaled_hdr (document));
        }

        /** Applies the same interpretation policy before planning or staging fallback exports. */
        private static void verify_source_color_policy (ImageDocument document,
                                                        EncoderSettings settings) throws Error {
            document.preview.color_provenance.require_export (
                settings.color_profile () == EncoderColorProfile.SOURCE);
        }

        /** Identifies explicit HDR transfer signaling independently of measured highlights. */
        private static bool has_signaled_hdr (ImageDocument document) throws Error {
            if (!document.hdr) {
                return false;
            }
            if (document.probe.gain_map) {
                return true;
            }
            var parser = new Json.Parser ();
            parser.load_from_data (document.metadata.json);
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RESPONSE ("Invalid source color metadata");
            }
            var node = root.get_object ().get_member ("colour");
            if (node == null || node.get_node_type () != Json.NodeType.OBJECT) {
                return false;
            }
            var transfer = node.get_object ().get_string_member_with_default ("transfer", "");
            return transfer == "PQ / ST 2084" || transfer == "HLG";
        }

        /** Selects a truthful RGB output profile when the source is not an RGB ICC image. */
        internal static EncoderColorProfile conversion_profile (ImageDocument document) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (document.metadata.json);
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RESPONSE ("Invalid source color metadata");
            }
            var color_node = root.get_object ().get_member ("colour");
            Json.Object? color = null;
            if (color_node != null && color_node.get_node_type () == Json.NodeType.OBJECT) {
                color = color_node.get_object ();
            }
            return EncoderColorProfile.for_source_details (color, document.hdr);
        }

#if PRIVATE_CODEC_TESTS
        /** Encodes the default source image as a still; omitted options infer a fidelity-first format. */
        public async void encode (ImageSource source, File destination, ExportOptions? options = null,
                                  RenderOptions? transform = null, Cancellable? cancel = null) throws Error {
            yield encode_typed (source, destination,
                options != null ? EncoderSettings.from_legacy (options) : null, transform, cancel);
        }
#endif

        /** Executes the encode operation using typed processing settings. */
        internal async void encode_typed (ImageSource source, File destination, EncoderSettings? options = null,
                                  RenderOptions? transform = null, Cancellable? cancel = null)
                                  throws Error {
            var settings = options ?? EncoderSettings.for_destination (destination);
            yield encode_selected (source, destination, settings, transform, cancel, null);
        }

#if PRIVATE_CODEC_TESTS
        /**
         * Exports the selected document page or fully composited animation frame as a still.
         * Re-decodes original-resolution pixels, not the document's preview. The source must
         * still match the opened document. Unsupported selections fail without publishing.
         * Omitted options infer a fidelity-first format from the destination basename.
         */
        public async void encode_document (ImageDocument document, File destination,
                                           ExportOptions? options = null, RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            yield encode_document_typed (document, destination,
                options != null ? EncoderSettings.from_legacy (options) : null, transform, cancel);
        }
#endif

        /** Executes the encode document operation using typed processing settings. */
        internal async void encode_document_typed (ImageDocument document, File destination,
                                           EncoderSettings? options = null, RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            var settings = options ?? EncoderSettings.for_destination (destination);
            yield encode_selected (document.source, destination, settings, transform, cancel, document);
        }

#if PRIVATE_CODEC_TESTS
        /**
         * Converts an entire document rather than extracting its selected still.
         * Timed images retain their sequence, and multipage images retain their pages.
         * An incompatible destination fails instead of silently flattening the source.
         * Omitted options infer a fidelity-first format from the destination basename.
         */
        public async void encode_complete_document (ImageDocument document, File destination,
                                                    ExportOptions? options = null,
                                                    Cancellable? cancel = null) throws Error {
            yield encode_complete_document_typed (document, destination,
                options != null ? EncoderSettings.from_legacy (options) : null, cancel);
        }
#endif

        /** Executes the encode complete document operation using typed processing settings. */
        internal async void encode_complete_document_typed (ImageDocument document, File destination,
                                                    EncoderSettings? options = null,
                                                    Cancellable? cancel = null) throws Error {
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            var settings = options ?? EncoderSettings.for_destination (destination);
            if (document.animated) {
                yield encode_animation_typed (document, destination, 0, document.frame_count, settings,
                    null, cancel);
            } else if (document.page_count > 1) {
                yield encode_multipage_typed (document, destination, 0, document.page_count, settings,
                    null, cancel);
            } else {
                yield encode_document_typed (document, destination, settings, null, cancel);
            }
        }

#if PRIVATE_CODEC_TESTS
        /**
         * Exports a consecutive frame or page range to caller-provided destinations.
         * Each still is independently published; cancellation or failure leaves earlier
         * successful outputs intact. No animation timing is embedded in the still files.
         */
        public async void encode_sequence (ImageDocument document, int first_index,
                                           File[] destinations, ExportOptions options,
                                           RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            yield encode_sequence_typed (document, first_index, destinations,
                EncoderSettings.from_legacy (options), transform, cancel);
        }
#endif

#if PRIVATE_CODEC_TESTS
        /** Executes the encode sequence operation using typed processing settings. */
        internal async void encode_sequence_typed (ImageDocument document, int first_index,
                                           File[] destinations, EncoderSettings options,
                                           RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            var total = document.animated ? document.frame_count : document.page_count;
            validate_range (first_index, destinations.length, total, 1,
                EncoderFormat.MAX_INCREMENTAL_IMAGES);
            var indices = new int[destinations.length];
            for (var index = 0; index < indices.length; index++) {
                indices[index] = first_index + index;
            }
            yield encode_indexed_sequence_typed (document, indices, destinations, options, transform,
                cancel);
        }
#endif

#if PRIVATE_CODEC_TESTS
        /** Exports distinct selected indices in caller order to separate still destinations. */
        public async void encode_indexed_sequence (ImageDocument document, int[] indices,
            File[] destinations, ExportOptions options, RenderOptions? transform = null,
            Cancellable? cancel = null) throws Error {
            yield encode_indexed_sequence_typed (document, indices, destinations,
                EncoderSettings.from_legacy (options), transform, cancel);
        }
#endif

#if PRIVATE_CODEC_TESTS
        /** Executes the encode indexed sequence operation using typed processing settings. */
        internal async void encode_indexed_sequence_typed (ImageDocument document, int[] indices,
            File[] destinations, EncoderSettings options, RenderOptions? transform = null,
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
#endif

#if PRIVATE_CODEC_TESTS
        /** Converts a timed range; omitted options infer a fidelity-first format. */
        public async void encode_animation (ImageDocument document, File destination,
                                            int first_frame, int frame_count,
                                            ExportOptions? options = null, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            yield encode_animation_typed (document, destination, first_frame, frame_count,
                options != null ? EncoderSettings.from_legacy (options) : null, transform, cancel);
        }
#endif

        /** Executes the encode animation operation using typed processing settings. */
        internal async void encode_animation_typed (ImageDocument document, File destination,
                                            int first_frame, int frame_count,
                                            EncoderSettings? options = null, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = (options ?? EncoderSettings.for_destination (destination)).snapshot ();
            if (settings.format == "apng") {
                settings.format = "png";
            }
            if (!document.animated ||
                !settings.descriptor ().supports_animation ()) {
                throw new ImageError.EXPORT ("Animation requires a timed source and encoder");
            }
            yield encode_container (document, destination, first_frame, frame_count, settings,
                transform, cancel);
        }

#if PRIVATE_CODEC_TESTS
        /** Combines consecutive images into an untimed collection; omitted options infer the format. */
        public async void encode_multipage (ImageDocument document, File destination,
                                            int first_index, int page_count,
                                            ExportOptions? options = null, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            yield encode_multipage_typed (document, destination, first_index, page_count,
                options != null ? EncoderSettings.from_legacy (options) : null, transform, cancel);
        }
#endif

        /** Executes the encode multipage operation using typed processing settings. */
        internal async void encode_multipage_typed (ImageDocument document, File destination,
                                            int first_index, int page_count,
                                            EncoderSettings? options = null, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = (options ?? EncoderSettings.for_destination (destination)).snapshot ();
            if (!settings.descriptor ().supports_multipage ()) {
                throw new ImageError.EXPORT ("The format does not support image collections");
            }
            yield encode_container (document, destination, first_index, page_count, settings,
                transform, cancel, true);
        }

        /** Plans the same container profile and metadata policy used for complete-document export. */
        private static EncoderSettings plan_container_conversion (ImageDocument document,
                                                               owned EncoderSettings settings, bool pages)
                                                               throws Error {
            if (settings.uses_conversion_policy ()) {
                settings.validate ();
                verify_source_color_policy (document, settings);
                if (pages && document.mime_type == "image/tiff" && !document.animated &&
                    settings.metadata_mode () == ExportMetadataMode.COMPATIBLE && !settings.retain_hdr_mastering &&
                    settings.descriptor ().kind == ImageFormat.TIFF &&
                    !settings.descriptor ().is_direct_hdr (settings)) {
                    settings.retain_page_metadata = true;
                }
                var source_profile = conversion_profile (document);
                // ISO BMFF timed tracks can carry different sample descriptions. A
                // selected sRGB frame does not establish the gamut of the entire track.
                if (!pages && document.animated && source_profile == EncoderColorProfile.SRGB &&
                    (document.decoder == "libheif-sequence" || document.decoder == "libavif-sequence")) {
                    source_profile = EncoderColorProfile.REC2020_SDR;
                }
                settings = settings.descriptor ().plan_conversion (settings,
                    document.hdr, true, pages, source_profile, false, document.has_alpha);
            }
            var capability = settings.descriptor ();
            // Only carriers with known global descriptive metadata may supply animation
            // tags. HEIF/AVIF tracks must not inherit unrelated primary-item metadata.
            if (!pages && capability.supports_animation_metadata () &&
                settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL && !(document.mime_type in new string[] {
                    "image/apng", "image/png", "image/gif", "image/webp", "image/jxl" })) {
                if (settings.metadata_mode () != ExportMetadataMode.COMPATIBLE) {
                    throw new ImageError.EXPORT ("Source has no verified animation metadata scope");
                }
                settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            return settings;
        }

#if PRIVATE_CODEC_TESTS
        /**
         * Plans a complete fidelity conversion without extracting the selected still.
         * The returned profile identifies the destination staging gamut or a per-page
         * source policy, not proof that every source color fits the destination. Use the original request for the actual export.
         */
        public ExportOptions plan_complete_document (ImageDocument document, ExportOptions options) throws Error {
            return plan_complete_document_typed (document, EncoderSettings.from_legacy (options)).to_legacy ();
        }
#endif

        /** Executes the plan complete document operation using typed processing settings. */
        internal EncoderSettings plan_complete_document_typed (ImageDocument document, EncoderSettings options)
                                                      throws Error {
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            if (!document.animated && document.page_count <= 1) {
                return plan_conversion_typed (document, options);
            }
            var settings = options.snapshot ();
            settings.validate ();
            if (!settings.uses_conversion_policy ()) {
                throw new ImageError.EXPORT ("A fidelity conversion policy is required");
            }
            var pages = !document.animated;
            settings = plan_container_conversion (document, settings, pages);
            var capability = settings.descriptor ();
            if (pages) {
                capability.validate_collection (settings, document.hdr);
            } else {
                capability.validate_animation (settings, document.hdr);
            }
            return settings;
        }

        /** Owns the full sequence transaction, including the original source pin. */
        private async void encode_container (ImageDocument document, File destination,
                                             int first, int count, EncoderSettings settings,
                                             RenderOptions? transform, Cancellable? cancel,
                                             bool pages = false) throws Error {
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            settings = plan_container_conversion (document, settings, pages);
            var capability = settings.descriptor ();
            if (pages) {
                capability.validate_collection (settings, document.hdr);
                if (EncoderLayouts.uses_named_exr_channels (capability, settings) &&
                    (count != EncoderLayouts.named_exr_channel_count (capability, settings) ||
                        (transform != null && !transform.is_default ()))) {
                    throw new ImageError.EXPORT ("Named OpenEXR requires one unedited source page per channel");
                }
                var layout = EncoderLayouts.texture_layout_name (capability, settings);
                if ((layout == "cubemap" && count != 6) ||
                    (layout == "mip-chain" && (count < 2 || count > 15)) ||
                    (layout == "cube-mip-chain" && (count < 12 || count > 90 || count % 6 != 0)) ||
                    (layout == "cube-array" && (count < 12 || count > 126 || count % 6 != 0)) ||
                    (layout == "mip-array" && count < 4) ||
                    (layout == "cube-array-mip-chain" && (count < 24 || count % 6 != 0))) {
                    throw new ImageError.EXPORT ("Invalid texture layout image count");
                }
            } else {
                capability.validate_animation (settings, document.hdr);
            }
            if (settings.retain_page_metadata && (!pages || document.animated ||
                document.mime_type != "image/tiff")) {
                throw new ImageError.EXPORT ("Page metadata retention requires a TIFF page source");
            }
            var heif_items = pages && (capability.kind == ImageFormat.HEIF ||
                capability.kind == ImageFormat.AVIF);
            var apng_mastering = document.animated && document.decoder in new string[] {
                "apng-native", "libheif-sequence", "libavif-sequence"
            };
            var tiff_items = pages && capability.kind == ImageFormat.TIFF;
            var item_mastering = !document.animated &&
                (document.decoder == "libheif-collection" || document.mime_type == "image/tiff");
            if (settings.retain_hdr_mastering && (!document.hdr ||
                (pages && !heif_items && !tiff_items) || (!apng_mastering && !item_mastering))) {
                throw new ImageError.EXPORT ("Mastering retention requires native HDR frames or items");
            }
            var collection = pages && capability.uses_collection_writer ();
            var resolved = capability.resolve (settings, document.hdr);
            var linear_pages = pages && (capability.kind == ImageFormat.TIFF ||
                capability.kind == ImageFormat.OPEN_EXR ||
                EncoderLayouts.uses_advanced_collection (capability, settings, resolved.hdr)) &&
                !capability.is_direct_hdr (settings);
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            var loops = pages ? 0 : settings.sequence_loop_count >= 0 ?
                settings.sequence_loop_count : document.loop_count;
            if (loops < 0 || loops > 65535) {
                throw new ImageError.EXPORT ("Invalid animation loop count");
            }
            validate_range (first, count, document.animated ? document.frame_count :
                document.page_count, 2, capability.kind == ImageFormat.ICNS ? 7 :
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
                    protected_source = yield ExportTransaction.prepare_export (document.source.file,
                        destination, stop);
                }
                yield document.verify_export_source (stop);
                var range_available = yield require_animation_encoder (capability.id, pages,
                    resolved.hdr, settings, stop);
                sequence_progress (destination, 0, count, "staging");
                stop.set_error_if_cancelled ();
                if (!pages && range_available && !settings.requires_extended_hdr_protocol () &&
                    !settings.has_jxl_tone_mapping () && !settings.retain_hdr_mastering &&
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
                var normalized = new EncoderSettings ();
                normalized.select_format (capability);
                normalized.bit_depth = resolved.bit_depth;
                normalized.set_range_mode (resolved.hdr ? ExportRangeMode.HDR : ExportRangeMode.SDR);
                normalized.set_color_profile (resolved.hdr ?
                    (linear_pages ? EncoderColorProfile.LINEAR_SRGB : EncoderColorProfile.REC2020) :
                    settings.color_profile () == EncoderColorProfile.SOURCE &&
                    capability.kind != ImageFormat.TIFF ? EncoderColorProfile.SRGB :
                    settings.color_profile ());
                normalized.set_metadata_mode (settings.metadata_mode ());
                normalized.retain_page_metadata = settings.retain_page_metadata;
                // TIFF stages are already complete final pages with their own ICC dictionaries.
                normalized.retain_hdr_mastering = settings.retain_hdr_mastering && !tiff_items;
                normalized.quality = settings.quality;
                normalized.lossless = settings.lossless;
                normalized.compression = settings.compression;
                normalized.jxl_min_nits = settings.jxl_min_nits;
                normalized.jxl_linear_below = settings.jxl_linear_below;
                normalized.jxl_relative_to_max_display = settings.jxl_relative_to_max_display;
                if (resolved.hdr && !linear_pages) {
                    normalized.set_representation_mode (capability.representation (settings));
                    normalized.reference_white_nits = settings.reference_white_nits;
                    normalized.peak_luminance_nits = settings.peak_luminance_nits;
                    normalized.set_gamut_mode (settings.gamut_mode ());
                    if (!tiff_items) {
                        normalized.set_mastering_mode (settings.mastering_mode ());
                        normalized.mastering_min_nits = settings.mastering_min_nits;
                        normalized.mastering_max_nits = settings.mastering_max_nits;
                        normalized.max_cll_nits = settings.max_cll_nits;
                        normalized.max_fall_nits = settings.max_fall_nits;
                    }
                }
                sequence_progress (destination, count, count, "encoding");
                stop.set_error_if_cancelled ();
                var selection = collection ? ExportSelection.COLLECTION :
                    capability.uses_sequence_writer () ? ExportSelection.SEQUENCE : ExportSelection.ANIMATION;
                var global_metadata = !pages && capability.supports_animation_metadata () &&
                    normalized.metadata_mode () != ExportMetadataMode.REMOVE_ALL;
                // Keep the original pinned inode as the primary input. The private IAS1
                // stream is separately bound; no unpinned original path or extra copy is used.
                output = yield worker.run (global_metadata ? document.source.file :
                    File.new_for_path (staging), "export-animation", null, stop, 0, null,
                    normalized, false, global_metadata ? protected_source : null, selection,
                    global_metadata ? File.new_for_path (staging) : null);
                yield document.verify_export_source (stop);
                sequence_progress (destination, count, count, "publishing");
                yield document.verify_export_source (stop);
                var payload = yield ExportTransaction.transfer_output (output + "." + capability.id, destination,
                    protected_source, ExportTransaction.MAX_EXPORT_BYTES, stop);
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
                ExportTransaction.release_export_source (protected_source);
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

        /** Rejects negotiated export variants before staging if the worker lacks their implementation. */
        private async void require_export_profile (EncoderSettings settings, Cancellable stop)
                                                    throws Error {
            var format = settings.descriptor ();
            if (EncoderLayouts.is_texture_layout (format, settings) ||
                EncoderLayouts.uses_named_exr_channels (format, settings)) {
                throw new ImageError.EXPORT ("Texture layouts and named channels require collection export");
            }
            var tiff_metadata = format.kind == ImageFormat.TIFF &&
                (settings.has_hdr_metadata () || settings.retain_hdr_mastering);
            var jxl_tone = settings.has_jxl_tone_mapping ();
            var exr_white = format.kind == ImageFormat.OPEN_EXR && settings.reference_white_nits != WorkingColor.REFERENCE_WHITE_NITS;
            var advanced_texture = EncoderLayouts.supports_advanced_textures (format) &&
                (settings.compression == "bc7-mode6" || settings.output_hdr (false) ||
                    settings.range_mode () == ExportRangeMode.PRESERVE);
            var precision_layout = EncoderLayouts.uses_precision_layout (format, settings);
            var parity_closure = EncoderLayouts.needs_parity_closure (format, settings);
            var advanced_profiles = EncoderLayouts.needs_advanced_profiles (format, settings);
            var specialist = EncoderLayouts.needs_specialist_layouts (format, settings);
            var final_layout = EncoderLayouts.needs_final_layouts (format, settings);
            var bc_supercompression = EncoderLayouts.supercompressed_block (format, settings) != "";
            var bmp_bitfields = settings.format == "bmp" &&
                settings.compression in new string[] { "rgb555", "bgra" };
            var pam_gray = settings.format == "pam" &&
                settings.compression in new string[] { "grayscale", "grayscale-alpha" };
            var tiff_extended = format.kind == ImageFormat.TIFF &&
                settings.compression in new string[] { "packbits", "zstd" };
            var bc_data = settings.format in new string[] { "dds", "ktx", "ktx2" } &&
                settings.compression in new string[] { "bc4", "bc5" };
            var bc_signed = settings.format in new string[] { "dds", "ktx", "ktx2" } &&
                settings.compression in new string[] { "bc4-snorm", "bc5-snorm" };
            var ktx2_bc = settings.format == "ktx2" &&
                settings.compression in new string[] { "bc1", "bc2", "bc3" };
            var bmp_rle = settings.format == "bmp" &&
                settings.compression in new string[] { "rle4", "rle8" };
            var icns_indexed = settings.format == "icns" &&
                settings.compression in new string[] { "indexed4", "indexed8" };
            var needs_variant = parity_closure || advanced_profiles || final_layout || specialist ||
                advanced_texture || precision_layout || bmp_bitfields || pam_gray ||
                tiff_extended || bc_data || bc_signed || ktx2_bc || bmp_rle ||
                bc_supercompression || icns_indexed || settings.measures_hdr_light () ||
                settings.uses_extended_gain_map_profile () || format.is_png_gain_map (settings);
            if (!needs_variant && !tiff_metadata && !jxl_tone && !exr_white) {
                return;
            }
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            var root = parser.get_root ().get_object ();
            if (tiff_metadata && !root.get_boolean_member_with_default ("tiff-icc-static-hdr", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for TIFF HDR metadata");
            }
            if (jxl_tone && !root.get_boolean_member_with_default ("jxl-tone-metadata", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for JPEG XL tone metadata");
            }
            if (exr_white && !root.get_boolean_member_with_default ("exr-reference-white", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for OpenEXR reference white");
            }
            if (!needs_variant) {
                return;
            }
            var linear_tiff_layout = format.kind == ImageFormat.TIFF &&
                precision_layout && (settings.output_hdr (false) || settings.range_mode () == ExportRangeMode.PRESERVE);
            var linear_gray = linear_tiff_layout &&
                settings.compression in new string[] { "grayscale", "grayscale-alpha" };
            unowned string precision_capability = format.kind == ImageFormat.TIFF ?
                (linear_gray ? "tiff-linear-gray-layouts" :
                    linear_tiff_layout ? "tiff-linear-sample-layouts" : "tiff-sample-layouts") :
                (settings.lossless ? "jp2-precision-layouts" : "jp2-lossy-precision-layouts");
            unowned string capability = settings.measures_hdr_light () ? "measured-hdr-light" :
                format.is_png_gain_map (settings) ? "png-gain-map" :
                parity_closure ? "priority2-parity-closure" : advanced_profiles ? "priority2-advanced-profiles" :
                final_layout ? "priority2-final-layouts" :
                specialist ? "priority2-specialist-layouts" : advanced_texture ? "advanced-still-textures" :
                bc_supercompression ? "ktx2-bc-supercompression" :
                precision_layout ? precision_capability : bmp_bitfields ? "bmp-bitfield-variants" :
                pam_gray ? "pam-gray" : tiff_extended ?
                (settings.compression == "packbits" ? "tiff-packbits" : "tiff-zstd") :
                bc_signed ? "bc-signed-textures" : bc_data ? "bc-data-textures" :
                ktx2_bc ? "ktx2-bc" : bmp_rle ? "bmp-rle" : icns_indexed ? "icns-indexed" :
                settings.uses_hlg_gain_map_profile () ? "jxl-gain-map-hlg" :
                    "jxl-gain-map-profiles";
            if (!root.get_boolean_member_with_default (capability, false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for %s".printf (capability));
            }
        }

        /** Confirms that the installed worker advertises the selected container operation. */
        private async bool require_animation_encoder (string id, bool pages, bool hdr,
                                                      EncoderSettings settings, Cancellable stop) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            var root = parser.get_root ().get_object ();
            var format = EncoderFormat.lookup (id);
            if (settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL && !settings.retain_page_metadata &&
                !root.get_boolean_member_with_default ("sequence-descriptive-metadata", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for sequence descriptive metadata");
            }
            if (!pages && id == "webp" && settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                !root.get_boolean_member_with_default ("webp-animation-metadata", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for WebP animation metadata");
            }
            if (settings.has_jxl_tone_mapping () &&
                !root.get_boolean_member_with_default ("jxl-tone-metadata", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for JPEG XL tone metadata");
            }
            if (pages && id == "exr" && settings.reference_white_nits != WorkingColor.REFERENCE_WHITE_NITS &&
                !root.get_boolean_member_with_default ("exr-reference-white", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for OpenEXR reference white");
            }
            if (pages && EncoderLayouts.needs_parity_closure (format, settings) &&
                !root.get_boolean_member_with_default ("priority2-parity-closure", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for named channels and linear BC7");
            }
            if (pages && EncoderLayouts.needs_final_layouts (format, settings, true) &&
                !root.get_boolean_member_with_default ("priority2-final-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for final layouts");
            }
            if (pages && EncoderLayouts.needs_advanced_profiles (format, settings) &&
                !root.get_boolean_member_with_default ("priority2-advanced-profiles", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for advanced profiles");
            }
            if (pages && EncoderLayouts.needs_specialist_layouts (format, settings) &&
                !root.get_boolean_member_with_default ("priority2-specialist-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for specialist layouts");
            }
            if (!root.get_boolean_member_with_default ("incremental-sequence", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for incremental export");
            }
            if (settings.requires_extended_hdr_protocol () &&
                !root.get_boolean_member_with_default ("extended-sequence-hdr", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for extended sequence HDR");
            }
            var heif_items = pages && (id == "heif" || id == "avif");
            var tiff_items = pages && id == "tiff";
            if (settings.measures_hdr_light () &&
                !root.get_boolean_member_with_default (pages && !tiff_items ? "measured-hdr-items" :
                    "measured-hdr-light", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for measured HDR metadata");
            }
            if (tiff_items) {
                if ((settings.has_hdr_metadata () || settings.retain_hdr_mastering) &&
                    !root.get_boolean_member_with_default ("tiff-icc-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for TIFF page HDR metadata");
                }
            } else if (!pages && id == "avif" && (settings.retain_hdr_mastering ||
                settings.mastering_mode () != MasteringDisplay.NONE || settings.measures_hdr_light ())) {
                if (!root.get_boolean_member_with_default ("avif-sequence-frame-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for AVIF frame HDR metadata");
                }
            } else if (!pages && id == "heif" && (settings.has_hdr_metadata () ||
                settings.retain_hdr_mastering)) {
                if (!root.get_boolean_member_with_default ("heif-sequence-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for HEIF frame HDR metadata");
                }
            } else if (heif_items && (settings.requires_extended_hdr_protocol () ||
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
            if (pages && id == "tiff" && EncoderLayouts.uses_precision_layout (format, settings) &&
                !root.get_boolean_member_with_default ("tiff-collection-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for TIFF collection layouts");
            }
            if (pages && id == "tiff" && settings.compression in new string[] { "packbits", "zstd" } &&
                !root.get_boolean_member_with_default ("tiff-" + settings.compression, false)) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF compression is unavailable");
            }
            if (pages && EncoderLayouts.uses_advanced_collection (format, settings, hdr) &&
                !root.get_boolean_member_with_default ("advanced-texture-collections", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for advanced texture collections");
            }
            if (pages && EncoderLayouts.is_texture_layout (format, settings) &&
                !root.get_boolean_member_with_default ("texture-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for texture layouts");
            }
            if (pages && EncoderLayouts.supercompressed_block (format, settings) != "" &&
                !root.get_boolean_member_with_default ("ktx2-bc-supercompression", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for BC supercompression");
            }
            if (pages && EncoderLayouts.texture_layout_name (format, settings) == "cube-array" &&
                !root.get_boolean_member_with_default ("texture-cube-arrays", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for cube arrays");
            }
            if (pages && EncoderLayouts.is_extended_texture_layout (format, settings) &&
                !root.get_boolean_member_with_default ("texture-layouts-v2", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for compressed texture layouts");
            }
            if (pages && settings.compression in new string[] { "bc4-snorm", "bc5-snorm" } &&
                !root.get_boolean_member_with_default ("bc-signed-textures", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for signed BC textures");
            }
            if (pages && settings.compression in new string[] { "bc4", "bc5" } &&
                !root.get_boolean_member_with_default ("bc-data-textures", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for BC4/BC5 textures");
            }
            var entries = root.get_array_member ("encoders");
            for (uint index = 0; index < entries.get_length (); index++) {
                var entry = entries.get_object_element (index);
                var mode = entry.get_object_member (pages ? "multipage" : "animation");
                var hdr_available = pages ? mode.get_boolean_member_with_default ("hdr-available",
                    id == "tiff" && entry.get_object_member ("hdr")
                        .get_boolean_member ("available")) :
                    mode.get_boolean_member_with_default ("direct-hdr-available", false);
                if (pages && hdr && format.is_direct_hdr (settings)) {
                    hdr_available = mode.get_boolean_member_with_default ("direct-hdr-available", false);
                }
                if (entry.get_string_member ("id") == id &&
                    mode.get_boolean_member ("available") && (hdr ? hdr_available :
                    !pages || mode.get_boolean_member_with_default ("sdr-available", true))) {
                    if (pages && id == "ktx2" && settings.compression == "zlib" &&
                        !mode.get_boolean_member_with_default ("zlib-compression", false)) {
                        throw new ImageError.CODEC_MISSING (
                            "Update the worker for compressed KTX2 arrays");
                    }
                    if (pages && (id == "dds" || id == "ktx" || id == "ktx2") &&
                        settings.compression in new string[] { "bc1", "bc2", "bc3" } &&
                        !mode.get_boolean_member_with_default ("block-compression", false)) {
                        throw new ImageError.CODEC_MISSING (
                            "Update the worker for block-compressed texture arrays");
                    }
                    if (pages && id == "ktx2" && settings.compression == "zstd" &&
                        !mode.get_boolean_member_with_default ("zstd-compression", false)) {
                        throw new ImageError.CODEC_MISSING (
                            "Update the worker for Zstandard KTX2 arrays");
                    }
                    return root.get_boolean_member_with_default ("apng-range", false);
                }
            }
            throw new ImageError.CODEC_MISSING ("The selected container encoder is unavailable");
        }

        /** Stages a native APNG range in one worker and checks its source identity manifest. */
        private async string stage_apng_range (ImageDocument document, int first, int count,
                                               EncoderSettings settings, RenderOptions recipe,
                                               void* protected_source, Cancellable stop)
                                               throws Error {
            var request = document.export_decode_options ();
            request.page = first;
            request.sequence_frames = count;
            request.source_hdr = document.hdr ? 1 : 0;
            var path = yield worker.run (document.source.file, "export-apng-range", recipe,
                stop, 0, request, settings, false, protected_source, ExportSelection.RANGE);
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
                                            string path, EncoderSettings settings,
                                            EncoderSettings resolved, RenderOptions recipe,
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
                    var input = protected_source != null ? ExportTransaction.pinned_file (protected_source)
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
                                document.animated ? ExportSelection.FRAME : ExportSelection.PAGE);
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
                                            EncoderSettings options, RenderOptions? transform,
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
            if (settings.uses_conversion_policy ()) {
                stop.set_error_if_cancelled ();
                // Open only a bounded preview to establish identity, range and color. The
                // existing pinned export path still decodes the full-resolution original.
                if (selection == null) {
                    var decode = new DecodeOptions ();
                    decode.preview_size = 1;
                    decode.raw_preview_first = false;
                    selection = yield new DecoderRegistry ().open (source, decode, stop);
                } else if (selected_index >= 0) {
                    selection = yield select_index (selection, selected_index, stop);
                    selected_index = -1;
                }
                yield selection.verify_export_source (stop);
                settings = plan_conversion_typed (selection, settings);
            }
            yield require_export_profile (settings, stop);
            DecodeOptions? request = selection != null ? selection.export_decode_options () : null;
            if (selected_index >= 0) {
                if (request == null || selection == null || selected_index >=
                    (selection.animated ? selection.frame_count : selection.page_count)) {
                    throw new IOError.INVALID_ARGUMENT ("Image index is outside the document");
                }
                request.page = selected_index;
            }
            var selection_kind = selection == null ? ExportSelection.NONE :
                selection.animated ? ExportSelection.FRAME : ExportSelection.PAGE;
            if (selection != null) {
                if (selection.timed_sequence && !selection.animated) {
                    throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
                }
                if (settings.descriptor ().is_coefficient_export (settings) &&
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
                        protected_source = yield ExportTransaction.prepare_export (source.file, destination, stop);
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
                var extension = settings.output_extension ();
                int64 started = OperationProfile.begin ();
                try {
                    var payload = yield ExportTransaction.transfer_output (output + "." + extension, destination,
                        protected_source, ExportTransaction.MAX_EXPORT_BYTES, stop);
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
                ExportTransaction.release_export_source (protected_source);
            }
        }
    }
}
