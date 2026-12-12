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

        /** Whether ordinary HDR conversion is installed, not merely a specialist representation. */
        private bool ordinary_hdr;
        /** Installed ordinary TIFF PackBits compression. */
        private bool packbits;
        /** Installed ordinary TIFF Zstandard compression. */
        private bool zstd;
        /** Installed exact-palette BMP RLE encoding. */
        private bool bmp_rle;
        /** Installed direct HDR animation support. */
        private bool hdr_animation;
        /** Installed SDR collection support. */
        private bool sdr_pages;
        /** Installed HDR collection support. */
        private bool hdr_pages;

        /** Whether the ordinary still conversion path is installed for the given output range. */
        public bool supports_still (bool hdr) {
            return hdr ? ordinary_hdr : (capabilities & OutputCapability.SDR) != 0;
        }

        /** Returns installed ordinary still sample depths, including automatic negotiation. */
        public SampleDepth[] supported_sample_depths (bool hdr) {
            return supports_still (hdr) ? new ConversionOptions (format).supported_sample_depths (hdr) :
                new SampleDepth[] {};
        }

        /** Returns installed ordinary still compression policies for the selected range. */
        public CompressionPolicy[] supported_compression_policies (bool hdr) {
            return supports_still (hdr) ? new ConversionOptions (format).supported_compression_policies (hdr) :
                new CompressionPolicy[] {};
        }

        /** Whether ordinary lossy quality is applicable to an installed still output. */
        public bool supports_quality (bool hdr) {
            return supports_still (hdr) && new ConversionOptions (format).supports_quality ();
        }

        /** Whether an installed still encoder exposes an explicit ordinary compression level. */
        public bool supports_compression_level (bool hdr) {
            return supports_still (hdr) && new ConversionOptions (format).supports_compression_level ();
        }

        /** Lists installed ordinary compression methods; source-dependent constraints still apply. */
        public CompressionMethod[] supported_compression_methods (bool hdr) {
            CompressionMethod[] result = {};
            if (!supports_still (hdr)) {
                return result;
            }
            foreach (var method in new ConversionOptions (format).supported_compression_methods ()) {
                if ((format == ImageFormat.TIFF && ((method == CompressionMethod.PACKBITS && !packbits) ||
                    (method == CompressionMethod.ZSTD && !zstd))) ||
                    (format == ImageFormat.BMP && method == CompressionMethod.RLE && !bmp_rle) ||
                    (format == ImageFormat.KTX2 && hdr && (method == CompressionMethod.ZLIB ||
                        method == CompressionMethod.ZSTD))) {
                    continue;
                }
                result += method;
            }
            return result;
        }

        /** Whether complete animation conversion is installed for the selected range. */
        public bool supports_animation (bool hdr) {
            return hdr ? hdr_animation : (capabilities & OutputCapability.ANIMATION) != 0;
        }

        /** Whether complete independent-page conversion is installed for the selected range. */
        public bool supports_multipage (bool hdr) {
            return hdr ? hdr_pages : sdr_pages;
        }

        /** Creates a read-only output snapshot from validated encoder facts. */
        internal OutputFormatInfo (EncoderFormat descriptor, OutputCapability capabilities,
                                   Json.Object entry, Json.Object catalog) {
            Object (format: descriptor.kind, extension: descriptor.extension,
                mime_type: descriptor.mime, capabilities: capabilities);
            ordinary_hdr = (capabilities & OutputCapability.HDR) != 0;
            if (format in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF }) {
                ordinary_hdr = (capabilities & OutputCapability.DIRECT_HDR) != 0;
            }
            packbits = catalog.get_boolean_member_with_default ("tiff-packbits", false);
            zstd = catalog.get_boolean_member_with_default ("tiff-zstd", false);
            bmp_rle = catalog.get_boolean_member_with_default ("bmp-rle", false);
            var animation = entry.get_object_member ("animation");
            var pages = entry.get_object_member ("multipage");
            hdr_animation = animation.get_boolean_member_with_default ("direct-hdr-available", false);
            sdr_pages = pages.get_boolean_member_with_default ("sdr-available", false);
            hdr_pages = pages.get_boolean_member_with_default ("hdr-available", false);
        }
    }

    /** Typed format discovery using the shared encoder policy and installed sandboxed codecs. */
    public sealed class FormatRegistry : Object {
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
            var response = yield new EncoderRegistry ().installed_encoders (stop);
            stop.set_error_if_cancelled ();
            return read_outputs (response);
        }

        /** Projects the validated, locally generated ABI 4 catalog into ordinary typed modes. */
        private static OutputFormatInfo[] read_outputs (string response) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (response);
            var catalog = parser.get_root ().get_object ();
            var entries = catalog.get_array_member ("encoders");
            var descriptors = EncoderFormat.all ();
            var result = new OutputFormatInfo[descriptors.length];
            for (var index = 0; index < descriptors.length; index++) {
                var entry = entries.get_object_element (index);
                var capabilities = OutputCapability.NONE;
                var sdr = entry.get_object_member ("sdr");
                if (sdr.get_boolean_member ("available")) {
                    capabilities |= OutputCapability.SDR;
                    if (sdr.get_boolean_member ("continuous-alpha")) {
                        capabilities |= OutputCapability.SDR_ALPHA;
                    }
                }
                if (entry.get_object_member ("hdr").get_boolean_member ("available")) {
                    capabilities |= OutputCapability.HDR;
                }
                var representations = entry.get_object_member ("hdr-representations");
                if (available (representations, "pq") || available (representations, "hlg")) {
                    capabilities |= OutputCapability.HDR | OutputCapability.DIRECT_HDR;
                }
                if (available (representations, "gain-map")) {
                    capabilities |= OutputCapability.HDR | OutputCapability.GAIN_MAP;
                }
                if (available (entry, "animation")) {
                    capabilities |= OutputCapability.ANIMATION;
                }
                if (available (entry, "multipage")) {
                    capabilities |= OutputCapability.MULTIPAGE;
                }
                result[index] = new OutputFormatInfo (descriptors[index], capabilities, entry, catalog);
            }
            return result;
        }

        /** Reads optional representation objects from the locally generated encoder catalog. */
        private static bool available (Json.Object object, string key) {
            return object.has_member (key) &&
                object.get_object_member (key).get_boolean_member ("available");
        }
    }
}
