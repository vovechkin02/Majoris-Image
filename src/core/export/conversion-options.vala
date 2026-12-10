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
        /** Standard output color space; explicit SDR spaces never silently discard HDR. */
        public ConversionColorSpace color_space { get; set;
            default = ConversionColorSpace.SOURCE; }
        /** Compatible output sample depth. */
        public SampleDepth sample_depth { get; set; default = SampleDepth.AUTOMATIC; }
        /** Codec quality in the inclusive range one to 100. */
        public int quality { get; set; default = 90; }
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
                    settings.lossless = true;
                    break;
                case CompressionPolicy.LOSSY:
                    if (!(format in new ImageFormat[] { ImageFormat.JPEG, ImageFormat.WEBP,
                        ImageFormat.AVIF, ImageFormat.HEIF, ImageFormat.JPEG_XL,
                        ImageFormat.JPEG_2000, ImageFormat.JPEG_2000_CODESTREAM,
                        ImageFormat.ULTRA_HDR_JPEG })) {
                        throw new ImageError.EXPORT ("Destination has no ordinary lossy mode");
                    }
                    settings.lossless = false;
                    break;
                default:
                    throw new ImageError.EXPORT ("Invalid compression policy");
            }
            settings.bit_depth = (int) sample_depth;
            settings.quality = quality;
            settings.validate ();
            return settings;
        }
    }
}
