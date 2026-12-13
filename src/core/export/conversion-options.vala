namespace ImageKit {
    /** Controls the requested output dynamic range. */
    public enum DynamicRangePolicy {
        /** Preserve compatible source dynamic range. */
        AUTOMATIC,
        /** Explicitly permit HDR-to-SDR tone mapping. */
        SDR,
        /** Encode compatible HDR output without enhancing SDR source luminance. */
        HDR
    }

    /** Selects a standard output color space or automatic source-aware color handling. */
    public enum ConversionColorSpace {
        /** Negotiate a compatible source-aware output profile. */
        SOURCE,
        /** Standard SDR sRGB. */
        SRGB;

        /** Maps the closed public choice to the internal encoder profile policy. */
        internal EncoderColorProfile encoder_profile () throws ImageError {
            switch (this) {
                case SOURCE:
                    return EncoderColorProfile.SOURCE;
                case SRGB:
                    return EncoderColorProfile.SRGB;
                default:
                    throw new ImageError.EXPORT ("Invalid conversion color space");
            }
        }
    }

    /** Controls how the destination handles source transparency. */
    public enum AlphaPolicy {
        /** Preserve alpha or fail if the destination cannot represent it. */
        PRESERVE,
        /** Composite against the caller-supplied encoded sRGB background. */
        COMPOSITE,
        /** Explicitly discard alpha. */
        DISCARD
    }

    /** Controls retention of descriptive image metadata, not required color signaling. */
    public enum MetadataPolicy {
        /** Preserve compatible descriptive metadata. */
        PRESERVE,
        /** Remove optional descriptive metadata. */
        REMOVE
    }

    /** Requests codec-default, lossless or quality-controlled lossy compression. */
    public enum CompressionPolicy {
        /** Use the ordinary source-aware codec defaults. */
        AUTOMATIC,
        /** Request lossless encoding or fail when unavailable. */
        LOSSLESS,
        /** Request a quality-controlled lossy encoder where supported. */
        LOSSY
    }

    /** Selects a standard lossless compression method where the codec implements it. */
    public enum CompressionMethod {
        /** Let the encoder select its ordinary default. */
        AUTOMATIC,
        /** Store without compression. */
        NONE,
        /** Deflate compression. */
        DEFLATE,
        /** LZW compression. */
        LZW,
        /** PackBits run-length compression. */
        PACKBITS,
        /** Zstandard compression. */
        ZSTD,
        /** Zlib container supercompression. */
        ZLIB,
        /** Run-length encoding. */
        RLE,
        /** Lossless OpenEXR wavelet compression. */
        PIZ
    }

    /** Selects the output precision; automatic retains compatible source precision. */
    public enum SampleDepth {
        /** Negotiate compatible source-aware precision. */
        AUTOMATIC = 0,
        /** One-bit samples. */
        BIT_1 = 1,
        /** Eight-bit samples. */
        BIT_8 = 8,
        /** Ten-bit samples. */
        BIT_10 = 10,
        /** Twelve-bit samples. */
        BIT_12 = 12,
        /** Sixteen-bit samples. */
        BIT_16 = 16,
        /** Thirty-two-bit samples. */
        BIT_32 = 32
    }

    /** Encoded sRGB background components, each in the inclusive range zero to one. */
    public struct CompositeColor {
        /** Encoded red component. */
        public double red;
        /** Encoded green component. */
        public double green;
        /** Encoded blue component. */
        public double blue;

        /** Constructs a background color; conversion validates the components. */
        public CompositeColor (double red, double green, double blue) {
            this.red = red;
            this.green = green;
            this.blue = blue;
        }
    }

    /** Ordinary conversion options; no specialist authoring or mastering settings. */
    public sealed class ConversionOptions : Object {
        /** Destination raster format. */
        public ImageFormat format { get; construct; }
        /** Automatic preservation, SDR mapping or explicit HDR encoding. */
        public DynamicRangePolicy dynamic_range { get; set; default = DynamicRangePolicy.AUTOMATIC; }
        /** Transparency handling. */
        public AlphaPolicy alpha_policy { get; set; default = AlphaPolicy.PRESERVE; }
        /** Optional descriptive metadata handling. */
        public MetadataPolicy metadata_policy { get; set; default = MetadataPolicy.PRESERVE; }
        /** Compression preference; unsupported explicit modes fail. */
        public CompressionPolicy compression { get; set; default = CompressionPolicy.AUTOMATIC; }
        /** Explicit ordinary compression method; automatic for fixed-method codecs. */
        public CompressionMethod compression_method { get; set; default = CompressionMethod.AUTOMATIC; }
        /** PNG Deflate level, zero to nine; minus one uses the codec default. */
        public int compression_level { get; set; default = -1; }
        /** Standard output color space; explicit SDR spaces never silently discard HDR. */
        public ConversionColorSpace color_space { get; set;
            default = ConversionColorSpace.SOURCE; }
        /** Compatible output sample depth. */
        public SampleDepth sample_depth { get; set; default = SampleDepth.AUTOMATIC; }
        /** Lossy quality, one to 100; minus one selects the codec default. */
        public int quality { get; set; default = -1; }
        /** Background used only for explicit compositing; defaults to black. */
        public CompositeColor background { get; set; }

        /** Creates source-preserving options for a known raster output format. */
        public ConversionOptions (ImageFormat format) {
            Object (format: format);
        }

        /** Infers the raster format from a destination extension using the existing registry. */
        public static ConversionOptions for_destination (File destination) throws Error {
            var descriptor = EncoderFormat.for_destination (destination);
            return new ConversionOptions (descriptor.kind);
        }

        /** Validates options before any source access or destination publication. */
        public void validate () throws Error {
            to_encoder_options ();
        }

        /** Copies ordinary parameters for independent policy discovery without mutating the caller. */
        internal ConversionOptions snapshot () {
            var result = new ConversionOptions (format);
            result.dynamic_range = dynamic_range;
            result.alpha_policy = alpha_policy;
            result.metadata_policy = metadata_policy;
            result.compression = compression;
            result.compression_method = compression_method;
            result.compression_level = compression_level;
            result.color_space = color_space;
            result.sample_depth = sample_depth;
            result.quality = quality;
            result.background = background;
            return result;
        }

        /** Builds private typed processing settings without legacy token serialization. */
        internal EncoderSettings to_encoder_options () throws Error {
            var descriptor = EncoderFormat.lookup_format (format);
            var settings = EncoderSettings.for_format (descriptor);
            switch (dynamic_range) {
                case DynamicRangePolicy.AUTOMATIC:
                    break;
                case DynamicRangePolicy.SDR:
                    settings.set_range_mode (ExportRangeMode.REQUEST_SDR);
                    break;
                case DynamicRangePolicy.HDR:
                    if (color_space != ConversionColorSpace.SOURCE) {
                        throw new ImageError.EXPORT ("Explicit HDR requires automatic color negotiation");
                    }
                    settings.set_range_mode (ExportRangeMode.REQUEST_HDR);
                    break;
                default:
                    throw new ImageError.EXPORT ("Invalid dynamic range policy");
            }
            switch (alpha_policy) {
                case AlphaPolicy.PRESERVE:
                    break;
                case AlphaPolicy.COMPOSITE:
                    settings.set_composite_background (background.red, background.green,
                        background.blue);
                    break;
                case AlphaPolicy.DISCARD:
                    settings.set_alpha_policy (ExportAlphaMode.DISCARD);
                    break;
                default:
                    throw new ImageError.EXPORT ("Invalid alpha policy");
            }
            switch (metadata_policy) {
                case MetadataPolicy.PRESERVE:
                    break;
                case MetadataPolicy.REMOVE:
                    settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
                    break;
                default:
                    throw new ImageError.EXPORT ("Invalid metadata policy");
            }
            settings.set_color_profile (color_space.encoder_profile ());
            switch (compression) {
                case CompressionPolicy.AUTOMATIC:
                    break;
                case CompressionPolicy.LOSSLESS:
                    settings.lossless = true;
                    break;
                case CompressionPolicy.LOSSY:
                    if (!descriptor.supports_quality ()) {
                        throw new ImageError.EXPORT ("Destination has no ordinary lossy mode");
                    }
                    settings.lossless = false;
                    break;
                default:
                    throw new ImageError.EXPORT ("Invalid compression policy");
            }
            var sdr_depths = descriptor.supported_sample_depths (false);
            bool accepts_sdr = dynamic_range != DynamicRangePolicy.HDR &&
                (sample_depth in sdr_depths) &&
                (compression in descriptor.compression_policies (false));
            bool accepts_hdr = !accepts_sdr && dynamic_range != DynamicRangePolicy.SDR &&
                (sample_depth in descriptor.supported_sample_depths (true)) &&
                (compression in descriptor.compression_policies (true));
            if (!accepts_sdr && !accepts_hdr) {
                throw new ImageError.EXPORT ("Unsupported ordinary precision, range or compression policy");
            }
            // JPEG lossless output is an original-source coefficient transform, not a raster encoder.
            if (format == ImageFormat.JPEG && compression == CompressionPolicy.LOSSLESS &&
                (dynamic_range == DynamicRangePolicy.HDR || color_space != ConversionColorSpace.SOURCE ||
                    metadata_policy != MetadataPolicy.PRESERVE || alpha_policy != AlphaPolicy.PRESERVE ||
                    !(sample_depth in new SampleDepth[] { SampleDepth.AUTOMATIC, SampleDepth.BIT_8 }))) {
                throw new ImageError.EXPORT ("Lossless JPEG requires original source color, metadata and precision");
            }
            settings.bit_depth = (int) sample_depth;
            if (!(compression_method in descriptor.supported_compression_methods (
                dynamic_range == DynamicRangePolicy.HDR)) ||
                (compression_method != CompressionMethod.AUTOMATIC && compression == CompressionPolicy.LOSSY)) {
                throw new ImageError.EXPORT ("Unsupported ordinary compression method");
            }
            var token = descriptor.compression_token (compression_method);
            if (token != null) {
                settings.compression = token;
            }
            if (format == ImageFormat.KTX2 && (compression_method == CompressionMethod.ZLIB ||
                compression_method == CompressionMethod.ZSTD) && !(sample_depth in sdr_depths)) {
                throw new ImageError.EXPORT ("KTX2 supercompression requires ordinary eight-bit output");
            }
            if (compression_level != -1) {
                if (!descriptor.supports_compression_level () || compression_level < 0 || compression_level > 9 ||
                    (compression_method == CompressionMethod.NONE && compression_level != 0) ||
                    (compression_method == CompressionMethod.DEFLATE && compression_level == 0)) {
                    throw new ImageError.EXPORT ("Invalid PNG compression level or method");
                }
                settings.compression = compression_level == 0 ? "none" :
                    "deflate-%d".printf (compression_level);
            }
            if (quality != -1) {
                if (!descriptor.supports_quality () || quality < 1 || quality > 100 ||
                    compression == CompressionPolicy.LOSSLESS) {
                    throw new ImageError.EXPORT ("Quality requires a supported lossy conversion");
                }
                settings.quality = quality;
                settings.lossless = false;
            }
            settings.validate ();
            return settings;
        }
    }
}
