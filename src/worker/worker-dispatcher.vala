namespace ImageKit {
    namespace WorkerDispatcher {
        /** Validates normalized sequence settings before invoking the native writer. */
        private static void write_sequence (string source, string output, ExportOptions settings)
                                            throws Error {
            var capability = EncoderFormat.lookup (settings.format);
            var hdr = settings.output_hdr (false);
            capability.validate_animation (settings, hdr);
            capability.validate_installed (settings);
            if (!capability.uses_sequence_writer () || settings.bit_depth == 0 ||
                settings.width != 0 || settings.height != 0 || settings.scale != 1 ||
                settings.get_alpha_policy () != ExportAlphaMode.LEGACY || settings.sequence_loop_count != -1 ||
                settings.sequence_timing != "exact") {
                throw new ImageError.EXPORT ("Invalid normalized sequence settings");
            }
            var transfer = hdr && capability.is_direct_hdr (settings) ?
                capability.representation (settings) == "hlg" ? 18 : 16 :
                settings.profile == "rec2020-sdr" && capability.kind != ImageFormat.TIFF ? 14 : 13;
            if (capability.kind == ImageFormat.TIFF && (settings.has_hdr_metadata () ||
                settings.retain_hdr_mastering)) {
                throw new ImageError.EXPORT ("TIFF HDR metadata must be authored in each staged page");
            }
            try {
                if (settings.has_jxl_tone_mapping ()) {
                    ImageNative.write_jxl_sequence_tone (source, output + ".jxl", settings.bit_depth,
                        transfer, settings.quality, settings.lossless, settings.jxl_min_nits,
                        settings.jxl_linear_below, settings.jxl_relative_to_max_display);
                    return;
                }
                if (capability.id == "heif" && (settings.has_hdr_metadata () ||
                    settings.retain_hdr_mastering)) {
                    ImageNative.write_heif_sequence_hdr (source, output + ".heif", settings.bit_depth,
                        transfer, settings.quality, settings.mastering_display,
                        settings.mastering_min_nits, settings.mastering_max_nits,
                        settings.max_cll_nits, settings.max_fall_nits, settings.retain_hdr_mastering);
                    return;
                }
                if (capability.id == "avif" && (settings.retain_hdr_mastering ||
                    settings.mastering_display != "none" || settings.measures_hdr_light ())) {
                    ImageNative.write_avif_frames_hdr (source, output + ".avif", settings.bit_depth,
                        transfer, settings.quality, settings.mastering_display,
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
                        transfer, settings.compression, settings.mastering_display,
                        settings.mastering_min_nits, settings.mastering_max_nits,
                        settings.max_cll_nits, settings.max_fall_nits);
                    return;
                }
                ImageNative.write_sequence_metadata (source, output + "." + capability.id,
                    capability.id, settings.bit_depth, transfer, settings.quality,
                    settings.lossless, settings.compression, settings.retain_page_metadata);
            } catch (Error error) {
                throw new ImageError.EXPORT ("%s", error.message);
            }
        }

        /** Assembles an untimed collection using the same isolated publication contract. */
        private static void write_collection (string source, string output, ExportOptions settings)
                                               throws Error {
            var capability = EncoderFormat.lookup (settings.format);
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
                capability.representation (settings) == "hlg" ? 18 : 16 :
                settings.profile == "rec2020-sdr" ? 14 : 13;
            if (settings.metadata == "compatible") {
                ImageNative.write_collection_descriptive (source, output + "." + capability.id,
                    capability.id, settings.bit_depth, transfer, settings.quality,
                    settings.mastering_display, settings.mastering_min_nits,
                    settings.mastering_max_nits, settings.max_cll_nits, settings.max_fall_nits,
                    settings.retain_hdr_mastering);
                return;
            }
            if (settings.has_hdr_metadata () || settings.retain_hdr_mastering) {
                ImageNative.write_collection_hdr (source, output + "." + capability.id,
                    capability.id, settings.bit_depth, transfer, settings.quality,
                    settings.mastering_display, settings.mastering_min_nits,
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
                EncoderLayouts.uses_basis (capability, settings) || EncoderLayouts.is_texture_layout (capability, settings) ||
                EncoderLayouts.supercompressed_block (capability, settings) != "" ||
                EncoderLayouts.texture_outer_compression (capability, settings) != "") {
                collection_id = capability.id + "-" + settings.compression;
            }
            if (collection_id == "ktx2-none-zstd" || collection_id == "ktx2-none-zlib") {
                collection_id = "ktx2" + EncoderLayouts.texture_outer_compression (capability, settings);
            }
            if (EncoderLayouts.uses_named_exr_channels (capability, settings)) {
                collection_id = "exr-" + settings.compression;
            }
            if (advanced) {
                collection_id = EncoderLayouts.advanced_collection_id (capability, settings);
            }
            ImageNative.write_collection (source, output + "." + capability.id,
                collection_id, settings.bit_depth, transfer, settings.quality, settings.lossless);
        }

        /** Reports checked container ranges without decoding any audio or video tracks. */
        private static void inspect_motion (WorkerOperation operation, string source, string output)
                                            throws Error {
            var facts = new Json.Object ();
            facts.set_int_member ("version", 1);
            if (operation == WorkerOperation.MOTION_PROBE) {
                int64 offset, length, timestamp;
                int kind;
                var result = ImageNative.motion_probe (source, out offset, out length,
                    out timestamp, out kind);
                if (result < 0) {
                    throw new ImageError.CORRUPT ("Invalid motion-photo container");
                }
                facts.set_int_member ("layout", result == 0 ? 0 : kind);
                facts.set_int_member ("offset", offset);
                facts.set_int_member ("length", length);
                facts.set_int_member ("timestamp-us", timestamp);
            } else if (operation == WorkerOperation.MOTION_IDENTIFIER) {
                int status;
                var identifier = ImageNative.motion_identifier (source, out status);
                if (status < 0 || (status == 1 && identifier == null)) {
                    throw new ImageError.CORRUPT ("Invalid still pairing metadata");
                }
                facts.set_string_member ("identifier", identifier ?? "");
            } else {
                var length = ImageNative.motion_companion_size (source);
                if (length <= 0) {
                    throw new ImageError.CORRUPT ("Invalid companion container framing");
                }
                facts.set_int_member ("length", length);
            }
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (facts);
            FileUtils.set_contents (output, Json.to_string (node, false));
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
            if (operation.is_retired_pair ()) {
                throw new ImageError.UNSUPPORTED ("Independent HDR rendition authoring was retired");
            }
            string json;
            FileUtils.get_contents (request_path, out json);
            var request = WorkerRequest.deserialize (json);
            var options = request.options;
            if (request.export_options.has_jxl_tone_mapping () &&
                !operation.supports_jxl_tone ()) {
                throw new ImageError.EXPORT ("JPEG XL tone metadata requires an export operation");
            }
            if (options.icc_environment != "") {
                if (!operation.supports_icc_source () ||
                    !ImageNative.configure_icc_environment (options.icc_environment)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid or unsupported ICC environment request");
                }
            }
            if (options.icc_visualization_profile != "") {
                var profile = Base64.decode (options.icc_visualization_profile);
                if (!operation.supports_icc_source () ||
                    Base64.encode (profile) != options.icc_visualization_profile ||
                    !ImageNative.configure_icc_visualization (profile)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid or unsupported ICC visualization request");
                }
            }
            if ((request.version == 14 || request.version == 15) &&
                !operation.supports_still_export ()) {
                throw new ImageError.DECODE ("Gain-map profiles require a still export");
            }
            if (request.transform.version == 4 && operation != WorkerOperation.DECODE &&
                operation != WorkerOperation.EXPORT) {
                throw new ImageError.INVALID_RECIPE ("HLG reference display requires a source still");
            }
            if (operation == WorkerOperation.MOTION_PROBE ||
                operation == WorkerOperation.MOTION_COMPANION ||
                operation == WorkerOperation.MOTION_IDENTIFIER) {
                if (edge_argument != "0" || request.export_selection != "none" ||
                    !request.transform.is_default ()) {
                    throw new ImageError.DECODE ("Invalid motion discovery request");
                }
                inspect_motion (operation, source, output);
                return;
            }
            if (operation == WorkerOperation.FRAME_TIMING || operation == WorkerOperation.FRAME_TIMING_HEIF) {
                if (request.version != 1 || edge_argument != "0" ||
                    request.export_selection != "none" || options.page != 0 ||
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
                if (request.export_selection != "range" || edge_argument != "0") {
                    throw new ImageError.EXPORT ("Invalid APNG range operation");
                }
                ApngRangeWriter.write (source, output, request);
                return;
            }
            if (request.export_selection == "range") {
                throw new ImageError.EXPORT ("Range selection requires APNG range export");
            }
            var media_source = operation == WorkerOperation.RENDER_MEDIA_SOURCE ||
                operation == WorkerOperation.EXPORT_MEDIA_SOURCE;
            if (media_source || operation == WorkerOperation.RENDER_MEDIA_FRAME ||
                operation == WorkerOperation.EXPORT_MEDIA_FRAME) {
                if (request.export_selection != "none" || options.page != 0 ||
                    request.sequence_frames != 0 || !(request.hdr_hint in new int[] { 0, 1 }) ||
                    (media_source ? ImageNative.media_validate_staged_pixels (source) :
                        ImageNative.media_validate_pixels (source)) != 1) {
                    throw new ImageError.CORRUPT ("Invalid linear media frame");
                }
                if (operation == WorkerOperation.EXPORT_MEDIA_FRAME ||
                    operation == WorkerOperation.EXPORT_MEDIA_SOURCE) {
                    if (edge_argument != "0" || request.export_options.metadata != "remove-all" ||
                        request.export_options.has_sequence_policy () ||
                        request.export_options.reference_white_nits != WorkingColor.REFERENCE_WHITE_NITS) {
                        throw new ImageError.EXPORT ("Invalid media frame export policy");
                    }
                    operation = WorkerOperation.EXPORT_BUFFER;
                } else {
                    if (media_source && edge_argument == "0") {
                        throw new ImageError.DECODE ("File-backed media rendering requires an edge");
                    }
                    operation = WorkerOperation.RENDER_BUFFER;
                }
            }

            var sequence_frame = operation == WorkerOperation.EXPORT_SEQUENCE_FRAME;
            if (sequence_frame) {
                var format = EncoderFormat.lookup (request.export_options.format);
                var collection_stage = EncoderLayouts.uses_advanced_collection (format, request.export_options,
                    request.export_options.output_hdr (false)) ||
                    EncoderLayouts.uses_icon_collection_profile (format, request.export_options);
                if (!(request.export_selection in new string[] { "frame", "page" }) ||
                    edge_argument != "0" || (request.export_options.metadata != "remove-all" &&
                        !request.export_options.retain_page_metadata &&
                        !(request.export_selection == "page" && format.kind == ImageFormat.PNG &&
                          request.export_options.metadata == "compatible")) ||
                    (!collection_stage &&
                        !(request.export_options.format in new string[] { "png", "tiff", "exr" }))) {
                    throw new ImageError.EXPORT ("Invalid sequence frame request");
                }
                operation = WorkerOperation.EXPORT;
            }
            if (request.export_options.has_sequence_policy ()) {
                throw new ImageError.EXPORT ("Sequence timing must be resolved before staging");
            }
            if (operation == WorkerOperation.EXPORT_ANIMATION) {
                if (!(request.export_selection in new string[] {
                    "animation", "sequence", "collection" }) ||
                    edge_argument != "0" ||
                    options.page != 0 || request.sequence_frames != 0 ||
                    !request.transform.is_default ()) {
                    throw new ImageError.EXPORT ("Invalid animation export request");
                }
                if (request.export_selection == "collection") {
                    write_collection (source, output, request.export_options);
                } else if (request.export_selection == "sequence") {
                    var settings = request.export_options;
                    var format = EncoderFormat.lookup (settings.format);
                    if (format.supports_animation_metadata () && settings.metadata != "remove-all") {
                        if (!FileUtils.test ("/metadata-source", FileTest.IS_REGULAR)) {
                            throw new ImageError.EXPORT ("Missing private animation staging stream");
                        }
                        write_sequence ("/metadata-source", output, settings);
                        // Read global tags once, after the codec has verified the entire timeline.
                        var metadata = FallbackMetadata.read_animation (source, output, settings.metadata);
                        metadata.write (output + "." + format.id, settings);
                    } else {
                        write_sequence (source, output, settings);
                    }
                } else {
                    var settings = request.export_options;
                    var format = EncoderFormat.lookup (settings.format);
                    if (format.kind == ImageFormat.WEBP && settings.metadata != "remove-all") {
                        if (!FileUtils.test ("/metadata-source", FileTest.IS_REGULAR)) {
                            throw new ImageError.EXPORT ("Missing private animation staging stream");
                        }
                        AnimationWriter.write ("/metadata-source", output, settings);
                        var metadata = FallbackMetadata.read_animation (source, output, settings.metadata);
                        metadata.write (output + ".webp", settings, null, true);
                    } else {
                        AnimationWriter.write (source, output, settings);
                    }
                }
                return;
            }
            if (request.export_selection == "animation" || request.export_selection == "sequence" ||
                request.export_selection == "collection" ||
                (request.export_selection != "none" && operation != WorkerOperation.EXPORT)) {
                throw new ImageError.EXPORT ("Image selection requires a source export");
            }
            int edge = int.parse (edge_argument);
            if (edge < 0 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid output edge");
            }
            if (request.export_selection != "none" &&
                (edge != 0 || options.raw_preview_only || options.sdr_presentation)) {
                throw new ImageError.EXPORT ("Selected image export requires original pixels");
            }
            if (operation == WorkerOperation.RENDER_BUFFER) {
                render_buffer (source, output, request, edge, media_source);
                return;
            }
            if (operation == WorkerOperation.COLOR_PROBE) {
                FileUtils.set_contents (output, MetadataReader.color_probe (source));
                return;
            }
            if (operation == WorkerOperation.EXPORT || operation == WorkerOperation.EXPORT_BUFFER ||
                operation == WorkerOperation.EXPORT_STAGED) {
                var encoding = request.export_options;
                if (encoding == null) {
                    throw new ImageError.EXPORT ("Missing export options");
                }
                encoding.validate ();
                var capability = EncoderFormat.lookup (encoding.format);
                capability.validate_installed (encoding);
                if (options.icc_visualization_profile != "" &&
                    (encoding.compression == "source-channels" || capability.is_coefficient_export (encoding))) {
                    throw new ImageError.COLOR_PROFILE ("ICC visualization requires pixel conversion");
                }
                if (encoding.format == "exr" && encoding.compression == "source-channels") {
                    if (operation != WorkerOperation.EXPORT || edge != 0 || !request.transform.is_default () ||
                        request.export_selection == "frame" || options.raw_preview_only ||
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
                    if (request.export_selection == "frame" || options.page != 0) {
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
                if (staged && (edge != 0 || options.page != 0 || request.sequence_frames != 0 ||
                    !FileUtils.test ("/metadata-source", FileTest.IS_REGULAR))) {
                    throw new ImageError.EXPORT ("Invalid staged export request");
                }
                var image = ImageProcessor.render_image (staged || media_source ?
                    ImageNative.read_staged_pixels (source) : ImageNative.read_pixels (source),
                    request.transform, 0);
                if (staged) {
                    // Do not run a metadata filter on the empty pixel transport. Attach only
                    // validated source tags after the encoder has generated its color profile.
                    var settings = request.export_options;
                    var metadata = FallbackMetadata.read ("/metadata-source", settings.metadata);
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
                    if (settings.profile == "source" &&
                        !facts.get_boolean_member_with_default ("header-read", false) &&
                        facts.get_int_member_with_default ("qoi-transfer", -1) < 0) {
                        throw new ImageError.COLOR_PROFILE ("Unknown fallback source color");
                    }
                    var encoding = settings.snapshot ();
                    encoding.metadata = "remove-all";
                    request.export_options = encoding;
                    string? donor = null;
                    try {
                        if (settings.format in new string[] { "png", "jxl", "heif", "avif", "uhdr" }) {
                            donor = metadata.prepare_donor (output, settings);
                        }
                        write_export (image, output, request, request.hdr_hint == 1,
                            null, -1, null, donor);
                        var suffix = encoding.format == "uhdr" ? "jpg" : encoding.format;
                        metadata.write (output + "." + suffix, settings, donor);
                    } finally {
                        if (donor != null) {
                            FileUtils.unlink (donor);
                        }
                    }
                } else {
                    write_export (image, output, request, request.hdr_hint == 1);
                }
                return;
            }
            Vips.Image? prepared;
            ImageProbe probe;
            try {
                probe = ImageInspector.inspect_and_prepare_pixels (source, request.hdr_hint,
                    options.page, out prepared, request.sequence_frames);
            } catch (Error error) {
                throw classify_source_error (operation, error);
            }
            if (options.icc_visualization_profile != "" &&
                (prepared == null || prepared.type_of ("majoris-image-icc-multiplex") == Type.INVALID)) {
                throw new ImageError.COLOR_PROFILE ("Source has no supported material identification profile");
            }
            if (operation == WorkerOperation.PROBE) {
                MetadataReader.update_probe_metadata (source, options, request.hdr_hint, probe, prepared);
                FileUtils.set_contents (output, probe.serialize ());
                return;
            }
            if (operation != WorkerOperation.THUMBNAIL && operation != WorkerOperation.DECODE &&
                operation != WorkerOperation.TILE &&
                operation != WorkerOperation.EXPORT) {
                throw new IOError.INVALID_ARGUMENT ("Unknown decoder operation");
            }
            if (operation == WorkerOperation.EXPORT && request.export_selection != "none") {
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
            var frame = request.export_selection == "frame";
            if (frame != probe.animated || request.options.page >= probe.pages ||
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
            var settings = request.export_options;
            var capability = EncoderFormat.lookup (settings.format);
            request.export_options = capability.resolve (settings, source_hdr);
            capability.validate_installed (request.export_options);
        }

        /** Encodes either native-decoded or transported full-resolution working pixels. */
        private void write_export (Vips.Image image, string output, WorkerRequest request,
                                   bool hdr, string? mastering_source = null,
                                   int mastering_page = -1, Vips.Image? mastering_frame = null,
                                   string? metadata_donor = null) throws Error {
            var extension = request.export_options.format == "uhdr" ? "jpg"
                : request.export_options.format;
            if (request.export_selection != "none") {
                // The selected image is a still, not a stacked page/animation strip.
                foreach (var field in new string[] { "n-pages", "page-height", "delay", "loop",
                    "gif-delay", "gif-loop" }) {
                    image.remove (field);
                }
            }
            ExportEngine.write_with_source (image, output + "." + extension,
                request.export_options, hdr, mastering_source, mastering_page, mastering_frame,
                metadata_donor);
        }

        /** Produces a bounded worker pixel-buffer representation. */
        private void render_buffer (string source, string output, WorkerRequest request, int edge,
                                    bool staged)
                                    throws Error {
            var image = ImageProcessor.render_image (staged ? ImageNative.read_staged_pixels (source) :
                ImageNative.read_pixels (source), request.transform, edge);
            if (request.options.sdr_presentation) {
                image = ToneMapper.map (image, ToneMappingMode.for_decode (request.options.tone_mode));
            }
            ImageNative.write_pixels (image, output);
        }

        /** Loads the requested source inside the validated worker environment. */
        private void process_source (WorkerOperation operation, string source, string output,
                                     WorkerRequest request, int edge, ImageProbe probe,
                                     Vips.Image? prepared, bool sequence_frame) throws Error {
            var options = request.options;
            if (request.transform.version == 4 && (probe.animated || probe.timed_sequence ||
                probe.pages > 1 || probe.gain_map || probe.raw || probe.vector)) {
                throw new ImageError.INVALID_RECIPE ("HLG reference display requires original still samples");
            }
            if (operation == WorkerOperation.EXPORT) {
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
            if (probe.vector && edge > 0 && request.transform.angle == 0) {
                // Resolve the same integer source rectangle as raster export. Arbitrary
                // rotation must run at original dimensions before safe trim and downsampling.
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
                var settings = request.export_options;
                var descriptive = settings.metadata in new string[] { "remove-gps",
                    "remove-identifying", "compatible" } && !settings.retain_page_metadata;
                var capability = EncoderFormat.lookup (settings.format);
                // Automatically retain verified mastering data on compatible direct HDR
                // destinations. Old content-light measurements do not describe edited pixels.
                var automatic_mastering = settings.metadata == "compatible" && settings.hdr &&
                    probe.hdr && capability.is_direct_hdr (settings) &&
                    settings.format in new string[] { "png", "tiff", "heif", "avif" } &&
                    settings.mastering_display == "none" && !settings.retain_page_metadata &&
                    !settings.retain_hdr_mastering && ImageNative.has_mastering_payload (input);
                if (settings.retain_page_metadata || settings.retain_hdr_mastering ||
                    descriptive || automatic_mastering) {
                    var frame_mastering = request.export_selection == "frame" && probe.animated &&
                        probe.loader in new string[] { "apng-native", "libheif-sequence", "libavif-sequence" };
                    var tiff_mastering = probe.mime == "image/tiff" && !probe.animated &&
                        !probe.timed_sequence;
                    var decoded_mastering = frame_mastering || tiff_mastering || automatic_mastering;
                    var item_mastering = request.export_selection == "page" &&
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
                    var item_stage = sequence_frame && request.export_selection == "page" &&
                        settings.format == "png" && settings.metadata == "compatible";
                    if (descriptive) {
                        if (!probe.animated && !probe.timed_sequence &&
                            probe.mime in new string[] { "image/heif", "image/heic", "image/avif" }) {
                            metadata = FallbackMetadata.read_heif_item (source, options.page, output,
                                settings.metadata);
                        } else if (!probe.animated && probe.pages > 1) {
                            if (probe.mime == "image/tiff" && settings.metadata == "compatible") {
                                metadata = FallbackMetadata.read_tiff_page (source, options.page,
                                    settings.metadata);
                            } else if (settings.metadata != "compatible") {
                                throw new ImageError.EXPORT ("Select page-local TIFF metadata explicitly");
                            }
                            // Other independent page carriers must not inherit primary-item tags.
                        } else if (probe.mime == "image/jxl") {
                            metadata = FallbackMetadata.read_jxl (source, output, settings.metadata);
                        } else {
                            metadata = FallbackMetadata.read (source, settings.metadata);
                        }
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
                    encoding.metadata = "remove-all";
                    encoding.retain_page_metadata = false;
                    encoding.retain_hdr_mastering = settings.retain_hdr_mastering || automatic_mastering;
                    request.export_options = encoding;
                    try {
                        write_export (image, output, request, probe.hdr,
                            encoding.retain_hdr_mastering && !decoded_mastering ? source : null,
                            encoding.retain_hdr_mastering && item_mastering ? options.page : -1,
                            encoding.retain_hdr_mastering && decoded_mastering ? input : null,
                            donor);
                        var target = output + "." + (encoding.format == "uhdr" ? "jpg" : encoding.format);
                        if (settings.retain_page_metadata) {
                            var before = ImageNative.metadata_color_identity (target);
                            ImageNative.transfer_tiff_metadata (source, options.page, target,
                                settings.metadata);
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
                        request.export_options = settings;
                    }
                } else {
                    write_export (image, output, request, probe.hdr);
                }
            } else if (operation == WorkerOperation.THUMBNAIL) {
                write_thumbnail (image, output, request, probe.hdr);
            } else {
                if (probe.hdr && options.sdr_presentation) {
                    image = ToneMapper.map (image, ToneMappingMode.for_decode (options.tone_mode));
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
            var image = hdr ? ToneMapper.map (input, ToneMappingMode.for_decode (request.options.tone_mode)) : input;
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
