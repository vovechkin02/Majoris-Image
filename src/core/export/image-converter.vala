namespace ImageKit {
    /** Selects whether a document is exported as one still or as its existing collection. */
    public enum ConversionScope {
        /** Default image or selected page/frame. */
        SELECTED,
        /** Preserve all existing pages or timed frames. */
        COMPLETE
    }

    /** Declares the dynamic range of canonical pixels or a negotiated output. */
    public enum ImageDynamicRange {
        /** Standard dynamic range. */
        SDR,
        /** High dynamic range, using the documented working reference white. */
        HDR
    }

    /** Immutable source-dependent policy result; not a guarantee of codec or pixel availability. */
    public sealed class ConversionPlan : Object {
        /** Actual destination identity, including an automatically selected Ultra HDR JPEG. */
        public ImageFormat format { get; construct; }
        /** Negotiated output dynamic range. */
        public ImageDynamicRange dynamic_range { get; construct; }
        /** Negotiated sample depth; automatic denotes codec-defined gain-map precision. */
        public SampleDepth sample_depth { get; construct; }
        /** Selected still or complete existing document. */
        public ConversionScope scope { get; construct; }
        /** Number of images selected by this policy. */
        public int image_count { get; construct; }

        /** Projects the existing encoder's resolved policy without exposing legacy tokens. */
        internal ConversionPlan (ImageFormat format, ImageDynamicRange dynamic_range,
                                 SampleDepth sample_depth, ConversionScope scope, int image_count) {
            Object (format: format, dynamic_range: dynamic_range, sample_depth: sample_depth,
                scope: scope, image_count: image_count);
        }
    }

    /** Narrow conversion facade over the existing sandboxed original-resolution encoder. */
    public sealed class ImageConverter : Object {
        /** Plans the same policy used by export without accessing a destination or publishing data. */
        public ConversionPlan plan (ImageDocument document, ConversionOptions options,
                                    ConversionScope scope = ConversionScope.SELECTED) throws Error {
            var settings = options.to_encoder_options ();
            var encoder = new EncoderRegistry ();
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            switch (scope) {
                case ConversionScope.SELECTED:
                    settings = encoder.plan_conversion_typed (document, settings);
                    break;
                case ConversionScope.COMPLETE:
                    settings = encoder.plan_complete_document_typed (document, settings);
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Invalid conversion scope");
            }
            var descriptor = settings.descriptor ();
            var range = settings.output_hdr (document.hdr) ? ImageDynamicRange.HDR :
                ImageDynamicRange.SDR;
            var count = scope == ConversionScope.COMPLETE ?
                (document.animated ? document.frame_count : document.page_count) : 1;
            return new ConversionPlan (descriptor.kind, range, (SampleDepth) settings.bit_depth,
                scope, count);
        }

        /** Converts a source with explicit selection scope, using bounded original-source probing. */
        public async void convert_source (ImageSource source, File destination,
                                          ConversionOptions options, ConversionScope scope,
                                          Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            var encoder = new EncoderRegistry ();
            cancel?.set_error_if_cancelled ();
            if (source.file.equal (destination)) {
                throw new IOError.INVALID_ARGUMENT ("Choose a separate destination for image export");
            }
            switch (scope) {
                case ConversionScope.SELECTED:
                    yield encoder.encode_typed (source, destination, settings, null, cancel);
                    break;
                case ConversionScope.COMPLETE:
                    var decode = new DecodeOptions ();
                    decode.preview_size = 1;
                    decode.raw_preview_first = false;
                    var document = yield new DecoderRegistry ().open (source, decode, cancel);
                    yield encoder.encode_complete_document_typed (document, destination, settings, cancel);
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Invalid conversion scope");
            }
        }

        /** Encodes canonical immutable pixels, retaining compatible editable snapshot metadata when available. */
        public async void convert_pixels (PixelBuffer pixels, ImageDynamicRange dynamic_range,
                                          File destination, ConversionOptions options,
                                          Cancellable? cancel = null) throws Error {
            if (dynamic_range != ImageDynamicRange.SDR && dynamic_range != ImageDynamicRange.HDR) {
                throw new IOError.INVALID_ARGUMENT ("Invalid pixel dynamic range");
            }
            var settings = options.to_encoder_options ();
            // Caller-created pixels have no original descriptive metadata.
            if (pixels.editable_metadata == null) {
                settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            yield new EncoderRegistry ().encode_pixels (pixels,
                dynamic_range == ImageDynamicRange.HDR, destination, settings, null, cancel, true);
        }

        /** Encodes a validated file-backed canonical media frame without a full memory snapshot. */
        public async void convert_media_source (MediaFrameSource frame, File destination,
            ConversionOptions options, Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            yield new EncoderRegistry ().encode_media_source_typed (frame, destination, settings, null, cancel);
        }

        /** Exports a mutable raster without materializing a full canonical PixelBuffer. */
        public async void convert_mutable (MutablePixelBuffer buffer, File destination,
                                           ConversionOptions options, Cancellable? cancel = null)
                                           throws Error {
            yield convert_mutable_region (buffer, PixelRegion (0, 0, buffer.width, buffer.height),
                destination, options, cancel);
        }

        /** Exports a stable mutable rectangle through the same isolated still encoder. */
        public async void convert_mutable_region (MutablePixelBuffer buffer, PixelRegion region,
            File destination, ConversionOptions options, Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            yield new EncoderRegistry ().encode_mutable (buffer, region, destination, settings, cancel);
        }

        /** Encodes the default still without exposing backend or worker parameters. */
        public async void convert (ImageSource source, File destination, ConversionOptions options,
                                   Cancellable? cancel = null) throws Error {
            yield convert_source (source, destination, options, ConversionScope.SELECTED, cancel);
        }

        /** Encodes the selected original-resolution page or composited frame. */
        public async void convert_document (ImageDocument document, File destination,
                                            ConversionOptions options,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            yield new EncoderRegistry ().encode_document_typed (document, destination, settings, null, cancel);
        }

        /** Preserves a compatible existing sequence or collection; never silently flattens it. */
        public async void convert_complete_document (ImageDocument document, File destination,
                                                     ConversionOptions options,
                                                     Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            yield new EncoderRegistry ().encode_complete_document_typed (document, destination, settings,
                cancel);
        }

        /** Exports an original-pixel rectangle from the selected image, without resampling. */
        public async void convert_crop (ImageDocument document, File destination,
                                        ConversionOptions options, PixelRegion region,
                                        Cancellable? cancel = null) throws Error {
            var crop = new ImageCrop (document, region);
            yield crop.export_to (destination, options, cancel);
        }
    }
}
