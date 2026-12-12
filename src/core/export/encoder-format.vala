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
            return kind in new ImageFormat[] { ImageFormat.TIFF, ImageFormat.ICO,
                ImageFormat.ICNS, ImageFormat.HEIF, ImageFormat.AVIF, ImageFormat.OPEN_EXR,
                ImageFormat.DDS, ImageFormat.KTX, ImageFormat.KTX2 };
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies collections that use the new untimed worker operation. */
        internal bool uses_collection_writer () {
            return supports_multipage () && kind != ImageFormat.TIFF;
        }
#endif

#if !WORKER_PROCESS
        /** Identifies collections whose file format permits independently sized images. */
        internal bool variable_page_size () {
            return kind in new ImageFormat[] { ImageFormat.TIFF, ImageFormat.ICO,
                ImageFormat.ICNS, ImageFormat.HEIF, ImageFormat.AVIF };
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
            var hdr = options.output_hdr (source_hdr);
            var items = kind == ImageFormat.HEIF || kind == ImageFormat.AVIF;
            var profile_allowed = options.color_profile () == EncoderColorProfile.SOURCE ||
                (hdr ? options.color_profile () == (items ? EncoderColorProfile.REC2020 : EncoderColorProfile.LINEAR_SRGB) :
                    options.color_profile () in sequence_sdr_profiles (true));
            var advanced = EncoderLayouts.uses_advanced_collection (this, options, hdr);
            if ((options.measures_hdr_light () && !(items && hdr && is_direct_hdr (options))) ||
                !uses_collection_writer () ||
                (kind == ImageFormat.OPEN_EXR && options.compression == "source-channels") ||
                (options.metadata_mode () != ExportMetadataMode.REMOVE_ALL && !(items && options.metadata_mode () == ExportMetadataMode.COMPATIBLE)) ||
                (!EncoderLayouts.uses_icon_collection_profile (this, options) && options.compression in new string[] {
                    "dib", "mono", "jp2", "indexed1", "indexed4",
                    "indexed8", "rle4", "rle8" }) ||
                (options.compression in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" } &&
                    kind != ImageFormat.DDS && kind != ImageFormat.KTX &&
                    kind != ImageFormat.KTX2) ||
                ((kind == ImageFormat.DDS || kind == ImageFormat.KTX ||
                    kind == ImageFormat.KTX2) &&
                    EncoderLayouts.texture_compression (this, options) == "bc1" &&
                    options.get_alpha_policy () == ExportAlphaMode.PRESERVE) ||
                (options.compression in new string[] { "zlib", "zstd" } &&
                    kind != ImageFormat.KTX2) ||
                (options.requires_extended_hdr_protocol () && !(items && hdr &&
                    is_direct_hdr (options))) ||
                (options.retain_hdr_mastering && !(items && hdr && is_direct_hdr (options))) ||
                options.width > MAX_ANIMATION_EDGE || options.height > MAX_ANIMATION_EDGE ||
                (items && options.lossless) ||
                (hdr && !advanced && kind != ImageFormat.OPEN_EXR && (!items || !is_direct_hdr (options))) ||
                (kind == ImageFormat.OPEN_EXR && !hdr) ||
                !profile_allowed) {
                throw new ImageError.EXPORT ("Incompatible independent collection options");
            }
            resolve (options, source_hdr);
        }
#endif

        /** Identifies native containers with a verified wide-gamut SDR staging contract. */
        internal bool supports_wide_sdr_sequence () {
            return kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.AVIF,
                ImageFormat.HEIF, ImageFormat.JPEG_XL, ImageFormat.TIFF, ImageFormat.WEBP };
        }

        /** Identifies common wide-gamut staging for timed or independent images. */
        private bool supports_wide_sdr_staging (bool pages) {
            return pages ? kind in new ImageFormat[] { ImageFormat.TIFF,
                ImageFormat.HEIF, ImageFormat.AVIF } : supports_wide_sdr_sequence ();
        }

        /** Shares the advertised and accepted SDR profile choices for sequences. */
        private EncoderColorProfile[] sequence_sdr_profiles (bool pages) {
            if (pages && kind == ImageFormat.TIFF) {
                return profiles (false);
            }
            return supports_wide_sdr_staging (pages) ?
                new EncoderColorProfile[] { EncoderColorProfile.SRGB, EncoderColorProfile.REC2020_SDR } :
                new EncoderColorProfile[] { EncoderColorProfile.SRGB };
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Identifies the new native sequence writer rather than the legacy strip saver. */
        internal bool uses_sequence_writer () {
            return kind == ImageFormat.PNG || kind == ImageFormat.AVIF ||
                kind == ImageFormat.TIFF || kind == ImageFormat.JPEG_XL || kind == ImageFormat.HEIF;
        }
#endif

        /** True only for writers that release each raster before accepting the next. */
        internal bool supports_incremental_output () {
            return kind == ImageFormat.PNG || kind == ImageFormat.TIFF;
        }

        /** Returns the safe range limit for this writer. */
        internal int sequence_image_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_IMAGES : MAX_SEQUENCE_IMAGES;
        }

        /** Returns the native per-frame pixel limit for timed output. */
        internal int64 animation_frame_pixel_limit () {
            return kind == ImageFormat.HEIF ? MAX_HEIF_ANIMATION_FRAME_PIXELS :
                MAX_ANIMATION_PIXELS;
        }

        /** Returns the cumulative source and output work limit. */
        internal int64 sequence_pixel_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_PIXELS : MAX_ANIMATION_PIXELS;
        }

        /** Returns the maximum private sequence staging size. */
        internal int64 sequence_byte_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_BYTES : MAX_ANIMATION_BYTES;
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Validates a resolved sequence mode against the source range and format contract. */
        internal void validate_animation (EncoderSettings options, bool source_hdr = false)
                                          throws Error {
            options.validate ();
            var hdr = options.output_hdr (source_hdr);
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
            if ((options.measures_hdr_light () && !pages && (kind != ImageFormat.HEIF &&
                kind != ImageFormat.AVIF && kind != ImageFormat.PNG)) ||
                (!supports_animation () && !pages) ||
                (EncoderLayouts.uses_precision_layout (this, options) &&
                    (!pages || (!hdr && !(options.color_profile () in new EncoderColorProfile[] { EncoderColorProfile.SOURCE, EncoderColorProfile.SRGB })))) ||
                (hdr && !pages && !supports_direct_hdr ()) ||
                (kind == ImageFormat.HEIF && options.lossless) ||
                (hdr && !pages && !is_direct_hdr (options)) ||
                !profile_allowed ||
                (options.metadata_mode () != ExportMetadataMode.REMOVE_ALL && !(pages && options.retain_page_metadata) &&
                    !(!pages && preserves_sequence_hdr (options, hdr)) &&
                    !(!pages && supports_animation_metadata () && options.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.COMPATIBLE,
                    ExportMetadataMode.REMOVE_GPS,
                    ExportMetadataMode.REMOVE_IDENTIFYING
                })) ||
                (options.retain_hdr_mastering && !((kind == ImageFormat.PNG ||
                    kind == ImageFormat.HEIF || kind == ImageFormat.AVIF || pages) && direct)) ||
                options.width > MAX_ANIMATION_EDGE || options.height > MAX_ANIMATION_EDGE ||
                (!pages && (int64) options.width * options.height >
                    animation_frame_pixel_limit ()) ||
                (kind == ImageFormat.GIF && options.get_alpha_policy () == ExportAlphaMode.PRESERVE) ||
                (options.has_hdr_metadata () && !(direct && (kind == ImageFormat.PNG ||
                    kind == ImageFormat.HEIF ||
                    kind == ImageFormat.AVIF || pages)))) {
                throw new ImageError.EXPORT (
                    "Incompatible sequence range, profile or timing policy");
            }
            // Resolve the actual range now; preserve must not hide incompatible precision.
            resolve (options, source_hdr);
        }
