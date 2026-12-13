namespace ImageKit {
    /** Coordinates encoding, source protection, and safe destination publication. */
    internal sealed class EncoderRegistry : Object {
        private WorkerClient worker = new WorkerClient ();

        /**
         * Queries the installed sandboxed worker for supported still-image and animation export modes.
         *
         * Returns a validated snapshot of installed modes and optional codec dependencies. It is not a
         * guarantee that any particular source can be exported. Cancellation and worker errors
         * propagate to the caller; malformed or mismatched catalogs raise INVALID_RESPONSE.
         */
        internal async EncoderCatalog installed_encoders (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var output = yield worker.run (null, WorkerOperation.ENCODERS, null, stop);
            try {
                var response = yield WorkerClient.read_text (output, stop);
                stop.set_error_if_cancelled ();
                return new EncoderCatalog (response);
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
            remaining.region = null;
            FileIOStream storage;
            var pixels = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-export-pixels-XXXXXX", out storage));
            try {
                var document = yield GlycinFallback.open (staged, request, stop, original,
                    120, animation, recipe, cursor, storage.output_stream);
                verify_source_color_policy (document, settings);
                yield storage.close_async (Priority.DEFAULT, stop);
                var buffer_options = new DecodeOptions ();
                buffer_options.source_hdr = document.hdr ? 1 : 0;
                var output = yield worker.run (pixels.file, WorkerOperation.EXPORT, remaining, stop, 0,
                    buffer_options, settings, null, ExportSelection.NONE, staged.file, WorkerInput.FALLBACK_RASTER);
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

        /** Shares the existing isolated canonical-pixel export path with ordinary image buffers. */
        internal async void encode_pixels (PixelBuffer pixels, bool hdr, File destination,
                                           EncoderSettings options, Cancellable? cancel) throws Error {
            var settings = options.snapshot ();
            var metadata = pixels.editable_metadata;
            pixels.color_provenance.require_export (
                settings.color_profile () == EncoderColorProfile.SOURCE);
            settings = plan_editable (settings, hdr, metadata);
            validate_pixel_export (settings, metadata != null);
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            yield require_export_profile (settings, stop);
            var input = yield WorkerClient.stage_pixels (pixels, stop);
            yield encode_pixel_input (input, hdr, destination, settings, stop, metadata);
        }

        /** Encodes a bounded file-backed snapshot of a mutable raster or rectangle. */
        internal async void encode_mutable (MutablePixelBuffer buffer, PixelRegion region,
                                            File destination, EncoderSettings options,
                                            Cancellable? cancel) throws Error {
            uint64 revision = buffer.revision;
            var settings = options.snapshot ();
            bool hdr = buffer.dynamic_range == ImageDynamicRange.HDR;
            buffer.color_provenance.require_export (
                settings.color_profile () == EncoderColorProfile.SOURCE);
            var metadata = buffer.editable_metadata;
            settings = plan_editable (settings, hdr, metadata);
            validate_pixel_export (settings, metadata != null);
            var stop = cancel ?? new Cancellable ();
            yield require_export_profile (settings, stop);
            var input = yield WorkerClient.stage_mutable_pixels (buffer, region, revision, stop);
            yield encode_pixel_input (input, hdr, destination, settings, stop, metadata);
        }

        /** Resolves ordinary editable conversion without claiming metadata on fresh pixels. */
        private static EncoderSettings plan_editable (owned EncoderSettings settings, bool hdr,
                                                       EditableMetadata? metadata) throws Error {
            settings.validate ();
            if (settings.descriptor ().is_coefficient_export (settings)) {
                throw new ImageError.EXPORT ("Lossless JPEG requires original source coefficients");
            }
            if (metadata == null) {
                settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            if (settings.uses_conversion_policy ()) {
                settings = settings.descriptor ().plan_conversion (settings, hdr, false, false,
                    metadata != null ? metadata.profile : EncoderColorProfile.SRGB, metadata == null, true);
            }
            // Retain only compatible immutable source metadata, including static HDR context.
            var capability = settings.descriptor ();
            var output_hdr = settings.output_hdr ();
            var retain_hdr = metadata != null && metadata.has_hdr_metadata && hdr && output_hdr &&
                capability.is_direct_hdr (settings) && capability.kind in new ImageFormat[] {
                    ImageFormat.PNG, ImageFormat.TIFF, ImageFormat.HEIF, ImageFormat.AVIF
                };
            if (metadata == null || settings.metadata_mode () != ExportMetadataMode.PRESERVE ||
                (!(metadata.has_tags && capability.supports_descriptive_metadata (settings, output_hdr)) &&
                    !retain_hdr)) {
                settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            return settings;
        }

        /** Freezes and validates the canonical pixel export policy before staging. */
        private static void validate_pixel_export (EncoderSettings settings,
                                                   bool editable) throws Error {
            settings.validate ();
            var capability = settings.descriptor ();
            if ((settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                !(editable && settings.metadata_mode () == ExportMetadataMode.PRESERVE)) ||
                capability.is_coefficient_export (settings)) {
                throw new ImageError.EXPORT (
                    "Pixel export requires compatible metadata and ordinary raster encoding");
            }
        }

        /** Publishes a validated canonical raster transport through the worker. */
        private async void encode_pixel_input (ImageSource input, bool hdr, File destination,
                                                EncoderSettings settings, Cancellable stop,
                                                EditableMetadata? metadata = null) throws Error {
            var request = new DecodeOptions ();
            request.source_hdr = hdr ? 1 : 0;
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield ExportTransaction.prepare_export (input.file, destination, stop);
                ImageSource? metadata_source = null;
                // Removing descriptive tags does not remove an original output ICC.
                // Only avoid staging when the negotiated output needs neither.
                if (metadata != null && (settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL ||
                    settings.color_profile () == EncoderColorProfile.SOURCE)) {
                    int64 staging = OperationProfile.begin ();
                    metadata_source = yield ImageSource.from_bytes (metadata.payload, stop);
                    OperationProfile.record ("editable-metadata-staging", staging,
                        metadata.payload.get_size ());
                }
                output = yield worker.run (input.file, WorkerOperation.EXPORT, new RenderOptions (), stop, 0,
                    request, settings, protected_source, ExportSelection.NONE,
                    metadata_source != null ? metadata_source.file : null,
                    metadata_source != null ? WorkerInput.EDITABLE_RASTER : WorkerInput.RASTER);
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

        /** Executes the plan conversion operation using typed processing settings. */
        internal EncoderSettings plan_conversion_typed (ImageDocument document, EncoderSettings options)
                                             throws Error {
            var settings = options.snapshot ();
            settings.validate ();
            if (!settings.uses_conversion_policy ()) {
                throw new ImageError.EXPORT ("A fidelity conversion policy is required");
            }
            if (settings.descriptor ().is_coefficient_export (settings) &&
                (document.mime_type != "image/jpeg" || document.hdr || document.animated ||
                    document.page_count != 1 || document.page != 0 || document.source_bit_depth != 8)) {
                throw new ImageError.EXPORT ("Lossless JPEG requires a single original eight-bit SDR JPEG");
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

        /** Executes the encode operation using typed processing settings. */
        internal async void encode_typed (ImageSource source, File destination, EncoderSettings options,
                                  RenderOptions? transform = null, Cancellable? cancel = null)
                                  throws Error {
            var settings = options;
            yield encode_selected (source, destination, settings, transform, cancel, null);
        }

        /** Executes the encode document operation using typed processing settings. */
        internal async void encode_document_typed (ImageDocument document, File destination,
                                           EncoderSettings options, RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            var settings = options;
            yield encode_selected (document.source, destination, settings, transform, cancel, document);
        }

        /** Executes the encode complete document operation using typed processing settings. */
        internal async void encode_complete_document_typed (ImageDocument document, File destination,
                                                    EncoderSettings options,
                                                    Cancellable? cancel = null) throws Error {
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            var settings = options;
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

        /** Executes the encode animation operation using typed processing settings. */
        internal async void encode_animation_typed (ImageDocument document, File destination,
                                            int first_frame, int frame_count,
                                            EncoderSettings options, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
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

        /** Executes the encode multipage operation using typed processing settings. */
        internal async void encode_multipage_typed (ImageDocument document, File destination,
                                            int first_index, int page_count,
                                            EncoderSettings options, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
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
                    settings.metadata_mode () == ExportMetadataMode.PRESERVE && !settings.retain_hdr_mastering &&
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
                if (settings.metadata_mode () != ExportMetadataMode.PRESERVE) {
                    throw new ImageError.EXPORT ("Source has no verified animation metadata scope");
                }
                if (!capability.preserves_sequence_hdr (settings, settings.output_hdr ())) {
                    settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
                }
            }
            return settings;
        }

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
            var automatic_range = settings.range_mode () == ExportRangeMode.REQUEST_AUTOMATIC;
            settings = plan_container_conversion (document, settings, pages);
            var capability = settings.descriptor ();
            if (pages) {
                capability.validate_collection (settings, document.hdr);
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
            var linear_pages = pages && capability.kind == ImageFormat.TIFF &&
                !capability.is_direct_hdr (settings);
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            var loops = pages ? 0 : document.loop_count;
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
                yield require_animation_encoder (pages, resolved.hdr, settings, stop);
                stop.set_error_if_cancelled ();
                if (!pages && !settings.requires_extended_hdr_protocol () &&
                    !settings.retain_hdr_mastering &&
                    document.animated &&
                    document.decoder == "apng-native") {
                    staging = yield stage_apng_range (document, first, count, settings, recipe,
                        protected_source, stop);
                } else {
                    var directory = DirUtils.make_tmp ("majoris-image-animation-XXXXXX");
                    staging = Path.build_filename (directory, "sequence");
                    yield stage_animation (document, first, count, staging,
                        settings, resolved, recipe, capability, loops, protected_source,
                        stop, pages, automatic_range && !resolved.hdr);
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
                // Staged pixels already have their requested transparency treatment.
                normalized.set_alpha_policy (capability.kind == ImageFormat.GIF ?
                    ExportAlphaMode.COMPOSITE : ExportAlphaMode.PRESERVE);
                if (resolved.hdr) {
                    normalized.set_representation_mode (linear_pages ? HdrRepresentation.LINEAR :
                        capability.representation (settings));

                    if (!linear_pages && !tiff_items) {
                        normalized.measure_hdr_light = settings.measure_hdr_light;
                    }
                }
                stop.set_error_if_cancelled ();
                var selection = collection ? ExportSelection.COLLECTION :
                    capability.uses_sequence_writer () ? ExportSelection.SEQUENCE : ExportSelection.ANIMATION;
                var global_metadata = !pages && capability.supports_animation_metadata () &&
                    normalized.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                    document.mime_type in new string[] {
                        "image/apng", "image/png", "image/gif", "image/webp", "image/jxl"
                    };
                // Keep the original pinned inode as the primary input. The private IAS1
                // stream is separately bound; no unpinned original path or extra copy is used.
                output = yield worker.run (global_metadata ? document.source.file :
                    File.new_for_path (staging), WorkerOperation.EXPORT, null, stop, 0, null,
                    normalized, global_metadata ? protected_source : null, selection,
                    global_metadata ? File.new_for_path (staging) : null);
                yield document.verify_export_source (stop);
                yield document.verify_export_source (stop);
                var payload = yield ExportTransaction.transfer_output (output + "." + capability.id, destination,
                    protected_source, ExportTransaction.MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield document.verify_export_source (stop);
                    yield publish_non_native_async (destination, payload, stop);
                }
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

        /** Rejects optional installed codec variants before staging source pixels. */
        private async void require_export_profile (EncoderSettings settings, Cancellable stop)
                                                    throws Error {
            var format = settings.descriptor ();
            var token = settings.compression;
            var optional = (format.kind == ImageFormat.TIFF && token in new string[] { "packbits", "zstd" }) ||
                (format.kind == ImageFormat.KTX2 && token == "zstd") ||
                (format.kind == ImageFormat.BMP && token in new string[] { "rgb555", "bgra", "rle4", "rle8" }) ||
                (format.kind == ImageFormat.PAM && token in new string[] { "grayscale", "grayscale-alpha" });
            if (!optional) {
                return;
            }
            var catalog = yield installed_encoders (stop);
            var facts = catalog.lookup (format);
            if (!facts.supports_compression (token)) {
                throw new ImageError.CODEC_MISSING ("Requested encoder option is unavailable: %s", token);
            }
        }

        /** Confirms installed container and optional sequence metadata support before staging. */
        private async void require_animation_encoder (bool pages, bool hdr,
                                                       EncoderSettings settings, Cancellable stop) throws Error {
            var catalog = yield installed_encoders (stop);
            var format = settings.descriptor ();
            var facts = catalog.lookup (format);
            if (!facts.supports_container (pages, hdr, format.is_direct_hdr (settings))) {
                throw new ImageError.CODEC_MISSING ("The selected container encoder is unavailable");
            }
            if (!pages && (settings.measure_hdr_light || settings.retain_hdr_mastering) &&
                !facts.animation_hdr_metadata) {
                throw new ImageError.CODEC_MISSING ("Requested timed HDR metadata writer is unavailable");
            }
            if (pages && !facts.supports_compression (settings.compression)) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF compression is unavailable");
            }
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
            var path = yield worker.run (document.source.file, WorkerOperation.EXPORT, recipe,
                stop, 0, request, settings, protected_source, ExportSelection.RANGE);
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

        /** Writes a bounded IAS1 or IAS2 stream of normalized PNG, TIFF, or OpenEXR images. */
        private async void stage_animation (ImageDocument document, int first, int count,
                                            string path, EncoderSettings settings,
                                            EncoderSettings resolved, RenderOptions recipe,
                                            EncoderFormat capability, int loops,
                                            void* protected_source,
                                            Cancellable stop, bool pages, bool require_sdr_source)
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
                stream.put_uint32 (pages ? EncoderFormat.ANIMATION_MAGIC :
                    capability.sequence_magic (), stop);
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
                            frame_output = yield worker.run (input, WorkerOperation.EXPORT, recipe,
                                stop, 0, request, still, protected_source,
                                document.animated ? ExportSelection.FRAME : ExportSelection.PAGE,
                                null, WorkerInput.SOURCE, true);
                            probe = ImageProbe.deserialize (yield WorkerClient.read_text (
                                frame_output, stop));
                        }
                        if (probe.animated != document.animated ||
                            probe.pages != (document.animated ? document.frame_count :
                                document.page_count) ||
                            (require_sdr_source && probe.hdr) ||
                            (!pages && probe.loop_count != document.loop_count)) {
                            throw new ImageError.EXPORT ("Inconsistent source range or loop count");
                        }
                        int64 duration_us = probe.frame_duration_us > 0 ? probe.frame_duration_us :
                            (int64) probe.frame_duration_ms * 1000;
                        if (!pages && probe.delay_denominator == 0 && probe.loader in new string[] {
                            "apng-native", "jxl-sequence-native", "libheif-sequence", "libavif-sequence"
                        }) {
                            throw new ImageError.EXPORT ("Native source delay exceeds the rational transport domain");
                        }
                        uint32 delay_record = 0;
                        var fraction = !pages && capability.uses_fraction_timing ();
                        if (fraction) {
                            uint32 numerator;
                            capability.sequence_fraction (duration_us, probe.delay_numerator,
                                probe.delay_denominator, out numerator, out delay_record);
                            stream.put_uint32 (numerator, stop);
                            total_bytes += 4;
                        } else if (!pages) {
                            delay_record = capability.sequence_delay_record (duration_us,
                                probe.delay_numerator, probe.delay_denominator);
                        }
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
                            delay_record, stop));
                    } finally {
                        if (frame_output != null) {
                            WorkerClient.cleanup (frame_output);
                        }
                    }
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
                                            Cancellable? cancel, ImageDocument? selection) throws Error {
            // Freeze the validated options before yielding to source preflight. The worker
            // request and publication suffix must refer to the same settings.
            var settings = options.snapshot ();
            settings.validate ();
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            if (source.file.equal (destination)) {
                throw new IOError.INVALID_ARGUMENT ("Choose a separate destination for image export");
            }
            var stop = cancel ?? new Cancellable ();
            var direct_export = selection == null;
            if (settings.uses_conversion_policy ()) {
                stop.set_error_if_cancelled ();
                // Open only a bounded preview to establish identity, range and color. The
                // existing pinned export path still decodes the full-resolution original.
                if (selection == null) {
                    var decode = new DecodeOptions ();
                    decode.preview_size = 1;
                    selection = yield new DecoderRegistry ().open (source, decode, stop);
                }
                yield selection.verify_export_source (stop);
                settings = plan_conversion_typed (selection, settings);
            }
            yield require_export_profile (settings, stop);
            DecodeOptions? request = selection != null ? selection.export_decode_options () : null;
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
                    output = yield worker.run (source.file, WorkerOperation.EXPORT, recipe, stop, 0, request,
                        settings, protected_source, selection_kind);
                } catch (Error error) {
                    if (!(error is ExportSourceError.CODEC_MISSING) &&
                        !(error is ExportSourceError.UNSUPPORTED)) {
                        throw error;
                    }
                    Error original = (error is ExportSourceError.CODEC_MISSING)
                        ? (Error) new ImageError.CODEC_MISSING ("%s", error.message)
                        : new ImageError.UNSUPPORTED ("%s", error.message);
                    // Only the fallback path needs a selected document for its provenance.
                    output = yield encode_fallback (source, protected_source, settings,
                        recipe, stop, original, selection);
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
            } catch (ImageError.SOURCE_CHANGED error) {
                // A direct conversion retains the transaction's existing error contract.
                if (direct_export) {
                    throw new IOError.BUSY ("Image source changed during export");
                }
                throw error;
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                ExportTransaction.release_export_source (protected_source);
            }
        }
    }
}
