namespace ImageKit {
    namespace WorkerDispatcher {
        /** Validates normalized sequence settings before invoking the native writer. */
        private static void write_sequence (string source, string output, EncoderSettings settings)
                                            throws Error {
            var capability = settings.descriptor ();
            var hdr = settings.output_hdr (false);
            capability.validate_animation (settings, hdr);
            capability.validate_installed (settings);
            if (!capability.uses_sequence_writer () || settings.bit_depth == 0 ||
                settings.width != 0 || settings.height != 0 || settings.scale != 1 ||
                settings.get_alpha_policy () != ExportAlphaMode.LEGACY) {
                throw new ImageError.EXPORT ("Invalid normalized sequence settings");
            }
            var transfer = hdr && capability.is_direct_hdr (settings) ?
                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16 :
                settings.color_profile () == EncoderColorProfile.REC2020_SDR && capability.kind != ImageFormat.TIFF ? 14 : 13;
            if (capability.kind == ImageFormat.TIFF && (settings.has_hdr_metadata () ||
                settings.retain_hdr_mastering)) {
                throw new ImageError.EXPORT ("TIFF HDR metadata must be authored in each staged page");
            }
            try {
                if (capability.id == "heif" && (settings.has_hdr_metadata () ||
                    settings.retain_hdr_mastering)) {
                    ImageNative.write_heif_sequence_hdr (source, output + ".heif", settings.bit_depth,
                        transfer, settings.quality, settings.mastering_mode ().token (),
                        settings.mastering_min_nits, settings.mastering_max_nits,
                        settings.max_cll_nits, settings.max_fall_nits, settings.retain_hdr_mastering);
                    return;
                }
                if (capability.id == "avif" && (settings.retain_hdr_mastering ||
                    settings.mastering_mode () != MasteringDisplay.NONE || settings.measures_hdr_light ())) {
                    ImageNative.write_avif_frames_hdr (source, output + ".avif", settings.bit_depth,
                        transfer, settings.quality, settings.mastering_mode ().token (),
                        settings.mastering_min_nits, settings.mastering_max_nits,
                        settings.max_cll_nits, settings.max_fall_nits, settings.retain_hdr_mastering);
                    return;
                }
                if (settings.retain_hdr_mastering) {
                    ImageNative.write_apng_retaining_mastering (source, output + "." + capability.id,
                        transfer, settings.compression, settings.max_cll_nits, settings.max_fall_nits);
                    return;
                }
                if (settings.has_hdr_metadata ()) {
                    if (capability.id == "avif") {
                        ImageNative.write_avif_hdr (source, output + ".avif", settings.bit_depth,
                            transfer, settings.quality, settings.max_cll_nits, settings.max_fall_nits);
                        return;
                    }
                    ImageNative.write_apng_hdr (source, output + "." + capability.id,
                        transfer, settings.compression, settings.mastering_mode ().token (),
                        settings.mastering_min_nits, settings.mastering_max_nits,
                        settings.max_cll_nits, settings.max_fall_nits);
                    return;
                }
                ImageNative.write_sequence_metadata (source, output + "." + capability.id,
                    capability.id, settings.bit_depth, transfer, settings.quality,
                    settings.lossless, settings.compression, settings.retain_page_metadata,
                    capability.preserves_sequence_hdr (settings, hdr));
            } catch (Error error) {
                throw new ImageError.EXPORT ("%s", error.message);
            }
        }