#endif

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Enables automatic static HDR retention only for ordinary direct sequence conversion. */
        internal bool preserves_sequence_hdr (EncoderSettings options, bool hdr) {
            return hdr && is_direct_hdr (options) &&
                kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF, ImageFormat.AVIF } &&
                options.metadata_mode () == ExportMetadataMode.COMPATIBLE &&
                !options.has_hdr_metadata () && !options.retain_hdr_mastering;
        }
#endif

        /** Identifies animation carriers with verified container-wide descriptive insertion. */
        internal bool supports_animation_metadata () {
            return kind == ImageFormat.PNG || kind == ImageFormat.JPEG_XL || kind == ImageFormat.WEBP;
        }

#if CORE_WORKER_CLIENT || WORKER_PROCESS
        /** Normalizes one staged image while leaving timing in the container transaction. */
        internal EncoderSettings sequence_still_settings (EncoderSettings settings,
                                                         EncoderSettings resolved, bool pages) {
            var advanced = pages && EncoderLayouts.uses_advanced_collection (this, settings, resolved.hdr);
            var native_pages = pages && (kind == ImageFormat.TIFF || kind == ImageFormat.OPEN_EXR ||
                advanced || EncoderLayouts.uses_icon_collection_profile (this, settings));
            var linear_pages = native_pages && !is_direct_hdr (settings);
            var still = settings.snapshot ();
            still.format = native_pages ? id : "png";
            still.bit_depth = native_pages ? resolved.bit_depth : resolved.bit_depth > 8 ? 16 : 8;
            still.hdr = resolved.hdr;
            still.set_range_mode (resolved.hdr ? ExportRangeMode.HDR : ExportRangeMode.SDR);
            still.set_color_profile (resolved.hdr ? (linear_pages ? EncoderColorProfile.LINEAR_SRGB :
                EncoderColorProfile.REC2020) : EncoderColorProfile.SRGB);
            if (!resolved.hdr && (settings.color_profile () == EncoderColorProfile.REC2020_SDR ||
                (pages && kind == ImageFormat.TIFF &&
                    (settings.color_profile () != EncoderColorProfile.SOURCE ||
                    still.retain_page_metadata || (settings.range_mode () != ExportRangeMode.LEGACY &&
                        !EncoderLayouts.uses_precision_layout (this, settings)))))) {
                still.set_color_profile (settings.color_profile ());
            }
            if (advanced) {
                still.compression = EncoderLayouts.texture_compression (this, settings);
            } else {
                still.compression = native_pages ? settings.compression : "deflate";
            }
            still.lossless = false;
            // Animation metadata is global; only independent HEIF/AVIF items and native
            // TIFF pages carry descriptive tags in their own staged raster.
            if (!still.retain_page_metadata && !(!pages && preserves_sequence_hdr (settings, resolved.hdr)) &&
                !(pages && (kind == ImageFormat.HEIF ||
                kind == ImageFormat.AVIF) && settings.metadata_mode () == ExportMetadataMode.COMPATIBLE)) {
                still.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            }
            // Timing is carried only by the sequence transport, never by an individual still request.
            // Static HDR metadata describes the final animation, not a staged frame.
            if ((kind == ImageFormat.PNG || (kind == ImageFormat.AVIF &&
                !settings.retain_hdr_mastering && settings.mastering_mode () == MasteringDisplay.NONE)) && !pages) {
                still.set_mastering_mode (MasteringDisplay.NONE);
                still.mastering_min_nits = 0;
                still.mastering_max_nits = 0;
                still.max_cll_nits = 0;
                still.max_fall_nits = 0;
            }
            if (settings.measures_hdr_light () && !(pages && kind == ImageFormat.TIFF)) {
                // TIFF stages already contain final samples and their independent ICC metadata.
                // Other final codecs measure their own quantized input, not staged PNGs.
                still.max_cll_nits = still.max_fall_nits = 0;
            }
            if (resolved.hdr && !linear_pages) {
                still.set_representation_mode (representation (settings));
            }
            if ((kind == ImageFormat.DDS || kind == ImageFormat.KTX ||
                kind == ImageFormat.KTX2) &&
                EncoderLayouts.texture_compression (this, settings) in new string[] { "bc1", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" } &&
                still.get_alpha_policy () in new ExportAlphaMode[] { ExportAlphaMode.LEGACY, ExportAlphaMode.AUTOMATIC }) {
                still.set_alpha_policy (EncoderLayouts.texture_compression (this, settings) == "bc1" ?
                    ExportAlphaMode.COMPOSITE : ExportAlphaMode.PRESERVE);
            }
            if (kind == ImageFormat.GIF && still.get_alpha_policy () == ExportAlphaMode.AUTOMATIC) {
                still.set_alpha_policy (ExportAlphaMode.COMPOSITE);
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
            return kind == ImageFormat.ULTRA_HDR_JPEG || kind == ImageFormat.HEIF ||
                kind == ImageFormat.AVIF;
        }

        /** Identifies containers with direct transfer-coded HDR support. */
        internal bool supports_direct_hdr () {
            return kind == ImageFormat.PNG || kind == ImageFormat.AVIF ||
                kind == ImageFormat.HEIF || kind == ImageFormat.JPEG_XL || kind == ImageFormat.TIFF;
        }

        /** Resolves the requested representation while preserving legacy gain-map defaults. */
        internal HdrRepresentation representation (EncoderSettings options) {
            if (options.representation_mode () != HdrRepresentation.LEGACY) {
                return options.representation_mode ();
            }
            return kind == ImageFormat.PNG ? HdrRepresentation.PQ :
                uses_gain_map () ? HdrRepresentation.GAIN_MAP : HdrRepresentation.LINEAR;
        }

        /** Identifies the JPEG XL forward or backward gain-map authoring modes. */
        internal bool is_jxl_gain_map (EncoderSettings options) {
            return kind == ImageFormat.JPEG_XL && (representation (options) == HdrRepresentation.GAIN_MAP ||
                options.uses_extended_gain_map_profile ());
        }

        /** Identifies explicitly selected Android-compatible PNG gain-map profiles. */
        internal bool is_png_gain_map (EncoderSettings options) {
            return kind == ImageFormat.PNG && (representation (options) == HdrRepresentation.GAIN_MAP ||
                options.uses_extended_gain_map_profile ());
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
        private int[] direct_depths () {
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

        /** Describes whether this mode can carry continuous alpha samples. */
        internal bool supports_alpha (bool hdr, EncoderSettings? options = null) {
            if (hdr && uses_gain_map () && (options == null || !is_direct_hdr (options))) {
                return false;
            }
            if ((kind == ImageFormat.DDS || kind == ImageFormat.KTX ||
                kind == ImageFormat.KTX2) && options != null &&
                EncoderLayouts.texture_compression (this, options) in new string[] { "bc1", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" }) {
                return false;
            }
            if (hdr && EncoderLayouts.supports_advanced_textures (this) && options != null &&
                EncoderLayouts.texture_compression (this, options) in new string[] { "bc6h-ufloat-mode11",
                    "bc6h-sfloat-mode11", "bc6h-ufloat-balanced", "bc6h-sfloat-balanced" }) {
                return false;
            }
            if (options != null && kind == ImageFormat.OPEN_EXR &&
                options.compression in new string[] { "grayscale", "tiled-grayscale" }) {
                return false;
            }
            if (options != null && EncoderLayouts.uses_precision_layout (this, options)) {
                var layout = EncoderLayouts.precision_layout (this, options);
                return layout == "rgba" || layout == "grayscale-alpha" ||
                    layout == "planar" || layout == "tiled";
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
                if (options.range_mode () != ExportRangeMode.LEGACY || options.hdr ||
                    options.get_alpha_policy () != ExportAlphaMode.LEGACY) {
                    throw new ImageError.EXPORT (
                        _("JPEG coefficient export requires legacy range and alpha policies."));
                }
            }
            if (options.range_mode () == ExportRangeMode.PRESERVE) {
                if (!accepts_mode (options, false) && !accepts_mode (options, true)) {
                    throw new ImageError.EXPORT (
                        _("No output mode supports the requested precision and profile."));
                }
            } else {
                validate_mode (options, options.output_hdr (false));
            }
        }

        /** Checks whether a source-dependent range request could use a given mode. */
        private bool accepts_mode (EncoderSettings options, bool hdr) {
            try {
                validate_mode (options, hdr);
                return true;
            } catch (Error error) {
                return false;
            }
        }

        /** Identifies direct HDR formats with standard static metadata containers. */
        private bool supports_static_hdr_metadata () {
            return kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF,
                ImageFormat.AVIF, ImageFormat.TIFF };
        }

        /** Identifies still modes with a bounded descriptive metadata adapter. */
        internal bool supports_descriptive_metadata (EncoderSettings options, bool hdr) {
            if (EncoderLayouts.uses_precision_layout (this, options) || EncoderLayouts.uses_extended_jpeg (this, options) ||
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
            EncoderLayouts.validate_sample_layout (this, options, hdr);
            if ((hdr && !supports_hdr ()) || (!hdr && depths.length == 0)) {
                throw new ImageError.EXPORT (_("The selected format cannot encode this range."));
            }
            if (!hdr && (options.representation_mode () != HdrRepresentation.LEGACY ||
                options.has_hdr_metadata ())) {
                throw new ImageError.EXPORT (_("HDR representation requires HDR output."));
            }
            if (options.retain_hdr_mastering && (!hdr || !is_direct_hdr (options) ||
                !supports_static_hdr_metadata () || !(options.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.REMOVE_ALL,
                    ExportMetadataMode.COMPATIBLE,
                    ExportMetadataMode.REMOVE_GPS,
                    ExportMetadataMode.REMOVE_IDENTIFYING
                }))) {
                throw new ImageError.EXPORT ("Mastering retention requires direct HDR PNG, TIFF, HEIF or AVIF");
            }
            if (!options.retain_page_metadata &&
                (options.metadata_mode () == ExportMetadataMode.REMOVE_GPS || options.metadata_mode () == ExportMetadataMode.REMOVE_IDENTIFYING ||
                    options.metadata_mode () == ExportMetadataMode.COMPATIBLE) &&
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
                        (!(options.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.COMPATIBLE,
                    ExportMetadataMode.REMOVE_GPS,
                    ExportMetadataMode.REMOVE_IDENTIFYING
                }) ||
                            !supports_descriptive_metadata (options, hdr))) ||
                    (options.bit_depth != 0 && !(options.bit_depth in direct_depths ())) ||
                    (!(kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.JPEG_XL,
                        ImageFormat.TIFF }) && options.lossless) ||
                    (options.has_hdr_metadata () && !supports_static_hdr_metadata ()) ||
                    (!(options.compression in new string[] { "none", "deflate", "lzw" }) &&
                        !(kind == ImageFormat.PNG && options.png_compression_level () >= 0) &&
                        !(kind == ImageFormat.TIFF && options.compression in
                            new string[] { "packbits", "zstd", "planar", "tiled", "grayscale", "grayscale-alpha" })) ||
                    (kind == ImageFormat.PNG && options.png_compression_level () < 0) ||
                    (!(kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.TIFF }) &&
                        options.compression != "deflate")) {
                    throw new ImageError.EXPORT (_("Invalid direct HDR export settings."));
                }
                return;
            }
            if (hdr && options.uses_extended_gain_map_profile () &&
                kind != ImageFormat.JPEG_XL && kind != ImageFormat.PNG) {
                throw new ImageError.EXPORT ("Extended gain-map profiles require JPEG XL or PNG");
            }
            if (hdr && (is_jxl_gain_map (options) || is_png_gain_map (options))) {
                if (options.bit_depth != 0 || options.lossless || options.quality != 90 ||
                    (options.color_profile () != EncoderColorProfile.SOURCE &&
                        options.color_profile () != (options.uses_hlg_gain_map_profile () ?
                            EncoderColorProfile.REC2020 : EncoderColorProfile.SRGB)) ||
                    (options.metadata_mode () != ExportMetadataMode.REMOVE_ALL &&
                        (!(options.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.COMPATIBLE,
                    ExportMetadataMode.REMOVE_GPS,
                    ExportMetadataMode.REMOVE_IDENTIFYING
                }) ||
                            !supports_descriptive_metadata (options, hdr))) || options.has_hdr_metadata () ||
                    options.compression != "deflate") {
                    throw new ImageError.EXPORT ("Invalid gain-map export settings");
                }
                return;
            }
            if (hdr && ((representation (options) == HdrRepresentation.GAIN_MAP) != uses_gain_map () ||
                (representation (options) == HdrRepresentation.LINEAR && kind == ImageFormat.PNG) ||
                options.has_hdr_metadata ())) {
                throw new ImageError.EXPORT (
                    _("Unsupported HDR representation or luminance policy."));
            }
            // Gain maps and coefficient transforms have codec-defined precision.
            if (!is_coefficient_export (options) && !(hdr && uses_gain_map ()) &&
                options.bit_depth != 0 && !(options.bit_depth in depths)) {
                throw new ImageError.EXPORT (
                    _("The selected precision is unavailable for this encoder."));
            }
            if (hdr && uses_gain_map () && options.range_mode () != ExportRangeMode.LEGACY &&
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
            EncoderLayouts.validate_compression (this, options, hdr);
        }

