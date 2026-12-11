namespace ImageKit {
    /** Indicates where Glycin-derived color interpretation originated. */
    internal enum GlycinColorProvenance {
        /** Source explicitly identifies an sRGB color state. */
        TAGGED_SRGB,
        /** ICC conversion could not be independently verified. */
        ICC_CONVERSION_UNVERIFIED,
        /** No source profile was available, so sRGB is assumed. */
        ASSUMED_SRGB,
        /** The source color state could not be determined. */
        UNKNOWN,
        /** QOI metadata explicitly indicates the sRGB transfer function. */
        TAGGED_QOI_SRGB,
        /** QOI metadata explicitly indicates linear transfer values. */
        QOI_LINEAR
    }

    /** Holds one document-scoped Glycin decoder between forward animation requests. */
    internal class GlycinFrameCursor : Object {
#if HAVE_GLYCIN
        /** Glycin image handle that owns its sandboxed decoding session. */
        internal Gly.Image? image { get; private set; }
        /** Source version against which the retained decoder was opened. */
        private string identity;
        /** Most recently consumed zero-based frame index. */
        internal int index { get; private set; }
        private Mutex mutex;
        private bool busy;
        private bool valid = true;

        /** Retains the loader after the first verified animation frame. */
        internal GlycinFrameCursor (Gly.Image image, string identity, int index) {
            this.image = image;
            this.identity = identity;
            this.index = index;
        }

        /** Reserves this decoder for a strictly forward request on the same source version. */
        internal bool try_claim (string stamp, int target) {
            mutex.lock ();
            bool can_reuse = valid && !busy && image != null && stamp != "" &&
                stamp == identity && target > index;
            if (can_reuse) {
                busy = true;
            }
            mutex.unlock ();
            return can_reuse;
        }

        /** Publishes decoder progress or invalidates a failed/canceled session. */
        internal void finish (int reached, bool success) {
            mutex.lock ();
            if (success) {
                index = reached;
            } else {
                valid = false;
                // Do not keep the sandboxed loader alive after an uncertain frame.
                image = null;
            }
            busy = false;
            mutex.unlock ();
        }
#endif
    }

    /** Adapts Glycin inspection/rendering to ImageKit document and pixel contracts. */
    internal class GlycinFallback : Object {
        // Glycin 1 does not expose ICC, transfer functions, page counts or source depth.
        // Negotiate decoder capabilities using the installed loader and sandboxed metadata.
        private const ImageCapabilities FEATURES = ImageCapabilities.STILL |
            ImageCapabilities.THUMBNAIL | ImageCapabilities.METADATA;

        /** Checks whether a native-decoder failure permits Glycin fallback. */
        internal static bool eligible (Error error) {
            return error is ImageError.CODEC_MISSING || error is ImageError.UNSUPPORTED;
        }

        /** Lists the Glycin loader formats available in this build. */
        internal static string[] installed () {
#if HAVE_GLYCIN
            return GlycinDiscovery.discover ();
#else
            return {};
#endif
        }
#if HAVE_GLYCIN
        /** Converts a Glycin frame to ImageKit pixel storage with a bounded preview edge. */
        [CCode (cname = "image_glycin_pixels_profile_async", finish_name = "image_glycin_pixels_finish",
            cheader_filename = "decoding/glycin-pixels.h")]
        private extern static async Bytes convert (Gly.Frame frame, int edge, double left, double top,
                                                   double crop_width, double crop_height, bool nearest,
                                                   bool gray_icc, bool linear_rgb, Cancellable stop,
                                                   out int w, out int h, out int depth) throws Error;

        /** Writes full-resolution working samples to a private file on a worker thread. */
        [CCode (cname = "image_glycin_stage_async", finish_name = "image_glycin_pixels_finish",
            cheader_filename = "decoding/glycin-pixels.h")]
        private extern static async Bytes stage_frame (Gly.Frame frame, OutputStream storage,
            bool gray_icc, bool linear_rgb, Cancellable stop,
            out int w, out int h, out int depth) throws Error;

        /** Stages only the selected source rectangle for a full-resolution geometry preview. */
        [CCode (cname = "image_glycin_stage_crop_async", finish_name = "image_glycin_pixels_finish",
            cheader_filename = "decoding/glycin-pixels.h")]
        private extern static async Bytes stage_crop (Gly.Frame frame, OutputStream storage,
            double left, double top, double width, double height, bool gray_icc, bool linear_rgb,
            Cancellable stop, out int w, out int h, out int depth) throws Error;

        /** Tests whether a Glycin loader can read a given MIME type. */
        private static bool has_loader (string mime, string[] loaders) {
            foreach (var loader in loaders) {
                if (GlycinDiscovery.matches (mime, loader)) {
                    return true;
                }
            }
            return false;
        }

        /** Extracts color provenance and profile diagnostics from Glycin metadata. */
        private static async Json.Object color_metadata (ImageSource source, Cancellable stop,
            bool preload, bool strict = false) throws Error {
            string? path = null;
            try {
                path = yield new WorkerClient ().run (source.file, "colour-probe", null, stop, 0,
                    null, null, preload);
                var parser = new Json.Parser ();
                parser.load_from_data (yield WorkerClient.read_text (path, stop));
                var root = parser.get_root ();
                if (root != null && root.get_node_type () == Json.NodeType.OBJECT) {
                    return root.get_object ();
                }
            } catch (Error error) {
                stop.set_error_if_cancelled ();
                if (strict) {
                    throw error;
                }
                debug ("Fallback source color could not be verified: %s", error.message);
            } finally {
                if (path != null) {
                    WorkerClient.cleanup (path);
                }
            }
            if (strict) {
                throw new ImageError.COLOR_PROFILE ("Fallback color probe returned no object");
            }
            return new Json.Object ();
        }

        /** Reads a bounded leading signature for format detection. */
        private static async string sniff (File source, Cancellable stop, bool preload) throws Error {
            int priority = preload ? Priority.LOW : Priority.DEFAULT;
            var stream = yield source.read_async (priority, stop);
            int64 started = OperationProfile.begin ();
            var prefix = yield read_sniff_stream (stream, 4096, priority, stop);
            OperationProfile.record ("source-header-read", started, prefix.get_size ());
            unowned uint8[] b = prefix.get_data ();
            if (b.length >= 14 && b[0] == 'q' && b[1] == 'o' && b[2] == 'i' && b[3] == 'f') {
                return "image/qoi";
            }
            bool uncertain;
            string mime = ContentType.get_mime_type (ContentType.guess (null, b, out uncertain));
            if (!uncertain && mime.has_prefix ("image/")) {
                return mime;
            }
            // A TGA 2.0 footer is a content signature, even on an extensionless GFile.
            started = OperationProfile.begin ();
            var info = yield source.query_info_async ("standard::size", 0, priority, stop);
            OperationProfile.record ("source-query", started);
            if (source.is_native () && info.get_size () >= 26) {
                var footer = yield source.read_async (priority, stop);
                var signature = yield read_sniff_stream (footer, 18, priority, stop, true);
                if (signature != null) {
                    uint8[] marker = "TRUEVISION-XFILE.".data;
                    unowned uint8[] end = signature.get_data ();
                    if (end.length == 18 && Memory.cmp (end, marker, 17) == 0 && end[17] == 0) {
                        return "image/x-tga";
                    }
                }
            }
            return "";
        }
#endif

        /** Builds an ImageDocument from Glycin frames after fallback has been authorized. */
        internal static async ImageDocument open (ImageSource source, DecodeOptions request, Cancellable stop,
                                                   Error original, uint seconds = 120,
                                                       ImageProbe? animation = null,
                                                       RenderOptions? crop = null,
                                                       bool preload = false,
                                                       GlycinFrameCursor? cursor = null,
                                                       OutputStream? export_storage = null,
                                                       OutputStream? geometry_storage = null) throws Error {
            if (request.icc_environment != "" || request.icc_visualization_profile != "") {
                // The fallback protocol cannot attest application-bound calculator evaluation.
                throw original;
            }
#if HAVE_GLYCIN
            var supported = FEATURES | ImageCapabilities.HIGH_DEPTH | ImageCapabilities.COLOR_MANAGED;
            if (animation != null) {
                supported |= ImageCapabilities.ANIMATION;
            }
            if ((crop != null && crop.version == 4) ||
                (request.page != 0 && animation == null) ||
                (request.required_capabilities & ~supported) != 0) {
                throw original;
            }
            OperationProfile.event ("glycin-attempt");
            int64 profile_started = OperationProfile.begin ();
            var identity = yield source.stamp (stop);
            OperationProfile.record ("glycin-source-stamp", profile_started);
            var mime = animation != null ? animation.mime : yield sniff (source.file, stop, preload);
            if (mime == "") {
                throw original;
            }
            profile_started = OperationProfile.begin ();
            var loaders = installed ();
            OperationProfile.record ("glycin-loader-discovery", profile_started);
            if (!has_loader (mime, loaders)) {
                throw original;
            }
            var view = crop ?? new RenderOptions ();
            view.validate ();

            var job = new Cancellable ();
            ulong handler = stop.connect (() => job.cancel ());
            var timed_out = false;
            var timeout = new TimeoutSource.seconds (seconds.clamp (1, 120));
            timeout.set_callback (() => {
                timed_out = true;
                job.cancel ();
                return Source.REMOVE;
            });
            timeout.attach (MainContext.get_thread_default ());
            var scheduler = JobScheduler.shared ();
            var admitted = false;
            var retained = false;
            var completed = false;
            try {
                profile_started = OperationProfile.begin ();
                var color = yield color_metadata (source, job, preload, export_storage != null);
                OperationProfile.record ("glycin-color-probe", profile_started);
                var tagged = color.get_boolean_member_with_default ("icc", false);
                if (color.get_boolean_member_with_default ("icc-invalid", false)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid embedded ICC profile");
                }
                if (color.get_boolean_member_with_default ("unverified-transfer", false)) {
                    throw new ImageError.COLOR_PROFILE ("Glycin 1 cannot verify the source transfer and primaries");
                }
                int64 color_source_depth = color.get_int_member_with_default ("source-bit-depth", 0);
                var known_header = color.get_boolean_member_with_default ("header-read", false);
                // PNG sRGB has no ICC transform to observe. The PNG loader publishes
                // its encoded samples in the declared sRGB space on this path.
                var provenance = (mime == "image/png" || mime == "image/apng") &&
                    color.get_boolean_member_with_default ("explicit-srgb", false)
                    ? GlycinColorProvenance.TAGGED_SRGB
                    : tagged ? GlycinColorProvenance.ICC_CONVERSION_UNVERIFIED
                    : known_header ? GlycinColorProvenance.ASSUMED_SRGB : GlycinColorProvenance.UNKNOWN;
                if (color.get_boolean_member_with_default ("invalid-qoi-colour", false)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid QOI color declaration");
                }
                int qoi_transfer = (int) color.get_int_member_with_default ("qoi-transfer", -1);
                if (qoi_transfer == 0) {
                    provenance = GlycinColorProvenance.TAGGED_QOI_SRGB;
                }
                if (qoi_transfer == 1) {
                    provenance = GlycinColorProvenance.QOI_LINEAR;
                }
                var verified = provenance == GlycinColorProvenance.TAGGED_SRGB ||
                    provenance == GlycinColorProvenance.TAGGED_QOI_SRGB;
                if (!verified && (request.required_capabilities & ImageCapabilities.COLOR_MANAGED) != 0) {
                    throw new ImageError.COLOR_PROFILE ("Glycin 1 cannot attest the decoded color state");
                }

                profile_started = OperationProfile.begin ();
                yield scheduler.acquire (preload ? JobScheduler.PRELOAD_PRIORITY :
                    JobScheduler.FOREGROUND_PRIORITY, job);
                OperationProfile.record ("glycin-scheduler-admission", profile_started);
                admitted = true;
                Gly.Image image;
                // Reuse only a document-owned forward cursor. Concurrent requests and
                // backward seeks open independent decoders to preserve seeking behavior.
                if (animation != null && cursor != null && cursor.try_claim (identity, request.page)) {
                    retained = true;
                    image = (Gly.Image) cursor.image;
                } else {
                    var loader = new Gly.Loader (source.file);
                    loader.set_sandbox_selector (Gly.SandboxSelector.BWRAP);
                    image = yield loader.load_async (job);
                }
                if (!GlycinDiscovery.matches (mime, image.get_mime_type ()) &&
                    !(animation != null && mime == "image/apng" && image.get_mime_type () == "image/png")) {
                    throw new ImageError.INVALID_RESPONSE ("Glycin loader MIME does not match the source signature");
                }
                if ((uint64) image.get_width () * image.get_height () > 67108864) {
                    throw new ImageError.MEMORY ("Glycin image exceeds the fallback pixel budget");
                }
                profile_started = OperationProfile.begin ();
                var frame = yield image.next_frame_async (job);
                if (retained) {
                    // The first next_frame call advances from the retained cursor.
                    // Continue only for forward seeks that skip additional frames.
                    for (int index = cursor.index + 1; index < request.page; index++) {
                        frame = yield image.next_frame_async (job);
                    }
                }
                if (animation == null && frame.get_delay () > 0) {
                    // A still preview can use frame zero, but Glycin 1 does
                    // not expose counts or loop metadata for unknown sequences.
                    if ((request.required_capabilities & ImageCapabilities.ANIMATION) != 0) {
                        throw original;
                    }
                }
                if (animation != null) {
                    if (frame.get_delay () <= 0) {
                        throw new ImageError.UNSUPPORTED ("Glycin has no animation loader for this image");
                    }
                    if (!retained) {
                        for (int index = 0; index < request.page; index++) {
                            frame = yield image.next_frame_async (job);
                        }
                    }
                }
                OperationProfile.record ("glycin-frame-advance", profile_started);
                // The converter bounds the actual crop allocation, not the uncropped frame.
                // A small full-resolution selection can be valid on a much larger source.
                int width, height, depth;
                profile_started = OperationProfile.begin ();
                Bytes bytes;
                var gray_icc = color.get_boolean_member_with_default ("gray-icc", false);
                if (export_storage != null) {
                    // Glycin 1 cannot attest ICC-converted output. Never label it as verified
                    // sRGB or reattach the original ICC after conversion.
                    if (tagged) {
                        throw new ImageError.COLOR_PROFILE (
                            "Fallback export cannot verify the ICC-converted color state");
                    }
                    // Apply the original-resolution crop before transport. Rotation and
                    // mirroring still run in the worker on these exact selected samples.
                    if (view.crop_x == 0 && view.crop_y == 0 &&
                        view.crop_width == 1 && view.crop_height == 1) {
                        yield stage_frame (frame, export_storage, gray_icc, qoi_transfer == 1,
                            job, out width, out height, out depth);
                        if (width != (int) frame.get_width () || height != (int) frame.get_height ()) {
                            throw new ImageError.INVALID_RESPONSE ("Incomplete fallback frame staging");
                        }
                    } else {
                        yield stage_crop (frame, export_storage, view.crop_x, view.crop_y,
                            view.crop_width, view.crop_height, gray_icc, qoi_transfer == 1,
                            job, out width, out height, out depth);
                    }
                    // Internal export callers use the document's geometry and provenance only.
                    // Keep a real, bounded sample instead of materializing another full frame.
                    int sample_depth;
                    bytes = yield convert (frame, 1, 0, 0, 1, 1, true, gray_icc,
                        qoi_transfer == 1, job, out width, out height, out sample_depth);
                } else if (geometry_storage != null) {
                    // Preview-only transport. It does not promote an unverified ICC state
                    // to an exportable source, and never exposes staged pixels to consumers.
                    yield stage_crop (frame, geometry_storage, view.crop_x, view.crop_y,
                        view.crop_width, view.crop_height, gray_icc, qoi_transfer == 1,
                        job, out width, out height, out depth);
                    int sample_depth;
                    bytes = yield convert (frame, 1, 0, 0, 1, 1, true, gray_icc,
                        qoi_transfer == 1, job, out width, out height, out sample_depth);
                } else {
                    bytes = yield convert (frame, request.preview_size, view.crop_x, view.crop_y,
                        view.crop_width, view.crop_height, view.nearest_neighbor, gray_icc,
                        qoi_transfer == 1, job, out width, out height, out depth);
                }
                OperationProfile.record ("glycin-pixel-conversion", profile_started);
                // Both independent probes constrain precision. A missing or lower
                // color-probe value must not conceal a deeper animated source.
                int source_depth = checked_source_sample_depth (color_source_depth,
                    animation != null ? animation.source_bit_depth : 0, depth);
                job.set_error_if_cancelled ();
                profile_started = OperationProfile.begin ();
                if (identity != "" && identity != (yield source.stamp (job))) {
                    throw new ImageError.SOURCE_CHANGED ("Image changed during Glycin decoding");
                }

                OperationProfile.record ("glycin-final-source-stamp", profile_started);
                var probe = new ImageProbe ();
                probe.width = (int) frame.get_width ();
                probe.height = (int) frame.get_height ();
                probe.depth = depth;
                probe.source_bit_depth = source_depth;
                probe.color_managed = verified;
                probe.color_diagnostic = verified ? "Validated sRGB declaration and decoder output contract."
                    : qoi_transfer == 1 ? "QOI declares linear samples. sRGB primaries are assumed."
                    : tagged ? "Glycin 1 applies the embedded ICC profile through Little CMS. Output color state is unverified."
                    : known_header ? "Untagged source uses the sRGB default."
                        : "Source color metadata unavailable. Preview uses the sRGB default.";
                probe.has_alpha = frame.get_memory_format ().has_alpha ();
                probe.loader = "Glycin";
                probe.mime = image.get_mime_type ();
                if (animation != null) {
                    probe.mime = animation.mime;
                    probe.animated = probe.timed_sequence = true;
                    probe.pages = animation.pages;
                    probe.loop_count = animation.loop_count;
                    probe.frame_duration_us = (int64) frame.get_delay ();
                    probe.frame_duration_ms = (int) (frame.get_delay () / 1000).clamp (0, int.MAX);
                }
                if ((probe.capabilities & request.required_capabilities) != request.required_capabilities) {
                    throw new ImageError.UNSUPPORTED ("Glycin output does not satisfy the requested precision");
                }
                var metadata = new Json.Object ();
                if (animation != null) {
                    var source_metadata = new Json.Parser ();
                    source_metadata.load_from_data (animation.metadata);
                    if (source_metadata.get_root ()?.get_node_type () == Json.NodeType.OBJECT) {
                        metadata.set_member ("source-image", source_metadata.get_root ().copy ());
                    }
                }
                metadata.set_boolean_member ("alpha", frame.get_memory_format ().has_alpha ());
                metadata.set_int_member ("effective-bit-depth", depth);
                metadata.set_member ("colour-probe", new Json.Node.alloc ().init_object (color));
                metadata.set_string_member ("colour", probe.color_diagnostic);
                metadata.set_string_member ("colour-provenance", provenance.to_string ());
                // Glycin 1 does not return the actual frame ICC or a conversion attestation.
                // The probe records source identity only; never promote it to frame evidence.
                metadata.set_boolean_member ("decoder-output-colour-verified", verified);
                metadata.set_string_member ("decoder-output-colour-evidence", verified ?
                    "explicit-source-format-contract" : "no-frame-colour-attestation");
                metadata.set_string_member ("decoder-output-colour", verified ? "sRGB (declared)"
                    : qoi_transfer == 1 ? "linear RGB (sRGB primaries assumed)" :
                    tagged ? "ICC-converted output unverified" : "sRGB assumed");
                metadata.set_string_member ("working-colour", "linear sRGB");
                var node = new Json.Node (Json.NodeType.OBJECT);
                node.set_object (metadata);
                var generator = new Json.Generator ();
                generator.set_root (node);
                probe.metadata = generator.to_data (null);
                var preview = new PixelBuffer (width, height, bytes);
                preview.record_color_provenance (tagged ? PixelColorProvenance.UNVERIFIED_ICC :
                    verified ? PixelColorProvenance.CANONICAL :
                    provenance == GlycinColorProvenance.UNKNOWN ? PixelColorProvenance.UNKNOWN :
                    PixelColorProvenance.ASSUMED_SRGB);
                var document = new ImageDocument (source, probe, preview,
                    request, new WorkerClient (), identity);
                if (animation != null && identity != "") {
                    // Retain at most one decoder per document; only validated frames
                    // update the cursor, never an unverified or canceled decode.
                    if (retained) {
                        document.glycin_cursor = cursor;
                    } else {
                        var owned_cursor = new GlycinFrameCursor (image, identity, request.page);
                        document.glycin_cursor = owned_cursor;
                    }
                }
                completed = true;
                return document;
            } catch (Gly.LoaderError.UNKNOWN_IMAGE_FORMAT error) {
                throw new ImageError.CODEC_MISSING ("No Glycin loader accepted %s", mime);
            } catch (Gly.LoaderError.FAILED error) {
                if (job.is_cancelled ()) {
                    if (timed_out && !stop.is_cancelled ()) {
                        throw new ImageError.TIMEOUT ("Glycin image decoding timed out");
                    }
                    job.set_error_if_cancelled ();
                }
                var message = error.message.down ();
                if (message.contains ("bwrap") || message.contains ("sandbox")) {
                    throw new ImageError.SANDBOX ("%s", error.message);
                }
                throw new ImageError.CORRUPT ("Glycin could not decode the image: %s", error.message);
            } catch (IOError.CANCELLED error) {
                if (timed_out && !stop.is_cancelled ()) {
                    throw new ImageError.TIMEOUT ("Glycin image decoding timed out");
                }
                throw error;
            } finally {
                if (retained) {
                    // A canceled next_frame_async may have moved the cursor. Discard
                    // that decoder rather than serving a potentially wrong frame.
                    cursor.finish (request.page, completed);
                }
                if (admitted) {
                    scheduler.release ();
                }
                stop.disconnect (handler);
                timeout.destroy ();
            }
#else
            throw original;
#endif
        }

        /** Renders the selected original crop before any rotation or mirroring. */
        internal static async PixelBuffer render (ImageSource source, DecodeOptions options,
                                                 RenderOptions transform, Cancellable stop,
                                                 Error original, uint seconds = 120,
                                                 ImageProbe? animation = null) throws Error {
            transform.validate ();
            var edits = transform.copy ();
            var requested = options.copy ();
            var edge = requested.preview_size;
            var needs_geometry = edits.rotation () != CropRotation.NONE || edits.flip_x ||
                edits.flip_y || edits.angle != 0;
            if (!needs_geometry) {
                var document = yield open (source, requested, stop, original, seconds,
                    animation, edits);
                return document.preview;
            }
            // Use the bounded, private MIF2 transport so a large crop is not forced into
            // a full-resolution PixelBuffer. Apply trim before downsampling, in source pixels.
            var identity = yield source.stamp (stop);
            FileIOStream storage;
            var pixels = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-crop-pixels-XXXXXX", out storage));
            PixelColorProvenance provenance = PixelColorProvenance.UNKNOWN;
            try {
                var decoded = yield open (source, requested, stop, original, seconds, animation, edits,
                    false, null, null, storage.output_stream);
                provenance = decoded.preview.color_provenance;
                yield storage.close_async (Priority.DEFAULT, stop);
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        yield storage.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close fallback crop storage: %s", error.message);
                    }
                }
            }
            edits.crop_x = edits.crop_y = 0;
            edits.crop_width = edits.crop_height = 1;
            var buffer_options = new DecodeOptions ();
            buffer_options.source_hdr = 0;
            var output = yield new WorkerClient (null, seconds).run (pixels.file,
                "render-media-source", edits, stop, edge, buffer_options);
            try {
                var result = yield WorkerClient.read_pixels (output, stop);
                stop.set_error_if_cancelled ();
                if (identity != "" && identity != (yield source.stamp (stop))) {
                    throw new ImageError.SOURCE_CHANGED ("Image changed during Glycin rendering");
                }
                result.record_color_provenance (provenance);
                return result;
            } finally {
                WorkerClient.cleanup (output);
            }
        }
    }
}
