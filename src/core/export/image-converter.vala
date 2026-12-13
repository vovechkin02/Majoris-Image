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
        /** Converts a source with explicit selection scope, using bounded original-source probing. */
        public async void convert (ImageSource source, File destination, ConversionOptions options,
                                   ConversionScope scope = ConversionScope.SELECTED,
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
            yield new EncoderRegistry ().encode_pixels (pixels,
                dynamic_range == ImageDynamicRange.HDR, destination, settings, cancel);
        }

        /** Exports the whole mutable raster or a stable rectangle without a full canonical snapshot. */
        public async void convert_mutable (MutablePixelBuffer buffer, File destination,
                                           ConversionOptions options, PixelRegion? region = null,
                                           Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            var selection = region != null ? (PixelRegion) region :
                PixelRegion (0, 0, buffer.width, buffer.height);
            yield new EncoderRegistry ().encode_mutable (buffer, selection, destination, settings, cancel);
        }

        /** Converts the selected original image or complete existing collection without flattening. */
        public async void convert_document (ImageDocument document, File destination,
                                            ConversionOptions options,
                                            ConversionScope scope = ConversionScope.SELECTED,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            var encoder = new EncoderRegistry ();
            switch (scope) {
                case ConversionScope.SELECTED:
                    yield encoder.encode_document_typed (document, destination, settings, null, cancel);
                    break;
                case ConversionScope.COMPLETE:
                    yield encoder.encode_complete_document_typed (document, destination, settings, cancel);
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Invalid conversion scope");
            }
        }

        /** Encodes the captured original-image geometry without resampling or preview conversion. */
        public async void convert_crop (ImageCrop crop, File destination, ConversionOptions options,
                                        Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            yield new EncoderRegistry ().encode_document_typed (crop.document, destination, settings,
                crop.create_geometry (), cancel);
        }
    }
}
