namespace ImageKit {
    /** A bounded, single-owner mutable raster with canonical samples and packed region access. */
    public sealed class MutablePixelBuffer : Object {
        /** Maximum packed storage per raster, independent of canonical snapshot size. */
        private const int64 MAX_STORAGE_BYTES = 256 * 1024 * 1024;
        /** Maximum dimensions accepted by the existing staged export transport. */
        private const int MAX_EDGE = 16384;
        /** Maximum pixel count fitting the existing 1 GiB MIF2 header and payload. */
        private const int64 MAX_STAGED_PIXELS = 67108863;
        /** Canonical bytes requested per original-source import strip. */
        private const int IMPORT_STRIP_BYTES = 32 * 1024 * 1024;

        /** Width in pixels. */
        public int width { get; private set; }
        /** Height in pixels. */
        public int height { get; private set; }
        /** Fixed packed storage representation. */
        public PixelFormat format { get; private set; }
        /** Explicit source range, independent of the monitor or storage precision. */
        public ImageDynamicRange dynamic_range { get; private set; }
        /** Least certain color interpretation of any pixels imported into this raster. */
        public PixelColorProvenance color_provenance { get; private set; default = PixelColorProvenance.CANONICAL; }
        /** Immutable source metadata; edits never mutate this envelope. */
        internal EditableMetadata? editable_metadata { get; private set; }
        /** Packed row width in bytes. */
        public int stride { get; private set; }
        /** Number of committed writes; initial content has revision zero. */
        public uint64 revision {
            get {
                return current_revision;
            }
        }

        /** Emitted synchronously after a successful mutation, on the owning context. */
        public signal void changed (PixelRegion region);

        /** Owned packed bytes, never lent to a consumer. */
        private uint8[] storage;
        /** Cached storage width of one pixel. */
        private int pixel_bytes;
        /** Monotonic commit count. */
        private uint64 current_revision;
        /** Guards synchronous notification against reentrant mutation. */
        private bool notifying;

        /** Creates black storage, transparent for alpha formats and opaque otherwise. */
        public MutablePixelBuffer (int width, int height, PixelFormat format = PixelFormat.RGBA8,
                                   ImageDynamicRange dynamic_range = ImageDynamicRange.SDR)
                                   throws Error {
            if (width <= 0 || height <= 0) {
                throw new IOError.INVALID_ARGUMENT ("Pixel dimensions must be positive");
            }
            if (format.bytes_per_pixel () == 0 ||
                (dynamic_range != ImageDynamicRange.SDR && dynamic_range != ImageDynamicRange.HDR)) {
                throw new IOError.INVALID_ARGUMENT ("Invalid pixel format or dynamic range");
            }
            if (dynamic_range == ImageDynamicRange.HDR && !format.is_floating_point ()) {
                throw new ImageError.UNSUPPORTED ("HDR requires floating-point pixel storage");
            }
            if (!supports_storage (width, height, format)) {
                throw new ImageError.MEMORY ("Mutable raster exceeds the packed storage budget");
            }
            this.width = width;
            this.height = height;
            this.format = format;
            this.dynamic_range = dynamic_range;
            pixel_bytes = format.bytes_per_pixel ();
            stride = width * pixel_bytes;
            storage = new uint8[stride * height];
        }

        /** Checks packed byte and staged geometry limits without allocating a raster. */
        public static bool supports_storage (int width, int height, PixelFormat format) {
            int bytes_per_pixel = format.bytes_per_pixel ();
            if (width <= 0 || height <= 0 || width > MAX_EDGE || height > MAX_EDGE ||
                bytes_per_pixel == 0) {
                return false;
            }
            int64 pixels = (int64) width * height;
            return pixels <= MAX_STAGED_PIXELS && pixels * bytes_per_pixel <= MAX_STORAGE_BYTES;
        }

        /** Copies canonical pixels; rejects unrepresentable range/alpha and rounds to the chosen precision. */
        public static MutablePixelBuffer from_pixels (PixelBuffer pixels,
            PixelFormat format, ImageDynamicRange dynamic_range,
            Cancellable? cancel = null) throws Error {
            cancel?.set_error_if_cancelled ();
            var result = new MutablePixelBuffer (pixels.width, pixels.height, format, dynamic_range);
            result.import_pixels (pixels, 0, 0, 0, pixels.height, cancel);
            result.editable_metadata = pixels.editable_metadata;
            cancel?.set_error_if_cancelled ();
            return result;
        }