        /** Assembles an untimed collection using the same isolated publication contract. */
        private static void write_collection (string source, string output, EncoderSettings settings)
                                               throws Error {
            var capability = settings.descriptor ();
            var hdr = settings.output_hdr (false);
            capability.validate_collection (settings, hdr);
            if (!capability.uses_collection_writer () || settings.bit_depth == 0 ||
                settings.width != 0 || settings.height != 0 || settings.scale != 1 ||
                settings.get_alpha_policy () != ExportAlphaMode.LEGACY ||
                !ImageNative.collection_available (capability.id)) {
                throw new ImageError.EXPORT ("Invalid normalized collection settings");
            }
            var advanced = EncoderLayouts.uses_advanced_collection (capability, settings, hdr);
            var transfer = hdr && capability.kind != ImageFormat.OPEN_EXR && !advanced ?
                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16 :
                settings.color_profile () == EncoderColorProfile.REC2020_SDR ? 14 : 13;
            if (settings.metadata_mode () == ExportMetadataMode.COMPATIBLE) {
                ImageNative.write_collection_descriptive (source, output + "." + capability.id,
                    capability.id, settings.bit_depth, transfer, settings.quality,
                    settings.mastering_mode ().token (), settings.mastering_min_nits,
                    settings.mastering_max_nits, settings.max_cll_nits, settings.max_fall_nits,
                    settings.retain_hdr_mastering);
                return;
            }
            if (settings.has_hdr_metadata () || settings.retain_hdr_mastering) {
                ImageNative.write_collection_hdr (source, output + "." + capability.id,
                    capability.id, settings.bit_depth, transfer, settings.quality,
                    settings.mastering_mode ().token (), settings.mastering_min_nits,
                    settings.mastering_max_nits, settings.max_cll_nits, settings.max_fall_nits,
                    settings.retain_hdr_mastering);
                return;
            }
            var collection_id = capability.kind == ImageFormat.KTX2 &&
                settings.compression in new string[] { "zlib", "zstd" } ?
                "ktx2-" + settings.compression : capability.id;
            if ((capability.kind == ImageFormat.DDS || capability.kind == ImageFormat.KTX ||
                capability.kind == ImageFormat.KTX2) &&
                settings.compression in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" }) {
                collection_id = capability.id + "-" + settings.compression;
            }
            if (EncoderLayouts.uses_icon_collection_profile (capability, settings) ||
                EncoderLayouts.uses_basis (capability, settings) ||
                EncoderLayouts.supercompressed_block (capability, settings) != "" ||
                EncoderLayouts.texture_outer_compression (capability, settings) != "") {
                collection_id = capability.id + "-" + settings.compression;
            }
            if (collection_id == "ktx2-none-zstd" || collection_id == "ktx2-none-zlib") {
                collection_id = "ktx2" + EncoderLayouts.texture_outer_compression (capability, settings);
            }
            if (advanced) {
                collection_id = EncoderLayouts.advanced_collection_id (capability, settings);
            }
            ImageNative.write_collection (source, output + "." + capability.id,
                collection_id, settings.bit_depth, transfer, settings.quality, settings.lossless);
        }