#if CORE_WORKER_CLIENT
        /** Checks policy shape without assuming the source has a particular dynamic range. */
        internal void validate_conversion (EncoderSettings options) throws Error {
            // Unlike a legacy request, a conversion can select an alternate encoder (JPEG
            // to Ultra HDR). Validate concrete range/representation combinations at planning.
            if (options.lossless && kind == ImageFormat.JPEG) {
                throw new ImageError.EXPORT ("Fidelity conversion cannot request a JPEG coefficient transform");
            }
            if (options.range_mode () == ExportRangeMode.FIDELITY_SDR &&
                (options.representation_mode () != HdrRepresentation.LEGACY || options.retain_hdr_mastering ||
                    options.has_hdr_metadata ())) {
                throw new ImageError.EXPORT ("Explicit SDR conversion cannot request HDR output settings");
            }
        }

        /** Chooses an existing encoding contract, without modifying the caller's request. */
        internal EncoderSettings plan_conversion (EncoderSettings options, bool source_hdr,
            bool sequence = false, bool pages = false, EncoderColorProfile source_profile = EncoderColorProfile.SOURCE,
            bool media = false, bool source_alpha = false, bool independent_page = false,
            int source_depth = 0, bool signaled_hdr = false) throws Error {
            var settings = options.snapshot ();
            settings.select_format (this);
            var explicit_sdr = options.range_mode () == ExportRangeMode.FIDELITY_SDR;
            // Linear-only containers can store SDR luminance without inventing highlights.
            var linear_only = kind in new ImageFormat[] { ImageFormat.OPEN_EXR, ImageFormat.PFM,
                ImageFormat.RADIANCE_HDR };
            var hdr = !explicit_sdr && (source_hdr || linear_only);
            if (kind == ImageFormat.JPEG && hdr) {
                settings.select_format (lookup_format (ImageFormat.ULTRA_HDR_JPEG));
            }
            var target = settings.descriptor ();
            if ((hdr && !target.supports_hdr ()) || (!hdr && target.sdr_depths.length == 0)) {
                throw new ImageError.EXPORT ("Destination cannot preserve the requested dynamic range; choose a compatible format or explicit SDR conversion");
            }
            settings.set_range_mode (explicit_sdr ? ExportRangeMode.SDR : hdr ?
                ExportRangeMode.HDR : ExportRangeMode.PRESERVE);
            // Prefer float storage where supported, PQ for integer HDR, and a gain map
            // for JPEG. Direct HEIF/AVIF supports continuous alpha unlike their gain maps.
            if (hdr && settings.representation_mode () == HdrRepresentation.LEGACY) {
                if (target.kind in new ImageFormat[] { ImageFormat.PNG, ImageFormat.HEIF,
                    ImageFormat.AVIF } || (target.kind == ImageFormat.TIFF &&
                    settings.bit_depth == 16) || (target.kind == ImageFormat.JPEG_XL &&
                    ((sequence && !pages) || signaled_hdr))) {
                    settings.set_representation_mode (HdrRepresentation.PQ);
                } else if (target.kind == ImageFormat.ULTRA_HDR_JPEG) {
                    settings.set_representation_mode (HdrRepresentation.GAIN_MAP);
                } else if (settings.retain_hdr_mastering || settings.has_hdr_metadata ()) {
                    settings.set_representation_mode (HdrRepresentation.PQ);
                } else {
                    settings.set_representation_mode (HdrRepresentation.LINEAR);
                }
            }
            if (hdr && target.kind == ImageFormat.ASTC && settings.compression == "deflate") {
                settings.compression = "astc-hdr-4x4";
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
                    if (target.is_png_gain_map (settings) || target.is_jxl_gain_map (settings)) {
                        settings.set_color_profile (settings.uses_hlg_gain_map_profile () ?
                            EncoderColorProfile.REC2020 : EncoderColorProfile.SRGB);
                    }
                } else if (sequence && pages && target.kind == ImageFormat.TIFF &&
                    !source_hdr && !EncoderLayouts.uses_precision_layout (target, settings)) {
                    // TIFF directories can carry independent ICC profiles. Choose from each
                    // selected page, rather than forcing the collection into one common gamut.
                    settings.set_color_profile (EncoderColorProfile.SOURCE);
                } else if (sequence && target.supports_wide_sdr_staging (pages) &&
                    !EncoderLayouts.uses_precision_layout (target, settings)) {
                    // A collection can contain different profiles. An unknown or wide-gamut
                    // animation uses a common Rec.2020 SDR space rather than clipping to sRGB.
                    settings.set_color_profile (pages || source_profile != EncoderColorProfile.SRGB ?
                        EncoderColorProfile.REC2020_SDR : EncoderColorProfile.SRGB);
                } else if (sequence || media || target.uses_fixed_profile () ||
                    target.kind == ImageFormat.GIF || EncoderLayouts.uses_precision_layout (target, settings) ||
                    EncoderLayouts.uses_extended_jpeg (target, settings)) {
                    settings.set_color_profile (EncoderColorProfile.SRGB);
                } else {
                    settings.set_color_profile (source_hdr && source_profile == EncoderColorProfile.SOURCE ?
                        EncoderColorProfile.REC2020_SDR : source_profile);
                }
            }
            if (settings.metadata_mode () == ExportMetadataMode.COMPATIBLE) {
                // Keep the descriptive policy separate from the encoder's clean raster.
                // Global animation tags and independent item tags use separate paths.
                if (settings.retain_page_metadata || (sequence &&
                    ((!pages && (target.supports_animation_metadata () ||
                        target.preserves_sequence_hdr (settings, hdr))) ||
                     (pages && (target.kind == ImageFormat.HEIF || target.kind == ImageFormat.AVIF))))) {
                    settings.set_metadata_mode (ExportMetadataMode.COMPATIBLE);
                } else if (!sequence && !media &&
                    target.supports_descriptive_metadata (settings, hdr)) {
                    settings.set_metadata_mode (ExportMetadataMode.COMPATIBLE);
                } else {
                    // Retain the preexisting native preservation path for formats
                    // without a verified descriptive adapter; never borrow other items' tags.
                    var preserves = !sequence && !media && !independent_page &&
                        !target.uses_fixed_profile () && !EncoderLayouts.uses_precision_layout (target, settings) &&
                        !EncoderLayouts.uses_extended_jpeg (target, settings) && target.kind != ImageFormat.GIF && !hdr;
                    settings.set_metadata_mode (preserves ? ExportMetadataMode.PRESERVE :
                        ExportMetadataMode.REMOVE_ALL);
                }
            }
            // Ordinary JPEG is eight-bit; automatic precision must not select the
            // specialist predictive or twelve-bit JPEG path. Gain maps define their depth.
            if (settings.bit_depth == 0 && target.kind == ImageFormat.JPEG) {
                settings.bit_depth = 8;
            }
            // A still with known integer source precision does not need arbitrary
            // upsampling. Unknown, media and heterogeneous sequence sources keep the
            // conservative destination default. Explicit requests remain untouched.
            if (!hdr && !source_hdr && !sequence && !media && settings.bit_depth == 0 &&
                source_depth > 0 && !EncoderLayouts.uses_precision_layout (target, settings)) {
                foreach (var depth in target.sdr_depths) {
                    if (depth >= source_depth) {
                        settings.bit_depth = depth;
                        break;
                    }
                }
            }
            // Resolve sample depth after selecting the actual destination contract.
            var resolved = target.resolve (settings, source_hdr);
            if (!(hdr && (target.uses_gain_map () && !target.is_direct_hdr (settings) ||
                target.is_png_gain_map (settings) || target.is_jxl_gain_map (settings)))) {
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

        /** Resolves source-dependent range and automatic sample depth in a private snapshot. */
        internal EncoderSettings resolve (EncoderSettings options, bool source_hdr) throws Error {
            options.validate ();
            var hdr = options.output_hdr (source_hdr);
            validate_mode (options, hdr);
            var resolved = options.snapshot ();
            resolved.hdr = hdr;
            // An explicit HDR-to-SDR conversion must not reuse an HDR source ICC profile.
            if (options.range_mode () != ExportRangeMode.LEGACY && source_hdr && !hdr &&
                resolved.color_profile () == EncoderColorProfile.SOURCE) {
                resolved.set_color_profile (EncoderColorProfile.SRGB);
            }
            resolved.set_range_mode (ExportRangeMode.LEGACY);
            if (resolved.bit_depth == 0 && !(hdr &&
                (is_jxl_gain_map (options) || is_png_gain_map (options)))) {
                var depths = hdr && is_direct_hdr (options) ? direct_depths () :
                    hdr ? hdr_depths : sdr_depths;
                // Gain maps do not consume this internal placeholder.
                resolved.bit_depth = kind == ImageFormat.JPEG ? 8 :
                    hdr && EncoderLayouts.is_hdr_texture_block (this, options) ? 16 :
                    depths.length > 0 ? depths[depths.length - 1] : 16;
            }
            return resolved;
        }

#if !WORKER_PROCESS
        /** Describes codec-specific controls used by a given output mode. */
        private Json.Object describe_mode (bool hdr, bool available) {
            var mode = new Json.Object ();
            mode.set_boolean_member ("available", available);
            mode.set_boolean_member ("implemented", hdr ? supports_hdr () : sdr_depths.length > 0);
            var depths = new Json.Array ();
            var selectable_depths = hdr ? hdr_depths : sdr_depths;
            foreach (var depth in selectable_depths) {
                depths.add_int_element (depth);
            }
            mode.set_array_member ("bit-depths", depths);
            var implemented = hdr ? supports_hdr () : sdr_depths.length > 0;
            var quality = implemented && (hdr ? uses_gain_map () || kind == ImageFormat.JPEG_XL :
                kind == ImageFormat.JPEG || kind == ImageFormat.WEBP ||
                kind == ImageFormat.AVIF || kind == ImageFormat.HEIF ||
                kind == ImageFormat.JPEG_XL || kind == ImageFormat.JPEG_2000 || kind == ImageFormat.JPEG_2000_CODESTREAM);
            // A missing required mode is an installation/qualification failure, not an
            // optional feature of the baseline still-codec profile.
            mode.set_boolean_member ("required-baseline", implemented);
            mode.set_boolean_member ("quality-selectable", quality);
            var lossless = "unsupported";
            if (implemented) {
                if (kind == ImageFormat.PNG || kind == ImageFormat.TIFF ||
                    kind == ImageFormat.OPEN_EXR || (uses_fixed_profile () &&
                    !is_quantized_output () && kind != ImageFormat.RADIANCE_HDR && kind != ImageFormat.JPEG_2000_CODESTREAM)) {
                    lossless = "intrinsic-compression";
                } else if (kind == ImageFormat.JPEG_XL || (!hdr && (kind == ImageFormat.WEBP ||
                    kind == ImageFormat.AVIF || kind == ImageFormat.HEIF ||
                    kind == ImageFormat.JPEG_2000 || kind == ImageFormat.JPEG_2000_CODESTREAM || kind == ImageFormat.JPEG))) {
                    lossless = "selectable";
                }
            }
            mode.set_string_member ("lossless", lossless);
            if (kind == ImageFormat.BMP && implemented) {
                mode.set_boolean_member ("rgb565-lossy", true);
            }
            if (kind == ImageFormat.ICNS && implemented) {
                mode.set_boolean_member ("mono-binary-samples-only", true);
                mode.set_boolean_member ("indexed-fixed-palette-only", true);
                mode.set_boolean_member ("indexed-mini-binary-alpha", true);
            }
            if ((kind == ImageFormat.BMP || kind == ImageFormat.ICO) && implemented) {
                mode.set_boolean_member ("indexed-exact-palette-only", true);
                mode.set_boolean_member ("indexed-binary-alpha", kind == ImageFormat.ICO);
            }
            if ((kind == ImageFormat.DDS || kind == ImageFormat.KTX ||
                kind == ImageFormat.KTX2) && implemented) {
                mode.set_boolean_member ("block-compression-lossy", true);
                mode.set_boolean_member ("bc1-continuous-alpha", false);
                mode.set_int_member ("bc2-alpha-bits", 4);
                mode.set_boolean_member ("bc3-continuous-alpha", true);
            }
            var compression = new Json.Array ();
            if (implemented) {
                foreach (var option in hdr && (EncoderLayouts.supports_advanced_textures (this) || kind == ImageFormat.ASTC) ?
                    EncoderLayouts.hdr_texture_compressions (this) : EncoderLayouts.compression_options (this)) {
                    compression.add_string_element (option);
                }
            }
            if (!hdr && implemented) {
                foreach (var selector in EncoderLayouts.astc_sdr_compressions (this)) {
                    compression.add_string_element (selector);
                }
            }
            mode.set_array_member ("compression-options", compression);
            if (kind == ImageFormat.KTX2) {
                mode.set_boolean_member ("level-supercompression", available);
            }
            if (EncoderLayouts.supports_advanced_textures (this)) {
                mode.set_boolean_member ("advanced-still-textures", available);
                mode.set_string_member ("bptc-decoder-scope", hdr ? "bc6h-mode11" : "bc7-mode6");
                if (hdr) {
                    mode.set_boolean_member ("half-float-quantized", true);
                    mode.set_boolean_member ("bc6h-alpha", false);
                    mode.set_boolean_member ("hdr-astc", kind == ImageFormat.KTX2 && available);
                }
            }
            mode.set_boolean_member ("gain-map", hdr && uses_gain_map ());
            mode.set_boolean_member ("continuous-alpha", implemented && supports_alpha (hdr));
            mode.set_string_member ("sample-type", !implemented ? "none" :
                hdr && uses_gain_map () ? "codec-defined" :
                kind == ImageFormat.RADIANCE_HDR ? "rgbe" : hdr && kind == ImageFormat.PNG ?
                "unsigned-integer" : hdr ? "float" :
                (kind == ImageFormat.GIF || kind == ImageFormat.XPM) ? "palette" :
                kind == ImageFormat.ASTC ? "block-compressed" : "unsigned-integer");
            var profile_choices = new Json.Array ();
            if (implemented) {
                foreach (var profile in profiles (hdr)) {
                    profile_choices.add_string_element (profile.token ());
                }
            }
            mode.set_array_member ("profiles", profile_choices);
            if (uses_fixed_profile () || (hdr && kind == ImageFormat.PNG)) {
                mode.set_string_member ("metadata", "remove-all");
            }
            mode.set_int_member ("automatic-bit-depth", kind == ImageFormat.JPEG ? 8 : selectable_depths.length > 0 ?
                selectable_depths[selectable_depths.length - 1] : 0);
            return mode;
        }
#endif

#if !WORKER_PROCESS
        /** Builds a public catalog entry from verified installation flags. */
        internal Json.Object describe (bool sdr_available, bool hdr_available,
                                       bool animation_available, bool direct_available,
                                       bool multipage_available = false,
                                       bool incremental_available = false,
                                       bool extended_hdr_available = false,
                                       bool source_metadata_available = false,
                                       bool extended_sequence_hdr_available = false,
                                       bool heif_static_hdr_available = false,
                                       bool jxl_gain_map_available = false,
                                       bool jxl_profiles_available = false,
                                       bool jxl_hlg_available = false,
                                       bool png_gain_map_available = false,
                                       bool tiff_static_hdr_available = false) {
            var entry = new Json.Object ();
            entry.set_string_member ("id", id);
            entry.set_string_member ("extension", extension);
            entry.set_string_member ("mime-type", mime);
            var alternate = new Json.Array ();
            foreach (var alias in aliases) {
                alternate.add_string_element (alias);
            }
            entry.set_array_member ("aliases", alternate);
            var still = describe_mode (false, sdr_available);
            if (kind == ImageFormat.ICNS) {
                var sizes = new Json.Array ();
                foreach (var size in new int[] { 16, 32, 48, 64, 128, 256, 512, 1024 }) {
                    sizes.add_int_element (size);
                }
                still.set_array_member ("square-icon-sizes", sizes);
            }
            if (kind == ImageFormat.PSD || kind == ImageFormat.PSB) {
                still.set_string_member ("document-mode", "flattened-composite");
            }
            if (kind == ImageFormat.KTX || kind == ImageFormat.KTX2 || kind == ImageFormat.ASTC) {
                still.set_string_member ("texture-mode", "2d-single-level");
            }
            entry.set_object_member ("sdr", still);
            entry.set_object_member ("hdr", describe_mode (true, hdr_available));
            var representations = new Json.Object ();
            if (supports_direct_hdr ()) {
                foreach (var mode in new string[] { "pq", "hlg" }) {
                    var details = new Json.Object ();
                    details.set_boolean_member ("available", direct_available);
                    details.set_boolean_member ("required-baseline", true);
                    details.set_boolean_member ("continuous-alpha", true);
                    details.set_boolean_member ("lossless-selectable", kind == ImageFormat.JPEG_XL);
                    details.set_boolean_member ("intrinsically-lossless", kind == ImageFormat.PNG ||
                        kind == ImageFormat.TIFF);
                    details.set_boolean_member ("source-mastering-retention", direct_available &&
                        source_metadata_available && (kind == ImageFormat.PNG ||
                        (kind == ImageFormat.TIFF && tiff_static_hdr_available) ||
                        (heif_static_hdr_available && (kind == ImageFormat.HEIF ||
                            kind == ImageFormat.AVIF))));
                    details.set_boolean_member ("static-hdr-metadata", direct_available &&
                        extended_hdr_available && (kind == ImageFormat.PNG ||
                        (kind == ImageFormat.TIFF && tiff_static_hdr_available) ||
                        (heif_static_hdr_available && (kind == ImageFormat.HEIF ||
                            kind == ImageFormat.AVIF))));
                    details.set_boolean_member ("hlg-peak-cap-selectable", direct_available &&
                        extended_hdr_available && mode == "hlg");
                    var policies = new Json.Array ();
                    foreach (var policy in extended_hdr_available && direct_available ?
                        new string[] { "reject", "clip", "compress" } : new string[] { "reject" }) {
                        policies.add_string_element (policy);
                    }
                    details.set_array_member ("gamut-policies", policies);
                    details.set_boolean_member ("quality-selectable",
                        kind != ImageFormat.PNG && kind != ImageFormat.TIFF);
                    details.set_string_member ("metadata", "remove-all");
                    details.set_string_member ("profile", "rec2020");
                    details.set_int_member ("default-reference-white-nits", WorkingColor.REFERENCE_WHITE_NITS);
                    details.set_int_member ("default-peak-nits", mode == "hlg" ? 1000 : 10000);
                    var depths = new Json.Array ();
                    foreach (var depth in direct_depths ()) {
                        depths.add_int_element (depth);
                    }
                    details.set_array_member ("bit-depths", depths);
                    representations.set_object_member (mode, details);
                }
            }
            if (uses_gain_map ()) {
                representations.set_object_member ("gain-map", describe_mode (true, hdr_available));
            } else if (supports_hdr () && kind != ImageFormat.PNG) {
                representations.set_object_member ("linear", describe_mode (true, hdr_available));
            }
            if (kind == ImageFormat.JPEG_XL || kind == ImageFormat.PNG) {
                foreach (var mode in new string[] { "gain-map", "gain-map-hdr-base",
                    "gain-map-rgb", "gain-map-hdr-base-rgb", "gain-map-hlg-base",
                    "gain-map-hlg-base-rgb" }) {
                    var legacy = mode == "gain-map";
                    var hlg = mode == "gain-map-hlg-base" || mode == "gain-map-hlg-base-rgb";
                    var backward = mode == "gain-map-hdr-base" || mode == "gain-map-hdr-base-rgb";
                    var rgb = mode == "gain-map-rgb" || mode == "gain-map-hdr-base-rgb" ||
                        mode == "gain-map-hlg-base-rgb";
                    var gain = new Json.Object ();
                    gain.set_boolean_member ("available", kind == ImageFormat.PNG ?
                        png_gain_map_available : jxl_gain_map_available &&
                        (hlg ? jxl_hlg_available : legacy || jxl_profiles_available));
                    gain.set_boolean_member ("required-baseline", kind == ImageFormat.PNG || legacy);
                    gain.set_boolean_member ("continuous-alpha", true);
                    gain.set_boolean_member ("quality-selectable", false);
                    gain.set_boolean_member ("lossless-selectable", false);
                    gain.set_string_member ("metadata", "remove-all");
                    gain.set_string_member ("profile", hlg ? "rec2020" : "srgb");
                    gain.set_string_member ("sample-type", "codec-defined");
                    gain.set_string_member ("base-transfer", hlg ? "hlg" : backward ? "pq" : "srgb");
                    gain.set_int_member ("gain-map-channels", rgb ? 3 : 1);
                    gain.set_int_member ("automatic-bit-depth", 0);
                    gain.set_array_member ("bit-depths", new Json.Array ());
                    representations.set_object_member (mode, gain);
                }
            }
            entry.set_object_member ("hdr-representations", representations);
            var animation = new Json.Object ();
            animation.set_boolean_member ("implemented", supports_animation ());
            animation.set_boolean_member ("available", animation_available);
            animation.set_boolean_member ("required-baseline", supports_animation ());
            if (supports_animation ()) {
                animation.set_int_member ("max-frames", incremental_available ?
                    sequence_image_limit () : MAX_SEQUENCE_IMAGES);
                animation.set_int_member ("max-frame-pixels", animation_frame_pixel_limit ());
                animation.set_int_member ("max-total-pixels", incremental_available ?
                    sequence_pixel_limit () : MAX_ANIMATION_PIXELS);
                animation.set_int_member ("max-staging-bytes", incremental_available ?
                    sequence_byte_limit () : MAX_ANIMATION_BYTES);
                animation.set_boolean_member ("incremental-output", incremental_available &&
                    supports_incremental_output ());
                animation.set_int_member ("delay-quantum-ms", kind == ImageFormat.PNG ? 0 :
                    kind == ImageFormat.GIF ? 10 : 1);
                animation.set_boolean_member ("rational-delays", kind == ImageFormat.PNG);
                animation.set_string_member ("profile", "srgb");
                var sequence_profiles = new Json.Array ();
                foreach (var profile in sequence_sdr_profiles (false)) {
                    sequence_profiles.add_string_element (profile.token ());
                }
                animation.set_array_member ("sdr-profiles", sequence_profiles);
                animation.set_boolean_member ("direct-hdr", supports_direct_hdr ());
                animation.set_boolean_member ("direct-hdr-available", supports_direct_hdr () &&
                    direct_available && animation_available &&
                    (kind != ImageFormat.JPEG_XL || extended_sequence_hdr_available));
                animation.set_boolean_member ("extended-hdr-policies", direct_available &&
                    animation_available && extended_sequence_hdr_available);
                var depths = new Json.Array ();
                foreach (var depth in sdr_depths) {
                    depths.add_int_element (depth);
                }
                animation.set_array_member ("sdr-bit-depths", depths);
                if (supports_direct_hdr ()) {
                    var hdr_depths = new Json.Array ();
                    foreach (var depth in direct_depths ()) {
                        hdr_depths.add_int_element (depth);
                    }
                    animation.set_array_member ("hdr-bit-depths", hdr_depths);
                }
                animation.set_string_member ("metadata", "remove-all");
            }
            entry.set_object_member ("animation", animation);
            var multipage = new Json.Object ();
            multipage.set_boolean_member ("implemented", supports_multipage ());
            multipage.set_boolean_member ("available", multipage_available);
            multipage.set_boolean_member ("required-baseline", supports_multipage ());
            if (supports_multipage ()) {
                multipage.set_int_member ("max-pages", incremental_available ?
                    (kind == ImageFormat.ICNS ? 7 : sequence_image_limit ()) : MAX_SEQUENCE_IMAGES);
                multipage.set_int_member ("max-total-pixels", incremental_available ?
                    sequence_pixel_limit () : MAX_ANIMATION_PIXELS);
                multipage.set_int_member ("max-staging-bytes", incremental_available ?
                    sequence_byte_limit () : MAX_ANIMATION_BYTES);
                multipage.set_boolean_member ("incremental-output", incremental_available &&
                    kind in new ImageFormat[] { ImageFormat.TIFF, ImageFormat.ICO,
                        ImageFormat.ICNS, ImageFormat.KTX, ImageFormat.KTX2, ImageFormat.DDS });
                multipage.set_boolean_member ("variable-page-size", variable_page_size ());
                var page_profiles = new Json.Array ();
                foreach (var profile in sequence_sdr_profiles (true)) {
                    page_profiles.add_string_element (profile.token ());
                }
                multipage.set_array_member ("sdr-profiles", page_profiles);
                multipage.set_boolean_member ("sdr-available",
                    multipage_available && sdr_available);
                multipage.set_boolean_member ("hdr-available", multipage_available &&
                    (kind == ImageFormat.TIFF || kind == ImageFormat.OPEN_EXR ? hdr_available :
                        (kind == ImageFormat.HEIF || kind == ImageFormat.AVIF) &&
                            direct_available));
                multipage.set_boolean_member ("direct-hdr-available", multipage_available &&
                    direct_available && (kind == ImageFormat.TIFF ? extended_sequence_hdr_available :
                        kind == ImageFormat.HEIF || kind == ImageFormat.AVIF));
                if (kind == ImageFormat.TIFF) {
                    multipage.set_boolean_member ("extended-hdr-policies", multipage_available &&
                        direct_available && extended_sequence_hdr_available);
                }
                multipage.set_string_member ("metadata", "remove-all");
                multipage.set_boolean_member ("page-metadata-retention",
                    source_metadata_available && multipage_available && kind == ImageFormat.TIFF);
            }
            entry.set_object_member ("multipage", multipage);
            // TurboJPEG is a mandatory dependency of the worker.
            entry.set_boolean_member ("lossless-jpeg-transform", kind == ImageFormat.JPEG);
            return entry;
        }
#endif

#if WORKER_PROCESS
        /** Maps gain-map families to the native JPEG, HEIF and AVIF container identifiers. */
        internal int gain_map_container () {
            return kind == ImageFormat.ULTRA_HDR_JPEG ? 0 : kind == ImageFormat.HEIF ? 1 : 2;
        }

        /** Checks the actual worker encoder dependency for the selected output mode. */
        internal bool available (bool hdr, string? identifier = null) {
            if (uses_raster_adapter ()) {
                return hdr ? (EncoderLayouts.supports_advanced_textures (this) || kind == ImageFormat.ASTC) :
                    ImageNative.raster_available (id);
            }
            if (uses_portable_writer ()) {
                return (hdr ? hdr_depths.length > 0 : sdr_depths.length > 0) &&
                    ImageNative.portable_available (id);
            }
            if (!hdr) {
                return sdr_depths.length > 0 && ImageNative.encoder_available (identifier ?? id);
            }
            if (kind == ImageFormat.PNG) {
                return ImageNative.direct_hdr_available (id);
            }
            if (uses_gain_map ()) {
                return ImageNative.gain_map_encoder_available (gain_map_container ());
            }
            if (kind == ImageFormat.OPEN_EXR || kind == ImageFormat.JPEG_XL) {
                return true; // Native encoders are mandatory build dependencies.
            }
            return kind == ImageFormat.TIFF && ImageNative.encoder_available (identifier ?? id);
        }

        /** Checks the selected representation, not the legacy aggregate HDR flag. */
        private bool available_for (EncoderSettings options, bool hdr) {
            if (hdr && is_png_gain_map (options)) {
                return true;
            }
            if (hdr && is_jxl_gain_map (options)) {
                return ImageNative.jxl_gain_map_available ();
            }
            if (hdr && is_direct_hdr (options)) {
                return supports_direct_hdr () && ImageNative.direct_hdr_available (id);
            }
            return available (hdr, options.format);
        }

        /** Checks availability before opening source pixels; coefficient JPEG is separate. */
        internal void validate_installed (EncoderSettings options) throws Error {
            if (kind == ImageFormat.TIFF && EncoderLayouts.uses_precision_layout (this, options) &&
                !ImageNative.encoder_available ("tiff-deflate")) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF sample layout is unavailable");
            }
            if (kind == ImageFormat.TIFF && options.compression in
                new string[] { "packbits", "zstd" } &&
                !ImageNative.encoder_available ("tiff-" + options.compression)) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF compression is unavailable");
            }
            if (is_coefficient_export (options)) {
                return;
            }
            if (options.range_mode () == ExportRangeMode.PRESERVE) {
                if ((accepts_mode (options, false) && available_for (options, false)) ||
                    (accepts_mode (options, true) && available_for (options, true))) {
                    return;
                }
            } else if (available_for (options, options.output_hdr (false))) {
                return;
            }
            throw new ImageError.CODEC_MISSING (_("The selected encoder is not installed."));
        }

        /** Serializes only worker installation facts; Core owns the public catalog schema. */
        internal static string availability_json () {
            var entries = new Json.Array ();
            foreach (var format in all ()) {
                var entry = new Json.Object ();
                entry.set_string_member ("id", format.id);
                entry.set_boolean_member ("sdr", format.available (false));
                entry.set_boolean_member ("hdr", format.available (true));
                entry.set_boolean_member ("direct-hdr", format.supports_direct_hdr () &&
                    ImageNative.direct_hdr_available (format.id));
                entry.set_boolean_member ("animation", format.supports_animation () &&
                    format.available (false) &&
                    ImageNative.animation_encoder_available (format.id));
                entry.set_boolean_member ("multipage", format.kind == ImageFormat.TIFF ?
                    format.available (false) &&
                        ImageNative.animation_encoder_available (format.id) :
                    format.uses_collection_writer () &&
                    ImageNative.collection_available (format.id) &&
                    (format.available (false) || format.available (true)));
                entries.add_object_element (entry);
            }
            var root = new Json.Object ();
            root.set_int_member ("version", 1);
            root.set_boolean_member ("incremental-sequence", true);
            root.set_boolean_member ("ktx2-collection-zlib",
                ImageNative.collection_available ("ktx2-zlib"));
            root.set_boolean_member ("ktx2-zstd", ImageNative.collection_available ("ktx2-zstd"));
            root.set_boolean_member ("advanced-still-textures", true);
            root.set_boolean_member ("bptc-all-mode-decode", true);
            root.set_boolean_member ("advanced-texture-collections",
                ImageNative.collection_available ("advanced-dds-array-none") &&
                ImageNative.collection_available ("advanced-ktx-array-bc7-mode6") &&
                ImageNative.collection_available ("advanced-ktx2-array-none"));
            root.set_boolean_member ("bc-data-textures", true);
            root.set_boolean_member ("bc-signed-textures", true);
            root.set_boolean_member ("generated-mipmaps", false);
            root.set_boolean_member ("priority2-parity-closure",
                ImageNative.collection_available ("advanced-ktx2-array-bc7-linear"));
            root.set_boolean_member ("priority2-advanced-profiles", true);
            root.set_boolean_member ("priority2-specialist-layouts", true);
            root.set_boolean_member ("priority2-final-layouts", true);
            root.set_boolean_member ("generated-bc-mipmaps", false);
            root.set_boolean_member ("jp2-lossy-precision-layouts",
                ImageNative.encoder_available ("jp2") && ImageNative.encoder_available ("j2k"));
            root.set_boolean_member ("jp2-precision-layouts", ImageNative.encoder_available ("jp2") &&
                ImageNative.encoder_available ("j2k"));
            root.set_boolean_member ("tiff-linear-gray-layouts",
                ImageNative.encoder_available ("tiff-deflate"));
            root.set_boolean_member ("tiff-collection-layouts",
                ImageNative.encoder_available ("tiff-deflate") &&
                ImageNative.animation_encoder_available ("tiff"));
            root.set_boolean_member ("tiff-linear-sample-layouts",
                ImageNative.encoder_available ("tiff-deflate"));
            root.set_boolean_member ("tiff-sample-layouts", ImageNative.encoder_available ("tiff-deflate"));
            root.set_boolean_member ("bmp-bitfield-variants", ImageNative.raster_available ("bmp-rgb555") &&
                ImageNative.raster_available ("bmp-bgra"));
            root.set_boolean_member ("pam-gray", ImageNative.raster_available ("pam-grayscale") &&
                ImageNative.raster_available ("pam-grayscale-alpha"));
            root.set_boolean_member ("ktx2-bc-supercompression",
                ImageNative.collection_available ("ktx2-bc1-zlib") &&
                ImageNative.collection_available ("ktx2-bc3-zstd") &&
                ImageNative.collection_available ("ktx2-bc5-snorm-zstd"));
            root.set_boolean_member ("tiff-packbits", ImageNative.encoder_available ("tiff-packbits"));
            root.set_boolean_member ("tiff-zstd", ImageNative.encoder_available ("tiff-zstd"));
            root.set_boolean_member ("ktx2-bc", ImageNative.raster_available ("ktx2-bc1") &&
                ImageNative.raster_available ("ktx2-bc2") &&
                ImageNative.raster_available ("ktx2-bc3") &&
                ImageNative.collection_available ("ktx2-bc1") &&
                ImageNative.collection_available ("ktx2-bc2") &&
                ImageNative.collection_available ("ktx2-bc3"));
            root.set_boolean_member ("ktx-bc", ImageNative.collection_available ("ktx-bc1") &&
                ImageNative.collection_available ("ktx-bc2") &&
                ImageNative.collection_available ("ktx-bc3"));
            root.set_boolean_member ("dds-bc2", ImageNative.raster_available ("dds-bc2"));
            root.set_boolean_member ("dds-bc-collections",
                ImageNative.collection_available ("dds-bc1") &&
                ImageNative.collection_available ("dds-bc2") &&
                ImageNative.collection_available ("dds-bc3"));
            root.set_boolean_member ("icns-indexed", ImageNative.raster_available ("icns-indexed4") &&
                ImageNative.raster_available ("icns-indexed8"));
            root.set_boolean_member ("icns-jp2", ImageNative.raster_available ("icns-jp2"));
            root.set_boolean_member ("legacy-icon-variants", true);
            root.set_boolean_member ("bmp-rle", ImageNative.raster_available ("bmp-rle4") &&
                ImageNative.raster_available ("bmp-rle8"));
            root.set_boolean_member ("bmp-rgb565", true);
            root.set_boolean_member ("indexed-bitmap-variants",
                ImageNative.raster_available ("bmp-indexed8") &&
                ImageNative.raster_available ("ico-indexed8"));
            root.set_boolean_member ("apng-range", true);
            root.set_boolean_member ("source-metadata", true);
            root.set_boolean_member ("extended-hdr", true);
            root.set_boolean_member ("sequence-descriptive-metadata", true);
            root.set_boolean_member ("webp-animation-metadata", true);
            root.set_boolean_member ("measured-hdr-light", true);
            root.set_boolean_member ("measured-hdr-items", true);
            root.set_boolean_member ("heif-static-hdr", true);
            root.set_boolean_member ("tiff-icc-static-hdr", true);
            root.set_boolean_member ("extended-sequence-hdr", true);
            root.set_boolean_member ("apng-static-hdr", true);
            root.set_boolean_member ("avif-sequence-content-light",
                ImageNative.avif_sequence_hdr_available ());
            root.set_boolean_member ("avif-sequence-frame-hdr", ImageNative.avif_sequence_hdr_available ());
            root.set_boolean_member ("apng-source-mastering", true);
            root.set_boolean_member ("heif-collection-static-hdr", true);
            root.set_boolean_member ("heif-sequence-static-hdr",
                ImageNative.animation_encoder_available ("heif"));
            root.set_boolean_member ("png-gain-map", true);
            root.set_boolean_member ("png-gain-map-pair", false);
            root.set_boolean_member ("png-gain-map-pair-primaries", false);

            root.set_boolean_member ("png-gain-map-pair-icc", false);
            root.set_boolean_member ("png-gain-map-pair-icc-hdr", false);
            root.set_boolean_member ("uhdr-gain-map-pair", false);
            root.set_boolean_member ("heif-gain-map-pair", false);
            root.set_boolean_member ("avif-gain-map-pair", false);
            root.set_boolean_member ("uhdr-gain-map-pair-primaries", false);
            root.set_boolean_member ("heif-gain-map-pair-primaries", false);
            root.set_boolean_member ("avif-gain-map-pair-primaries", false);
            root.set_boolean_member ("jxl-gain-map", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-profiles",
                ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-hlg", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-pair", false);
            root.set_boolean_member ("jxl-gain-map-pair-primaries", false);
            root.set_boolean_member ("jxl-gain-map-pair-icc", false);
            root.set_boolean_member ("jxl-gain-map-pair-icc-hdr", false);
            root.set_array_member ("encoders", entries);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (root);
            return Json.to_string (node, false);
        }
#endif
    }
}