        /** Imports the original selected image in bounded strips, never from its scaled preview. */
        public static async MutablePixelBuffer from_document (ImageDocument document,
            PixelFormat format, Cancellable? cancel = null) throws Error {
            var crop = new ImageCrop (document, PixelRegion (0, 0, document.width, document.height));
            return yield from_crop (crop, format, cancel);
        }

        /** Imports an oriented crop into private packed storage; no partial result is published. */
        public static async MutablePixelBuffer from_crop (ImageCrop crop, PixelFormat format,
            Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            stop.set_error_if_cancelled ();
            var result = new MutablePixelBuffer (crop.width, crop.height, format, crop.dynamic_range);
            var document = crop.document;
            // The native worker can evaluate an entire selected raster once. Keep the
            // Glycin and vector region routes, which have different decoding contracts.
            bool native_raster = document.supports_native_raster_import ();
            if (native_raster) {
                yield result.import_native_raster (crop, stop);
            } else {
                int tile_width = int.min (4096, crop.width);
                int strip_height = int.min (4096, IMPORT_STRIP_BYTES / (tile_width * 16));
                for (int y = 0; y < crop.height; y += strip_height) {
                    int rows = int.min (strip_height, crop.height - y);
                    for (int x = 0; x < crop.width; x += tile_width) {
                        stop.set_error_if_cancelled ();
                        int columns = int.min (tile_width, crop.width - x);
                        var pixels = yield crop.render_region (PixelRegion (x, y, columns, rows), stop);
                        yield result.import_strip (pixels, x, y, stop, null);
                    }
                }
                result.editable_metadata = yield document.capture_editable_metadata (stop);
            }
            yield crop.document.verify_export_source (stop);
            stop.set_error_if_cancelled ();
            return result;
        }