        /**
         * Starts the requested sandboxed worker operation with cancellation and resource limits.
         */
        internal void run (WorkerOperation operation, string source, string output, string request_path,
                           string edge_argument) throws Error {
            if (operation == WorkerOperation.CODECS) {
                FileUtils.set_contents (output, ImageNative.codec_catalog_json ());
                return;
            }
            if (operation == WorkerOperation.ENCODERS) {
                FileUtils.set_contents (output, EncoderFormat.availability_json ());
                return;
            }
            string json;
            FileUtils.get_contents (request_path, out json);
            var request = WorkerRequest.deserialize (json);
            var options = request.processing_decode;
            if ((request.version == 14 || request.version == 15) &&
                !operation.supports_still_export ()) {
                throw new ImageError.DECODE ("Gain-map profiles require a still export");
            }
            if (operation == WorkerOperation.FRAME_TIMING || operation == WorkerOperation.FRAME_TIMING_HEIF) {
                if (request.version != 1 || edge_argument != "0" ||
                    request.selection_mode () != ExportSelection.NONE || options.page != 0 ||
                    request.sequence_frames != 0 || !request.transform.is_default ()) {
                    throw new ImageError.DECODE ("Invalid frame timing request");
                }
                var timing = ImageNative.frame_timing (source, operation == WorkerOperation.FRAME_TIMING_HEIF);
                if (timing == null) {
                    throw new ImageError.UNSUPPORTED ("No container-only frame timing available");
                }
                FileUtils.set_contents (output, timing);
                return;
            }
            if (operation == WorkerOperation.EXPORT_APNG_RANGE) {
                if (request.selection_mode () != ExportSelection.RANGE || edge_argument != "0") {
                    throw new ImageError.EXPORT ("Invalid APNG range operation");
                }
                ApngRangeWriter.write (source, output, request);
                return;
            }
            if (request.selection_mode () == ExportSelection.RANGE) {
                throw new ImageError.EXPORT ("Range selection requires APNG range export");
            }
            var sequence_frame = operation == WorkerOperation.EXPORT_SEQUENCE_FRAME;
            if (sequence_frame) {
                var format = request.processing_options.descriptor ();
                var collection_stage = EncoderLayouts.uses_advanced_collection (format, request.processing_options,
                    request.processing_options.output_hdr (false)) ||
                    EncoderLayouts.uses_icon_collection_profile (format, request.processing_options);
                if (!(request.selection_mode () in new ExportSelection[] { ExportSelection.FRAME, ExportSelection.PAGE }) ||
                    edge_argument != "0" || (request.processing_options.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                        !request.processing_options.retain_page_metadata &&
                        !(request.selection_mode () == ExportSelection.PAGE && format.kind == ImageFormat.PNG &&
                          request.processing_options.metadata_mode () == ExportMetadataMode.COMPATIBLE) &&
                        !(request.selection_mode () == ExportSelection.FRAME && format.kind == ImageFormat.PNG &&
                          format.preserves_sequence_hdr (request.processing_options,
                              request.processing_options.output_hdr (false)))) ||
                    (!collection_stage &&
                        !(request.processing_options.format in new string[] { "png", "tiff", "exr" }))) {
                    throw new ImageError.EXPORT ("Invalid sequence frame request");
                }
                operation = WorkerOperation.EXPORT;
            }
            if (operation == WorkerOperation.EXPORT_ANIMATION) {
                if (!(request.selection_mode () in new ExportSelection[] {
                    ExportSelection.ANIMATION,
                    ExportSelection.SEQUENCE,
                    ExportSelection.COLLECTION
                }) ||
                    edge_argument != "0" ||
                    options.page != 0 || request.sequence_frames != 0 ||
                    !request.transform.is_default ()) {
                    throw new ImageError.EXPORT ("Invalid animation export request");
                }
                if (request.selection_mode () == ExportSelection.COLLECTION) {
                    write_collection (source, output, request.processing_options);
                } else if (request.selection_mode () == ExportSelection.SEQUENCE) {
                    var settings = request.processing_options;
                    var format = settings.descriptor ();
                    if (format.supports_animation_metadata () && settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL) {
                        if (FileUtils.test ("/metadata-source", FileTest.IS_REGULAR)) {
                            write_sequence ("/metadata-source", output, settings);
                            // Read global tags only when a source with verified global scope was bound.
                            var metadata = FallbackMetadata.read_animation (source, output, settings.metadata_mode ());
                            metadata.write (output + "." + format.id, settings);
                        } else if (format.preserves_sequence_hdr (settings, settings.output_hdr (false))) {
                            write_sequence (source, output, settings);
                        } else {
                            throw new ImageError.EXPORT ("Missing private animation staging stream");
                        }
                    } else {
                        write_sequence (source, output, settings);
                    }
                } else {
                    var settings = request.processing_options;
                    var format = settings.descriptor ();
                    if (format.kind == ImageFormat.WEBP && settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL) {
                        if (!FileUtils.test ("/metadata-source", FileTest.IS_REGULAR)) {
                            throw new ImageError.EXPORT ("Missing private animation staging stream");
                        }
                        AnimationWriter.write ("/metadata-source", output, settings);
                        var metadata = FallbackMetadata.read_animation (source, output, settings.metadata_mode ());
                        metadata.write (output + ".webp", settings, null, true);
                    } else {
                        AnimationWriter.write (source, output, settings);
                    }
                }
                return;
            }
            if (request.selection_mode () == ExportSelection.ANIMATION || request.selection_mode () == ExportSelection.SEQUENCE ||
                request.selection_mode () == ExportSelection.COLLECTION ||
                (request.selection_mode () != ExportSelection.NONE && operation != WorkerOperation.EXPORT)) {
                throw new ImageError.EXPORT ("Image selection requires a source export");
            }
            int edge = int.parse (edge_argument);
            if (edge < 0 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid output edge");
            }
            if (request.selection_mode () != ExportSelection.NONE &&
                (edge != 0 || options.raw_preview_only || options.sdr_presentation)) {
                throw new ImageError.EXPORT ("Selected image export requires original pixels");
            }
            if (operation == WorkerOperation.IMPORT_RASTER &&
                (edge != 0 || options.raw_preview_only || options.sdr_presentation ||
                 request.transform.rotation () != CropRotation.NONE || request.transform.flip_x ||
                 request.transform.flip_y)) {
                throw new IOError.INVALID_ARGUMENT ("Raster import requires exact untransformed source rows");
            }
            if (operation == WorkerOperation.RENDER_BUFFER) {
                var staged = validate_buffer (source, request);
                if (staged && edge == 0) {
                    throw new ImageError.DECODE ("File-backed raster rendering requires an edge");
                }
                render_buffer (source, output, request, edge, staged);
                return;
            }
            if (operation == WorkerOperation.CAPTURE_EDITABLE_METADATA) {
                if (edge_argument != "0" || options.page != 0 || request.sequence_frames != 0 ||
                    request.selection_mode () != ExportSelection.NONE || !request.transform.is_default ()) {
                    throw new ImageError.DECODE ("Invalid editable metadata capture request");
                }
                FallbackMetadata metadata;
                try {
                    metadata = FallbackMetadata.read_fallback_still (source, output);
                } catch (Error error) {
                    debug ("Optional editable metadata omitted: %s", error.message);
                    metadata = new FallbackMetadata ();
                }
                metadata.save_editable (output, "");
                return;
            }
            if (operation == WorkerOperation.COLOR_PROBE) {
                FileUtils.set_contents (output, MetadataReader.color_probe (source));
                return;
            }
            if (operation == WorkerOperation.EXPORT_EDITABLE) {
                write_editable (source, output, request, edge);
                return;
            }
            if (operation == WorkerOperation.EXPORT || operation == WorkerOperation.EXPORT_BUFFER ||
                operation == WorkerOperation.EXPORT_STAGED) {
                var encoding = request.processing_options;
                if (encoding == null) {
                    throw new ImageError.EXPORT ("Missing export options");
                }
                encoding.validate ();
                var capability = encoding.descriptor ();
                capability.validate_installed (encoding);
                if (encoding.format == "exr" && encoding.compression == "source-channels") {
                    if (operation != WorkerOperation.EXPORT || edge != 0 || !request.transform.is_default () ||
                        request.selection_mode () == ExportSelection.FRAME || options.raw_preview_only ||
                        options.sdr_presentation || encoding.range_mode () == ExportRangeMode.SDR) {
                        throw new ImageError.EXPORT ("OpenEXR source-channel copy requires unchanged native input");
                    }
                    // Resolve only for validation: automatic depth means retain original channel types.
                    capability.resolve (encoding, true);
                    ImageNative.exr_copy_part (source, output + ".exr", options.page);
                    return;
                }
                // Perfect JPEG transforms operate on coefficients before pixel decoding.
                if ((encoding.retain_page_metadata || encoding.retain_hdr_mastering) &&
                    operation != WorkerOperation.EXPORT) {
                    throw new ImageError.EXPORT ("Source metadata requires native source export");
                }
                if (capability.is_coefficient_export (encoding)) {
                    if (request.selection_mode () == ExportSelection.FRAME || options.page != 0) {
                        throw new ImageError.EXPORT (
                            "JPEG coefficient export cannot select a frame or additional page");
                    }
                    if (operation == WorkerOperation.EXPORT_BUFFER ||
                        operation == WorkerOperation.EXPORT_STAGED) {
                        throw new ImageError.EXPORT (
                            "JPEG coefficient export requires the original JPEG");
                    }
                    LosslessJpeg.write (source, output + "." + encoding.format,
                        encoding, request.transform);
                    return;
                }
            }
            if (operation == WorkerOperation.EXPORT_BUFFER || operation == WorkerOperation.EXPORT_STAGED) {
                resolve_export (request, request.hdr_hint == 1);
                var staged = operation == WorkerOperation.EXPORT_STAGED;
                var file_backed = !staged && validate_buffer (source, request);
                if (!staged && (edge != 0 ||
                    request.processing_options.metadata_mode () != ExportMetadataMode.REMOVE_ALL)) {
                    throw new ImageError.EXPORT ("Invalid canonical raster export request");
                }
                if (staged && (edge != 0 || options.page != 0 || request.sequence_frames != 0 ||
                    !FileUtils.test ("/metadata-source", FileTest.IS_REGULAR))) {
                    throw new ImageError.EXPORT ("Invalid staged export request");
                }
                var image = ImageProcessor.render_image (staged || file_backed ?
                    ImageNative.read_staged_pixels (source) : ImageNative.read_pixels (source),
                    request.transform, 0);
                if (staged) {
                    // Do not run a metadata filter on the empty pixel transport. Attach only
                    // validated source tags after the encoder has generated its color profile.
                    var settings = request.processing_options;
                    var metadata = FallbackMetadata.read ("/metadata-source", settings.metadata_mode ());
                    // The host already rejects unverified Glycin ICC conversion. Enforce
                    // the same source-color contract again at the isolated staging boundary.
                    var parser = new Json.Parser ();
                    parser.load_from_data (MetadataReader.color_probe ("/metadata-source"));
                    var facts = parser.get_root ().get_object ();
                    if (facts.get_boolean_member_with_default ("icc", false) ||
                        facts.get_boolean_member_with_default ("icc-invalid", false) ||
                        facts.get_boolean_member_with_default ("unverified-transfer", false)) {
                        throw new ImageError.COLOR_PROFILE (
                            "Fallback pixels cannot attest the original ICC or transfer state");
                    }
                    if (settings.color_profile () == EncoderColorProfile.SOURCE &&
                        !facts.get_boolean_member_with_default ("header-read", false) &&
                        facts.get_int_member_with_default ("qoi-transfer", -1) < 0) {
                        throw new ImageError.COLOR_PROFILE ("Unknown fallback source color");
                    }
                    write_staged_metadata (image, output, request, metadata);
                } else {
                    write_export (image, output, request, request.hdr_hint == 1);
                }
                return;
            }
            Vips.Image? prepared;
            ImageProbe probe;
            var transform = request.transform;
            bool forward_rows = (operation == WorkerOperation.DECODE || operation == WorkerOperation.TILE ||
                operation == WorkerOperation.IMPORT_RASTER) &&
                transform.rotation () == CropRotation.NONE && !transform.flip_y;
            try {
                probe = ImageInspector.inspect_and_prepare_pixels (source, request.hdr_hint,
                    options.page, out prepared, request.sequence_frames, forward_rows);
            } catch (Error error) {
                throw classify_source_error (operation, error);
            }
            if (operation == WorkerOperation.PROBE) {
                MetadataReader.update_probe_metadata (source, options, request.hdr_hint, probe, prepared);
                FileUtils.set_contents (output, probe.serialize ());
                return;
            }
            if (operation != WorkerOperation.THUMBNAIL && operation != WorkerOperation.DECODE &&
                operation != WorkerOperation.TILE && operation != WorkerOperation.IMPORT_RASTER &&
                operation != WorkerOperation.EXPORT) {
                throw new IOError.INVALID_ARGUMENT ("Unknown decoder operation");
            }
            if (operation == WorkerOperation.EXPORT && request.selection_mode () != ExportSelection.NONE) {
                validate_selection (request, probe);
            }
            if (sequence_frame && (int64) probe.width * probe.height >
                EncoderFormat.MAX_ANIMATION_PIXELS) {
                throw new ImageError.MEMORY ("Sequence frame exceeds the per-image pixel budget");
            }
            process_source (operation, source, output, request, edge, probe, prepared,
                sequence_frame);
            if (sequence_frame) {
                // The manifest and encoded still describe the same decoded frame.
                FileUtils.set_contents (output, probe.serialize ());
            }
        }

