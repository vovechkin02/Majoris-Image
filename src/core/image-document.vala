namespace ImageKit {
    /** An oriented image page. Its source remains available for lazy region reads. */
    public sealed class ImageDocument : Object {
        /** Original source object retained by this document. */
        public ImageSource source { get; private set; }
        /** Width of the oriented decoded page in source pixels. */
        public int width { get; private set; }
        /** Height of the oriented decoded page in source pixels. */
        public int height { get; private set; }
        /** Zero-based page index requested or represented by this image. */
        public int page { get; private set; }
        /** Number of document pages, distinct from its animation frame count. */
        public int page_count { get; private set; }
        /** Decoder-reported sample precision in bits per channel; the preview uses float32. */
        public int bit_depth { get; private set; }
        /** Source sample precision, or zero when the decoder cannot establish it. */
        public int source_bit_depth { get; private set; }
        /** Precision in bits per channel of the materialized preview buffer. */
        public int pixel_buffer_bit_depth {
            get {
                return 32;
            }
        }
        /** Whether the decoded image exposes an alpha channel. */
        public bool has_alpha { get; private set; }
        /** Whether an identified color profile or equivalent color handling applies. */
        public bool color_managed { get; private set; }
        /** Human-readable diagnostic describing color-profile interpretation or fallback. */
        public string color_diagnostic { get; private set; }
        /** Whether the opened source contains high-dynamic-range image data. */
        public bool hdr { get; private set; }
        /** Whether source HDR values have been converted for SDR presentation. */
        public bool tone_mapped { get; private set; }
        /** Returns the effective typed tone policy for this document's SDR presentation. */
        public ToneMappingMode tone_mapping () {
            return options.tone_mapping ();
        }
        /** Whether the source is vector-based rather than solely raster pixels. */
        public bool vector { get; private set; }
        /** Whether this opened document supports efficient source-region rendering. */
        public bool supports_regions { get; private set; }
        /** Whether the image contains animation frames. */
        public bool animated { get; private set; }
        /** Whether frame timing is represented as an explicit sequence timeline. */
        public bool timed_sequence { get; private set; }
        /** Zero-based frame index represented by this document. */
        public int frame { get; private set; }
        /** Number of animation frames, independent of document pages. */
        public int frame_count { get; private set; }
        /** Animation repeat count supplied by the source; interpret with decoder semantics. */
        public int loop_count { get; private set; }
        /** Duration of the current frame in milliseconds. */
        public int frame_duration_ms { get; private set; }
        /** Presentation timestamp of the frame in microseconds. */
        public int64 frame_timestamp_us { get; private set; }
        /** Duration of the timed-sequence frame in microseconds. */
        public int64 frame_duration_us { get; private set; }
        /** RAW preview/development state observed when this document was opened. */
        public RawState raw_state { get; private set; }
        /** Capabilities supported by the selected backend or reported image. */
        public ImageCapabilities capabilities { get; private set; }
        /** Human-readable name of the decoder that opened the image. */
        public string decoder { get; private set; }
        /** MIME type associated with the opened document. */
        public string mime_type { get; private set; }
        /** Nonfatal decoder or presentation diagnostic shown to the caller. */
        public string warning { get; private set; }
        /** Parsed image metadata associated with the currently opened page or frame. */
        public ImageMetadata metadata { get; private set; }
        /** Decoded preview pixels retained for immediate display; held by the document. */
        public PixelBuffer preview { get; private set; }
        /** Decoder probe metadata used to construct this document. */
        internal ImageProbe probe { get; private set; }
        private DecodeSettings options;
        private WorkerClient worker;
        private string identity;
        // Never exported: one incremental Glycin decoder, owned by this document.
        internal GlycinFrameCursor? glycin_cursor;
        // Order by invocation, not completion, so a stale concurrent decode cannot
        // replace a newer cursor. A subsequent deliberate rewind is still publishable.
        private Mutex glycin_cursor_mutex;
        private uint64 next_glycin_request;
        private uint64 latest_glycin_publication;

        private const size_t INDEX_CACHE_BYTES = 64 * 1024 * 1024;
        private const int INDEX_CACHE_ENTRIES = 16;
        /** Retains an immutable native indexed preview and the exact requested preview edge. */
        private class IndexedPreview : Object {
            public int index;
            public int edge;
            public ImageDocument document;

            /** Associates one verified result with its decode request. */
            public IndexedPreview (int index, int edge, ImageDocument document) {
                this.index = index;
                this.edge = edge;
                this.document = document;
            }
        }

        private Mutex index_cache_mutex;
        private Gee.ArrayList<IndexedPreview> index_cache = new Gee.ArrayList<IndexedPreview> ();
        private size_t index_cache_bytes;
        private int64[]? frame_durations;
        private bool allow_index_cache = true;

        /** Creates a document from a verified probe and preview with retained source identity. */
        internal ImageDocument (ImageSource source, ImageProbe probe, PixelBuffer preview,
                                DecodeOptions options, WorkerClient worker, string identity) {
            this.source = source;
            this.probe = probe;
            this.preview = preview;
            this.options = DecodeSettings.from_legacy (options);
            this.worker = worker;
            this.identity = identity;
            width = probe.width;
            height = probe.height;
            page_count = probe.animated ? 1 : probe.pages;
            frame_count = probe.animated ? probe.pages : 1;
            loop_count = probe.loop_count;
            frame_duration_ms = probe.frame_duration_ms;
            frame_timestamp_us = probe.frame_timestamp_us;
            frame_duration_us = probe.frame_duration_us > 0 ? probe.frame_duration_us
                : (int64) frame_duration_ms * 1000;
            page = probe.animated ? 0 : options.page;
            frame = probe.animated ? options.page : 0;
            bit_depth = probe.depth;
            source_bit_depth = probe.source_bit_depth;
            has_alpha = probe.has_alpha;
            color_managed = probe.color_managed;
            color_diagnostic = probe.color_diagnostic;
            hdr = probe.hdr;
            tone_mapped = hdr && options.sdr_presentation;
            vector = probe.vector;
            supports_regions = options.allow_regions && probe.region && source.file.is_native ();
            animated = probe.animated;
            timed_sequence = probe.timed_sequence;
            raw_state = probe.raw ? (options.raw_preview_only ? RawState.RAW_PREVIEW_AVAILABLE :
                                     RawState.RAW_DEVELOPED) : RawState.NOT_RAW;
            decoder = probe.loader;
            capabilities = probe.capabilities;
            mime_type = probe.mime;
            if (options.raw_preview_only && probe.raw) {
                warning = "Showing the camera's embedded RAW preview";
            } else if (probe.timed_sequence && !probe.animated) {
                warning = "The installed decoder supplied a still preview of this timed sequence";
            } else {
                warning = DecoderRoute.from_label (probe.loader) == DecoderRoute.FALLBACK
                    ? probe.color_diagnostic : "";
            }
            metadata = new ImageMetadata (probe.metadata);
        }

        /**
         * Opens a zero-based page without mutating the existing document. Errors propagate to
         * the caller.
         */
        public async ImageDocument open_page (int index, Cancellable? cancel = null) throws Error {
            if (index < 0 || index >= page_count) {
                throw new IOError.INVALID_ARGUMENT ("Page is outside the document");
            }
            return yield open_index (index, cancel);
        }

        /**
         * Opens a zero-based animation frame with its corresponding time metadata. Errors
         * propagate to the caller.
         */
        public async ImageDocument open_frame (int index, Cancellable? cancel = null) throws Error {
            if (!animated || index < 0 || index >= frame_count) {
                throw new IOError.INVALID_ARGUMENT ("Frame is outside the animation");
            }
            return yield open_index (index, cancel, true);
        }

        /**
         * Opens an indexed frame or page with a bounded preview, retaining source identity,
         * original geometry and timing. This is not a full-resolution pixel export.
         */
        public async ImageDocument open_preview_index (int index, int edge,
                                                       Cancellable? cancel = null) throws Error {
            if (edge < 1 || edge > 256 || index < 0 ||
                index >= (animated ? frame_count : page_count) ||
                (timed_sequence && !animated)) {
                throw new IOError.INVALID_ARGUMENT ("Invalid indexed preview request");
            }
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            var result = yield open_index (index, stop, animated, edge);
            stop.set_error_if_cancelled ();
            if (result.preview.width > edge || result.preview.height > edge ||
                result.decoder != decoder || result.animated != animated || (animated ? result.frame : result.page) != index ||
                (animated ? result.frame_count : result.page_count) !=
                (animated ? frame_count : page_count)) {
                throw new ImageError.INVALID_RESPONSE (
                    "Indexed preview does not match the request");
            }
            return result;
        }

        /**
         * Reads the native container's frame durations in microseconds without decoding previews.
         * The fast path is optional; UNSUPPORTED means callers should use indexed frame reads.
         * Timing describes container declarations, not validation of every compressed raster.
         */
        public async int64[] read_frame_durations (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            var operation = DecoderTiming.frame_timing_operation (decoder, mime_type);
            if (!animated || frame_count < 2 || frame_count > 65536 || identity == "" ||
                !worker.supports_builtin_operations () || operation == null) {
                throw new ImageError.UNSUPPORTED ("No container-only frame timing available");
            }
            yield verify_source (stop);
            // Copy under the same lock as the indexed preview cache. A subsequent
            // batch must still revalidate the original file before using timings.
            index_cache_mutex.lock ();
            int64[]? cached = frame_durations;
            index_cache_mutex.unlock ();
            if (cached != null) {
                OperationProfile.event ("frame-timing-cache-hit");
                return (owned) cached;
            }
            var output = yield worker.run (source.file, operation, null, stop);
            try {
                var parser = new Json.Parser ();
                parser.load_from_data (yield WorkerClient.read_text (output, stop));
                var root = parser.get_root ();
                if (root == null || root.get_node_type () != Json.NodeType.ARRAY) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid frame timing response");
                }
                if (root.get_array ().get_length () != (uint) frame_count) {
                    throw new ImageError.UNSUPPORTED ("Container and decoder frame counts differ");
                }
                var durations = new int64[frame_count];
                var values = root.get_array ();
                int64 elapsed = 0;
                for (var i = 0; i < durations.length; i++) {
                    var entry = values.get_element ((uint) i);
                    if (entry == null || entry.get_value_type () != typeof (int64) ||
                        entry.get_int () <= 0 || entry.get_int () > 9007199254740991L - elapsed) {
                        throw new ImageError.INVALID_RESPONSE ("Invalid frame timing duration");
                    }
                    durations[i] = entry.get_int ();
                    if (i == frame && (durations[i] != frame_duration_us ||
                        (frame_timestamp_us > 0 &&
                        Math.fabs ((double) frame_timestamp_us - elapsed) > 1000))) {
                        throw new ImageError.UNSUPPORTED ("Container and decoder timing differ");
                    }
                    elapsed += durations[i];
                }
                yield verify_source (stop);
                index_cache_mutex.lock ();
                frame_durations = durations;
                index_cache_mutex.unlock ();
                return durations;
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Reuses only exact native indexed requests after the caller verifies source identity. */
        private ImageDocument? cached_index (int index, int edge) {
            index_cache_mutex.lock ();
            ImageDocument? cached = null;
            for (var i = 0; i < index_cache.size; i++) {
                var entry = index_cache[i];
                if (entry.index == index && entry.edge == edge) {
                    index_cache.remove_at (i);
                    index_cache.add (entry);
                    cached = entry.document;
                    break;
                }
            }
            index_cache_mutex.unlock ();
            if (cached != null) {
                OperationProfile.event ("indexed-preview-cache-hit");
            }
            return cached;
        }

        /** Retains a small LRU of source-verified results without storing unbounded sequences. */
        private void remember_index (int index, int edge, ImageDocument result) {
            size_t length = result.preview.bytes.get_size ();
            if (length > INDEX_CACHE_BYTES || result == this || result.glycin_cursor != null ||
                result.animated != animated ||
                (animated ? result.frame != index || result.frame_count != frame_count :
                    result.page != index || result.page_count != page_count)) {
                return;
            }
            index_cache_mutex.lock ();
            for (var i = 0; i < index_cache.size; i++) {
                var existing = index_cache[i];
                if (existing.index == index && existing.edge == edge) {
                    index_cache_bytes -= existing.document.preview.bytes.get_size ();
                    index_cache.remove_at (i);
                    break;
                }
            }
            while (index_cache.size >= INDEX_CACHE_ENTRIES ||
                   length > INDEX_CACHE_BYTES - index_cache_bytes) {
                var oldest = index_cache.remove_at (0);
                index_cache_bytes -= oldest.document.preview.bytes.get_size ();
            }
            // A retained child must not itself retain a chain of more preview caches.
            result.allow_index_cache = false;
            index_cache.add (new IndexedPreview (index, edge, result));
            index_cache_bytes += length;
            index_cache_mutex.unlock ();
        }

        /** Drops cached previews when the retained source version is no longer current. */
        private void clear_index_cache () {
            index_cache_mutex.lock ();
            index_cache.clear ();
            index_cache_bytes = 0;
            frame_durations = null;
            index_cache_mutex.unlock ();
        }

        /** Assigns a publication order before any asynchronous APNG source operations. */
        private uint64 begin_glycin_request () {
            glycin_cursor_mutex.lock ();
            uint64 sequence = ++next_glycin_request;
            glycin_cursor_mutex.unlock ();
            return sequence;
        }

        /** Holds a strong reference to the currently retained decoder while opening a frame. */
        private GlycinFrameCursor? current_glycin_cursor () {
            glycin_cursor_mutex.lock ();
            var current = glycin_cursor;
            glycin_cursor_mutex.unlock ();
            return current;
        }

        /** Publishes only the newest completed request, including intentional later rewinds. */
        private void publish_glycin_cursor (uint64 sequence, GlycinFrameCursor candidate) {
            glycin_cursor_mutex.lock ();
            if (sequence > latest_glycin_publication) {
                glycin_cursor = candidate;
                latest_glycin_publication = sequence;
            }
            glycin_cursor_mutex.unlock ();
        }

        /** Opens a particular page/frame index according to decoder capabilities. */
        private async ImageDocument open_index (int index, Cancellable? cancel,
            bool animation_frame = false, int preview_edge = 0) throws Error {
            var stop = cancel ?? new Cancellable ();
            // Capture invocation order before the first yield. Completion order is
            // nondeterministic when two APNG frames are requested concurrently.
            uint64 publication_order = animated && mime_type == "image/apng"
                ? begin_glycin_request () : 0;
            yield verify_source (stop);
            var route = DecoderRoute.from_label (decoder);
            if (route == DecoderRoute.FALLBACK && !animated && index == 0 && preview_edge == 0) {
                return this;
            }
            var requested = options.to_legacy ();
            requested.page = index;
            if (preview_edge != 0) {
                requested.preview_size = preview_edge;
            }
            if (identity != "" && DecoderTiming.uses_known_frame_count (decoder)) {
                requested.sequence_frames = frame_count;
            }
            if (route == DecoderRoute.FALLBACK && !animated && index == 0) {
                var opened = yield GlycinFallback.open (source, requested, stop,
                    new ImageError.UNSUPPORTED ("Cannot reopen fallback preview"));
                yield verify_source (stop);
                return opened;
            }
            if (animated && mime_type == "image/apng" && decoder != "apng-native" &&
                (preview_edge != 0 || index != frame ||
                (animation_frame && route != DecoderRoute.FALLBACK))) {
                try {
                    var opened = yield GlycinFallback.open (source, requested, stop,
                        new ImageError.CODEC_MISSING ("APNG frame decoding requires Glycin"),
                        120, probe, null, current_glycin_cursor ());
                    // The first fallback frame may originate from a native APNG
                    // preview. Publish only the newest initiated successful request;
                    // a later rewind takes precedence over older in-flight frames.
                    if (opened.glycin_cursor != null) {
                        publish_glycin_cursor (publication_order, opened.glycin_cursor);
                    }
                    return opened;
                } catch (ImageError.CODEC_MISSING error) {
                    if (index == frame && preview_edge == 0) {
                        return this;
                    }
                    throw error;
                }
            }
            if (animated && index == frame && preview_edge == 0) {
                return this;
            }
            // Re-selecting the current native page does not require another
            // worker decode. The source stamp above is still mandatory, and
            // custom backends and different preview sizes retain their routes.
            if (!animated && index == page && identity != "" &&
                route != DecoderRoute.FALLBACK && worker.supports_builtin_operations () &&
                (preview_edge == 0 || preview_edge == options.preview_size)) {
                OperationProfile.event ("indexed-preview-cache-hit");
                return this;
            }
            // The stamp is checked before every cache hit, including remote sources.
            var cacheable = allow_index_cache && identity != "" && route != DecoderRoute.FALLBACK &&
                worker.supports_builtin_operations () && (animated || page_count > 1);
            if (cacheable) {
                var cached = cached_index (index, requested.preview_size);
                if (cached != null) {
                    return cached;
                }
            }
            var opened = yield DecoderRegistry.open_with (worker, source, requested, stop,
                identity == "" ? null : identity);
            stop.set_error_if_cancelled ();
            if (cacheable) {
                remember_index (index, requested.preview_size, opened);
            }
            return opened;
        }

        /** Render presentation pixels from the existing preview when possible. */
        public async PixelBuffer render_preview (bool tone_map = false,
            Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            if (!hdr || tone_mapped == tone_map) {
                return preview;
            }
            if (!tone_map) {
                return yield render_region (0, 0, width, height,
                    int.max (preview.width, preview.height), false, stop);
            }
            var requested = options.to_legacy ();
            requested.sdr_presentation = true;
            requested.source_hdr = 1;
            requested.page = 0;
            return yield new WorkerClient ().render_pixels (preview, null, 0, requested, stop);
        }

        /** Coordinates refer to the oriented page at its original resolution. */
        public async PixelBuffer render_region (int x, int y, int width, int height, int edge,
                                                bool tone_map = false,
                                                    Cancellable? cancel = null) throws Error {
            if (x < 0 || y < 0 || width < 1 || height < 1 || x > this.width - width ||
                y > this.height - height || edge < 1 || edge > 4096) {
                throw new IOError.INVALID_ARGUMENT ("Invalid image region or output size");
            }
            var transform = new RenderOptions ();
            transform.crop_x = (double) x / this.width;
            transform.crop_y = (double) y / this.height;
            transform.crop_width = (double) width / this.width;
            transform.crop_height = (double) height / this.height;
            return yield render_selected_edit (transform, edge, tone_map, false, cancel);
        }

        /** Compatibility recipe preview; new consumers use ImageCrop.render_preview(). */
#if PRIVATE_CODEC_TESTS
        /** Private geometry operation used by the component and codec regression tests. */
        public async PixelBuffer render_edit (RenderOptions transform, int edge,
                                               bool tone_map = false,
                                               Cancellable? cancel = null) throws Error {
#else
        /** Private geometry operation used by the component and codec regression tests. */
        internal async PixelBuffer render_edit (RenderOptions transform, int edge,
                                               bool tone_map = false,
                                               Cancellable? cancel = null) throws Error {
#endif
            if (edge < 1 || edge > 4096 || (timed_sequence && !animated)) {
                throw new IOError.INVALID_ARGUMENT ("Invalid selected-image edit preview");
            }
            if (raw_state == RawState.RAW_PREVIEW_AVAILABLE) {
                throw new ImageError.UNSUPPORTED ("Develop the RAW image before editing it");
            }
            return yield render_selected_edit (transform, edge, tone_map, true, cancel);
        }

        /** Renders an exact validated crop with no preview scaling and verified source identity. */
        internal async PixelBuffer render_crop_pixels (RenderOptions transform,
                                                       Cancellable? cancel) throws Error {
            return yield render_selected_edit (transform, 0, false, true, cancel);
        }

        /** Keeps region previews and full edit previews on their appropriate source route. */
        private async PixelBuffer render_selected_edit (RenderOptions transform, int edge,
            bool tone_map, bool require_identity, Cancellable? cancel) throws Error {
            transform.validate ();
            var recipe = transform.copy ();
            var requested = require_identity ? export_decode_options () : options.to_legacy ();
            requested.source_hdr = hdr ? 1 : 0;
            var route = DecoderRoute.from_label (decoder);
            if (identity != "" && DecoderTiming.uses_known_frame_count (decoder)) {
                requested.sequence_frames = frame_count;
            }
            requested.sdr_presentation = tone_map;
            var stop = cancel ?? new Cancellable ();
            if (require_identity) {
                yield verify_export_source (stop);
            } else {
                yield verify_source (stop);
            }
            if (route == DecoderRoute.FALLBACK || (animated && mime_type == "image/apng" &&
                decoder != "apng-native")) {
                requested.preview_size = edge;
                var fallback = yield GlycinFallback.render (source, requested, recipe, stop,
                    new ImageError.UNSUPPORTED ("Glycin could not re-decode this region"), 120,
                    animated ? probe : null);
                yield verify_source (stop);
                if (edge > 0 && (fallback.width > edge || fallback.height > edge)) {
                    throw new ImageError.INVALID_RESPONSE ("Edit preview exceeded its requested edge");
                }
                return fallback;
            }
            var output = yield worker.run (source.file, "tile", recipe, stop, edge, requested);
            try {
                var pixels = yield WorkerClient.read_pixels (output, stop);
                yield verify_source (stop);
                if (edge > 0 && (pixels.width > edge || pixels.height > edge)) {
                    throw new ImageError.INVALID_RESPONSE ("Edit preview exceeded its requested edge");
                }
                return pixels;
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Identifies bundled native raster sources with the single-job strip contract. */
        internal bool supports_native_raster_import () {
            return worker.supports_builtin_operations () &&
                DecoderRoute.from_label (decoder) == DecoderRoute.WORKER && !vector &&
                !(animated && mime_type == "image/apng" && decoder != "apng-native");
        }

        /** Starts one native decoder job for exact source rows; caller owns its temporary output. */
        internal async string stage_raster_import (PixelRegion region, Cancellable stop) throws Error {
            if (!region.is_within (width, height)) {
                throw new IOError.INVALID_ARGUMENT ("Invalid original raster import region");
            }
            yield verify_export_source (stop);
            var recipe = new RenderOptions ();
            recipe.crop_x = (double) region.x / width;
            recipe.crop_y = (double) region.y / height;
            recipe.crop_width = (double) region.width / width;
            recipe.crop_height = (double) region.height / height;
            var requested = export_decode_options ();
            requested.source_hdr = hdr ? 1 : 0;
            return yield worker.run (source.file, "import-raster", recipe, stop, 0, requested);
        }

        /** Reads the bounded private metadata envelope from a completed native import. */
        internal async EditableMetadata read_editable_metadata (string path, Cancellable stop) throws Error {
            var payload = yield WorkerClient.read_output (path, 12 * 1024 * 1024, stop);
            return new EditableMetadata (payload, EncoderRegistry.conversion_profile (this), hdr);
        }

        /** Captures descriptive metadata for a fallback still without asserting ICC interpretation. */
        internal async EditableMetadata? capture_editable_metadata (Cancellable stop) throws Error {
            if (!worker.supports_builtin_operations () || animated || timed_sequence || page_count != 1 || vector) {
                return null;
            }
            yield verify_export_source (stop);
            var output = yield worker.run (source.file, "capture-editable-metadata", null, stop);
            try {
                return yield read_editable_metadata (output, stop);
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Copies the selected decode settings without retaining preview-only policies. */
        internal DecodeOptions export_decode_options () {
            var request = options.to_legacy ();
            request.page = animated ? frame : page;
            request.preview_size = 0;
            request.raw_preview_only = false;
            request.sdr_presentation = false;
            request.source_hdr = -1;
            request.sequence_frames = identity != "" && DecoderTiming.uses_known_frame_count (decoder)
                ? frame_count : 0;
            return request;
        }

        /** Requires a verifiable source identity for exporting a previously selected image. */
        internal async void verify_export_source (Cancellable stop) throws Error {
            stop.set_error_if_cancelled ();
            if (identity == "") {
                throw new ImageError.UNSUPPORTED ("Cannot verify the selected image source");
            }
            yield verify_source (stop);
        }

        /** Rechecks the source stamp and rejects a source replaced after opening. */
        private async void verify_source (Cancellable stop) throws Error {
            stop.set_error_if_cancelled ();
            if (identity != "" && identity != (yield source.stamp (stop))) {
                clear_index_cache ();
                OperationProfile.event ("source-validation-failure");
                throw new ImageError.SOURCE_CHANGED ("Image source changed; reload it before rendering more regions");
            }
            stop.set_error_if_cancelled ();
        }
    }
}
