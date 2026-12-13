namespace ImageKit {
    /** Identifies supported raster output formats in stable, append-only catalog order. */
    public enum ImageFormat {
        /** JPEG image output. */
        JPEG,
        /** PNG image output. */
        PNG,
        /** TIFF image output. */
        TIFF,
        /** WEBP image output. */
        WEBP,
        /** AVIF image output. */
        AVIF,
        /** HEIF image output. */
        HEIF,
        /** JPEG XL image output. */
        JPEG_XL,
        /** OPEN EXR image output. */
        OPEN_EXR,
        /** ULTRA HDR JPEG image output. */
        ULTRA_HDR_JPEG,
        /** GIF image output. */
        GIF,
        /** JPEG 2000 image output. */
        JPEG_2000,
        /** BMP image output. */
        BMP,
        /** ICO image output. */
        ICO,
        /** QOI image output. */
        QOI,
        /** TGA image output. */
        TGA,
        /** DDS image output. */
        DDS,
        /** PBM image output. */
        PBM,
        /** PGM image output. */
        PGM,
        /** PPM image output. */
        PPM,
        /** RADIANCE HDR image output. */
        RADIANCE_HDR,
        /** PFM image output. */
        PFM,
        /** PAM image output. */
        PAM,
        /** PCX image output. */
        PCX,
        /** XBM image output. */
        XBM,
        /** XPM image output. */
        XPM,
        /** ICNS image output. */
        ICNS,
        /** WBMP image output. */
        WBMP,
        /** FARBFELD image output. */
        FARBFELD,
        /** PSD image output. */
        PSD,
        /** PSB image output. */
        PSB,
        /** KTX image output. */
        KTX,
        /** KTX2 image output. */
        KTX2,
        /** ASTC image output. */
        ASTC,
        /** JPEG 2000 CODESTREAM image output. */
        JPEG_2000_CODESTREAM,
    }

    /** Defines the supported still-image export contract shared by Core and the worker. */
    internal sealed class EncoderFormat : Object {
        /** Maximum number of images in one bounded sequence export. */
        internal const int MAX_SEQUENCE_IMAGES = 128;
        /** Extended range for sequential APNG and TIFF writers. */
        internal const int MAX_INCREMENTAL_IMAGES = 1024;
        /** Maximum cumulative pixel work for sequential writers, not a heap allocation. */
        internal const int64 MAX_INCREMENTAL_PIXELS = 536870912;
        /** Maximum private staging stream size for sequential writers. */
        internal const int64 MAX_INCREMENTAL_BYTES = 536870912;
        /** Maximum sum of canvas pixels across an animated export. */
        internal const int64 MAX_ANIMATION_PIXELS = 33554432;
        /** Native HEVC sequence writer canvas limit, distinct from aggregate work. */
        private const int64 MAX_HEIF_ANIMATION_FRAME_PIXELS = 16777216;
        /** Maximum encoded staging bytes for the entire animation. */
        internal const int MAX_ANIMATION_BYTES = 134217728;
        /** Maximum encoded bytes for a single staged PNG. */
        internal const int MAX_FRAME_BYTES = 33554432;
        /** Common GIF/WebP canvas edge limit. */
        internal const int MAX_ANIMATION_EDGE = 16383;
        /** Big-endian magic identifying the private staged animation transport. */
        internal const uint32 ANIMATION_MAGIC = 0x49415331;
        /** Private APNG staging signature carrying exact rational frame delays. */
        internal const uint32 APNG_ANIMATION_MAGIC = 0x49415332;
        /** Private timed record with separate 32-bit numerator and denominator. */
        internal const uint32 FRACTION_ANIMATION_MAGIC = 0x49415333;

        /** Version of the private installed encoder facts envelope. */
        internal const int AVAILABILITY_VERSION = 2;

        /** Stable identifier accepted by EncoderSettings.format. */
        internal string id;
        /** Preferred filename extension, without a leading dot. */
        internal string extension;
        /** MIME type of the encoded container. */
        internal string mime;
        /** Additional accepted format identifiers for the same encoder family. */
        internal string[] aliases;
        /** Requested SDR sample depths; empty means no supported SDR path. */
        internal int[] sdr_depths;
        /** Selectable HDR sample depths; gain maps use codec-defined precision. */
        internal int[] hdr_depths;
        /** Implementation family used to select codec-specific options. */
        internal ImageFormat kind;

        /** Creates a descriptor for an implemented still-image encoder. */
        private EncoderFormat (string id, string extension, string mime, ImageFormat kind,
                               string[] aliases, int[] sdr_depths, int[] hdr_depths) {
            this.id = id;
            this.extension = extension;
            this.mime = mime;
            this.kind = kind;
            this.aliases = aliases;
            this.sdr_depths = sdr_depths;
            this.hdr_depths = hdr_depths;
        }

        /** Index of canonical protocol identifiers and aliases; initialized once under its lock. */
        private static HashTable<string, EncoderFormat>? identifier_index;

        /** Constructs the descriptor for a typed format; this is the sole identity table. */
        private static EncoderFormat? find_format (ImageFormat kind) {
            switch (kind) {
                case ImageFormat.JPEG:
                    return new EncoderFormat ("jpeg", "jpg", "image/jpeg", ImageFormat.JPEG,
                        { "jpg" }, { 8, 12, 16 }, {});
                case ImageFormat.PNG:
                    return new EncoderFormat ("png", "png", "image/png", ImageFormat.PNG,
                        {}, { 8, 16 }, { 16 });
                case ImageFormat.TIFF:
                    return new EncoderFormat ("tiff", "tiff", "image/tiff", ImageFormat.TIFF,
                        { "tif" }, { 8, 16 }, { 32 });
                case ImageFormat.WEBP:
                    return new EncoderFormat ("webp", "webp", "image/webp", ImageFormat.WEBP,
                        {}, { 8 }, {});
                case ImageFormat.AVIF:
                    return new EncoderFormat ("avif", "avif", "image/avif", ImageFormat.AVIF,
                        {}, { 8, 10, 12 }, {});
                case ImageFormat.HEIF:
                    return new EncoderFormat ("heif", "heif", "image/heif", ImageFormat.HEIF,
                        { "heic" }, { 8, 10, 12 }, {});
                case ImageFormat.JPEG_XL:
                    return new EncoderFormat ("jxl", "jxl", "image/jxl", ImageFormat.JPEG_XL,
                        {}, { 8, 16 }, { 16, 32 });
                case ImageFormat.OPEN_EXR:
                    return new EncoderFormat ("exr", "exr", "image/x-exr", ImageFormat.OPEN_EXR,
                        {}, {}, { 16, 32 });
                case ImageFormat.ULTRA_HDR_JPEG:
                    return new EncoderFormat ("uhdr", "jpg", "image/jpeg", ImageFormat.ULTRA_HDR_JPEG,
                        {}, {}, {});
                case ImageFormat.GIF:
                    return new EncoderFormat ("gif", "gif", "image/gif", ImageFormat.GIF,
                        {}, { 8 }, {});
                case ImageFormat.JPEG_2000:
                    return new EncoderFormat ("jp2", "jp2", "image/jp2", ImageFormat.JPEG_2000,
                        {}, { 8, 10, 12, 16 }, {});
                case ImageFormat.BMP:
                    return new EncoderFormat ("bmp", "bmp", "image/bmp", ImageFormat.BMP,
                        {}, { 8 }, {});
                case ImageFormat.ICO:
                    return new EncoderFormat ("ico", "ico", "image/vnd.microsoft.icon", ImageFormat.ICO,
                        {}, { 8 }, {});
                case ImageFormat.QOI:
                    return new EncoderFormat ("qoi", "qoi", "image/qoi", ImageFormat.QOI,
                        {}, { 8 }, {});
                case ImageFormat.TGA:
                    return new EncoderFormat ("tga", "tga", "image/x-tga", ImageFormat.TGA,
                        {}, { 8 }, {});
                case ImageFormat.DDS:
                    return new EncoderFormat ("dds", "dds", "image/vnd-ms.dds", ImageFormat.DDS,
                        {}, { 8 }, { 16, 32 });
                case ImageFormat.PBM:
                    return new EncoderFormat ("pbm", "pbm", "image/x-portable-bitmap", ImageFormat.PBM,
                        {}, { 1 }, {});
                case ImageFormat.PGM:
                    return new EncoderFormat ("pgm", "pgm", "image/x-portable-graymap", ImageFormat.PGM,
                        {}, { 8, 16 }, {});
                case ImageFormat.PPM:
                    return new EncoderFormat ("ppm", "ppm", "image/x-portable-pixmap", ImageFormat.PPM,
                        { "pnm" }, { 8, 16 }, {});
                case ImageFormat.RADIANCE_HDR:
                    return new EncoderFormat ("hdr", "hdr", "image/vnd.radiance",
                        ImageFormat.RADIANCE_HDR, { "rgbe" }, {}, { 32 });
                case ImageFormat.PFM:
                    return new EncoderFormat ("pfm", "pfm", "image/x-portable-floatmap", ImageFormat.PFM,
                        {}, {}, { 32 });
                case ImageFormat.PAM:
                    return new EncoderFormat ("pam", "pam", "image/x-portable-arbitrarymap",
                        ImageFormat.PAM, {}, { 8, 16 }, {});
                case ImageFormat.PCX:
                    return new EncoderFormat ("pcx", "pcx", "image/x-pcx",
                        ImageFormat.PCX, {}, { 8 }, {});
                case ImageFormat.XBM:
                    return new EncoderFormat ("xbm", "xbm", "image/x-xbitmap",
                        ImageFormat.XBM, {}, { 1 }, {});
                case ImageFormat.XPM:
                    return new EncoderFormat ("xpm", "xpm", "image/x-xpixmap",
                        ImageFormat.XPM, {}, { 8 }, {});
                case ImageFormat.ICNS:
                    return new EncoderFormat ("icns", "icns", "image/x-icns",
                        ImageFormat.ICNS, {}, { 8 }, {});
                case ImageFormat.WBMP:
                    return new EncoderFormat ("wbmp", "wbmp", "image/vnd.wap.wbmp",
                        ImageFormat.WBMP, {}, { 1 }, {});
                case ImageFormat.FARBFELD:
                    return new EncoderFormat ("farbfeld", "ff", "image/x-farbfeld",
                        ImageFormat.FARBFELD, { "ff" }, { 16 }, {});
                case ImageFormat.PSD:
                    return new EncoderFormat ("psd", "psd", "image/vnd.adobe.photoshop",
                        ImageFormat.PSD, {}, { 8, 16 }, {});
                case ImageFormat.PSB:
                    return new EncoderFormat ("psb", "psb", "image/x-photoshop-large",
                        ImageFormat.PSB, {}, { 8, 16 }, {});
                case ImageFormat.KTX:
                    return new EncoderFormat ("ktx", "ktx", "image/ktx",
                        ImageFormat.KTX, {}, { 8 }, { 16, 32 });
                case ImageFormat.KTX2:
                    return new EncoderFormat ("ktx2", "ktx2", "image/ktx2",
                        ImageFormat.KTX2, {}, { 8 }, { 16, 32 });
                case ImageFormat.ASTC:
                    return new EncoderFormat ("astc", "astc", "image/astc",
                        ImageFormat.ASTC, {}, { 8 }, { 16 });
                case ImageFormat.JPEG_2000_CODESTREAM:
                    return new EncoderFormat ("j2k", "j2k", "image/x-jp2-codestream",
                        ImageFormat.JPEG_2000_CODESTREAM, {}, { 8, 10, 12, 16 }, {});
                default:
                    return null;
            }
        }

        /** Returns fresh descriptors in stable enum and worker protocol catalog order. */
        internal static EncoderFormat[] all () {
            var formats = new EncoderFormat[(int) ImageFormat.JPEG_2000_CODESTREAM + 1];
            for (var index = 0; index < formats.length; index++) {
                var format = find_format ((ImageFormat) index);
                assert (format != null);
                formats[index] = format;
            }
            return formats;
        }

        /** Resolves a stable protocol identifier or alias through the derived identity index. */
        internal static EncoderFormat lookup (string id) throws Error {
            lock (identifier_index) {
                if (identifier_index == null) {
                    var index = new HashTable<string, EncoderFormat> (str_hash, str_equal);
                    foreach (var format in all ()) {
                        index.insert (format.id, format);
                        foreach (var alias in format.aliases) {
                            index.insert (alias, format);
                        }
                    }
                    identifier_index = index;
                }
                var descriptor = identifier_index.lookup (id);
                if (descriptor == null) {
                    throw new ImageError.EXPORT (_("Invalid export options."));
                }
                return lookup_format (descriptor.kind);
            }
        }

        /** Resolves a typed format without allocating unrelated format descriptors. */
        internal static EncoderFormat lookup_format (ImageFormat kind) throws Error {
            var format = find_format (kind);
            if (format == null) {
                throw new ImageError.EXPORT ("Unknown image format");
            }
            return format;
        }

#if CORE_WORKER_CLIENT
        /** Resolves a destination basename without opening it; APNG is a PNG sequence. */
        internal static EncoderFormat for_destination (File destination) throws Error {
            var basename = destination.get_basename ();
            if (basename == null) {
                throw new ImageError.EXPORT (_("Choose an output filename with a supported image extension."));
            }
            var dot = basename.last_index_of_char ('.');
            if (dot <= 0 || dot == basename.length - 1) {
                throw new ImageError.EXPORT (_("Choose an output filename with a supported image extension."));
            }
            var extension = basename.substring (dot + 1).down ();
            if (extension == "apng") {
                extension = "png";
            }
            try {
                return lookup (extension);
            } catch (ImageError.EXPORT error) {
                throw new ImageError.EXPORT (_("Unsupported image output extension: %s").printf (extension));
            }
        }
#endif

        /** Identifies encoders with a timed-image output path. */
        internal bool supports_animation () {
            return kind in new ImageFormat[] { ImageFormat.GIF, ImageFormat.WEBP,
                ImageFormat.PNG, ImageFormat.AVIF, ImageFormat.JPEG_XL, ImageFormat.HEIF };
        }

        /** Identifies independent image containers, distinct from animation modes. */
        internal bool supports_multipage () {
            return kind in new ImageFormat[] { ImageFormat.TIFF, ImageFormat.HEIF, ImageFormat.AVIF };
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies collections that use the new untimed worker operation. */
        internal bool uses_collection_writer () {
            return supports_multipage () && kind != ImageFormat.TIFF;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Validates untimed collection policies before staging any selected images. */
        internal void validate_collection (EncoderSettings options, bool source_hdr) throws Error {
            if (kind == ImageFormat.TIFF) {
                validate_animation (options, source_hdr);
                return;
            }
            options.validate ();
            var hdr = options.output_hdr ();
            var profile_allowed = options.color_profile () == EncoderColorProfile.SOURCE ||
                (hdr ? options.color_profile () == EncoderColorProfile.REC2020 :
                    options.color_profile () in sequence_sdr_profiles (true));
            if (!uses_collection_writer () || options.lossless ||
                (options.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                    options.metadata_mode () != ExportMetadataMode.PRESERVE) ||
                ((options.measure_hdr_light || options.retain_hdr_mastering ||
                    options.requires_extended_hdr_protocol ()) && !(hdr && is_direct_hdr (options))) ||
                (hdr && !is_direct_hdr (options)) || !profile_allowed) {
                throw new ImageError.EXPORT ("Incompatible independent collection options");
            }
            resolve (options, source_hdr);
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies native containers with a verified wide-gamut SDR staging contract. */
        internal bool supports_wide_sdr_sequence () {
            return kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.AVIF,
                ImageFormat.HEIF, ImageFormat.JPEG_XL, ImageFormat.TIFF, ImageFormat.WEBP };
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies common wide-gamut staging for timed or independent images. */
        private bool supports_wide_sdr_staging (bool pages) {
            return pages ? kind in new ImageFormat[] { ImageFormat.TIFF,
                ImageFormat.HEIF, ImageFormat.AVIF } : supports_wide_sdr_sequence ();
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Shares the advertised and accepted SDR profile choices for sequences. */
        private EncoderColorProfile[] sequence_sdr_profiles (bool pages) {
            if (pages && kind == ImageFormat.TIFF) {
                return profiles (false);
            }
            return supports_wide_sdr_staging (pages) ?
                new EncoderColorProfile[] { EncoderColorProfile.SRGB, EncoderColorProfile.REC2020_SDR } :
                new EncoderColorProfile[] { EncoderColorProfile.SRGB };
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies the new native sequence writer rather than the legacy strip saver. */
        internal bool uses_sequence_writer () {
            return kind == ImageFormat.PNG || kind == ImageFormat.AVIF ||
                kind == ImageFormat.TIFF || kind == ImageFormat.JPEG_XL || kind == ImageFormat.HEIF;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** True only for writers that release each raster before accepting the next. */
        internal bool supports_incremental_output () {
            return kind == ImageFormat.PNG || kind == ImageFormat.TIFF;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Returns the safe range limit for this writer. */
        internal int sequence_image_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_IMAGES : MAX_SEQUENCE_IMAGES;
        }
#endif

#if CORE_WORKER_CLIENT
        /** Returns the native per-frame pixel limit for timed output. */
        internal int64 animation_frame_pixel_limit () {
            return kind == ImageFormat.HEIF ? MAX_HEIF_ANIMATION_FRAME_PIXELS :
                MAX_ANIMATION_PIXELS;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Returns the cumulative source and output work limit. */
        internal int64 sequence_pixel_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_PIXELS : MAX_ANIMATION_PIXELS;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Returns the maximum private sequence staging size. */
        internal int64 sequence_byte_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_BYTES : MAX_ANIMATION_BYTES;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Validates a resolved sequence mode against the source range and format contract. */
        internal void validate_animation (EncoderSettings options, bool source_hdr = false)
                                          throws Error {
            options.validate ();
            var hdr = options.output_hdr ();
            var pages = kind == ImageFormat.TIFF;
            var direct = hdr && is_direct_hdr (options);
            bool profile_allowed;
            if (hdr) {
                profile_allowed = options.color_profile () == EncoderColorProfile.SOURCE ||
                    options.color_profile () == (pages && !direct ? EncoderColorProfile.LINEAR_SRGB : EncoderColorProfile.REC2020);
            } else {
                profile_allowed = options.color_profile () == EncoderColorProfile.SOURCE ||
                    options.color_profile () in sequence_sdr_profiles (pages);
            }
            if ((options.measure_hdr_light && !pages && (kind != ImageFormat.HEIF &&
                kind != ImageFormat.AVIF && kind != ImageFormat.PNG)) ||
                (!supports_animation () && !pages) ||
                (uses_precision_layout (options) &&
                    (!pages || (!hdr && !(options.color_profile () in new EncoderColorProfile[] { EncoderColorProfile.SOURCE, EncoderColorProfile.SRGB })))) ||
                (hdr && !pages && !supports_direct_hdr ()) ||
                (kind == ImageFormat.HEIF && options.lossless) ||
                (hdr && !pages && !is_direct_hdr (options)) ||
                !profile_allowed ||
                (options.metadata_mode () != ExportMetadataMode.REMOVE_ALL && !(pages && options.retain_page_metadata) &&
                    !(!pages && preserves_sequence_hdr (options, hdr)) &&
                    !(!pages && supports_animation_metadata () && options.metadata_mode () == ExportMetadataMode.PRESERVE)) ||
                (options.retain_hdr_mastering && !((kind == ImageFormat.PNG ||
                    kind == ImageFormat.HEIF || kind == ImageFormat.AVIF || pages) && direct)) ||
                (kind == ImageFormat.GIF && options.get_alpha_policy () == ExportAlphaMode.PRESERVE) ||
                (options.measure_hdr_light && !(direct && (kind == ImageFormat.PNG ||
                    kind == ImageFormat.HEIF ||
                    kind == ImageFormat.AVIF || pages)))) {
                throw new ImageError.EXPORT (
                    "Incompatible sequence range, profile or timing policy");
            }
            // Validate the resolved range and sample precision.
            resolve (options, source_hdr);
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Enables automatic static HDR retention only for ordinary direct sequence conversion. */
        internal bool preserves_sequence_hdr (EncoderSettings options, bool hdr) {
            return hdr && is_direct_hdr (options) &&
                kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF } &&
                options.metadata_mode () == ExportMetadataMode.PRESERVE &&
                !options.measure_hdr_light && !options.retain_hdr_mastering;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies animation carriers with verified container-wide descriptive insertion. */
        internal bool supports_animation_metadata () {
            return kind == ImageFormat.PNG || kind == ImageFormat.JPEG_XL || kind == ImageFormat.WEBP;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Normalizes one staged image while leaving timing in the container transaction. */
        internal EncoderSettings sequence_still_settings (EncoderSettings settings,
                                                         EncoderSettings resolved, bool pages) {
            var native_pages = pages && kind == ImageFormat.TIFF;
            var linear_pages = native_pages && !is_direct_hdr (settings);
            var still = settings.snapshot ();
            still.format = native_pages ? id : "png";
            still.bit_depth = native_pages ? resolved.bit_depth : resolved.bit_depth > 8 ? 16 : 8;
            still.set_range_mode (resolved.hdr ? ExportRangeMode.HDR : ExportRangeMode.SDR);
            still.set_color_profile (resolved.hdr ? (linear_pages ? EncoderColorProfile.LINEAR_SRGB :
                EncoderColorProfile.REC2020) : EncoderColorProfile.SRGB);
            if (!resolved.hdr && (settings.color_profile () == EncoderColorProfile.REC2020_SDR ||
                (pages && kind == ImageFormat.TIFF &&
                    (settings.color_profile () != EncoderColorProfile.SOURCE ||
                    still.retain_page_metadata || !uses_precision_layout (settings))))) {
                still.set_color_profile (settings.color_profile ());
            }
            still.compression = native_pages ? settings.compression : "deflate";
            still.lossless = false;
            // Animation metadata is global; only independent HEIF/AVIF items and native
            // TIFF pages carry descriptive tags in their own staged raster.
            if (!still.retain_page_metadata && !(!pages && preserves_sequence_hdr (settings, resolved.hdr)) &&
                !(pages && (kind == ImageFormat.HEIF ||
                kind == ImageFormat.AVIF) && settings.metadata_mode () == ExportMetadataMode.PRESERVE)) {
                still.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            // Timing is carried only by the sequence transport, never by an individual still request.
            // Static HDR metadata describes the final animation, not a staged frame.
            if ((kind == ImageFormat.PNG || (kind == ImageFormat.AVIF &&
                !settings.retain_hdr_mastering)) && !pages) {
                still.measure_hdr_light = false;
            }
            if (settings.measure_hdr_light && !(pages && kind == ImageFormat.TIFF)) {
                // TIFF stages already contain final samples and their independent ICC metadata.
                // Other final codecs measure their own quantized input, not staged PNGs.
                still.measure_hdr_light = false;
            }
            if (resolved.hdr) {
                still.set_representation_mode (linear_pages ? HdrRepresentation.LINEAR :
                    representation (settings));
            } else {
                still.set_representation_mode (HdrRepresentation.NONE);
            }
            return still;
        }
#endif

        /** Rejects durations that cannot be represented exactly in the selected container. */
        internal void validate_delay (int64 duration_ms) throws Error {
            if (duration_ms <= 0 || duration_ms > 16777215 ||
                (kind == ImageFormat.GIF && (duration_ms % 10 != 0 || duration_ms > 655350))) {
                throw new ImageError.EXPORT (
                    "Frame duration cannot be represented by this encoder");
            }
            if (kind == ImageFormat.PNG) {
                var divisor = duration_ms;
                int64 remainder = 1000;
                while (remainder != 0) {
                    var next = divisor % remainder;
                    divisor = remainder;
                    remainder = next;
                }
                if (duration_ms / divisor > 65535) {
                    throw new ImageError.EXPORT ("APNG delay exceeds its rational timebase");
                }
            }
        }

        /** Preserves exact source timing, rejecting unrepresentable destination delays. */
        internal int64 sequence_delay (int64 duration_us) throws Error {
            if (duration_us <= 0 || duration_us > 16777215000L || duration_us % 1000 != 0) {
                throw new ImageError.EXPORT ("Source frame duration cannot be preserved exactly");
            }
            var duration_ms = duration_us / 1000;
            validate_delay (duration_ms);
            return duration_ms;
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Whether the ordinary sequence codec can negotiate a shared rational clock. */
        internal bool uses_fraction_timing () {
            return kind == ImageFormat.JPEG_XL || kind == ImageFormat.HEIF ||
                kind == ImageFormat.AVIF;
        }

        /** Chooses the private timed stream signature for the destination. */
        internal uint32 sequence_magic () {
            if (uses_fraction_timing ()) {
                return FRACTION_ANIMATION_MAGIC;
            }
            return kind == ImageFormat.PNG ? APNG_ANIMATION_MAGIC : ANIMATION_MAGIC;
        }
#endif

        /** Returns a reduced positive delay without rounding known source fractions. */
        internal void sequence_fraction (int64 duration_us, int numerator, int denominator,
                                         out uint32 reduced_numerator,
                                         out uint32 reduced_denominator) throws Error {
            if (numerator < 0 || denominator < 0 || (denominator == 0 && numerator != 0)) {
                throw new ImageError.EXPORT ("Invalid source rational frame delay");
            }
            int64 top = denominator != 0 ? numerator : duration_us;
            int64 bottom = denominator != 0 ? denominator : 1000000;
            if (top <= 0 || top > 16777215000L || top * 1000 > bottom * 16777215L) {
                throw new ImageError.EXPORT ("Frame duration exceeds the sequence timebase");
            }
            int64 divisor = top;
            int64 remainder = bottom;
            while (remainder != 0) {
                var next = divisor % remainder;
                divisor = remainder;
                remainder = next;
            }
            if (top / divisor > int.MAX || bottom / divisor > int.MAX) {
                throw new ImageError.EXPORT ("Frame delay exceeds the rational transport domain");
            }
            reduced_numerator = (uint32) (top / divisor);
            reduced_denominator = (uint32) (bottom / divisor);
        }

        /** Encodes an exact frame delay for the destination staging contract. */
        internal uint32 sequence_delay_record (int64 duration_us, int numerator = 0,
                                               int denominator = 0) throws Error {
            if (numerator < 0 || denominator < 0 || (denominator == 0 && numerator != 0)) {
                throw new ImageError.EXPORT ("Invalid source rational frame delay");
            }
            if (kind != ImageFormat.PNG) {
                if (denominator != 0) {
                    int64 scaled = (int64) numerator * 1000;
                    if (scaled % denominator != 0) {
                        throw new ImageError.EXPORT ("Destination cannot represent the source frame delay");
                    }
                    var duration_ms = scaled / denominator;
                    validate_delay (duration_ms);
                    return (uint32) duration_ms;
                }
                return (uint32) sequence_delay (duration_us);
            }
            if (denominator != 0) {
                if (numerator == 0) {
                    throw new ImageError.EXPORT ("Zero-duration frames are not supported");
                }
                if (numerator > 65535 || denominator > 65535) {
                    uint32 top, bottom;
                    sequence_fraction (duration_us, numerator, denominator, out top, out bottom);
                    if (top > 65535 || bottom > 65535) {
                        throw new ImageError.EXPORT ("APNG cannot represent the source delay exactly");
                    }
                    return (top << 16) | bottom;
                }
                return ((uint32) numerator << 16) | (uint32) denominator;
            }
            if (duration_us <= 0 || duration_us > 65535000000L) {
                throw new ImageError.EXPORT ("APNG delay exceeds its rational timebase");
            }
            int64 divisor = duration_us;
            int64 remainder = 1000000;
            while (remainder != 0) {
                var next = divisor % remainder;
                divisor = remainder;
                remainder = next;
            }
            var reduced_numerator = duration_us / divisor;
            var reduced_denominator = 1000000 / divisor;
            if (reduced_numerator > 65535 || reduced_denominator > 65535) {
                throw new ImageError.EXPORT ("APNG cannot represent the source delay exactly");
            }
            return ((uint32) reduced_numerator << 16) | (uint32) reduced_denominator;
        }

        /** Whether the legacy HDR path uses the gain-map encoder. */
        internal bool uses_gain_map () {
            return kind == ImageFormat.ULTRA_HDR_JPEG;
        }

        /** Identifies containers with direct transfer-coded HDR support. */
        internal bool supports_direct_hdr () {
            return kind == ImageFormat.PNG || kind == ImageFormat.AVIF ||
                kind == ImageFormat.HEIF || kind == ImageFormat.JPEG_XL || kind == ImageFormat.TIFF;
        }

        /** Returns the explicitly negotiated HDR representation. */
        internal HdrRepresentation representation (EncoderSettings options) {
            return options.representation_mode ();
        }

        /** Identifies integer PQ/HLG instead of linear or gain-map data. */
        internal bool is_direct_hdr (EncoderSettings options) {
            var mode = representation (options);
            return mode == HdrRepresentation.PQ || mode == HdrRepresentation.HLG;
        }

#if WORKER_PROCESS
        /** Returns the transfer-specific permitted absolute channel peak. */
        internal double direct_peak (EncoderSettings options) {
            return representation (options) == HdrRepresentation.HLG ? 1000 : 10000;
        }
#endif

        /** Returns precision choices for the direct HDR representation. */
        internal int[] direct_depths () {
            return kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.JPEG_XL, ImageFormat.TIFF }
                ? new int[] { 16 } : new int[] { 10, 12 };
        }

        /** Whether an HDR export path is implemented, independent of installation. */
        internal bool supports_hdr () {
            return hdr_depths.length > 0 || uses_gain_map () || supports_direct_hdr ();
        }

        /** Identifies source-dependent JPEG coefficient transforms, not pixel re-encoding. */
        internal bool is_coefficient_export (EncoderSettings options) {
            return kind == ImageFormat.JPEG && options.lossless &&
                options.compression != "predictive";
        }

        /** Identifies explicit JPEG 2000 precision layouts. */
        internal bool uses_precision_layout (EncoderSettings options) {
            return (kind == ImageFormat.JPEG_2000 || kind == ImageFormat.JPEG_2000_CODESTREAM) &&
                (options.bit_depth == 10 || options.bit_depth == 12 ||
                 options.compression in new string[] { "grayscale", "grayscale-alpha", "rgba" });
        }

        /** Returns the component arrangement for a selected precision profile. */
        internal static string precision_layout (EncoderSettings options) {
            return options.compression in new string[] { "grayscale", "grayscale-alpha", "rgba" } ? options.compression : "rgb";
        }

        /** Identifies texture containers with ordinary floating-point output. */
        internal bool supports_float_textures () {
            return kind in new ImageFormat[] { ImageFormat.DDS, ImageFormat.KTX, ImageFormat.KTX2 };
        }

        /** Distinguishes explicit sample encoding from the existing JPEG coefficient path. */
        internal bool uses_extended_jpeg (EncoderSettings options) {
            return kind == ImageFormat.JPEG && (options.compression == "predictive" ||
                (!options.lossless && options.bit_depth == 12));
        }

        /** Returns accepted codec compression tokens, including remaining private compatibility selectors. */
        internal string[] compression_options () {
            if (kind == ImageFormat.JPEG) {
                return { "none", "deflate", "lzw", "predictive" };
            }
            if (kind == ImageFormat.OPEN_EXR) {
                return { "none", "deflate", "lzw", "scanline-none", "scanline-zip", "scanline-rle",
                    "scanline-piz" };
            }
            if (kind == ImageFormat.TGA) {
                return { "none", "deflate", "lzw", "rle" };
            }
            if (kind == ImageFormat.PSD || kind == ImageFormat.PSB) {
                return { "none", "deflate", "lzw", "rle", "zip" };
            }
            if (kind == ImageFormat.PFM) {
                return { "none", "deflate", "lzw" };
            }
            if (kind == ImageFormat.PNG) {
                return { "none", "deflate" };
            }
            if (kind == ImageFormat.TIFF) {
                return { "none", "deflate", "lzw", "packbits", "zstd" };
            }
            if (supports_float_textures ()) {
                return kind == ImageFormat.KTX2 ? new string[] { "none", "zlib", "zstd" } :
                    new string[] { "none" };
            }
            if (kind == ImageFormat.JPEG_2000) {
                return { "none", "deflate", "lzw", "grayscale", "grayscale-alpha", "rgba" };
            }
            if (kind == ImageFormat.JPEG_2000_CODESTREAM) {
                return { "none", "deflate", "lzw", "grayscale" };
            }
            if (kind == ImageFormat.PGM || kind == ImageFormat.PPM) {
                return { "none", "deflate", "lzw" };
            }
            if (kind == ImageFormat.PAM) {
                return { "none", "grayscale", "grayscale-alpha" };
            }
            if (kind == ImageFormat.BMP) {
                return { "none", "rgb565", "indexed1", "indexed4", "indexed8", "rle4", "rle8",
                    "rgb555", "bgra" };
            }
            if (kind == ImageFormat.ICO) {
                return { "none" };
            }
            if (kind == ImageFormat.ICNS) {
                return { "none" };
            }
            return {};
        }

        /** Validates the precision encoder requirements before checking the output range. */
        internal void validate_sample_layout (EncoderSettings options,
                                                        bool hdr) throws Error {
            var profile = options.color_profile ();
            var metadata = options.metadata_mode ();
            if (uses_extended_jpeg (options) && (hdr || metadata != ExportMetadataMode.REMOVE_ALL ||
                (profile != EncoderColorProfile.SOURCE && profile != EncoderColorProfile.SRGB) ||
                (options.compression == "predictive" && !options.lossless) ||
                (options.lossless && options.bit_depth == 0))) {
                throw new ImageError.EXPORT ("Extended JPEG requires explicit SDR sample and privacy policy");
            }
            if (kind == ImageFormat.JPEG && !options.lossless && options.bit_depth == 16) {
                throw new ImageError.EXPORT ("16-bit JPEG requires predictive lossless coding");
            }
            var explicit_precision = uses_precision_layout (options);
            var required_profile = EncoderColorProfile.SRGB;
            if (explicit_precision && (hdr ||
                metadata != ExportMetadataMode.REMOVE_ALL ||
                (profile != EncoderColorProfile.SOURCE && profile != required_profile) ||
                (!options.lossless &&
                    precision_layout (options) in new string[] { "rgba", "grayscale-alpha" }) ||
                (kind == ImageFormat.JPEG_2000_CODESTREAM && options.compression in
                    new string[] { "rgba", "grayscale-alpha" }))) {
                throw new ImageError.EXPORT ("Explicit layouts require a compatible SDR or linear HDR profile, " +
                    "metadata removal; JPEG 2000 alpha layouts require reversible coding");
            }
        }

        /** Validates codec compression after common range and precision checks. */
        internal void validate_compression (EncoderSettings options,
                                                  bool hdr) throws Error {
            if (kind == ImageFormat.ASTC) {
                if (!(options.compression in new string[] { "none", "deflate" }) ||
                    options.lossless || !(options.bit_depth in (hdr ? new int[] { 0, 16 } : new int[] { 0, 8 }))) {
                    throw new ImageError.EXPORT ("ASTC uses automatic lossy 4x4 encoding");
                }
                return;
            }
            if (supports_float_textures ()) {
                if (!(options.compression in (hdr ? new string[] { "none", "deflate", "lzw" } :
                    kind == ImageFormat.KTX2 ? new string[] { "none", "deflate", "lzw", "zlib", "zstd" } :
                    new string[] { "none", "deflate", "lzw" })) ||
                    (hdr && options.lossless && options.bit_depth == 16)) {
                    throw new ImageError.EXPORT ("Unsupported ordinary texture encoding");
                }
                return;
            }
            if (kind == ImageFormat.PNG && options.png_compression_level () >= 0) {
                return;
            }
            var compression = compression_options ();
            var legacy_compression = (kind == ImageFormat.DDS || kind == ImageFormat.KTX ||
                kind == ImageFormat.KTX2 ||
                kind == ImageFormat.ICO || kind == ImageFormat.ICNS || kind == ImageFormat.BMP ||
                kind == ImageFormat.PAM) &&
                options.compression in new string[] { "deflate", "lzw" };
            if (!legacy_compression && (compression.length > 0 ?
                !(options.compression in compression) :
                !(options.compression in new string[] { "none", "deflate", "lzw" }))) {
                throw new ImageError.EXPORT (_("Unsupported compression option."));
            }
            if (kind == ImageFormat.BMP && options.lossless &&
                options.compression in new string[] { "rgb565", "rgb555" }) {
                throw new ImageError.EXPORT (_("16-bit BMP bitfields quantize color samples."));
            }

        }

        /** Selects the bounded explicit Magick raster adapter. */
        internal bool uses_raster_adapter () {
            return kind in new ImageFormat[] { ImageFormat.BMP, ImageFormat.ICO,
                ImageFormat.QOI, ImageFormat.TGA, ImageFormat.DDS, ImageFormat.PAM,
                ImageFormat.PCX, ImageFormat.XBM, ImageFormat.XPM, ImageFormat.ICNS,
                ImageFormat.WBMP, ImageFormat.FARBFELD, ImageFormat.PSD, ImageFormat.PSB,
                ImageFormat.KTX, ImageFormat.KTX2, ImageFormat.ASTC };
        }

        /** Selects portable bitmap or float-map output without source metadata. */
        internal bool uses_portable_writer () {
            return kind in new ImageFormat[] { ImageFormat.PBM, ImageFormat.PGM,
                ImageFormat.PPM, ImageFormat.PFM, ImageFormat.RADIANCE_HDR };
        }

        /** Identifies formats whose interoperable output contract omits source metadata. */
        internal bool uses_fixed_profile () {
            return uses_raster_adapter () || uses_portable_writer () || kind == ImageFormat.JPEG_2000_CODESTREAM;
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Describes whether this mode can carry continuous alpha samples. */
        internal bool supports_alpha (bool hdr, EncoderSettings? options = null) {
            if (hdr && uses_gain_map () && (options == null || !is_direct_hdr (options))) {
                return false;
            }
            if (options != null && uses_precision_layout (options)) {
                var layout = EncoderFormat.precision_layout (options);
                return layout == "rgba" || layout == "grayscale-alpha";
            }
            if (options != null && kind == ImageFormat.BMP && options.compression == "bgra") {
                return true;
            }
            if (options != null && kind == ImageFormat.PAM && options.compression == "grayscale") {
                return false;
            }
            return kind != ImageFormat.JPEG && kind != ImageFormat.GIF &&
                kind != ImageFormat.ULTRA_HDR_JPEG && kind != ImageFormat.JPEG_2000 && kind != ImageFormat.JPEG_2000_CODESTREAM &&
                !(kind in new ImageFormat[] { ImageFormat.BMP, ImageFormat.PCX,
                    ImageFormat.XBM, ImageFormat.XPM, ImageFormat.WBMP }) &&
                !uses_portable_writer ();
        }
#endif

        /** Identifies writers that quantize color or compress samples irreversibly. */
        private bool is_quantized_output () {
            return kind in new ImageFormat[] { ImageFormat.GIF, ImageFormat.PBM,
                ImageFormat.XBM, ImageFormat.XPM, ImageFormat.WBMP, ImageFormat.ASTC };
        }

        /** Lists the accepted profile requests for the chosen encoded representation. */
        private EncoderColorProfile[] profiles (bool hdr) {
            if (hdr) {
                return (uses_gain_map () || kind == ImageFormat.PNG) ?
                    new EncoderColorProfile[] { EncoderColorProfile.SOURCE, EncoderColorProfile.REC2020 } :
                    new EncoderColorProfile[] { EncoderColorProfile.SOURCE, EncoderColorProfile.LINEAR_SRGB };
            }
            if (kind == ImageFormat.GIF || uses_fixed_profile ()) {
                return { EncoderColorProfile.SOURCE, EncoderColorProfile.SRGB };
            }
            return { EncoderColorProfile.SOURCE, EncoderColorProfile.SRGB,
                EncoderColorProfile.DISPLAY_P3, EncoderColorProfile.ADOBE_RGB,
                EncoderColorProfile.PROPHOTO, EncoderColorProfile.REC2020_SDR };
        }

        /** Rejects incompatible range, precision, profile and compression requests. */
        internal void validate (EncoderSettings options) throws Error {
            if (is_coefficient_export (options)) {
                if (options.range_mode () != ExportRangeMode.SDR ||
                    options.get_alpha_policy () != ExportAlphaMode.PRESERVE) {
                    throw new ImageError.EXPORT (
                        _("JPEG coefficient export requires SDR and preserved alpha."));
                }
            }
            validate_mode (options, options.output_hdr ());
        }

        /** Identifies direct HDR formats with standard static metadata containers. */
        private bool supports_static_hdr_metadata () {
            return kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF,
                ImageFormat.AVIF, ImageFormat.TIFF };
        }

        /** Identifies still modes with a bounded descriptive metadata adapter. */
        internal bool supports_descriptive_metadata (EncoderSettings options, bool hdr) {
            if (uses_precision_layout (options) || uses_extended_jpeg (options) ||
                is_coefficient_export (options)) {
                return false;
            }
            if (!hdr) {
                return kind in new ImageFormat[] { ImageFormat.JPEG, ImageFormat.PNG,
                    ImageFormat.TIFF, ImageFormat.WEBP, ImageFormat.JPEG_XL, ImageFormat.HEIF,
                    ImageFormat.AVIF };
            }
            return kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.TIFF,
                ImageFormat.JPEG_XL, ImageFormat.ULTRA_HDR_JPEG } ||
                (is_direct_hdr (options) && kind in new ImageFormat[] {
                    ImageFormat.HEIF, ImageFormat.AVIF });
        }

        /** Validates a specific output mode before encoding or checking installation. */
        private void validate_mode (EncoderSettings options, bool hdr) throws Error {
            var depths = hdr ? hdr_depths : sdr_depths;
            validate_sample_layout (options, hdr);
            if ((hdr && !supports_hdr ()) || (!hdr && depths.length == 0)) {
                throw new ImageError.EXPORT (_("The selected format cannot encode this range."));
            }
            if ((hdr && options.representation_mode () == HdrRepresentation.NONE) ||
                (!hdr && (options.representation_mode () != HdrRepresentation.NONE ||
                options.measure_hdr_light))) {
                throw new ImageError.EXPORT (_("Output range and HDR representation must agree."));
            }
            if (options.retain_hdr_mastering && (!hdr || !is_direct_hdr (options) ||
                !supports_static_hdr_metadata () || options.metadata_mode () == ExportMetadataMode.NATIVE_PRESERVE)) {
                throw new ImageError.EXPORT ("Mastering retention requires direct HDR PNG, TIFF, HEIF or AVIF");
            }
            if (!options.retain_page_metadata &&
                options.metadata_mode () == ExportMetadataMode.PRESERVE &&
                !supports_descriptive_metadata (options, hdr)) {
                throw new ImageError.EXPORT ("Source metadata policy is unavailable for this mode");
            }
            if (options.retain_page_metadata && hdr && is_direct_hdr (options)) {
                throw new ImageError.EXPORT ("Page metadata retention requires linear HDR TIFF");
            }
            if (hdr && is_direct_hdr (options)) {
                if (!supports_direct_hdr () ||
                    !(options.color_profile () in new EncoderColorProfile[] { EncoderColorProfile.SOURCE, EncoderColorProfile.REC2020 }) ||
                    (options.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                        (options.metadata_mode () != ExportMetadataMode.PRESERVE ||
                            !supports_descriptive_metadata (options, hdr))) ||
                    (options.bit_depth != 0 && !(options.bit_depth in direct_depths ())) ||
                    (!(kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.JPEG_XL,
                        ImageFormat.TIFF }) && options.lossless) ||
                    (options.measure_hdr_light && !supports_static_hdr_metadata ()) ||
                    (!(options.compression in new string[] { "none", "deflate", "lzw" }) &&
                        !(kind == ImageFormat.PNG && options.png_compression_level () >= 0) &&
                        !(kind == ImageFormat.TIFF && options.compression in
                            new string[] { "packbits", "zstd" })) ||
                    (kind == ImageFormat.PNG && options.png_compression_level () < 0) ||
                    (!(kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.TIFF }) &&
                        options.compression != "deflate")) {
                    throw new ImageError.EXPORT (_("Invalid direct HDR export settings."));
                }
                return;
            }
            if (hdr && ((representation (options) == HdrRepresentation.GAIN_MAP) != uses_gain_map () ||
                (representation (options) == HdrRepresentation.LINEAR &&
                    kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF }) ||
                options.measure_hdr_light)) {
                throw new ImageError.EXPORT (
                    _("Unsupported HDR representation or luminance policy."));
            }
            // Gain maps and coefficient transforms have codec-defined precision.
            if (!is_coefficient_export (options) && !(hdr && uses_gain_map ()) &&
                options.bit_depth != 0 && !(options.bit_depth in depths)) {
                throw new ImageError.EXPORT (
                    _("The selected precision is unavailable for this encoder."));
            }
            if (hdr && uses_gain_map () &&
                (options.bit_depth != 0 || options.lossless)) {
                throw new ImageError.EXPORT (
                    _("Gain-map precision is codec-defined; use zero and disable lossless."));
            }
            if (!(options.color_profile () in profiles (hdr))) {
                throw new ImageError.EXPORT (_("The selected output profile is unavailable."));
            }
            if (uses_fixed_profile () && options.metadata_mode () != ExportMetadataMode.REMOVE_ALL) {
                throw new ImageError.EXPORT (_("This format requires explicit metadata removal."));
            }
            if (kind == ImageFormat.RADIANCE_HDR && options.lossless) {
                throw new ImageError.EXPORT (_("RGBE uses shared-exponent quantization."));
            }
            if (is_quantized_output () && options.lossless) {
                throw new ImageError.EXPORT (_("Quantized output cannot guarantee lossless pixels."));
            }
            validate_compression (options, hdr);
        }

#if CORE_WORKER_CLIENT
        /** Checks policy shape without assuming the source has a particular dynamic range. */
        internal void validate_conversion (EncoderSettings options) throws Error {
            // Unlike a legacy request, a conversion can select an alternate encoder (JPEG
            // to Ultra HDR). Validate concrete range/representation combinations at planning.
            if (options.range_mode () == ExportRangeMode.REQUEST_SDR &&
                (options.representation_mode () != HdrRepresentation.NONE || options.retain_hdr_mastering ||
                    options.measure_hdr_light)) {
                throw new ImageError.EXPORT ("Explicit SDR conversion cannot request HDR output settings");
            }
        }

        /** Chooses an existing encoding contract, without modifying the caller's request. */
        internal EncoderSettings plan_conversion (EncoderSettings options, bool source_hdr,
            bool sequence = false, bool pages = false, EncoderColorProfile source_profile = EncoderColorProfile.SOURCE,
            bool unprofiled_pixels = false, bool source_alpha = false, bool independent_page = false,
            int source_depth = 0, bool signaled_hdr = false) throws Error {
            var settings = options.snapshot ();
            settings.select_format (this);
            if (is_coefficient_export (settings)) {
                if (source_hdr || sequence || unprofiled_pixels || source_alpha ||
                    settings.range_mode () == ExportRangeMode.REQUEST_HDR) {
                    throw new ImageError.EXPORT ("Lossless JPEG requires a single original SDR JPEG");
                }
                settings.set_range_mode (ExportRangeMode.SDR);
                settings.set_metadata_mode (ExportMetadataMode.NATIVE_PRESERVE);
                settings.set_alpha_policy (ExportAlphaMode.PRESERVE);
                settings.bit_depth = 8;
                settings.validate ();
                return settings;
            }
            var explicit_sdr = options.range_mode () == ExportRangeMode.REQUEST_SDR;
            var explicit_hdr = options.range_mode () == ExportRangeMode.REQUEST_HDR;
            // Linear-only containers can store SDR luminance without inventing highlights.
            var linear_only = kind in new ImageFormat[] { ImageFormat.OPEN_EXR, ImageFormat.PFM,
                ImageFormat.RADIANCE_HDR };
            var hdr = !explicit_sdr && (explicit_hdr || source_hdr || linear_only);
            if (kind == ImageFormat.JPEG && hdr) {
                settings.select_format (lookup_format (ImageFormat.ULTRA_HDR_JPEG));
            }
            var target = settings.descriptor ();
            if ((hdr && !target.supports_hdr ()) || (!hdr && target.sdr_depths.length == 0)) {
                throw new ImageError.EXPORT ("Destination cannot preserve the requested dynamic range; choose a compatible format or explicit SDR conversion");
            }
            settings.set_range_mode (hdr ? ExportRangeMode.HDR : ExportRangeMode.SDR);
            // Prefer float storage where supported, PQ for integer HDR, and a gain map
            // for JPEG. Direct HEIF/AVIF supports continuous alpha unlike their gain maps.
            if (hdr && settings.representation_mode () == HdrRepresentation.NONE) {
                if (target.kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF,
                    ImageFormat.AVIF } || (target.kind == ImageFormat.TIFF &&
                    (settings.bit_depth == 16 || (explicit_hdr && settings.bit_depth == 0))) ||
                    (target.kind == ImageFormat.JPEG_XL && ((sequence && !pages) || signaled_hdr ||
                    (explicit_hdr && settings.bit_depth != 32)))) {
                    settings.set_representation_mode (HdrRepresentation.PQ);
                } else if (target.kind == ImageFormat.ULTRA_HDR_JPEG) {
                    settings.set_representation_mode (HdrRepresentation.GAIN_MAP);
                } else if (settings.retain_hdr_mastering || settings.measure_hdr_light) {
                    settings.set_representation_mode (HdrRepresentation.PQ);
                } else {
                    settings.set_representation_mode (HdrRepresentation.LINEAR);
                }
            }

            // Select existing standard alpha-bearing representations instead of losing alpha.
            if (!hdr && source_alpha && settings.get_alpha_policy () == ExportAlphaMode.PRESERVE &&
                settings.compression == "deflate") {
                if (target.kind == ImageFormat.BMP) {
                    settings.compression = "bgra";
                } else if (target.kind == ImageFormat.JPEG_2000 && settings.lossless) {
                    settings.compression = "rgba";
                }
            }
            if (settings.color_profile () == EncoderColorProfile.SOURCE) {
                if (hdr) {
                    settings.set_color_profile (target.is_direct_hdr (settings) || target.uses_gain_map () ?
                        EncoderColorProfile.REC2020 : EncoderColorProfile.LINEAR_SRGB);
                } else if (sequence && pages && target.kind == ImageFormat.TIFF &&
                    !source_hdr && !target.uses_precision_layout (settings)) {
                    // TIFF directories can carry independent ICC profiles. Choose from each
                    // selected page, rather than forcing the collection into one common gamut.
                    settings.set_color_profile (EncoderColorProfile.SOURCE);
                } else if (sequence && target.supports_wide_sdr_staging (pages) &&
                    !target.uses_precision_layout (settings)) {
                    // A collection can contain different profiles. An unknown or wide-gamut
                    // animation uses a common Rec.2020 SDR space rather than clipping to sRGB.
                    settings.set_color_profile (pages || source_profile != EncoderColorProfile.SRGB ?
                        EncoderColorProfile.REC2020_SDR : EncoderColorProfile.SRGB);
                } else if (sequence || unprofiled_pixels || target.uses_fixed_profile () ||
                    target.kind == ImageFormat.GIF || target.uses_precision_layout (settings) ||
                    target.uses_extended_jpeg (settings)) {
                    settings.set_color_profile (EncoderColorProfile.SRGB);
                } else {
                    settings.set_color_profile (source_hdr && source_profile == EncoderColorProfile.SOURCE ?
                        EncoderColorProfile.REC2020_SDR : source_profile);
                }
            }
            if (settings.metadata_mode () == ExportMetadataMode.PRESERVE) {
                // Keep the descriptive policy separate from the encoder's clean raster.
                // Global animation tags and independent item tags use separate paths.
                var bounded_transfer = settings.retain_page_metadata || (sequence &&
                    ((!pages && (target.supports_animation_metadata () ||
                        target.preserves_sequence_hdr (settings, hdr))) ||
                     (pages && (target.kind == ImageFormat.HEIF || target.kind == ImageFormat.AVIF)))) ||
                    (!sequence && !unprofiled_pixels && target.supports_descriptive_metadata (settings, hdr));
                if (!bounded_transfer) {
                    // Retain the preexisting native preservation path for formats
                    // without a verified descriptive adapter; never borrow other items' tags.
                    var preserves = !sequence && !unprofiled_pixels && !independent_page &&
                        !target.uses_fixed_profile () && !target.uses_precision_layout (settings) &&
                        !target.uses_extended_jpeg (settings) && target.kind != ImageFormat.GIF && !hdr;
                    settings.set_metadata_mode (preserves ? ExportMetadataMode.NATIVE_PRESERVE :
                        ExportMetadataMode.REMOVE_ALL);
                }
            }
            // Ordinary JPEG is eight-bit; automatic precision must not select the
            // specialist predictive or twelve-bit JPEG path. Gain maps define their depth.
            if (settings.bit_depth == 0 && target.kind == ImageFormat.JPEG) {
                settings.bit_depth = 8;
            }
            // A still with known integer source precision does not need arbitrary
            // upsampling. Unknown, freshly created and heterogeneous sequence sources keep the
            // conservative destination default. Explicit requests remain untouched.
            if (!hdr && !source_hdr && !sequence && !unprofiled_pixels && settings.bit_depth == 0 &&
                source_depth > 0 && !target.uses_precision_layout (settings)) {
                foreach (var depth in target.sdr_depths) {
                    if (depth >= source_depth) {
                        settings.bit_depth = depth;
                        break;
                    }
                }
            }
            // Resolve sample depth after selecting the actual destination contract.
            var resolved = target.resolve (settings, source_hdr);
            if (!(hdr && target.uses_gain_map () && !target.is_direct_hdr (settings))) {
                settings.bit_depth = resolved.bit_depth;
            }
            if (sequence) {
                if (pages) {
                    target.validate_collection (settings, source_hdr);
                } else {
                    target.validate_animation (settings, source_hdr);
                }
            }
            return settings;
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Resolves automatic sample depth in a private snapshot. */
        internal EncoderSettings resolve (EncoderSettings options, bool source_hdr) throws Error {
            options.validate ();
            var hdr = options.output_hdr ();
            validate_mode (options, hdr);
            var resolved = options.snapshot ();
            // An explicit HDR-to-SDR conversion must not reuse an HDR source ICC profile.
            if (source_hdr && !hdr &&
                resolved.color_profile () == EncoderColorProfile.SOURCE) {
                resolved.set_color_profile (EncoderColorProfile.SRGB);
            }
            resolved.set_range_mode (hdr ? ExportRangeMode.HDR : ExportRangeMode.SDR);
            if (resolved.bit_depth == 0 && !(hdr && uses_gain_map ())) {
                var depths = hdr && is_direct_hdr (options) ? direct_depths () :
                    hdr ? hdr_depths : sdr_depths;
                resolved.bit_depth = kind == ImageFormat.JPEG ? 8 :
                    depths.length > 0 ? depths[depths.length - 1] : 16;
            }
            return resolved;
        }
#endif

#if CORE_WORKER_CLIENT
        /** Reports whether the destination exposes an ordinary lossy quality control. */
        internal bool supports_quality () {
            switch (kind) {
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

        /** Lists standard compression methods for the selected range; SDR is the default. */
        internal CompressionMethod[] supported_compression_methods (bool hdr = false) {
            switch (kind) {
                case ImageFormat.PNG:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.DEFLATE };
                case ImageFormat.TIFF:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.DEFLATE, CompressionMethod.LZW,
                        CompressionMethod.PACKBITS, CompressionMethod.ZSTD };
                case ImageFormat.KTX2:
                    return hdr ? new CompressionMethod[] { CompressionMethod.AUTOMATIC, CompressionMethod.NONE } :
                        new CompressionMethod[] { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                            CompressionMethod.ZLIB, CompressionMethod.ZSTD };
                case ImageFormat.OPEN_EXR:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.DEFLATE, CompressionMethod.RLE, CompressionMethod.PIZ };
                case ImageFormat.TGA:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.RLE };
                case ImageFormat.PSD:
                case ImageFormat.PSB:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.NONE,
                        CompressionMethod.RLE, CompressionMethod.DEFLATE };
                case ImageFormat.BMP:
                    return { CompressionMethod.AUTOMATIC, CompressionMethod.RLE };
                default:
                    return { CompressionMethod.AUTOMATIC };
            }
        }

        /** Maps ordinary compression choices to the descriptor's wire token without resolving a source. */
        internal string? compression_token (CompressionMethod method) {
            switch (method) {
                case CompressionMethod.NONE:
                    return kind == ImageFormat.OPEN_EXR ? "scanline-none" : "none";
                case CompressionMethod.DEFLATE:
                    return kind == ImageFormat.OPEN_EXR ? "scanline-zip" :
                        kind == ImageFormat.PSD || kind == ImageFormat.PSB ? "zip" : "deflate";
                case CompressionMethod.LZW:
                    return "lzw";
                case CompressionMethod.PACKBITS:
                    return "packbits";
                case CompressionMethod.RLE:
                    return kind == ImageFormat.OPEN_EXR ? "scanline-rle" :
                        kind == ImageFormat.BMP ? "rle8" : "rle";
                case CompressionMethod.PIZ:
                    return "scanline-piz";
                case CompressionMethod.ZSTD:
                    return "zstd";
                case CompressionMethod.ZLIB:
                    return "zlib";
                default:
                    return null;
            }
        }

        /** Lists ordinary still precision choices, independent of codec installation. */
        internal SampleDepth[] supported_sample_depths (bool hdr) {
            if (!hdr && sdr_depths.length == 0) {
                return {};
            }
            if (hdr && kind == ImageFormat.JPEG) {
                // JPEG HDR conversion selects the Ultra HDR carrier automatically.
                return { SampleDepth.AUTOMATIC };
            }
            if (hdr && !supports_hdr ()) {
                return {};
            }
            int[] depths = hdr ? hdr_depths : sdr_depths;
            if (hdr && kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.AVIF, ImageFormat.HEIF }) {
                depths = direct_depths ();
            } else if (hdr && kind == ImageFormat.TIFF) {
                depths = { 16, 32 };
            } else if (!hdr && kind == ImageFormat.JPEG) {
                // Predictive 16-bit JPEG is not an ordinary conversion choice.
                depths = { 8, 12 };
            }
            SampleDepth[] result = { SampleDepth.AUTOMATIC };
            foreach (var depth in depths) {
                result += (SampleDepth) depth;
            }
            return result;
        }

        /** Reports whether an explicit Deflate level is supported by this format. */
        internal bool supports_compression_level () {
            return kind == ImageFormat.PNG;
        }

        /** Lists ordinary still compression policies; actual pixels may impose further constraints. */
        internal CompressionPolicy[] supported_compression_policies (bool hdr) {
            if (supported_sample_depths (hdr).length == 0) {
                return {};
            }
            return compression_policies (hdr);
        }

        /** Returns ordinary policies for a range already known to have supported precisions. */
        internal CompressionPolicy[] compression_policies (bool hdr) {
            CompressionPolicy[] result = { CompressionPolicy.AUTOMATIC };
            if (!(kind in new ImageFormat[] { ImageFormat.ULTRA_HDR_JPEG,
                ImageFormat.GIF, ImageFormat.PBM, ImageFormat.XBM, ImageFormat.XPM,
                ImageFormat.WBMP, ImageFormat.ASTC, ImageFormat.RADIANCE_HDR }) &&
                !(hdr && (kind == ImageFormat.JPEG || kind == ImageFormat.AVIF || kind == ImageFormat.HEIF))) {
                result += CompressionPolicy.LOSSLESS;
            }
            if (supports_quality ()) {
                result += CompressionPolicy.LOSSY;
            }
            return result;
        }

#endif

#if WORKER_PROCESS
        /** Checks the actual worker encoder dependency for the selected output mode. */
        internal bool available (bool hdr, string? identifier = null) {
            if (uses_raster_adapter ()) {
                return hdr ? (supports_float_textures () || kind == ImageFormat.ASTC) :
                    ImageNative.raster_available (id);
            }
            if (uses_portable_writer ()) {
                return (hdr ? hdr_depths.length > 0 : sdr_depths.length > 0) &&
                    ImageNative.portable_available (id);
            }
            if (!hdr) {
                return sdr_depths.length > 0 && ImageNative.encoder_available (identifier ?? id);
            }
            if (kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF }) {
                return ImageNative.direct_hdr_available (id);
            }
            if (uses_gain_map ()) {
                return ImageNative.gain_map_encoder_available ();
            }
            if (kind == ImageFormat.OPEN_EXR || kind == ImageFormat.JPEG_XL) {
                return true; // Native encoders are mandatory build dependencies.
            }
            return kind == ImageFormat.TIFF && ImageNative.encoder_available (identifier ?? id);
        }

        /** Checks the selected representation, not the legacy aggregate HDR flag. */
        private bool available_for (EncoderSettings options, bool hdr) {
            if (hdr && is_direct_hdr (options)) {
                return supports_direct_hdr () && ImageNative.direct_hdr_available (id);
            }
            return available (hdr, options.format);
        }

        /** Checks availability before opening source pixels; coefficient JPEG is separate. */
        internal void validate_installed (EncoderSettings options) throws Error {
            if (kind == ImageFormat.TIFF && options.compression in
                new string[] { "packbits", "zstd" } &&
                !ImageNative.encoder_available ("tiff-" + options.compression)) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF compression is unavailable");
            }
            if (is_coefficient_export (options)) {
                return;
            }
            if (available_for (options, options.output_hdr ())) {
                return;
            }
            throw new ImageError.CODEC_MISSING (_("The selected encoder is not installed."));
        }

        /** Serializes actual installed modes and optional codec features, not format policy. */
        internal static string availability_json () {
            var entries = new Json.Array ();
            foreach (var format in all ()) {
                var entry = new Json.Object ();
                var sdr = format.available (false);
                var hdr = format.available (true);
                var animation = format.supports_animation () && sdr &&
                    ImageNative.animation_encoder_available (format.id);
                entry.set_string_member ("id", format.id);
                entry.set_boolean_member ("sdr", sdr);
                entry.set_boolean_member ("hdr", hdr);
                entry.set_boolean_member ("direct-hdr", format.supports_direct_hdr () &&
                    ImageNative.direct_hdr_available (format.id));
                entry.set_boolean_member ("animation", animation);
                entry.set_boolean_member ("multipage", format.kind == ImageFormat.TIFF ?
                    sdr && ImageNative.animation_encoder_available (format.id) :
                    format.uses_collection_writer () && (sdr || hdr) &&
                    ImageNative.collection_available (format.id));
                entry.set_boolean_member ("packbits", format.kind == ImageFormat.TIFF &&
                    sdr && ImageNative.encoder_available ("tiff-packbits"));
                entry.set_boolean_member ("zstd", (format.kind == ImageFormat.TIFF &&
                    (sdr || hdr) && ImageNative.encoder_available ("tiff-zstd")) ||
                    (format.kind == ImageFormat.KTX2 && sdr && ImageNative.raster_available ("ktx2-zstd")));
                entry.set_boolean_member ("rle", format.kind == ImageFormat.BMP && sdr &&
                    ImageNative.raster_available ("bmp-rle8"));
                entry.set_boolean_member ("alpha-layout", format.kind == ImageFormat.BMP && sdr &&
                    ImageNative.raster_available ("bmp-bgra"));
                entry.set_boolean_member ("rgb555", format.kind == ImageFormat.BMP && sdr &&
                    ImageNative.raster_available ("bmp-rgb555"));
                entry.set_boolean_member ("rle4", format.kind == ImageFormat.BMP && sdr &&
                    ImageNative.raster_available ("bmp-rle4"));
                entry.set_boolean_member ("gray-layout", format.kind == ImageFormat.PAM && sdr &&
                    ImageNative.raster_available ("pam-grayscale") &&
                    ImageNative.raster_available ("pam-grayscale-alpha"));
                entry.set_boolean_member ("animation-hdr-metadata", animation &&
                    (format.kind == ImageFormat.AVIF ? ImageNative.avif_sequence_hdr_available () :
                        format.kind == ImageFormat.HEIF || format.kind == ImageFormat.PNG));
                entries.add_object_element (entry);
            }
            var root = new Json.Object ();
            root.set_int_member ("version", AVAILABILITY_VERSION);
            root.set_array_member ("encoders", entries);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (root);
            return Json.to_string (node, false);
        }
#endif
    }
}