        /** Rejects a mismatched or unavailable frame/page before starting the encoder. */
        private void validate_selection (WorkerRequest request, ImageProbe probe) throws Error {
            var frame = request.selection_mode () == ExportSelection.FRAME;
            if (frame != probe.animated || request.processing_decode.page >= probe.pages ||
                (probe.timed_sequence && !probe.animated)) {
                throw new ImageError.EXPORT ("The requested image selection is unavailable");
            }
            if (frame && probe.mime == "image/apng" && probe.loader != "apng-native") {
                // The PNG loader may expose a default poster rather than animation frame zero.
                throw new ExportSourceError.CODEC_MISSING (
                    "Selected APNG frames require composited Glycin decoding");
            }
        }

        /** Marks only eligible source-stage failures, never encoder or transform failures. */
        private Error classify_source_error (WorkerOperation operation, Error error) {
            if (operation == WorkerOperation.EXPORT) {
                if (error is ImageError.UNSUPPORTED) {
                    return new ExportSourceError.UNSUPPORTED ("%s", error.message);
                }
                if (error is ImageError.CODEC_MISSING) {
                    return new ExportSourceError.CODEC_MISSING ("%s", error.message);
                }
            }
            return error;
        }

        /** Validates the source-dependent output mode before pixel transforms. */
        private void resolve_export (WorkerRequest request, bool source_hdr) throws Error {
            var settings = request.processing_options;
            var capability = settings.descriptor ();
            request.processing_options = capability.resolve (settings, source_hdr);
            capability.validate_installed (request.processing_options);
        }