        /** Consumes one validated native strip set and applies orientation while packing. */
        private async void import_native_raster (ImageCrop crop, Cancellable stop) throws Error {
            var output = yield crop.document.stage_raster_import (crop.region, stop);
            try {
                yield crop.document.verify_export_source (stop);
                editable_metadata = yield crop.document.read_editable_metadata (output + ".metadata", stop);
                int columns = crop.region.width;
                int height = crop.region.height;
                var manifest = yield WorkerClient.read_text (output, stop);
                if (manifest != "%d %d".printf (columns, height)) {
                    throw new ImageError.INVALID_RESPONSE ("Raster import geometry changed");
                }
                int strip_height = int.min (4096, IMPORT_STRIP_BYTES / (columns * 16));
                for (int y = 0; y < height; y += strip_height) {
                    stop.set_error_if_cancelled ();
                    int rows = int.min (strip_height, height - y);
                    var path = "%s.%d".printf (output, y / strip_height);
                    var pixels = yield WorkerClient.read_pixels (path, stop,
                        (int64) columns * rows * 16 + 12);
                    if (pixels.width != columns || pixels.height != rows) {
                        throw new ImageError.INVALID_RESPONSE ("Invalid native raster import strip");
                    }
                    yield import_strip (pixels, 0, y, stop, crop);
                    FileUtils.unlink (path);
                }
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Copies a decoded strip in short owner-context batches to keep GTK responsive. */
        private async void import_strip (PixelBuffer pixels, int left, int top, Cancellable stop,
                                         ImageCrop? orientation) throws Error {
            int batch_rows = int.max (1, 32768 / pixels.width);
            for (int y = 0; y < pixels.height; y += batch_rows) {
                stop.set_error_if_cancelled ();
                import_pixels (pixels, left, top, y, int.min (batch_rows, pixels.height - y), stop,
                    orientation);
                var idle = new IdleSource ();
                idle.set_callback (() => {
                    import_strip.callback ();
                    return Source.REMOVE;
                });
                idle.attach (MainContext.ref_thread_default ());
                yield;
            }
        }

        /** Copies canonical rows into a private raster, optionally applying an exact orientation. */
        private void import_pixels (PixelBuffer pixels, int left, int top, int first_row,
                                    int row_count, Cancellable? cancel,
                                    ImageCrop? orientation = null) throws Error {
            if ((int) pixels.color_provenance > (int) color_provenance) {
                color_provenance = pixels.color_provenance;
            }
            int origin, column_step, row_step;
            import_layout (PixelRegion (left, top, pixels.width, pixels.height), orientation,
                out origin, out column_step, out row_step);
            unowned uint8[] source = pixels.bytes.get_data ();
            for (int y = first_row; y < first_row + row_count; y++) {
                cancel?.set_error_if_cancelled ();
                int destination = origin + y * row_step;
                for (var x = 0; x < pixels.width; x++) {
                    var color = PixelStorage.read (PixelFormat.RGBA32F, source,
                        y * pixels.stride + x * 16);
                    validate_color (color);
                    PixelStorage.write (format, storage, destination, color);
                    destination += column_step;
                }
            }
        }

        /** Resolves validated source-strip coordinates to signed packed destination strides. */
        private void import_layout (PixelRegion part, ImageCrop? orientation,
                                    out int origin, out int column_step, out int row_step) throws Error {
            column_step = pixel_bytes;
            row_step = stride;
            int x = part.x;
            int y = part.y;
            if (orientation == null) {
                validate_region (part);
            } else {
                int source_width = orientation.region.width;
                int source_height = orientation.region.height;
                if (!part.is_within (source_width, source_height) ||
                    width != orientation.width || height != orientation.height) {
                    throw new IOError.INVALID_ARGUMENT ("Invalid oriented import strip");
                }
                switch (orientation.rotation) {
                    case CropRotation.CLOCKWISE_90:
                        x = source_height - 1 - part.y;
                        y = part.x;
                        column_step = stride;
                        row_step = -pixel_bytes;
                        break;
                    case CropRotation.CLOCKWISE_180:
                        x = source_width - 1 - part.x;
                        y = source_height - 1 - part.y;
                        column_step = -pixel_bytes;
                        row_step = -stride;
                        break;
                    case CropRotation.CLOCKWISE_270:
                        x = part.y;
                        y = source_width - 1 - part.x;
                        column_step = -stride;
                        row_step = pixel_bytes;
                        break;
                    default:
                        break;
                }
                bool swapped = (int) orientation.rotation % 2 != 0;
                if (orientation.flip_x) {
                    x = width - 1 - x;
                    if (swapped) {
                        row_step = -row_step;
                    } else {
                        column_step = -column_step;
                    }
                }
                if (orientation.flip_y) {
                    y = height - 1 - y;
                    if (swapped) {
                        column_step = -column_step;
                    } else {
                        row_step = -row_step;
                    }
                }
            }
            origin = y * stride + x * pixel_bytes;
        }

        /** Reads a single pixel in linear sRGB with straight alpha. */
        public PixelColor get_pixel (int x, int y) throws Error {
            validate_region (PixelRegion (x, y, 1, 1));
            return PixelStorage.read (format, storage, y * stride + x * pixel_bytes);
        }

        /** Replaces one pixel and emits its one-pixel dirty rectangle. */
        public void set_pixel (int x, int y, PixelColor color) throws Error {
            var region = PixelRegion (x, y, 1, 1);
            validate_mutation (region);
            validate_color (color);
            PixelStorage.write (format, storage, y * stride + x * pixel_bytes, color);
            publish_change (region);
        }

        /** Returns an independent packed snapshot of a rectangle in this buffer's format. */
        public Bytes read_region (PixelRegion region) throws Error {
            validate_region (region);
            int row_bytes = region.width * pixel_bytes;
            var result = new uint8[row_bytes * region.height];
            for (var y = 0; y < region.height; y++) {
                int offset = (region.y + y) * stride + region.x * pixel_bytes;
                Memory.copy (&result[y * row_bytes], &storage[offset], row_bytes);
            }
            return new Bytes.take ((owned) result);
        }

        /**
         * Replaces a rectangle from immutable packed bytes, optionally with padded rows.
         * The input length must equal source_stride times height (zero means tightly packed).
         * All samples and bounds are checked before the first write; failure changes nothing.
         */
        public void write_region (PixelRegion region, Bytes bytes, int source_stride = 0)
                                  throws Error {
            validate_mutation (region);
            int row_bytes = region.width * pixel_bytes;
            int input_stride = source_stride == 0 ? row_bytes : source_stride;
            if (input_stride < row_bytes ||
                bytes.get_size () != (uint64) input_stride * region.height ||
                bytes.get_size () > int.MAX) {
                throw new IOError.INVALID_ARGUMENT ("Invalid packed region byte count or stride");
            }
            unowned uint8[] source = bytes.get_data ();
            if (format.is_floating_point ()) {
                for (var y = 0; y < region.height; y++) {
                    for (var x = 0; x < region.width; x++) {
                        validate_color (PixelStorage.read (format, source,
                            y * input_stride + x * pixel_bytes));
                    }
                }
            }
            for (var y = 0; y < region.height; y++) {
                int offset = (region.y + y) * stride + region.x * pixel_bytes;
                Memory.copy (&storage[offset], &source[y * input_stride], row_bytes);
            }
            publish_change (region);
        }

        /** Commits a staged region only if no other mutation has occurred since it was read. */
        public void write_region_if_current (PixelRegion region, Bytes bytes, uint64 expected_revision,
                                             int source_stride = 0) throws Error {
            if (revision != expected_revision) {
                throw new IOError.BUSY ("Pixel buffer changed since the region was staged");
            }
            write_region (region, bytes, source_stride);
        }

        /** Fills a rectangle with one representable sample, quantized once for integer storage. */
        public void fill_region (PixelRegion region, PixelColor color) throws Error {
            validate_mutation (region);
            validate_color (color);
            var packed = new uint8[pixel_bytes];
            PixelStorage.write (format, packed, 0, color);
            int start = region.y * stride + region.x * pixel_bytes;
            for (var x = 0; x < region.width; x++) {
                Memory.copy (&storage[start + x * pixel_bytes], packed, pixel_bytes);
            }
            int row_bytes = region.width * pixel_bytes;
            for (var y = 1; y < region.height; y++) {
                Memory.copy (&storage[start + y * stride], &storage[start], row_bytes);
            }
            publish_change (region);
        }

        /** Clears to transparent black, or opaque black for RGB-only storage. */
        public void clear_region (PixelRegion region) throws Error {
            fill_region (region, PixelColor (0, 0, 0, format.has_alpha () ? 0 : 1));
        }

        /** Returns independent canonical pixels for rendering or export, without tone mapping. */
        public PixelBuffer snapshot (Cancellable? cancel = null) throws Error {
            return snapshot_region (PixelRegion (0, 0, width, height), cancel);
        }

        /** Returns canonical pixels for a dirty tile or other bounded rectangular consumer. */
        public PixelBuffer snapshot_region (PixelRegion region, Cancellable? cancel = null)
                                            throws Error {
            validate_region (region);
            cancel?.set_error_if_cancelled ();
            if (!PixelBuffer.supports_dimensions (region.width, region.height)) {
                throw new ImageError.MEMORY ("Region exceeds the canonical snapshot budget");
            }
            int output_stride = region.width * 16;
            var result = new uint8[output_stride * region.height];
            // Small reads avoid table setup; larger snapshots reuse exact transfer values.
            float[] srgb8 = {};
            if ((int64) region.width * region.height >= 256 &&
                (format == PixelFormat.RGB8 || format == PixelFormat.RGBA8)) {
                srgb8 = PixelStorage.srgb8_lookup ();
            }
            bool has_alpha = format.has_alpha ();
            for (var y = 0; y < region.height; y++) {
                cancel?.set_error_if_cancelled ();
                int input_offset = (region.y + y) * stride + region.x * pixel_bytes;
                if (format == PixelFormat.RGBA32F) {
                    Memory.copy (&result[y * output_stride], &storage[input_offset], output_stride);
                } else {
                    for (var x = 0; x < region.width; x++) {
                        int offset = input_offset + x * pixel_bytes;
                        var color = srgb8.length != 0 ?
                            PixelStorage.read_srgb8 (storage, offset, has_alpha, srgb8) :
                            PixelStorage.read (format, storage, offset);
                        PixelStorage.write (PixelFormat.RGBA32F, result,
                            y * output_stride + x * 16, color);
                    }
                }
            }
            cancel?.set_error_if_cancelled ();
            var pixels = new PixelBuffer (region.width, region.height, new Bytes.take ((owned) result));
            pixels.record_color_provenance (color_provenance);
            pixels.editable_metadata = editable_metadata;
            return pixels;
        }

        /**
         * Returns a reduced canonical snapshot for presentation, with one sample per
         * step-by-step block (including partial edge blocks). Nearest selects the
         * central source pixel; filtered sampling averages premultiplied linear light.
         * This never changes the source or applies display tone mapping.
         */
        public PixelBuffer sample_region (PixelRegion region, int step, bool nearest,
                                          Cancellable? cancel = null) throws Error {
            validate_region (region);
            cancel?.set_error_if_cancelled ();
            if (step < 1 || step > MAX_EDGE) {
                throw new IOError.INVALID_ARGUMENT ("Invalid raster sampling step");
            }
            if (step == 1) {
                return snapshot_region (region, cancel);
            }
            int output_width = (region.width + step - 1) / step;
            int output_height = (region.height + step - 1) / step;
            if (!PixelBuffer.supports_dimensions (output_width, output_height)) {
                throw new ImageError.MEMORY ("Sampled region exceeds the canonical snapshot budget");
            }
            var result = new uint8[output_width * output_height * 16];
            float[] srgb8 = {};
            if ((!nearest || (int64) output_width * output_height >= 256) &&
                (format == PixelFormat.RGB8 || format == PixelFormat.RGBA8)) {
                srgb8 = PixelStorage.srgb8_lookup ();
            }
            bool has_alpha = format.has_alpha ();
            for (var y = 0; y < output_height; y++) {
                cancel?.set_error_if_cancelled ();
                int top = region.y + y * step;
                int rows = int.min (step, region.y + region.height - top);
                for (var x = 0; x < output_width; x++) {
                    int left = region.x + x * step;
                    int columns = int.min (step, region.x + region.width - left);
                    PixelColor color;
                    if (nearest) {
                        int offset = (top + rows / 2) * stride + (left + columns / 2) * pixel_bytes;
                        color = srgb8.length != 0 ?
                            PixelStorage.read_srgb8 (storage, offset, has_alpha, srgb8) :
                            PixelStorage.read (format, storage, offset);
                    } else {
                        color = average_block (left, top, columns, rows, srgb8, cancel);
                    }
                    PixelStorage.write (PixelFormat.RGBA32F, result,
                        (y * output_width + x) * 16, color);
                }
            }
            cancel?.set_error_if_cancelled ();
            var pixels = new PixelBuffer (output_width, output_height, new Bytes.take ((owned) result));
            pixels.record_color_provenance (color_provenance);
            return pixels;
        }

        /** Averages a bounded source block in premultiplied linear light, then restores straight alpha. */
        private PixelColor average_block (int left, int top, int columns, int rows,
                                          float[] srgb8, Cancellable? cancel) throws Error {
            double red = 0, green = 0, blue = 0, alpha = 0;
            bool has_alpha = format.has_alpha ();
            for (var y = 0; y < rows; y++) {
                cancel?.set_error_if_cancelled ();
                int offset = (top + y) * stride + left * pixel_bytes;
                for (var x = 0; x < columns; x++) {
                    int index = offset + x * pixel_bytes;
                    var color = srgb8.length != 0 ?
                        PixelStorage.read_srgb8 (storage, index, has_alpha, srgb8) :
                        PixelStorage.read (format, storage, index);
                    red += (double) color.red * color.alpha;
                    green += (double) color.green * color.alpha;
                    blue += (double) color.blue * color.alpha;
                    alpha += color.alpha;
                }
            }
            if (alpha == 0) {
                return PixelColor (0, 0, 0, 0);
            }
            return PixelColor ((float) (red / alpha), (float) (green / alpha),
                (float) (blue / alpha), (float) (alpha / ((double) columns * rows)));
        }

        /** Rejects empty, negative or out-of-bounds rectangles before offset arithmetic. */
        private void validate_region (PixelRegion region) throws Error {
            if (!region.is_within (width, height)) {
                throw new IOError.INVALID_ARGUMENT ("Pixel region is outside the raster");
            }
        }

        /** Prevents nested mutation during synchronous dirty-region notification. */
        private void validate_mutation (PixelRegion region) throws Error {
            validate_region (region);
            if (notifying) {
                throw new IOError.BUSY ("Cannot change pixels during a change notification");
            }
            if (current_revision == uint64.MAX) {
                throw new IOError.FAILED ("Pixel revision limit reached");
            }
        }

        /** Rejects nonfinite, out-of-range or unrepresentable color components. */
        private void validate_color (PixelColor color) throws Error {
            if (!PixelStorage.accepts (format, color)) {
                throw new IOError.INVALID_ARGUMENT ("Pixel cannot be represented in this format");
            }
        }

        /** Advances the revision and notifies observers only after all bytes are committed. */
        private void publish_change (PixelRegion region) {
            current_revision++;
            notifying = true;
            notify_property ("revision");
            changed (region);
            notifying = false;
        }
    }
}
