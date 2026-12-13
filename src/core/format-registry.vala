namespace ImageKit {
    /** Installed output modes; source-specific precision, alpha and color constraints still apply. */
    [Flags]
    public enum OutputCapability {
        /** No installed output mode. */
        NONE = 0,
        /** Ordinary SDR still encoding. */
        SDR = 1 << 0,
        /** Any supported HDR still representation. */
        HDR = 1 << 1,
        /** Direct PQ or HLG still encoding. */
        DIRECT_HDR = 1 << 2,
        /** HDR gain-map still encoding. */
        GAIN_MAP = 1 << 3,
        /** Existing timed sequence encoding. */
        ANIMATION = 1 << 4,
        /** Existing independent page or image collection encoding. */
        MULTIPAGE = 1 << 5,
        /** SDR still mode supports continuous alpha. */
        SDR_ALPHA = 1 << 6
    }

    /** Immutable output identity and installed mode snapshot, derived from the encoder catalog. */
    public sealed class OutputFormatInfo : Object {
        /** Typed destination identity, including formats sharing one MIME type. */
        public ImageFormat format { get; construct; }
        /** Preferred filename extension without a leading dot. */
        public string extension { get; construct; }
        /** External MIME identity of the destination. */
        public string mime_type { get; construct; }
        /** Installed output modes, never inferred from reader capabilities. */
        public OutputCapability capabilities { get; construct; }

        /** Installed facts shared by all mode and parameter queries. */
        private EncoderAvailability? installed;

        /** Whether the ordinary still conversion path is installed for the given output range. */
        public bool supports_still (bool hdr) {
            if (installed == null) {
                return false;
            }
            return hdr ? installed.hdr || installed.direct_hdr : installed.sdr;
        }

        /** Returns installed ordinary still sample depths, including automatic negotiation. */
        public SampleDepth[] supported_sample_depths (bool hdr) {
            if (installed == null || !supports_still (hdr)) {
                return {};
            }
            var descriptor = installed.format;
            SampleDepth[] result = {};
            foreach (var depth in descriptor.supported_sample_depths (hdr)) {
                if (depth == SampleDepth.AUTOMATIC || !hdr ||
                    (installed.hdr && (int) depth in descriptor.hdr_depths) ||
                    (installed.direct_hdr && (int) depth in descriptor.direct_depths ())) {
                    result += depth;
                }
            }
            return result;
        }

        /** Returns installed ordinary still compression policies for the selected range. */
        public CompressionPolicy[] supported_compression_policies (bool hdr) {
            if (installed == null || !supports_still (hdr)) {
                return {};
            }
            return installed.format.supported_compression_policies (hdr);
        }

        /** Whether ordinary lossy quality is applicable to an installed still output. */
        public bool supports_quality (bool hdr) {
            return installed != null && supports_still (hdr) && installed.format.supports_quality ();
        }

        /** Whether an installed still encoder exposes an explicit ordinary compression level. */
        public bool supports_compression_level (bool hdr) {
            return installed != null && supports_still (hdr) && installed.format.supports_compression_level ();
        }

        /** Lists installed ordinary compression methods; source-dependent constraints still apply. */
        public CompressionMethod[] supported_compression_methods (bool hdr) {
            if (installed == null || !supports_still (hdr)) {
                return {};
            }
            var descriptor = installed.format;
            CompressionMethod[] result = {};
            foreach (var method in descriptor.supported_compression_methods (hdr)) {
                var token = descriptor.compression_token (method);
                if (token == null || installed.supports_compression (token)) {
                    result += method;
                }
            }
            return result;
        }

        /** Whether complete animation conversion is installed for the selected range. */
        public bool supports_animation (bool hdr) {
            return installed != null && installed.supports_container (false, hdr);
        }

        /** Whether complete independent-page conversion is installed for the selected range. */
        public bool supports_multipage (bool hdr) {
            return installed != null && installed.supports_container (true, hdr);
        }

        /** Creates a read-only output snapshot directly from validated encoder facts. */
        internal OutputFormatInfo (EncoderAvailability facts) {
            Object (format: facts.format.kind, extension: facts.format.extension,
                mime_type: facts.format.mime, capabilities: describe_capabilities (facts));
            installed = facts;
        }

        /** Projects installed modes without serializing descriptor policy into another catalog. */
        private static OutputCapability describe_capabilities (EncoderAvailability facts) {
            var capabilities = OutputCapability.NONE;
            if (facts.sdr) {
                capabilities |= OutputCapability.SDR;
                if (facts.format.supports_alpha (false)) {
                    capabilities |= OutputCapability.SDR_ALPHA;
                }
            }
            if (facts.hdr) {
                capabilities |= OutputCapability.HDR;
                if (facts.format.uses_gain_map ()) {
                    capabilities |= OutputCapability.GAIN_MAP;
                }
            }
            if (facts.direct_hdr) {
                capabilities |= OutputCapability.HDR | OutputCapability.DIRECT_HDR;
            }
            if (facts.animation) {
                capabilities |= OutputCapability.ANIMATION;
            }
            if (facts.multipage) {
                capabilities |= OutputCapability.MULTIPAGE;
            }
            return capabilities;
        }
    }

    /** Typed format discovery using the shared encoder policy and installed sandboxed codecs. */
    public sealed class FormatRegistry : Object {
        /** Plans the same policy used by export without accessing a destination or publishing data. */
        public ConversionPlan plan (ImageDocument document, ConversionOptions options,
                                    ConversionScope scope = ConversionScope.SELECTED) throws Error {
            return plan_settings (document, options.to_encoder_options (), scope);
        }

        /** Returns precisions accepted by the actual source-dependent conversion planner. */
        public SampleDepth[] supported_sample_depths (ImageDocument document, ConversionOptions options,
                                                      ConversionScope scope = ConversionScope.SELECTED)
                                                      throws Error {
            var candidate = options.snapshot ();
            SampleDepth[] result = {};
            foreach (var depth in new SampleDepth[] { SampleDepth.AUTOMATIC, SampleDepth.BIT_1,
                SampleDepth.BIT_8, SampleDepth.BIT_10, SampleDepth.BIT_12, SampleDepth.BIT_16,
                SampleDepth.BIT_32 }) {
                candidate.sample_depth = depth;
                try {
                    var planned = plan (document, candidate, scope);
                    if (depth == SampleDepth.AUTOMATIC || planned.sample_depth == depth) {
                        result += depth;
                    }
                } catch (ImageError.EXPORT error) {
                    // This precision is incompatible with the selected source and options.
                }
            }
            return result;
        }

        /** Lists compression methods accepted by the actual source and selection policy. */
        public CompressionMethod[] supported_compression_methods (ImageDocument document,
            ConversionOptions options, ConversionScope scope = ConversionScope.SELECTED) throws Error {
            var candidate = options.snapshot ();
            CompressionMethod[] result = {};
            foreach (var method in EncoderFormat.lookup_format (options.format).supported_compression_methods ()) {
                candidate.compression_method = method;
                if (accepts_plan (document, candidate, scope)) {
                    result += method;
                }
            }
            return result;
        }

        /** Lists ordinary compression policies accepted by the source and selection policy. */
        public CompressionPolicy[] supported_compression_policies (ImageDocument document,
            ConversionOptions options, ConversionScope scope = ConversionScope.SELECTED) throws Error {
            var candidate = options.snapshot ();
            CompressionPolicy[] result = {};
            foreach (var policy in new CompressionPolicy[] { CompressionPolicy.AUTOMATIC,
                CompressionPolicy.LOSSLESS, CompressionPolicy.LOSSY }) {
                candidate.compression = policy;
                if (accepts_plan (document, candidate, scope)) {
                    result += policy;
                }
            }
            return result;
        }

        /** Reports whether explicit lossy quality applies to the selected conversion policy. */
        public bool supports_quality (ImageDocument document, ConversionOptions options,
                                      ConversionScope scope = ConversionScope.SELECTED) throws Error {
            if (!EncoderFormat.lookup_format (options.format).supports_quality ()) {
                return false;
            }
            var candidate = options.snapshot ();
            candidate.quality = 75;
            return accepts_plan (document, candidate, scope);
        }

        /** Lists standard color spaces accepted by the source and selection policy. */
        public ConversionColorSpace[] supported_color_spaces (ImageDocument document,
            ConversionOptions options, ConversionScope scope = ConversionScope.SELECTED) throws Error {
            var candidate = options.snapshot ();
            ConversionColorSpace[] result = {};
            foreach (var space in new ConversionColorSpace[] { ConversionColorSpace.SOURCE,
                ConversionColorSpace.SRGB }) {
                candidate.color_space = space;
                if (accepts_plan (document, candidate, scope)) {
                    result += space;
                }
            }
            return result;
        }

        /** Tests one policy without hiding source corruption, unsupported decoding, or argument errors. */
        private bool accepts_plan (ImageDocument document, ConversionOptions options,
                                   ConversionScope scope) throws Error {
            try {
                plan (document, options, scope);
                return true;
            } catch (ImageError.EXPORT error) {
                return false;
            }
        }

        /** Shares the source-dependent policy between planning and precision discovery. */
        private ConversionPlan plan_settings (ImageDocument document, EncoderSettings settings,
                                              ConversionScope scope) throws Error {
            var encoder = new EncoderRegistry ();
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            EncoderSettings planned;
            switch (scope) {
                case ConversionScope.SELECTED:
                    planned = encoder.plan_conversion_typed (document, settings);
                    break;
                case ConversionScope.COMPLETE:
                    planned = encoder.plan_complete_document_typed (document, settings);
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Invalid conversion scope");
            }
            var descriptor = planned.descriptor ();
            var range = planned.output_hdr () ? ImageDynamicRange.HDR :
                ImageDynamicRange.SDR;
            var count = scope == ConversionScope.COMPLETE ?
                (document.animated ? document.frame_count : document.page_count) : 1;
            return new ConversionPlan (descriptor.kind, range, (SampleDepth) planned.bit_depth,
                scope, count);
        }

        /** Returns every defined output format in stable catalog order, without worker access. */
        public ImageFormat[] output_formats () {
            var descriptors = EncoderFormat.all ();
            var result = new ImageFormat[descriptors.length];
            for (var index = 0; index < descriptors.length; index++) {
                result[index] = descriptors[index].kind;
            }
            return result;
        }

        /** Resolves a destination name without accessing the file or inspecting its contents. */
        public ImageFormat infer_output (File destination) throws Error {
            return EncoderFormat.for_destination (destination).kind;
        }

        /** Queries reader MIME capabilities including input-only RAW and vector formats. */
        public async InputFormatInfo[] installed_inputs (Cancellable? cancel = null) throws Error {
            var decoder = new DecoderRegistry ();
            return yield decoder.input_formats (cancel);
        }

        /** Queries every output format, including unavailable modes, using validated worker facts. */
        public async OutputFormatInfo[] installed_outputs (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var catalog = yield new EncoderRegistry ().installed_encoders (stop);
            stop.set_error_if_cancelled ();
            var entries = catalog.entries ();
            var result = new OutputFormatInfo[entries.length];
            for (var index = 0; index < entries.length; index++) {
                result[index] = new OutputFormatInfo (entries[index]);
            }
            return result;
        }
    }
}