        /** Encodes either native-decoded or transported full-resolution working pixels. */
        private void write_export (Vips.Image image, string output, WorkerRequest request,
                                   bool hdr, string? mastering_source = null,
                                   int mastering_page = -1, Vips.Image? mastering_frame = null,
                                   string? metadata_donor = null) throws Error {
            var extension = request.processing_options.output_extension ();
            if (request.selection_mode () != ExportSelection.NONE) {
                // The selected image is a still, not a stacked page/animation strip.
                foreach (var field in new string[] { "n-pages", "page-height", "delay", "loop",
                    "gif-delay", "gif-loop" }) {
                    image.remove (field);
                }
            }
            ExportEngine.write_with_source (image, output + "." + extension,
                request.processing_options, hdr, mastering_source, mastering_page, mastering_frame,
                metadata_donor);
        }

        /** Encodes an editable raster using only its bounded, sanitized import snapshot. */
        private void write_editable (string source, string output, WorkerRequest request, int edge) throws Error {
            var settings = request.processing_options;
            var options = request.processing_decode;
            if (edge != 0 || options.page != 0 || request.sequence_frames != 0 ||
                request.selection_mode () != ExportSelection.NONE || !request.transform.is_default () ||
                !(request.hdr_hint in new int[] { 0, 1 }) ||
                !(settings.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.COMPATIBLE, ExportMetadataMode.REMOVE_ALL }) ||
                settings.has_hdr_metadata () ||
                settings.retain_hdr_mastering || settings.retain_page_metadata ||
                settings.descriptor ().is_coefficient_export (settings) ||
                settings.compression == "source-channels") {
                throw new ImageError.EXPORT ("Invalid editable raster export policy");
            }
            bool staged = ImageNative.validate_staged_pixels (source) == 1;
            if (!staged && ImageNative.validate_canonical_pixels (source) != 1) {
                throw new ImageError.CORRUPT ("Invalid editable raster transport");
            }
            resolve_export (request, request.hdr_hint == 1);
            settings = request.processing_options;
            var image = staged ? ImageNative.read_staged_pixels (source) : ImageNative.read_pixels (source);
            string icc, mastering;
            bool light;
            var metadata = FallbackMetadata.load_editable ("/metadata-source", out icc,
                out mastering, out light);
            if (settings.color_profile () == EncoderColorProfile.SOURCE && icc != "" &&
                request.hdr_hint == 0 && !settings.hdr) {
                var profile = Base64.decode (icc);
                if (Base64.encode (profile) != icc || !ImageNative.restore_editable_icc (image, profile)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid retained editable ICC profile");
                }
            }
            var capability = settings.descriptor ();
            var retain_hdr = request.hdr_hint == 1 && settings.hdr &&
                settings.metadata_mode () == ExportMetadataMode.COMPATIBLE &&
                capability.is_direct_hdr (settings) && capability.kind in new ImageFormat[] {
                    ImageFormat.PNG, ImageFormat.TIFF, ImageFormat.HEIF, ImageFormat.AVIF
                };
            if (retain_hdr && mastering != "") {
                var payload = Base64.decode (mastering);
                if (Base64.encode (payload) != mastering ||
                    !ImageNative.restore_editable_mastering (image, payload)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid retained editable mastering payload");
                }
            }
            write_staged_metadata (image, output, request, metadata,
                retain_hdr && mastering != "", retain_hdr && light);
        }

