namespace ImageKit {
    /** Controls whether conversion preserves source range or intentionally maps to SDR. */
    public enum DynamicRangePolicy {
        /** Preserve compatible source dynamic range. */
        PRESERVE,
        /** Explicitly permit HDR-to-SDR tone mapping. */
        SDR
    }

    /** Selects a standard output color space or automatic source-aware color handling. */
    public enum ConversionColorSpace {
        /** Negotiate a compatible source-aware output profile. */
        SOURCE,
        /** Standard SDR sRGB. */
        SRGB,
        /** Standard SDR Display P3. */
        DISPLAY_P3,
        /** Standard SDR Adobe RGB. */
        ADOBE_RGB,
        /** Standard SDR ProPhoto RGB. */
        PROPHOTO_RGB,
        /** Standard SDR Rec.2020. */
        REC_2020_SDR;

        /** Maps the closed public choice to the internal encoder profile policy. */
        internal EncoderColorProfile encoder_profile () throws ImageError {
            switch (this) {
                case SOURCE:
                    return EncoderColorProfile.SOURCE;
                case SRGB:
                    return EncoderColorProfile.SRGB;
                case DISPLAY_P3:
                    return EncoderColorProfile.DISPLAY_P3;
                case ADOBE_RGB:
                    return EncoderColorProfile.ADOBE_RGB;
                case PROPHOTO_RGB:
                    return EncoderColorProfile.PROPHOTO;
                case REC_2020_SDR:
                    return EncoderColorProfile.REC2020_SDR;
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
        ZSTD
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
        /** Explicit source-range preservation or SDR mapping. */
        public DynamicRangePolicy dynamic_range { get; set; default = DynamicRangePolicy.PRESERVE; }
        /** Transparency handling. */
        public AlphaPolicy alpha_policy { get; set; default = AlphaPolicy.PRESERVE; }
        /** Optional descriptive metadata handling. */
        public MetadataPolicy metadata_policy { get; set; default = MetadataPolicy.PRESERVE; }
        /** Compression preference; unsupported explicit modes fail. */
        public CompressionPolicy compression { get; set; default = CompressionPolicy.AUTOMATIC; }
        /** Explicit ordinary compression method; automatic for fixed-method codecs. */
        public CompressionMethod compression_method { get; set; default = CompressionMethod.AUTOMATIC; }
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

        /** Reports whether the destination exposes an ordinary lossy quality control. */
        public bool supports_quality () {
            switch (format) {
                case ImageFormat.JPEG:
                case ImageFormat.ULTRA_HDR_JPEG:
                case ImageFormat.WEBP:
                case ImageFormat.AVIF:
                case ImageFormat.HEIF:
                case ImageFormat.JPEG_XL:
                case ImageFormat.JPEG_2000:
                case ImageFormat.JPEG_2000_CODESTREAM:
                    return true;
                default:
                    return false;
            }
        }

        /** Lists the standard compression methods implemented by the selected codec. */
        public CompressionMethod[] supported_compression_methods () {
            switch (format) {
                case ImageFormat.PNG:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.DEFLATE };
                case ImageFormat.TIFF:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.DEFLATE, CompressionMethod.LZW,
                        CompressionMethod.PACKBITS, CompressionMethod.ZSTD };
                default:
                    return { CompressionMethod.AUTOMATIC };
            }
        }

        /** Validates options before any source access or destination publication. */
        public void validate () throws Error {
            to_encoder_options ();
        }

        /** Builds private typed processing settings without legacy token serialization. */
        internal EncoderSettings to_encoder_options () throws Error {
            var descriptor = EncoderFormat.lookup_format (format);
            var settings = EncoderSettings.for_format (descriptor);
            switch (dynamic_range) {
                case DynamicRangePolicy.PRESERVE:
                    break;
                case DynamicRangePolicy.SDR:
                    settings.set_range_mode (ExportRangeMode.FIDELITY_SDR);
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
                    if (format in new ImageFormat[] { ImageFormat.JPEG,
                        ImageFormat.ULTRA_HDR_JPEG, ImageFormat.GIF, ImageFormat.PBM,
                        ImageFormat.XBM, ImageFormat.XPM, ImageFormat.WBMP,
                        ImageFormat.ASTC, ImageFormat.RADIANCE_HDR }) {
                        throw new ImageError.EXPORT ("Destination cannot guarantee lossless pixels");
                    }
                    settings.lossless = true;
                    break;
                case CompressionPolicy.LOSSY:
                    if (!supports_quality ()) {
                        throw new ImageError.EXPORT ("Destination has no ordinary lossy mode");
                    }
                    settings.lossless = false;
                    break;
                default:
                    throw new ImageError.EXPORT ("Invalid compression policy");
            }
            settings.bit_depth = (int) sample_depth;
            if (!(compression_method in supported_compression_methods ()) ||
                (compression_method != CompressionMethod.AUTOMATIC && compression == CompressionPolicy.LOSSY)) {
                throw new ImageError.EXPORT ("Unsupported ordinary compression method");
            }
            switch (compression_method) {
                case CompressionMethod.NONE: settings.compression = "none"; break;
                case CompressionMethod.DEFLATE: settings.compression = "deflate"; break;
                case CompressionMethod.LZW: settings.compression = "lzw"; break;
                case CompressionMethod.PACKBITS: settings.compression = "packbits"; break;
                case CompressionMethod.ZSTD: settings.compression = "zstd"; break;
                default: break;
            }
            if (quality != -1) {
                if (!supports_quality () || quality < 1 || quality > 100 ||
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