        /** Attaches isolated descriptive tags after encoding either kind of staged canonical raster. */
        private void write_staged_metadata (Vips.Image image, string output, WorkerRequest request,
                                            FallbackMetadata metadata,
                                            bool retain_mastering = false,
                                            bool measure_light = false) throws Error {
            var settings = request.processing_options;
            if (settings.metadata_mode () == ExportMetadataMode.REMOVE_ALL) {
                write_export (image, output, request, request.hdr_hint == 1);
                return;
            }
            var encoding = settings.snapshot ();
            encoding.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            encoding.retain_hdr_mastering = retain_mastering;
            if (measure_light) {
                encoding.max_cll_nits = encoding.max_fall_nits = -1;
            }
            request.processing_options = encoding;
            string? donor = null;
            try {
                if (settings.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                    settings.format in new string[] { "png", "jxl", "heif", "avif", "uhdr" }) {
                    donor = metadata.prepare_donor (output, settings);
                }
                write_export (image, output, request, request.hdr_hint == 1, null, -1,
                    retain_mastering ? image : null, donor);
                metadata.write (output + "." + encoding.output_extension (), settings, donor);
            } finally {
                request.processing_options = settings;
                if (donor != null) {
                    FileUtils.unlink (donor);
                }
            }
        }

        /** Validates the canonical raster transport and identifies its file-backed layout. */
        private bool validate_buffer (string source, WorkerRequest request) throws Error {
            var staged = ImageNative.validate_staged_pixels (source) == 1;
            if (request.selection_mode () != ExportSelection.NONE || request.options.page != 0 ||
                request.sequence_frames != 0 || !(request.hdr_hint in new int[] { 0, 1 }) ||
                (!staged && ImageNative.validate_canonical_pixels (source) != 1)) {
                throw new ImageError.CORRUPT ("Invalid canonical raster buffer");
            }
            return staged;
        }

        /** Produces a bounded worker pixel-buffer representation. */
        private void render_buffer (string source, string output, WorkerRequest request, int edge,
                                    bool staged)
                                    throws Error {
            var image = ImageProcessor.render_image (staged ? ImageNative.read_staged_pixels (source) :
                ImageNative.read_pixels (source), request.transform, edge);
            if (request.processing_decode.sdr_presentation) {
                image = ToneMapper.map (image, request.processing_decode.tone_mapping ());
            }
            ImageNative.write_pixels (image, output);
        }

        /** Loads the requested source inside the validated worker environment. */
        private void process_source (WorkerOperation operation, string source, string output,
                                     WorkerRequest request, int edge, ImageProbe probe,
                                     Vips.Image? prepared, bool sequence_frame) throws Error {
            var options = request.processing_decode;
            bool page_color = false;
            if (operation == WorkerOperation.EXPORT) {
                var encoding = request.processing_options;
                var descriptor = encoding.descriptor ();
                page_color = sequence_frame && request.selection_mode () == ExportSelection.PAGE &&
                    descriptor.kind == ImageFormat.TIFF &&
                    encoding.color_profile () == EncoderColorProfile.SOURCE &&
                    !encoding.output_hdr (probe.hdr) &&
                    !EncoderLayouts.uses_precision_layout (descriptor, encoding);
                resolve_export (request, probe.hdr);
            }
            if (operation == WorkerOperation.THUMBNAIL && probe.raw) {
                options.raw_preview_only = options.raw_preview_first;
            }
            Vips.Image input;
            try {
                input = prepared ?? ImageInspector.open_pixels (source, probe, options);
            } catch (Error e) {
                if (operation != WorkerOperation.THUMBNAIL || !options.raw_preview_only) {
                    throw classify_source_error (operation, e);
                }
                options.raw_preview_only = false;
                input = ImageInspector.open_pixels (source, probe, options);
            }
            Vips.Image oriented;
            ImageProcessor.check (Vips.autorot (input, out oriented, null));
            probe.width = oriented.width ();
            probe.height = oriented.height ();
            probe.has_alpha = input.has_alpha ();
            if (options.raw_preview_only && probe.raw) {
                probe.depth = input.format () == 2 || input.format () == 3 ? 16 : 8;
                probe.embedded_preview = true;
                probe.region = false;
                probe.loader = "LibRaw embedded preview";
            }
            if (operation == WorkerOperation.DECODE) {
                MetadataReader.update_probe_metadata (source, options, request.hdr_hint, probe, prepared);
            }
            if (probe.vector && edge > 0) {
                // Resolve the same integer source rectangle as raster export.
                var crop = request.transform;
                int x, y, width, height;
                ImageProcessor.resolve_crop (crop, probe.width, probe.height,
                    out x, out y, out width, out height);
                input = ImageNative.svg_region (source, (double) x / probe.width,
                    (double) y / probe.height, (double) width / probe.width,
                    (double) height / probe.height, probe.width, probe.height, edge);
                request.transform.crop_x = request.transform.crop_y = 0;
                request.transform.crop_width = request.transform.crop_height = 1;
            }
            var image = ImageProcessor.render_image (input, request.transform, edge);
            if (operation == WorkerOperation.EXPORT) {
                var settings = request.processing_options;
                if (page_color) {
                    // Derive the profile from the actual selected page's working image.
                    // The staged TIFF carries it through final directory assembly.
                    var parser = new Json.Parser ();
                    parser.load_from_data (ImageNative.image_details (image));
                    settings.set_color_profile (EncoderColorProfile.for_source_details (
                        parser.get_root ().get_object (), probe.hdr));
                }
                var capability = settings.descriptor ();
                if (sequence_frame && request.selection_mode () == ExportSelection.FRAME &&
                    capability.kind == ImageFormat.PNG && capability.preserves_sequence_hdr (settings, probe.hdr)) {
                    ExportEngine.write_automatic_hdr_stage (input, image,
                        output + "." + capability.id, settings, probe.hdr);
                    return;
                }
                var descriptive = settings.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.REMOVE_GPS,
                    ExportMetadataMode.REMOVE_IDENTIFYING,
                    ExportMetadataMode.COMPATIBLE
                } && !settings.retain_page_metadata;
                // Automatically retain verified mastering data on compatible direct HDR
                // destinations. Old content-light measurements do not describe edited pixels.
                var automatic_mastering = settings.metadata_mode () == ExportMetadataMode.COMPATIBLE && settings.hdr &&
                    probe.hdr && capability.is_direct_hdr (settings) &&
                    settings.format in new string[] { "png", "tiff", "heif", "avif" } &&
                    settings.mastering_mode () == MasteringDisplay.NONE && !settings.retain_page_metadata &&
                    !settings.retain_hdr_mastering && ImageNative.has_mastering_payload (input);
                // Old light measurements cannot describe transformed output samples.
                var automatic_light = !sequence_frame && settings.metadata_mode () == ExportMetadataMode.COMPATIBLE &&
                    settings.hdr && probe.hdr && capability.is_direct_hdr (settings) &&
                    settings.format in new string[] { "png", "tiff", "heif", "avif" } &&
                    settings.max_cll_nits == 0 && settings.max_fall_nits == 0 &&
                    !settings.retain_page_metadata &&
                    ExportEngine.has_source_light (input);
                if (settings.retain_page_metadata || settings.retain_hdr_mastering ||
                    descriptive || automatic_mastering || automatic_light) {
                    var frame_mastering = request.selection_mode () == ExportSelection.FRAME && probe.animated &&
                        probe.loader in new string[] { "apng-native", "libheif-sequence", "libavif-sequence" };
                    var tiff_mastering = probe.mime == "image/tiff" && !probe.animated &&
                        !probe.timed_sequence;
                    var decoded_mastering = frame_mastering || tiff_mastering || automatic_mastering;
                    var item_mastering = request.selection_mode () == ExportSelection.PAGE &&
                        probe.loader == "libheif-collection" && !probe.animated &&
                        !probe.timed_sequence && !probe.gain_map && probe.pages > 1;
                    if (settings.retain_page_metadata &&
                        (probe.mime != "image/tiff" || probe.animated) ||
                        settings.retain_hdr_mastering &&
                        (!probe.hdr || (!decoded_mastering && !item_mastering &&
                         (!(probe.mime in new string[] { "image/png", "image/heif", "image/heic",
                            "image/avif" }) || probe.timed_sequence || probe.animated ||
                            probe.pages > 1)))) {
                        throw new ImageError.EXPORT ("Source cannot supply the requested metadata");
                    }
                    FallbackMetadata? metadata = null;
                    string? donor = null;
                    var item_stage = sequence_frame && request.selection_mode () == ExportSelection.PAGE &&
                        settings.format == "png" && settings.metadata_mode () == ExportMetadataMode.COMPATIBLE;
                    if (descriptive) {
                        metadata = FallbackMetadata.read_selected (source, output, probe,
                            options.page, settings.metadata_mode ());
                        if (metadata != null && settings.format in new string[] {
                            "png", "jxl", "heif", "avif", "uhdr" }) {
                            var donor_settings = settings.snapshot ();
                            if (item_stage) {
                                // Use the HEIF-compatible EXIF/XMP subset and a canonical
                                // JPEG donor, then transfer into the private PNG record.
                                donor_settings.format = "heif";
                            }
                            donor = metadata.prepare_donor (output, donor_settings);
                        }
                    }
                    var encoding = settings.snapshot ();
                    encoding.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
                    encoding.retain_page_metadata = false;
                    encoding.retain_hdr_mastering = settings.retain_hdr_mastering || automatic_mastering;
                    if (automatic_light) {
                        encoding.max_cll_nits = encoding.max_fall_nits = -1;
                    }
                    request.processing_options = encoding;
                    try {
                        write_export (image, output, request, probe.hdr,
                            encoding.retain_hdr_mastering && !decoded_mastering ? source : null,
                            encoding.retain_hdr_mastering && item_mastering ? options.page : -1,
                            encoding.retain_hdr_mastering && decoded_mastering ? input : null,
                            donor);
                        var target = output + "." + encoding.output_extension ();
                        if (settings.retain_page_metadata) {
                            var before = ImageNative.metadata_color_identity (target);
                            ImageNative.transfer_tiff_metadata (source, options.page, target,
                                settings.metadata_mode ().token ());
                            if (before != ImageNative.metadata_color_identity (target)) {
                                throw new ImageError.EXPORT ("TIFF metadata changed output color or geometry");
                            }
                        } else if (item_stage) {
                            if (donor != null) {
                                ImageNative.attach_descriptive_metadata (donor, target, "png-item");
                            }
                        } else if (metadata != null) {
                            metadata.write (target, settings, donor);
                        }
                    } finally {
                        if (donor != null) {
                            FileUtils.unlink (donor);
                        }
                        request.processing_options = settings;
                    }
                } else {
                    write_export (image, output, request, probe.hdr);
                }
            } else if (operation == WorkerOperation.IMPORT_RASTER) {
                FallbackMetadata metadata;
                try {
                    metadata = FallbackMetadata.read_selected (source, output, probe, options.page);
                } catch (Error error) {
                    debug ("Optional editable metadata omitted: %s", error.message);
                    metadata = new FallbackMetadata ();
                }
                metadata.save_editable (output + ".metadata",
                    probe.hdr ? "" : ImageNative.capture_editable_icc (image),
                    probe.hdr ? ImageNative.capture_editable_mastering (input) : "",
                    probe.hdr && ExportEngine.has_source_light (input));
                ImageNative.write_pixel_strips (image, output);
                FileUtils.set_contents (output, "%d %d".printf (image.width (), image.height ()));
            } else if (operation == WorkerOperation.THUMBNAIL) {
                write_thumbnail (image, output, request, probe.hdr);
            } else {
                if (probe.hdr && options.sdr_presentation) {
                    image = ToneMapper.map (image, options.tone_mapping ());
                }
                ImageNative.write_pixels (image, output);
                if (operation == WorkerOperation.DECODE) {
                    FileUtils.set_contents ("/job/image.json", probe.serialize ());
                }
            }
        }

        /** Produces a thumbnail in the desktop cache-compatible format. */
        private void write_thumbnail (Vips.Image input, string output, WorkerRequest request,
                                      bool hdr) throws Error {
            var image = hdr ? ToneMapper.map (input, request.processing_decode.tone_mapping ()) : input;
            Vips.Image srgb;
            ImageProcessor.check (Vips.colorspace (image, out srgb, 22, null));
            ImageNative.tag_srgb (srgb);
            foreach (var field in srgb.fields ()) {
                if (field.has_prefix ("exif-") || field.has_prefix ("png-comment-") ||
                        field == "exif-data" || field == "xmp-data" || field == "iptc-data") {
                    srgb.remove (field);
                }
            }
            if (request.thumbnail_uri != "" && request.thumbnail_mtime != "") {
                srgb.set_string ("png-comment-0-Thumb::URI", request.thumbnail_uri);
                srgb.set_string ("png-comment-1-Thumb::MTime", request.thumbnail_mtime);
            }
            ImageProcessor.check (srgb.write_to_file (output + ".png", null));
        }
    }
}
