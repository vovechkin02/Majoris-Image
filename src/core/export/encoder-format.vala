namespace ImageKit {
    /** Identifies the implemented encoder paths independently of file aliases. */
    internal enum EncoderKind {
        JPEG, PNG, TIFF, WEBP, AVIF, HEIF, JXL, EXR, UHDR, GIF, JP2, BMP, ICO, QOI, TGA, DDS, PBM, PGM, PPM, RADIANCE, PFM,
        PAM, PCX, XBM, XPM, ICNS, WBMP, FARBFELD, PSD, PSB, KTX, KTX2, ASTC, J2K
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

        /** Stable identifier accepted by ExportOptions.format. */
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
        internal EncoderKind kind;

        /** Creates a descriptor for an implemented still-image encoder. */
        private EncoderFormat (string id, string extension, string mime, EncoderKind kind,
                               string[] aliases, int[] sdr_depths, int[] hdr_depths) {
            this.id = id;
            this.extension = extension;
            this.mime = mime;
            this.kind = kind;
            this.aliases = aliases;
            this.sdr_depths = sdr_depths;
            this.hdr_depths = hdr_depths;
        }

        /** Returns the supported format families in stable catalog order. */
        internal static EncoderFormat[] all () {
            var jpeg = new EncoderFormat ("jpeg", "jpg", "image/jpeg", EncoderKind.JPEG,
                { "jpg" }, { 8, 12, 16 }, {});
            var png = new EncoderFormat ("png", "png", "image/png", EncoderKind.PNG,
                {}, { 8, 16 }, { 16 });
            var tiff = new EncoderFormat ("tiff", "tiff", "image/tiff", EncoderKind.TIFF,
                { "tif" }, { 8, 16 }, { 32 });
            var webp = new EncoderFormat ("webp", "webp", "image/webp", EncoderKind.WEBP,
                {}, { 8 }, {});
            var avif = new EncoderFormat ("avif", "avif", "image/avif", EncoderKind.AVIF,
                {}, { 8, 10, 12 }, {});
            var heif = new EncoderFormat ("heif", "heif", "image/heif", EncoderKind.HEIF,
                { "heic" }, { 8, 10, 12 }, {});
            var jxl = new EncoderFormat ("jxl", "jxl", "image/jxl", EncoderKind.JXL,
                {}, { 8, 16 }, { 16, 32 });
            var exr = new EncoderFormat ("exr", "exr", "image/x-exr", EncoderKind.EXR,
                {}, {}, { 16, 32 });
            var uhdr = new EncoderFormat ("uhdr", "jpg", "image/jpeg", EncoderKind.UHDR,
                {}, {}, {});
            var gif = new EncoderFormat ("gif", "gif", "image/gif", EncoderKind.GIF,
                {}, { 8 }, {});
            var jp2 = new EncoderFormat ("jp2", "jp2", "image/jp2", EncoderKind.JP2,
                {}, { 8, 10, 12, 16 }, {});
            var bmp = new EncoderFormat ("bmp", "bmp", "image/bmp", EncoderKind.BMP,
                {}, { 8 }, {});
            var ico = new EncoderFormat ("ico", "ico", "image/vnd.microsoft.icon", EncoderKind.ICO,
                {}, { 8 }, {});
            var qoi = new EncoderFormat ("qoi", "qoi", "image/qoi", EncoderKind.QOI,
                {}, { 8 }, {});
            var tga = new EncoderFormat ("tga", "tga", "image/x-tga", EncoderKind.TGA,
                {}, { 8 }, {});
            var dds = new EncoderFormat ("dds", "dds", "image/vnd-ms.dds", EncoderKind.DDS,
                {}, { 8 }, { 16, 32 });
            var pbm = new EncoderFormat ("pbm", "pbm", "image/x-portable-bitmap", EncoderKind.PBM,
                {}, { 1 }, {});
            var pgm = new EncoderFormat ("pgm", "pgm", "image/x-portable-graymap", EncoderKind.PGM,
                {}, { 8, 16 }, {});
            var ppm = new EncoderFormat ("ppm", "ppm", "image/x-portable-pixmap", EncoderKind.PPM,
                { "pnm" }, { 8, 16 }, {});
            var radiance = new EncoderFormat ("hdr", "hdr", "image/vnd.radiance",
                EncoderKind.RADIANCE, { "rgbe" }, {}, { 32 });
            var pfm = new EncoderFormat ("pfm", "pfm", "image/x-portable-floatmap", EncoderKind.PFM,
                {}, {}, { 32 });
            var pam = new EncoderFormat ("pam", "pam", "image/x-portable-arbitrarymap",
                EncoderKind.PAM, {}, { 8, 16 }, {});
            var pcx = new EncoderFormat ("pcx", "pcx", "image/x-pcx",
                EncoderKind.PCX, {}, { 8 }, {});
            var xbm = new EncoderFormat ("xbm", "xbm", "image/x-xbitmap",
                EncoderKind.XBM, {}, { 1 }, {});
            var xpm = new EncoderFormat ("xpm", "xpm", "image/x-xpixmap",
                EncoderKind.XPM, {}, { 8 }, {});
            var icns = new EncoderFormat ("icns", "icns", "image/x-icns",
                EncoderKind.ICNS, {}, { 8 }, {});
            var wbmp = new EncoderFormat ("wbmp", "wbmp", "image/vnd.wap.wbmp",
                EncoderKind.WBMP, {}, { 1 }, {});
            var farbfeld = new EncoderFormat ("farbfeld", "ff", "image/x-farbfeld",
                EncoderKind.FARBFELD, { "ff" }, { 16 }, {});
            var psd = new EncoderFormat ("psd", "psd", "image/vnd.adobe.photoshop",
                EncoderKind.PSD, {}, { 8, 16 }, {});
            var psb = new EncoderFormat ("psb", "psb", "image/x-photoshop-large",
                EncoderKind.PSB, {}, { 8, 16 }, {});
            var ktx = new EncoderFormat ("ktx", "ktx", "image/ktx",
                EncoderKind.KTX, {}, { 8 }, { 16, 32 });
            var ktx2 = new EncoderFormat ("ktx2", "ktx2", "image/ktx2",
                EncoderKind.KTX2, {}, { 8 }, { 16, 32 });
            var astc = new EncoderFormat ("astc", "astc", "image/astc",
                EncoderKind.ASTC, {}, { 8 }, { 16 });
            var j2k = new EncoderFormat ("j2k", "j2k", "image/x-jp2-codestream",
                EncoderKind.J2K, {}, { 8, 10, 12, 16 }, {});
            return { jpeg, png, tiff, webp, avif, heif, jxl, exr, uhdr, gif, jp2,
                bmp, ico, qoi, tga, dds, pbm, pgm, ppm, radiance, pfm, pam, pcx, xbm, xpm,
                icns, wbmp, farbfeld, psd, psb, ktx, ktx2, astc, j2k };
        }

        /** Resolves a supported format or alias without consulting runtime codec plugins. */
        internal static EncoderFormat lookup (string id) throws Error {
            foreach (var format in all ()) {
                if (format.id == id || id in format.aliases) {
                    return format;
                }
            }
            throw new ImageError.EXPORT (_("Invalid export options."));
        }

        /** Identifies encoders with a timed-image output path. */
        internal bool supports_animation () {
            return kind in new EncoderKind[] { EncoderKind.GIF, EncoderKind.WEBP,
                EncoderKind.PNG, EncoderKind.AVIF, EncoderKind.JXL, EncoderKind.HEIF };
        }

        /** Identifies independent image containers, distinct from animation modes. */
        internal bool supports_multipage () {
            return kind in new EncoderKind[] { EncoderKind.TIFF, EncoderKind.ICO,
                EncoderKind.ICNS, EncoderKind.HEIF, EncoderKind.AVIF, EncoderKind.EXR,
                EncoderKind.DDS, EncoderKind.KTX, EncoderKind.KTX2 };
        }

        /** Identifies collections that use the new untimed worker operation. */
        internal bool uses_collection_writer () {
            return supports_multipage () && kind != EncoderKind.TIFF;
        }

        /** Identifies collections whose file format permits independently sized images. */
        internal bool variable_page_size () {
            return kind in new EncoderKind[] { EncoderKind.TIFF, EncoderKind.ICO,
                EncoderKind.ICNS, EncoderKind.HEIF, EncoderKind.AVIF };
        }

        /** Resolves outer KTX2 level compression independently of the payload codec. */
        internal string texture_outer_compression (ExportOptions options) {
            if (kind != EncoderKind.KTX2 || options.compression.contains ("basis-")) {
                return "";
            }
            return options.compression.has_suffix ("-zstd") ? "-zstd" :
                options.compression.has_suffix ("-zlib") ? "-zlib" : "";
        }

        /** Returns the selector before optional lossless level compression. */
        internal string texture_selector_without_outer (ExportOptions options) {
            var suffix = texture_outer_compression (options);
            return suffix == "" ? options.compression :
                options.compression.substring (0, options.compression.length - suffix.length);
        }

        /** Returns the geometry selector for a supported texture layout, or an empty string. */
        internal string texture_layout_name (ExportOptions options) {
            if (!(kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX,
                EncoderKind.KTX2 })) {
                return "";
            }
            var token = texture_selector_without_outer (options);
            foreach (var layout in new string[] { "cubemap", "mip-chain", "cube-mip-chain",
                "cube-array", "mip-array", "cube-array-mip-chain" }) {
                if (token == layout || token == layout + "-none") {
                    return layout;
                }
                foreach (var block in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm", "bc7-mode6", "bc7-balanced", "bc7-linear" }) {
                    if (token == layout + "-" + block) {
                        return layout;
                    }
                }
                foreach (var block in astc_sdr_compressions ()) {
                    if (token == layout + "-" + block) {
                        return layout;
                    }
                }
                if (kind == EncoderKind.KTX2) {
                    foreach (var block in new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" }) {
                        if (token == layout + "-" + block) {
                            return layout;
                        }
                    }
                }
                foreach (var block in hdr_texture_compressions ()) {
                    if (block != "none" && token == layout + "-" + block) {
                        return layout;
                    }
                }
            }
            return "";
        }

        /** Recognizes bounded canonical portable-image sample-grid selectors. */
        internal bool uses_portable_samples (ExportOptions options) {
            if (!(kind in new EncoderKind[] { EncoderKind.PGM, EncoderKind.PPM, EncoderKind.PAM })) {
                return false;
            }
            var token = options.compression;
            if (kind == EncoderKind.PAM && token in new string[] { "blackandwhite",
                "blackandwhite-alpha" }) {
                return true;
            }
            var prefix = token.has_prefix ("maxval-") ? "maxval-" :
                kind == EncoderKind.PAM && token.has_prefix ("gray-maxval-") ? "gray-maxval-" :
                kind == EncoderKind.PAM && token.has_prefix ("gray-alpha-maxval-") ?
                    "gray-alpha-maxval-" : "";
            if (prefix == "") {
                return false;
            }
            var number = token.substring (prefix.length);
            if (number.length == 0 || number.length > 5 || number[0] == '0') {
                return false;
            }
            for (var index = 0; index < number.length; index++) {
                if (number[index] < '0' || number[index] > '9') {
                    return false;
                }
            }
            return int.parse (number) <= 65535;
        }

        /** Identifies the explicit JPEG 2000 signed or subsampled component layouts. */
        internal bool uses_jp2_components (ExportOptions options) {
            return kind in new EncoderKind[] { EncoderKind.JP2, EncoderKind.J2K } &&
                options.compression in new string[] { "signed-rgb", "signed-gray", "ycbcr422", "ycbcr420" };
        }

        /** Identifies icon collections whose staging payload already contains the encoded icon. */
        internal bool uses_icon_collection_profile (ExportOptions options) {
            return (kind == EncoderKind.ICO && options.compression in new string[] { "dib",
                "indexed1", "indexed4", "indexed8" }) ||
                (kind == EncoderKind.ICNS && options.compression in new string[] { "mono", "jp2",
                    "indexed4", "indexed8" });
        }

        /** Gates the added sample and collection representations on the matching worker. */
        internal bool needs_final_layouts (ExportOptions options, bool pages = false) {
            return uses_portable_samples (options) || uses_jp2_components (options) ||
                (texture_outer_compression (options) != "" && supercompressed_block (options) == "") ||
                (pages && uses_icon_collection_profile (options)) ||
                (kind == EncoderKind.TIFF && is_direct_hdr (options) &&
                    options.compression in new string[] { "grayscale", "grayscale-alpha" });
        }

        /** Identifies explicit TIFF and JPEG 2000 sample layouts. */
        internal bool uses_precision_layout (ExportOptions options) {
            if (uses_portable_samples (options) || uses_jp2_components (options)) {
                return true;
            }
            if (kind == EncoderKind.TIFF) {
                return options.compression in new string[] { "grayscale", "grayscale-alpha",
                    "planar", "tiled" };
            }
            return (kind == EncoderKind.JP2 || kind == EncoderKind.J2K) &&
                (options.bit_depth == 10 || options.bit_depth == 12 ||
                 options.compression in new string[] { "grayscale", "grayscale-alpha", "rgba" });
        }

        /** Returns the component arrangement for a selected precision profile. */
        internal string precision_layout (ExportOptions options) {
            return uses_portable_samples (options) || uses_jp2_components (options) ||
                options.compression in new string[] { "grayscale", "grayscale-alpha", "rgba",
                    "planar", "tiled" } ? options.compression : "rgb";
        }

        /** Identifies generated mip-chain requests separately from explicit collections. */
        internal bool generates_mipmaps (ExportOptions options) {
            return kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX, EncoderKind.KTX2 } &&
                (options.compression == "generate-mipmaps" ||
                 options.compression.has_prefix ("generate-mipmaps-"));
        }

        /** Returns standardized two-dimensional ASTC footprints. */
        internal static string[] astc_footprints () {
            return { "4x4", "5x4", "5x5", "6x5", "6x6", "8x5", "8x6", "8x8",
                "10x5", "10x6", "10x8", "10x10", "12x10", "12x12" };
        }

        /** Returns explicit LDR ASTC selectors, excluding ambiguous raw linear output. */
        internal string[] astc_sdr_compressions () {
            string[] selectors = {};
            if (!(kind in new EncoderKind[] { EncoderKind.ASTC, EncoderKind.KTX, EncoderKind.KTX2 })) {
                return selectors;
            }
            foreach (var footprint in astc_footprints ()) {
                selectors += "astc-srgb-" + footprint;
                if (kind != EncoderKind.ASTC) {
                    selectors += "astc-linear-" + footprint;
                }
            }
            return selectors;
        }

        /** Recognizes explicit ASTC output and distinguishes it from the raw legacy default. */
        internal bool uses_astc_profile (ExportOptions options) {
            var block = texture_compression (options);
            return block in astc_sdr_compressions () ||
                ((kind == EncoderKind.ASTC || kind == EncoderKind.KTX2) &&
                    block.has_prefix ("astc-hdr-") && block in hdr_texture_compressions ());
        }

        /** Identifies the named-plane EXR selector, including invalid requests to be rejected. */
        internal bool uses_named_exr_channels (ExportOptions options) {
            return kind == EncoderKind.EXR && options.compression.has_prefix ("channels:");
        }

        /** Returns the number of unique bounded ASCII channel names or rejects the selector. */
        internal int named_exr_channel_count (ExportOptions options) throws Error {
            var names = options.compression.substring ("channels:".length).split (",");
            if (names.length < 2 || names.length > 16 || options.compression.length > 540) {
                throw new ImageError.EXPORT ("Invalid OpenEXR channel count");
            }
            for (var index = 0; index < names.length; index++) {
                if (!Regex.match_simple ("^[A-Za-z0-9_.]{1,32}\\z", names[index])) {
                    throw new ImageError.EXPORT ("Invalid OpenEXR channel name");
                }
                for (var previous = 0; previous < index; previous++) {
                    if (names[index] == names[previous]) {
                        throw new ImageError.EXPORT ("Duplicate OpenEXR channel name");
                    }
                }
            }
            if ("Y" in names ? ("R" in names || "G" in names || "B" in names) :
                !("R" in names && "G" in names && "B" in names)) {
                throw new ImageError.EXPORT ("OpenEXR named channels require RGB or Y display channels");
            }
            return names.length;
        }

        /** Identifies profiles requiring the channel authoring and linear BC7 generation. */
        internal bool needs_parity_closure (ExportOptions options) {
            return uses_named_exr_channels (options) ||
                (supports_advanced_textures () && texture_compression (options) == "bc7-linear");
        }

        /** Identifies selectors added by the advanced profile and EXR layout continuation. */
        internal bool needs_advanced_profiles (ExportOptions options) {
            return (uses_astc_profile (options) && (kind == EncoderKind.ASTC ||
                !is_hdr_texture_block (options))) ||
                (supports_advanced_textures () && texture_compression (options) in new string[] {
                    "bc7-balanced", "bc6h-ufloat-balanced", "bc6h-sfloat-balanced" }) ||
                (kind == EncoderKind.EXR &&
                options.compression in new string[] { "source-channels", "tiled-mipmaps", "tiled-ripmaps" });
        }

        /** Identifies the three containers that carry explicit advanced texture representations. */
        internal bool supports_advanced_textures () {
            return kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX, EncoderKind.KTX2 };
        }

        /** Lists the explicit linear HDR compression choices for this texture container. */
        private string[] hdr_texture_compressions () {
            if (kind == EncoderKind.ASTC) {
                string[] selectors = {};
                foreach (var footprint in astc_footprints ()) {
                    selectors += "astc-hdr-" + footprint;
                }
                return selectors;
            }
            if (kind == EncoderKind.KTX2) {
                return { "none", "bc6h-ufloat-mode11", "bc6h-sfloat-mode11",
                    "bc6h-ufloat-balanced", "bc6h-sfloat-balanced",
                    "astc-hdr-4x4", "astc-hdr-5x4", "astc-hdr-5x5", "astc-hdr-6x5",
                    "astc-hdr-6x6", "astc-hdr-8x5", "astc-hdr-8x6", "astc-hdr-8x8",
                    "astc-hdr-10x5", "astc-hdr-10x6", "astc-hdr-10x8", "astc-hdr-10x10",
                    "astc-hdr-12x10", "astc-hdr-12x12" };
            }
            return { "none", "bc6h-ufloat-mode11", "bc6h-sfloat-mode11",
                    "bc6h-ufloat-balanced", "bc6h-sfloat-balanced" };
        }

        /** Identifies block-compressed HDR texture choices, which consume half-float precision. */
        private bool is_hdr_texture_block (ExportOptions options) {
            var compression = texture_compression (options);
            return (supports_advanced_textures () || kind == EncoderKind.ASTC) && compression != "none" &&
                compression in hdr_texture_compressions ();
        }

        /** Identifies the ETC1S/UASTC Basis texture payload. */
        internal bool uses_basis (ExportOptions options) {
            return kind == EncoderKind.KTX2 && texture_compression (options) in
                new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" };
        }

        /** Identifies normalized advanced texture surfaces carried in an untimed collection. */
        internal bool uses_advanced_collection (ExportOptions options, bool hdr) {
            return supports_advanced_textures () && (hdr || uses_astc_profile (options) ||
                texture_compression (options) in new string[] { "bc7-mode6", "bc7-balanced", "bc7-linear" });
        }

        /** Builds the exact private collection mode from the chosen geometry and codec. */
        internal string advanced_collection_id (ExportOptions options) {
            var layout = texture_layout_name (options);
            return "advanced-" + id + "-" + (layout == "" ? "array" : layout) + "-" +
                texture_compression (options) + texture_outer_compression (options);
        }

        /** Identifies explicit collection-only GPU texture layouts. */
        internal bool is_texture_layout (ExportOptions options) {
            return texture_layout_name (options) != "";
        }

        /** Resolves an exact KTX2 block plus lossless supercompression option. */
        internal string supercompressed_block (ExportOptions options) {
            if (kind != EncoderKind.KTX2) {
                return "";
            }
            foreach (var block in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                "bc4-snorm", "bc5-snorm" }) {
                if (options.compression == block + "-zlib" ||
                    options.compression == block + "-zstd") {
                    return block;
                }
            }
            return "";
        }

        /** Returns the block codec independently of the selected texture geometry. */
        internal string texture_compression (ExportOptions options) {
            var token = texture_selector_without_outer (options);
            if (generates_mipmaps (options)) {
                return token == "generate-mipmaps" ? "none" :
                    token.substring ("generate-mipmaps-".length);
            }
            var layout = texture_layout_name (options);
            if (layout == "") {
                return token;
            }
            return token == layout ? "none" : token.substring (layout.length + 1);
        }

        /** Identifies layout modes that require a worker with the expanded writer. */
        internal bool is_extended_texture_layout (ExportOptions options) {
            return is_texture_layout (options) &&
                !(options.compression in new string[] { "cubemap", "mip-chain" });
        }

        /** Validates untimed collection policies before staging any selected images. */
        internal void validate_collection (ExportOptions options, bool source_hdr) throws Error {
            if (kind == EncoderKind.TIFF) {
                validate_animation (options, source_hdr);
                return;
            }
            options.validate ();
            var hdr = options.output_hdr (source_hdr);
            var items = kind == EncoderKind.HEIF || kind == EncoderKind.AVIF;
            string[] allowed_profiles = hdr ? (items ? new string[] { "source", "rec2020" } :
                new string[] { "source", "linear-srgb" }) : new string[] { "source", "srgb" };
            var advanced = uses_advanced_collection (options, hdr);
            var geometry = texture_layout_name (options);
            if ((options.measures_hdr_light () && !(items && hdr && is_direct_hdr (options))) ||
                !uses_collection_writer () || options.has_sequence_policy () ||
                (kind == EncoderKind.EXR && options.compression == "source-channels") ||
                generates_mipmaps (options) ||
                (geometry in new string[] { "mip-chain", "cube-mip-chain", "mip-array",
                    "cube-array-mip-chain" } &&
                    (options.width != 0 || options.height != 0 || options.scale != 1)) ||
                options.metadata != "remove-all" ||
                (!uses_icon_collection_profile (options) && options.compression in new string[] {
                    "generate-mipmaps", "dib", "mono", "jp2", "indexed1", "indexed4",
                    "indexed8", "rle4", "rle8" }) ||
                (options.compression in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" } &&
                    kind != EncoderKind.DDS && kind != EncoderKind.KTX &&
                    kind != EncoderKind.KTX2) ||
                ((kind == EncoderKind.DDS || kind == EncoderKind.KTX ||
                    kind == EncoderKind.KTX2) &&
                    texture_compression (options) == "bc1" &&
                    options.alpha_mode == "preserve") ||
                (options.compression in new string[] { "zlib", "zstd" } &&
                    kind != EncoderKind.KTX2) ||
                (options.requires_extended_hdr_protocol () && !(items && hdr &&
                    is_direct_hdr (options))) ||
                (options.retain_hdr_mastering && !(items && hdr && is_direct_hdr (options))) ||
                options.width > MAX_ANIMATION_EDGE || options.height > MAX_ANIMATION_EDGE ||
                (items && options.lossless) ||
                (hdr && !advanced && kind != EncoderKind.EXR && (!items || !is_direct_hdr (options))) ||
                (kind == EncoderKind.EXR && !hdr) ||
                !(options.profile in allowed_profiles)) {
                throw new ImageError.EXPORT ("Incompatible independent collection options");
            }
            resolve (options, source_hdr);
        }

        /** Identifies the new native sequence writer rather than the legacy strip saver. */
        internal bool uses_sequence_writer () {
            return kind == EncoderKind.PNG || kind == EncoderKind.AVIF ||
                kind == EncoderKind.TIFF || kind == EncoderKind.JXL || kind == EncoderKind.HEIF;
        }

        /** True only for writers that release each raster before accepting the next. */
        internal bool supports_incremental_output () {
            return kind == EncoderKind.PNG || kind == EncoderKind.TIFF;
        }

        /** Returns the safe range limit for this writer. */
        internal int sequence_image_limit () {
            return supports_incremental_output () ? MAX_INCREMENTAL_IMAGES : MAX_SEQUENCE_IMAGES;
        }

        /** Returns the native per-frame pixel limit for timed output. */
        internal int64 animation_frame_pixel_limit () {
            return kind == EncoderKind.HEIF ? MAX_HEIF_ANIMATION_FRAME_PIXELS :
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

        /** Validates a resolved sequence mode against the source range and format contract. */
        internal void validate_animation (ExportOptions options, bool source_hdr = false)
                                          throws Error {
            options.validate ();
            var hdr = options.output_hdr (source_hdr);
            var pages = kind == EncoderKind.TIFF;
            var direct = hdr && is_direct_hdr (options);
            string[] allowed_profiles = hdr ? (pages && !direct ?
                new string[] { "source", "linear-srgb" } :
                new string[] { "source", "rec2020" }) : new string[] { "source", "srgb" };
            if ((options.measures_hdr_light () && !pages && (kind != EncoderKind.HEIF &&
                kind != EncoderKind.AVIF && kind != EncoderKind.PNG)) ||
                (!supports_animation () && !pages) ||
                (uses_precision_layout (options) && !pages) ||
                (hdr && !pages && !supports_direct_hdr ()) ||
                (kind == EncoderKind.HEIF && options.lossless) ||
                (hdr && !pages && !is_direct_hdr (options)) ||
                !(options.profile in allowed_profiles) ||
                (options.metadata != "remove-all" && !(pages && options.retain_page_metadata)) ||
                (options.retain_hdr_mastering && !((kind == EncoderKind.PNG ||
                    kind == EncoderKind.HEIF || kind == EncoderKind.AVIF || pages) && direct)) ||
                options.width > MAX_ANIMATION_EDGE || options.height > MAX_ANIMATION_EDGE ||
                (!pages && (int64) options.width * options.height >
                    animation_frame_pixel_limit ()) ||
                (kind == EncoderKind.GIF && options.alpha_mode == "preserve") ||
                (pages && options.has_sequence_policy ()) ||
                (options.has_hdr_metadata () && !(direct && (kind == EncoderKind.PNG ||
                    kind == EncoderKind.HEIF ||
                    kind == EncoderKind.AVIF || pages)))) {
                throw new ImageError.EXPORT (
                    "Incompatible sequence range, profile or timing policy");
            }
            // Resolve the actual range now; preserve must not hide incompatible precision.
            resolve (options, source_hdr);
        }

        /** Normalizes one staged image while leaving timing in the container transaction. */
        internal ExportOptions sequence_still_settings (ExportOptions settings,
                                                         ExportOptions resolved, bool pages) {
            var advanced = pages && uses_advanced_collection (settings, resolved.hdr);
            var native_pages = pages && (kind == EncoderKind.TIFF || kind == EncoderKind.EXR ||
                advanced || uses_icon_collection_profile (settings));
            var linear_pages = native_pages && !is_direct_hdr (settings);
            var still = settings.snapshot ();
            still.format = native_pages ? id : "png";
            still.bit_depth = native_pages ? resolved.bit_depth : resolved.bit_depth > 8 ? 16 : 8;
            still.hdr = resolved.hdr;
            still.dynamic_range = resolved.hdr ? "hdr" : "sdr";
            still.profile = resolved.hdr ? (linear_pages ? "linear-srgb" : "rec2020") :
                still.retain_page_metadata ? settings.profile : "srgb";
            if (pages && uses_named_exr_channels (settings)) {
                still.compression = "grayscale";
            } else if (advanced) {
                still.compression = texture_compression (settings);
            } else {
                still.compression = native_pages ? settings.compression : "deflate";
            }
            still.lossless = false;
            // JPEG XL tone metadata is global to the final animation, not its staging PNGs.
            still.jxl_min_nits = 0;
            still.jxl_linear_below = 0;
            still.jxl_relative_to_max_display = false;
            // Timing is carried only by IAS1, never by an individual still request.
            // Static HDR metadata describes the final animation, not a staged frame.
            if ((kind == EncoderKind.PNG || (kind == EncoderKind.AVIF &&
                !settings.retain_hdr_mastering && settings.mastering_display == "none")) && !pages) {
                still.mastering_display = "none";
                still.mastering_min_nits = 0;
                still.mastering_max_nits = 0;
                still.max_cll_nits = 0;
                still.max_fall_nits = 0;
            }
            if (settings.measures_hdr_light () && !(pages && kind == EncoderKind.TIFF)) {
                // TIFF stages already contain final samples and their independent ICC metadata.
                // Other final codecs measure their own quantized input, not staged PNGs.
                still.max_cll_nits = still.max_fall_nits = 0;
            }
            still.sequence_loop_count = -1;
            still.sequence_timing = "exact";
            still.sequence_duration_ms = 0;
            if (resolved.hdr && !linear_pages) {
                still.hdr_representation = representation (settings);
            }
            if ((kind == EncoderKind.DDS || kind == EncoderKind.KTX ||
                kind == EncoderKind.KTX2) &&
                texture_compression (settings) in new string[] { "bc1", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" } &&
                still.alpha_mode in new string[] { "legacy", "automatic" }) {
                still.alpha_mode = texture_compression (settings) == "bc1" ? "composite" : "preserve";
            }
            if (kind == EncoderKind.GIF && still.alpha_mode == "automatic") {
                still.alpha_mode = "composite";
            }
            return still;
        }

        /** Rejects durations that cannot be represented exactly in the selected container. */
        internal void validate_delay (int64 duration_ms) throws Error {
            if (duration_ms <= 0 || duration_ms > 16777215 ||
                (kind == EncoderKind.GIF && (duration_ms % 10 != 0 || duration_ms > 655350))) {
                throw new ImageError.EXPORT (
                    "Frame duration cannot be represented by this encoder");
            }
            if (kind == EncoderKind.PNG) {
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

        /** Applies an explicit timing conversion without silently changing exact timing. */
        internal int64 sequence_delay (int64 duration_us, ExportOptions options) throws Error {
            int64 quantum = kind == EncoderKind.GIF ? 10000 : 1000;
            int64 duration_ms;
            if (options.sequence_timing == "constant") {
                duration_ms = options.sequence_duration_ms;
            } else if (duration_us <= 0 || duration_us > 16777215000L) {
                throw new ImageError.EXPORT ("Invalid source frame duration");
            } else if (options.sequence_timing == "nearest") {
                duration_ms = int64.max (1, (duration_us + quantum / 2) / quantum) *
                    (quantum / 1000);
            } else {
                if (duration_us % 1000 != 0) {
                    throw new ImageError.EXPORT ("Exact timing requires whole milliseconds");
                }
                duration_ms = duration_us / 1000;
            }
            validate_delay (duration_ms);
            return duration_ms;
        }

        /** Whether the legacy HDR path uses the gain-map encoder. */
        internal bool uses_gain_map () {
            return kind == EncoderKind.UHDR || kind == EncoderKind.HEIF ||
                kind == EncoderKind.AVIF;
        }

        /** Identifies containers with direct transfer-coded HDR support. */
        internal bool supports_direct_hdr () {
            return kind == EncoderKind.PNG || kind == EncoderKind.AVIF ||
                kind == EncoderKind.HEIF || kind == EncoderKind.JXL || kind == EncoderKind.TIFF;
        }

        /** Resolves the requested representation while preserving legacy gain-map defaults. */
        internal string representation (ExportOptions options) {
            if (options.hdr_representation != "legacy") {
                return options.hdr_representation;
            }
            return kind == EncoderKind.PNG ? "pq" : uses_gain_map () ? "gain-map" : "linear";
        }

        /** Identifies the JPEG XL forward or backward gain-map authoring modes. */
        internal bool is_jxl_gain_map (ExportOptions options) {
            return kind == EncoderKind.JXL && (representation (options) == "gain-map" ||
                options.uses_extended_gain_map_profile ());
        }

        /** Identifies explicitly selected Android-compatible PNG gain-map profiles. */
        internal bool is_png_gain_map (ExportOptions options) {
            return kind == EncoderKind.PNG && (representation (options) == "gain-map" ||
                options.uses_extended_gain_map_profile ());
        }

        /** Identifies integer PQ/HLG instead of linear or gain-map data. */
        internal bool is_direct_hdr (ExportOptions options) {
            var mode = representation (options);
            return mode == "pq" || mode == "hlg";
        }

        /** Returns the transfer-specific permitted absolute channel peak. */
        internal double direct_peak (ExportOptions options) {
            return options.peak_luminance_nits != 0 ? options.peak_luminance_nits :
                representation (options) == "hlg" ? 1000 : 10000;
        }

        /** Returns precision choices for the direct HDR representation. */
        private int[] direct_depths () {
            return kind in new EncoderKind[] { EncoderKind.PNG, EncoderKind.JXL, EncoderKind.TIFF }
                ? new int[] { 16 } : new int[] { 10, 12 };
        }

        /** Whether an HDR export path is implemented, independent of installation. */
        internal bool supports_hdr () {
            return hdr_depths.length > 0 || uses_gain_map () || supports_direct_hdr ();
        }

        /** Identifies source-dependent JPEG coefficient transforms, not pixel re-encoding. */
        internal bool is_coefficient_export (ExportOptions options) {
            return kind == EncoderKind.JPEG && options.lossless &&
                options.compression != "predictive";
        }

        /** Distinguishes explicit sample encoding from the existing JPEG coefficient path. */
        internal bool uses_extended_jpeg (ExportOptions options) {
            return kind == EncoderKind.JPEG && (options.compression == "predictive" ||
                (!options.lossless && options.bit_depth == 12));
        }

        /** Identifies selectors requiring the specialist codec implementation generation. */
        internal bool needs_specialist_layouts (ExportOptions options) {
            return uses_extended_jpeg (options) || uses_basis (options) ||
                (kind == EncoderKind.TIFF && is_direct_hdr (options) &&
                    options.compression in new string[] { "planar", "tiled" }) ||
                (kind == EncoderKind.EXR && !(options.compression in
                    new string[] { "none", "deflate", "lzw" })) ||
                (kind == EncoderKind.PFM && options.compression == "grayscale") ||
                (generates_mipmaps (options) && (options.output_hdr (false) ||
                    options.dynamic_range == "preserve" || texture_compression (options) in new string[] { "bc7-mode6", "bc7-balanced", "bc7-linear" })) ||
                (texture_layout_name (options) in new string[] { "mip-array", "cube-array-mip-chain" } &&
                    !uses_advanced_collection (options, options.output_hdr (false)));
        }

        /** Selects the bounded explicit Magick raster adapter. */
        internal bool uses_raster_adapter () {
            return kind in new EncoderKind[] { EncoderKind.BMP, EncoderKind.ICO,
                EncoderKind.QOI, EncoderKind.TGA, EncoderKind.DDS, EncoderKind.PAM,
                EncoderKind.PCX, EncoderKind.XBM, EncoderKind.XPM, EncoderKind.ICNS,
                EncoderKind.WBMP, EncoderKind.FARBFELD, EncoderKind.PSD, EncoderKind.PSB,
                EncoderKind.KTX, EncoderKind.KTX2, EncoderKind.ASTC };
        }

        /** Selects portable bitmap or float-map output without source metadata. */
        internal bool uses_portable_writer () {
            return kind in new EncoderKind[] { EncoderKind.PBM, EncoderKind.PGM,
                EncoderKind.PPM, EncoderKind.PFM, EncoderKind.RADIANCE };
        }

        /** Identifies formats whose interoperable output contract omits source metadata. */
        internal bool uses_fixed_profile () {
            return uses_raster_adapter () || uses_portable_writer () || kind == EncoderKind.J2K;
        }

        /** Describes whether this mode can carry continuous alpha samples. */
        internal bool supports_alpha (bool hdr, ExportOptions? options = null) {
            if (hdr && uses_gain_map () && (options == null || !is_direct_hdr (options))) {
                return false;
            }
            if ((kind == EncoderKind.DDS || kind == EncoderKind.KTX ||
                kind == EncoderKind.KTX2) && options != null &&
                texture_compression (options) in new string[] { "bc1", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" }) {
                return false;
            }
            if (hdr && supports_advanced_textures () && options != null &&
                texture_compression (options) in new string[] { "bc6h-ufloat-mode11",
                    "bc6h-sfloat-mode11", "bc6h-ufloat-balanced", "bc6h-sfloat-balanced" }) {
                return false;
            }
            if (options != null && kind == EncoderKind.EXR &&
                options.compression in new string[] { "grayscale", "tiled-grayscale" }) {
                return false;
            }
            if (options != null && uses_portable_samples (options)) {
                return kind == EncoderKind.PAM && (options.compression.has_prefix ("maxval-") ||
                    options.compression.has_prefix ("gray-alpha-maxval-") ||
                    options.compression == "blackandwhite-alpha");
            }
            if (options != null && uses_precision_layout (options)) {
                var layout = precision_layout (options);
                return layout == "rgba" || layout == "grayscale-alpha" ||
                    layout == "planar" || layout == "tiled";
            }
            if (options != null && kind == EncoderKind.BMP && options.compression == "bgra") {
                return true;
            }
            if (options != null && kind == EncoderKind.PAM && options.compression == "grayscale") {
                return false;
            }
            return kind != EncoderKind.JPEG && kind != EncoderKind.GIF &&
                kind != EncoderKind.UHDR && kind != EncoderKind.JP2 && kind != EncoderKind.J2K &&
                !(kind in new EncoderKind[] { EncoderKind.BMP, EncoderKind.PCX,
                    EncoderKind.XBM, EncoderKind.XPM, EncoderKind.WBMP }) &&
                !uses_portable_writer ();
        }

        /** Identifies writers that quantize color or compress samples irreversibly. */
        private bool is_quantized_output () {
            return kind in new EncoderKind[] { EncoderKind.GIF, EncoderKind.PBM,
                EncoderKind.XBM, EncoderKind.XPM, EncoderKind.WBMP, EncoderKind.ASTC };
        }

        /** Lists the accepted profile requests for the chosen encoded representation. */
        private string[] profiles (bool hdr) {
            if (hdr) {
                return (uses_gain_map () || kind == EncoderKind.PNG) ?
                    new string[] { "source", "rec2020" } :
                    new string[] { "source", "linear-srgb" };
            }
            if (kind == EncoderKind.GIF || uses_fixed_profile ()) {
                return { "source", "srgb" };
            }
            return { "source", "srgb", "display-p3", "adobe-rgb", "prophoto", "rec2020-sdr" };
        }

        /** Rejects incompatible range, precision, profile and compression requests. */
        internal void validate (ExportOptions options) throws Error {
            if (is_coefficient_export (options)) {
                if (options.dynamic_range != "legacy" || options.hdr ||
                    options.alpha_mode != "legacy") {
                    throw new ImageError.EXPORT (
                        _("JPEG coefficient export requires legacy range and alpha policies."));
                }
            }
            if (options.dynamic_range == "preserve") {
                if (!accepts_mode (options, false) && !accepts_mode (options, true)) {
                    throw new ImageError.EXPORT (
                        _("No output mode supports the requested precision and profile."));
                }
            } else {
                validate_mode (options, options.output_hdr (false));
            }
        }

        /** Checks whether a source-dependent range request could use a given mode. */
        private bool accepts_mode (ExportOptions options, bool hdr) {
            try {
                validate_mode (options, hdr);
                return true;
            } catch (Error error) {
                return false;
            }
        }

        /** Identifies direct HDR formats with standard static metadata containers. */
        private bool supports_static_hdr_metadata () {
            return kind in new EncoderKind[] { EncoderKind.PNG, EncoderKind.HEIF,
                EncoderKind.AVIF, EncoderKind.TIFF };
        }

        /** Identifies still modes with a bounded descriptive metadata adapter. */
        internal bool supports_descriptive_metadata (ExportOptions options, bool hdr) {
            if (uses_precision_layout (options) || uses_extended_jpeg (options) ||
                is_coefficient_export (options)) {
                return false;
            }
            if (!hdr) {
                return kind in new EncoderKind[] { EncoderKind.JPEG, EncoderKind.PNG,
                    EncoderKind.TIFF, EncoderKind.WEBP, EncoderKind.JXL, EncoderKind.HEIF,
                    EncoderKind.AVIF };
            }
            return kind in new EncoderKind[] { EncoderKind.PNG, EncoderKind.TIFF,
                EncoderKind.JXL, EncoderKind.UHDR } ||
                (is_direct_hdr (options) && kind in new EncoderKind[] {
                    EncoderKind.HEIF, EncoderKind.AVIF });
        }

        /** Validates a specific output mode before encoding or checking installation. */
        private void validate_mode (ExportOptions options, bool hdr) throws Error {
            if (options.has_jxl_tone_mapping () && (!hdr || kind != EncoderKind.JXL ||
                is_jxl_gain_map (options) || !(options.metadata in new string[] {
                    "remove-all", "compatible", "remove-gps", "remove-identifying" }) ||
                (options.jxl_min_nits > 0 && (!options.lossless ||
                    (!is_direct_hdr (options) && options.bit_depth != 32))) ||
                (is_direct_hdr (options) && (options.jxl_min_nits >
                    (representation (options) == "hlg" ? 1000 : 10000) ||
                    (!options.jxl_relative_to_max_display && options.jxl_linear_below >
                        (representation (options) == "hlg" ? 1000 : 10000)))))) {
                throw new ImageError.EXPORT ("Native JPEG XL tone metadata requires a compatible HDR output");
            }
            var depths = hdr ? hdr_depths : sdr_depths;
            if (uses_named_exr_channels (options)) {
                named_exr_channel_count (options);
                if (!hdr || !options.lossless || options.bit_depth != 32 ||
                    options.metadata != "remove-all" || options.alpha_mode != "legacy" ||
                    options.width != 0 || options.height != 0 || options.scale != 1 ||
                    options.profile != "linear-srgb" || is_direct_hdr (options) ||
                    options.retain_page_metadata || options.retain_hdr_mastering ||
                    options.has_hdr_metadata () || options.reference_white_nits != 203 ||
                    options.peak_luminance_nits != 0 || options.hdr_gamut_policy != "reject") {
                    throw new ImageError.EXPORT ("Named EXR channels require unchanged linear FLOAT planes");
                }
            }
            if (kind == EncoderKind.EXR && options.compression == "source-channels" &&
                (!hdr || !options.lossless || options.profile != "source" ||
                    options.bit_depth != 0 || options.metadata != "remove-all" ||
                    options.alpha_mode != "legacy" || options.width != 0 || options.height != 0 ||
                    options.scale != 1 || options.retain_page_metadata || options.retain_hdr_mastering ||
                    options.has_hdr_metadata () || options.reference_white_nits != 203)) {
                throw new ImageError.EXPORT ("Source-channel EXR requires unchanged source samples and geometry");
            }
            if (kind == EncoderKind.EXR && options.compression == "tiled-source-window" &&
                (options.width != 0 || options.height != 0 || options.scale != 1)) {
                throw new ImageError.EXPORT ("Source-window EXR output requires unchanged geometry");
            }
            if (uses_extended_jpeg (options) && (hdr || options.metadata != "remove-all" ||
                !(options.profile in new string[] { "source", "srgb" }) ||
                (options.compression == "predictive" && !options.lossless) ||
                (options.lossless && options.bit_depth == 0))) {
                throw new ImageError.EXPORT ("Extended JPEG requires explicit SDR sample and privacy policy");
            }
            if (kind == EncoderKind.JPEG && !options.lossless && options.bit_depth == 16) {
                throw new ImageError.EXPORT ("16-bit JPEG requires predictive lossless coding");
            }
            var linear_tiff_layout = hdr && kind == EncoderKind.TIFF &&
                !is_direct_hdr (options) && uses_precision_layout (options);
            var direct_tiff_layout = hdr && kind == EncoderKind.TIFF && is_direct_hdr (options) &&
                uses_precision_layout (options);
            if (uses_precision_layout (options) && ((hdr && !linear_tiff_layout && !direct_tiff_layout) ||
                options.metadata != "remove-all" || !(options.profile in (direct_tiff_layout ?
                    new string[] { "source", "rec2020" } : linear_tiff_layout ?
                    new string[] { "source", "linear-srgb" } : new string[] { "source", "srgb" })) ||
                (kind != EncoderKind.TIFF && !options.lossless &&
                    precision_layout (options) in new string[] { "rgba", "grayscale-alpha" }) ||
                (kind == EncoderKind.J2K && options.compression in
                    new string[] { "rgba", "grayscale-alpha" }))) {
                throw new ImageError.EXPORT ("Explicit layouts require a compatible SDR or linear HDR profile, " +
                    "metadata removal; JPEG 2000 alpha layouts require reversible coding");
            }
            if (uses_jp2_components (options) && options.compression in
                new string[] { "ycbcr422", "ycbcr420" } && (kind == EncoderKind.J2K || options.lossless)) {
                throw new ImageError.EXPORT ("Subsampled sYCC requires boxed JP2 and lossy output");
            }
            if ((hdr && !supports_hdr ()) || (!hdr && depths.length == 0)) {
                throw new ImageError.EXPORT (_("The selected format cannot encode this range."));
            }
            if (!hdr && (options.hdr_representation != "legacy" ||
                options.reference_white_nits != 203 || options.peak_luminance_nits != 0 ||
                options.has_hdr_metadata () || options.hdr_gamut_policy != "reject")) {
                throw new ImageError.EXPORT (_("HDR representation requires HDR output."));
            }
            if (options.retain_hdr_mastering && (!hdr || !is_direct_hdr (options) ||
                !supports_static_hdr_metadata () || !(options.metadata in new string[] {
                    "remove-all", "compatible", "remove-gps", "remove-identifying" }))) {
                throw new ImageError.EXPORT ("Mastering retention requires direct HDR PNG, TIFF, HEIF or AVIF");
            }
            if (!options.retain_page_metadata &&
                (options.metadata == "remove-gps" || options.metadata == "remove-identifying" ||
                    options.metadata == "compatible") &&
                !supports_descriptive_metadata (options, hdr)) {
                throw new ImageError.EXPORT ("Source metadata policy is unavailable for this mode");
            }
            if (options.retain_page_metadata && hdr && is_direct_hdr (options)) {
                throw new ImageError.EXPORT ("Page metadata retention requires linear HDR TIFF");
            }
            if (hdr && is_direct_hdr (options)) {
                if (!supports_direct_hdr () ||
                    !(options.profile in new string[] { "source", "rec2020" }) ||
                    (options.metadata != "remove-all" &&
                        (!(options.metadata in new string[] { "compatible", "remove-gps", "remove-identifying" }) ||
                            !supports_descriptive_metadata (options, hdr))) ||
                    (options.bit_depth != 0 && !(options.bit_depth in direct_depths ())) ||
                    (!(kind in new EncoderKind[] { EncoderKind.PNG, EncoderKind.JXL,
                        EncoderKind.TIFF }) && options.lossless) ||
                    (options.has_hdr_metadata () && !supports_static_hdr_metadata ()) ||
                    options.reference_white_nits > direct_peak (options) ||
                    (representation (options) == "hlg" && direct_peak (options) > 1000) ||
                    (!(options.compression in new string[] { "none", "deflate", "lzw" }) &&
                        !(kind == EncoderKind.TIFF && options.compression in
                            new string[] { "packbits", "zstd", "planar", "tiled", "grayscale", "grayscale-alpha" })) ||
                    (kind == EncoderKind.PNG && !(options.compression in new string[] {
                        "none", "deflate" })) ||
                    (!(kind in new EncoderKind[] { EncoderKind.PNG, EncoderKind.TIFF }) &&
                        options.compression != "deflate")) {
                    throw new ImageError.EXPORT (_("Invalid direct HDR export settings."));
                }
                return;
            }
            if (hdr && options.uses_extended_gain_map_profile () &&
                kind != EncoderKind.JXL && kind != EncoderKind.PNG) {
                throw new ImageError.EXPORT ("Extended gain-map profiles require JPEG XL or PNG");
            }
            if (hdr && (is_jxl_gain_map (options) || is_png_gain_map (options))) {
                if (options.bit_depth != 0 || options.lossless || options.quality != 90 ||
                    !(options.profile in (options.uses_hlg_gain_map_profile () ?
                        new string[] { "source", "rec2020" } : new string[] { "source", "srgb" })) ||
                    (options.metadata != "remove-all" &&
                        (!(options.metadata in new string[] { "compatible", "remove-gps", "remove-identifying" }) ||
                            !supports_descriptive_metadata (options, hdr))) || options.reference_white_nits != 203 ||
                    options.peak_luminance_nits != 0 || options.has_hdr_metadata () ||
                    options.hdr_gamut_policy != "reject" || options.compression != "deflate") {
                    throw new ImageError.EXPORT ("Invalid gain-map export settings");
                }
                return;
            }
            if (hdr && ((representation (options) == "gain-map") != uses_gain_map () ||
                (representation (options) == "linear" && kind == EncoderKind.PNG) ||
                (kind != EncoderKind.EXR && options.reference_white_nits != 203) ||
                options.peak_luminance_nits != 0 ||
                options.has_hdr_metadata () || options.hdr_gamut_policy != "reject")) {
                throw new ImageError.EXPORT (
                    _("Unsupported HDR representation or luminance policy."));
            }
            // Gain maps and coefficient transforms have codec-defined precision.
            if (!is_coefficient_export (options) && !(hdr && uses_gain_map ()) &&
                options.bit_depth != 0 && !(options.bit_depth in depths)) {
                throw new ImageError.EXPORT (
                    _("The selected precision is unavailable for this encoder."));
            }
            if (hdr && uses_gain_map () && options.dynamic_range != "legacy" &&
                (options.bit_depth != 0 || options.lossless)) {
                throw new ImageError.EXPORT (
                    _("Gain-map precision is codec-defined; use zero and disable lossless."));
            }
            if (!(options.profile in profiles (hdr))) {
                throw new ImageError.EXPORT (_("The selected output profile is unavailable."));
            }
            if (uses_fixed_profile () && options.metadata != "remove-all") {
                throw new ImageError.EXPORT (_("This format requires explicit metadata removal."));
            }
            if (kind == EncoderKind.RADIANCE && options.lossless) {
                throw new ImageError.EXPORT (_("RGBE uses shared-exponent quantization."));
            }
            if (is_quantized_output () && options.lossless) {
                throw new ImageError.EXPORT (_("Quantized output cannot guarantee lossless pixels."));
            }
            if (kind == EncoderKind.ASTC && hdr) {
                if (!uses_astc_profile (options) || !is_hdr_texture_block (options) ||
                    options.lossless || !(options.bit_depth in new int[] { 0, 16 })) {
                    throw new ImageError.EXPORT ("Raw HDR ASTC requires an explicit footprint and lossy HDR output");
                }
                return;
            }
            if (hdr && supports_advanced_textures ()) {
                var block = texture_compression (options);
                if (!(block in hdr_texture_compressions () ||
                    block in new string[] { "deflate", "lzw" }) ||
                    (is_hdr_texture_block (options) && (options.lossless ||
                        !(options.bit_depth in new int[] { 0, 16 }))) ||
                    (!is_hdr_texture_block (options) && options.lossless && options.bit_depth == 16)) {
                    throw new ImageError.EXPORT ("Invalid advanced HDR texture precision or compression");
                }
                return;
            }
            if (uses_basis (options) && (options.lossless || generates_mipmaps (options))) {
                throw new ImageError.EXPORT ("Basis requires explicit lossy still or collection output");
            }
            if ((supports_advanced_textures () || kind == EncoderKind.ASTC) && is_hdr_texture_block (options)) {
                throw new ImageError.EXPORT ("HDR texture blocks require linear HDR output");
            }
            var compression = compression_options ();
            var legacy_compression = (kind == EncoderKind.DDS || kind == EncoderKind.KTX ||
                kind == EncoderKind.KTX2 ||
                kind == EncoderKind.ICO || kind == EncoderKind.ICNS || kind == EncoderKind.BMP ||
                kind == EncoderKind.PAM) &&
                options.compression in new string[] { "deflate", "lzw" };
            if (uses_astc_profile (options) && options.lossless) {
                throw new ImageError.EXPORT ("ASTC block compression is lossy");
            }
            if (!is_texture_layout (options) && !uses_named_exr_channels (options) &&
                !uses_portable_samples (options) &&
                !uses_astc_profile (options) &&
                !legacy_compression && (compression.length > 0 ?
                !(texture_selector_without_outer (options) in compression) :
                !(options.compression in new string[] { "none", "deflate", "lzw" }))) {
                throw new ImageError.EXPORT (_("Unsupported compression option."));
            }
            if (kind == EncoderKind.BMP && options.lossless &&
                options.compression in new string[] { "rgb565", "rgb555" }) {
                throw new ImageError.EXPORT (_("16-bit BMP bitfields quantize color samples."));
            }
            if ((kind == EncoderKind.DDS || kind == EncoderKind.KTX ||
                kind == EncoderKind.KTX2) && options.lossless &&
                texture_compression (options) in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm", "bc7-mode6", "bc7-balanced", "bc7-linear" }) {
                throw new ImageError.EXPORT (_("Block-compressed textures cannot guarantee lossless pixels."));
            }
        }

#if CORE_WORKER_CLIENT
        /** Checks policy shape without assuming the source has a particular dynamic range. */
        internal void validate_conversion (ExportOptions options) throws Error {
            // Unlike a legacy request, a conversion can select an alternate encoder (JPEG
            // to Ultra HDR). Validate concrete range/representation combinations at planning.
            if (options.lossless && kind == EncoderKind.JPEG) {
                throw new ImageError.EXPORT ("Fidelity conversion cannot request a JPEG coefficient transform");
            }
            if (options.dynamic_range == "fidelity-sdr" &&
                (options.hdr_representation != "legacy" || options.retain_hdr_mastering ||
                    options.has_hdr_metadata () || options.has_jxl_tone_mapping () ||
                    options.reference_white_nits != 203 || options.peak_luminance_nits != 0 ||
                    options.hdr_gamut_policy != "reject")) {
                throw new ImageError.EXPORT ("Explicit SDR conversion cannot request HDR output settings");
            }
        }

        /** Chooses an existing encoding contract, without modifying the caller's request. */
        internal ExportOptions plan_conversion (ExportOptions options, bool source_hdr,
            bool sequence = false, bool pages = false, string source_profile = "source",
            bool media = false, bool source_alpha = false, bool independent_page = false) throws Error {
            var settings = options.snapshot ();
            settings.format = id;
            var explicit_sdr = options.dynamic_range == "fidelity-sdr";
            // Linear-only containers can store SDR luminance without inventing highlights.
            var linear_only = kind in new EncoderKind[] { EncoderKind.EXR, EncoderKind.PFM,
                EncoderKind.RADIANCE };
            var hdr = !explicit_sdr && (source_hdr || linear_only);
            if (kind == EncoderKind.JPEG && hdr) {
                settings.format = "uhdr";
            }
            var target = lookup (settings.format);
            if ((hdr && !target.supports_hdr ()) || (!hdr && target.sdr_depths.length == 0)) {
                throw new ImageError.EXPORT ("Destination cannot preserve the requested dynamic range; choose a compatible format or explicit SDR conversion");
            }
            settings.dynamic_range = explicit_sdr ? "sdr" : hdr ? "hdr" : "preserve";
            // Prefer float storage where supported, PQ for integer HDR, and a gain map
            // for JPEG. Direct HEIF/AVIF supports continuous alpha unlike their gain maps.
            if (hdr && settings.hdr_representation == "legacy") {
                if (target.kind in new EncoderKind[] { EncoderKind.PNG, EncoderKind.HEIF,
                    EncoderKind.AVIF } || (sequence && !pages && target.kind == EncoderKind.JXL)) {
                    settings.hdr_representation = "pq";
                } else if (target.kind == EncoderKind.UHDR) {
                    settings.hdr_representation = "gain-map";
                } else if (settings.retain_hdr_mastering || settings.has_hdr_metadata ()) {
                    settings.hdr_representation = "pq";
                } else {
                    settings.hdr_representation = "linear";
                }
            }
            if (hdr && target.kind == EncoderKind.ASTC && settings.compression == "deflate") {
                settings.compression = "astc-hdr-4x4";
            }
            // Select existing standard alpha-bearing representations instead of losing alpha.
            if (!hdr && source_alpha && settings.alpha_mode == "preserve" &&
                settings.compression == "deflate") {
                if (target.kind == EncoderKind.BMP) {
                    settings.compression = "bgra";
                } else if (target.kind == EncoderKind.JP2 && settings.lossless) {
                    settings.compression = "rgba";
                }
            }
            if (settings.profile == "source") {
                if (hdr) {
                    settings.profile = target.is_direct_hdr (settings) || target.uses_gain_map () ?
                        "rec2020" : "linear-srgb";
                    if (target.is_png_gain_map (settings) || target.is_jxl_gain_map (settings)) {
                        settings.profile = settings.uses_hlg_gain_map_profile () ? "rec2020" : "srgb";
                    }
                } else if (sequence || media || target.uses_fixed_profile () ||
                    target.kind == EncoderKind.GIF || target.uses_precision_layout (settings) ||
                    target.uses_extended_jpeg (settings)) {
                    settings.profile = "srgb";
                } else {
                    settings.profile = source_hdr && source_profile == "source" ?
                        "rec2020-sdr" : source_profile;
                }
            }
            if (settings.metadata == "compatible") {
                // Keep the descriptive policy separate from the encoder's clean raster.
                // Sequence staging is metadata-free except for explicitly selected TIFF pages.
                if (settings.retain_page_metadata) {
                    settings.metadata = "compatible";
                } else if (!sequence && !media &&
                    target.supports_descriptive_metadata (settings, hdr)) {
                    settings.metadata = "compatible";
                } else {
                    // Retain the preexisting native preservation path for formats
                    // without a verified descriptive adapter; never borrow other items' tags.
                    var preserves = !sequence && !media && !independent_page &&
                        !target.uses_fixed_profile () && !target.uses_precision_layout (settings) &&
                        !target.uses_extended_jpeg (settings) && target.kind != EncoderKind.GIF && !hdr;
                    settings.metadata = preserves ? "preserve" : "remove-all";
                }
            }
            // Ordinary JPEG is eight-bit; automatic precision must not select the
            // specialist predictive or twelve-bit JPEG path. Gain maps define their depth.
            if (settings.bit_depth == 0 && target.kind == EncoderKind.JPEG) {
                settings.bit_depth = 8;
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
        internal ExportOptions resolve (ExportOptions options, bool source_hdr) throws Error {
            options.validate ();
            var hdr = options.output_hdr (source_hdr);
            validate_mode (options, hdr);
            var resolved = options.snapshot ();
            resolved.hdr = hdr;
            // An explicit HDR-to-SDR conversion must not reuse an HDR source ICC profile.
            if (options.dynamic_range != "legacy" && source_hdr && !hdr &&
                resolved.profile == "source") {
                resolved.profile = "srgb";
            }
            resolved.dynamic_range = "legacy";
            if (resolved.bit_depth == 0 && !(hdr &&
                (is_jxl_gain_map (options) || is_png_gain_map (options)))) {
                var depths = hdr && is_direct_hdr (options) ? direct_depths () :
                    hdr ? hdr_depths : sdr_depths;
                // Gain maps do not consume this internal placeholder.
                resolved.bit_depth = kind == EncoderKind.JPEG ? 8 :
                    hdr && is_hdr_texture_block (options) ? 16 :
                    depths.length > 0 ? depths[depths.length - 1] : 16;
            }
            return resolved;
        }

        /** Returns meaningful compression choices; other codecs ignore the legacy field. */
        private string[] compression_options () {
            if (kind == EncoderKind.JPEG) {
                return { "none", "deflate", "lzw", "predictive" };
            }
            if (kind == EncoderKind.EXR) {
                return { "none", "deflate", "lzw", "tiled", "grayscale", "grayscale-alpha",
                    "tiled-grayscale", "tiled-grayscale-alpha", "tiled-source-window",
                    "tiled-mipmaps", "tiled-ripmaps", "source-channels" };
            }
            if (kind == EncoderKind.PFM) {
                return { "none", "deflate", "lzw", "grayscale" };
            }
            if (kind == EncoderKind.PNG) {
                return { "none", "deflate" };
            }
            if (kind == EncoderKind.TIFF) {
                return { "none", "deflate", "lzw", "packbits", "zstd", "grayscale",
                    "grayscale-alpha", "planar", "tiled" };
            }
            if (kind == EncoderKind.DDS || kind == EncoderKind.KTX) {
                return { "none", "bc1", "bc2", "bc3", "bc4", "bc5", "bc4-snorm", "bc5-snorm", "bc7-mode6", "bc7-balanced", "bc7-linear",
                    "generate-mipmaps", "generate-mipmaps-bc1", "generate-mipmaps-bc2",
                    "generate-mipmaps-bc3", "generate-mipmaps-bc4", "generate-mipmaps-bc5",
                    "generate-mipmaps-bc4-snorm", "generate-mipmaps-bc5-snorm", "generate-mipmaps-bc7-mode6", "generate-mipmaps-bc7-balanced",
                    "generate-mipmaps-bc7-linear" };
            }
            if (kind == EncoderKind.KTX2) {
                return { "none", "zlib", "zstd", "bc1", "bc2", "bc3", "bc4", "bc5", "bc4-snorm", "bc7-mode6", "bc7-balanced", "bc7-linear",
                    "bc5-snorm", "generate-mipmaps", "generate-mipmaps-bc1", "generate-mipmaps-bc2",
                    "generate-mipmaps-bc3", "generate-mipmaps-bc4", "generate-mipmaps-bc5",
                    "generate-mipmaps-bc4-snorm", "generate-mipmaps-bc5-snorm", "generate-mipmaps-bc7-mode6", "generate-mipmaps-bc7-balanced",
                    "generate-mipmaps-bc7-linear",
                    "bc1-zlib", "bc2-zlib", "bc3-zlib", "bc4-zlib", "bc5-zlib",
                    "bc4-snorm-zlib", "bc5-snorm-zlib", "bc1-zstd", "bc2-zstd", "bc3-zstd",
                    "bc4-zstd", "bc5-zstd", "bc4-snorm-zstd", "bc5-snorm-zstd", "basis-etc1s", "basis-uastc", "basis-uastc-zstd" };
            }
            if (kind == EncoderKind.JP2) {
                return { "none", "deflate", "lzw", "grayscale", "grayscale-alpha", "rgba",
                    "signed-rgb", "signed-gray", "ycbcr422", "ycbcr420" };
            }
            if (kind == EncoderKind.J2K) {
                return { "none", "deflate", "lzw", "grayscale", "signed-rgb", "signed-gray" };
            }
            if (kind == EncoderKind.PGM || kind == EncoderKind.PPM) {
                return { "none", "deflate", "lzw", "maxval-15", "maxval-31", "maxval-100",
                    "maxval-1023", "maxval-4095", "maxval-10000" };
            }
            if (kind == EncoderKind.PAM) {
                return { "none", "grayscale", "grayscale-alpha", "blackandwhite",
                    "blackandwhite-alpha", "maxval-1023", "maxval-4095", "gray-maxval-1023",
                    "gray-alpha-maxval-1023" };
            }
            if (kind == EncoderKind.BMP) {
                return { "none", "rgb565", "indexed1", "indexed4", "indexed8", "rle4", "rle8",
                    "rgb555", "bgra" };
            }
            if (kind == EncoderKind.ICO) {
                return { "none", "dib", "indexed1", "indexed4", "indexed8" };
            }
            if (kind == EncoderKind.ICNS) {
                return { "none", "mono", "jp2", "indexed4", "indexed8" };
            }
            return {};
        }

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
            var quality = implemented && (hdr ? uses_gain_map () || kind == EncoderKind.JXL :
                kind == EncoderKind.JPEG || kind == EncoderKind.WEBP ||
                kind == EncoderKind.AVIF || kind == EncoderKind.HEIF ||
                kind == EncoderKind.JXL || kind == EncoderKind.JP2 || kind == EncoderKind.J2K);
            // A missing required mode is an installation/qualification failure, not an
            // optional feature of the baseline still-codec profile.
            mode.set_boolean_member ("required-baseline", implemented);
            mode.set_boolean_member ("quality-selectable", quality);
            var lossless = "unsupported";
            if (implemented) {
                if (kind == EncoderKind.PNG || kind == EncoderKind.TIFF ||
                    kind == EncoderKind.EXR || (uses_fixed_profile () &&
                    !is_quantized_output () && kind != EncoderKind.RADIANCE && kind != EncoderKind.J2K)) {
                    lossless = "intrinsic-compression";
                } else if (kind == EncoderKind.JXL || (!hdr && (kind == EncoderKind.WEBP ||
                    kind == EncoderKind.AVIF || kind == EncoderKind.HEIF ||
                    kind == EncoderKind.JP2 || kind == EncoderKind.J2K || kind == EncoderKind.JPEG))) {
                    lossless = "selectable";
                }
            }
            mode.set_string_member ("lossless", lossless);
            if (kind == EncoderKind.BMP && implemented) {
                mode.set_boolean_member ("rgb565-lossy", true);
            }
            if (kind == EncoderKind.ICNS && implemented) {
                mode.set_boolean_member ("mono-binary-samples-only", true);
                mode.set_boolean_member ("indexed-fixed-palette-only", true);
                mode.set_boolean_member ("indexed-mini-binary-alpha", true);
            }
            if ((kind == EncoderKind.BMP || kind == EncoderKind.ICO) && implemented) {
                mode.set_boolean_member ("indexed-exact-palette-only", true);
                mode.set_boolean_member ("indexed-binary-alpha", kind == EncoderKind.ICO);
            }
            if ((kind == EncoderKind.DDS || kind == EncoderKind.KTX ||
                kind == EncoderKind.KTX2) && implemented) {
                mode.set_boolean_member ("block-compression-lossy", true);
                mode.set_boolean_member ("bc1-continuous-alpha", false);
                mode.set_int_member ("bc2-alpha-bits", 4);
                mode.set_boolean_member ("bc3-continuous-alpha", true);
            }
            var compression = new Json.Array ();
            if (implemented) {
                foreach (var option in hdr && (supports_advanced_textures () || kind == EncoderKind.ASTC) ?
                    hdr_texture_compressions () : compression_options ()) {
                    compression.add_string_element (option);
                    if (hdr && supports_advanced_textures ()) {
                        compression.add_string_element (option == "none" ? "generate-mipmaps" :
                            "generate-mipmaps-" + option);
                    }
                }
            }
            if (!hdr && implemented) {
                foreach (var selector in astc_sdr_compressions ()) {
                    compression.add_string_element (selector);
                    if (kind != EncoderKind.ASTC) {
                        compression.add_string_element ("generate-mipmaps-" + selector);
                    }
                }
            }
            mode.set_array_member ("compression-options", compression);
            if (kind == EncoderKind.KTX2) {
                mode.set_boolean_member ("level-supercompression", available);
            }
            if (supports_advanced_textures ()) {
                mode.set_boolean_member ("advanced-still-textures", available);
                mode.set_string_member ("bptc-decoder-scope", hdr ? "bc6h-mode11" : "bc7-mode6");
                if (hdr) {
                    mode.set_boolean_member ("half-float-quantized", true);
                    mode.set_boolean_member ("bc6h-alpha", false);
                    mode.set_boolean_member ("hdr-astc", kind == EncoderKind.KTX2 && available);
                }
            }
            mode.set_boolean_member ("gain-map", hdr && uses_gain_map ());
            mode.set_boolean_member ("continuous-alpha", implemented && supports_alpha (hdr));
            mode.set_string_member ("sample-type", !implemented ? "none" :
                hdr && uses_gain_map () ? "codec-defined" :
                kind == EncoderKind.RADIANCE ? "rgbe" : hdr && kind == EncoderKind.PNG ?
                "unsigned-integer" : hdr ? "float" :
                (kind == EncoderKind.GIF || kind == EncoderKind.XPM) ? "palette" :
                kind == EncoderKind.ASTC ? "block-compressed" : "unsigned-integer");
            var profile_choices = new Json.Array ();
            if (implemented) {
                foreach (var profile in profiles (hdr)) {
                    profile_choices.add_string_element (profile);
                }
            }
            mode.set_array_member ("profiles", profile_choices);
            if (uses_fixed_profile () || (hdr && kind == EncoderKind.PNG)) {
                mode.set_string_member ("metadata", "remove-all");
            }
            mode.set_int_member ("automatic-bit-depth", kind == EncoderKind.JPEG ? 8 : selectable_depths.length > 0 ?
                selectable_depths[selectable_depths.length - 1] : 0);
            return mode;
        }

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
            if (kind == EncoderKind.ICNS) {
                var sizes = new Json.Array ();
                foreach (var size in new int[] { 16, 32, 48, 64, 128, 256, 512, 1024 }) {
                    sizes.add_int_element (size);
                }
                still.set_array_member ("square-icon-sizes", sizes);
            }
            if (kind == EncoderKind.PSD || kind == EncoderKind.PSB) {
                still.set_string_member ("document-mode", "flattened-composite");
            }
            if (kind == EncoderKind.KTX || kind == EncoderKind.KTX2 || kind == EncoderKind.ASTC) {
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
                    details.set_boolean_member ("lossless-selectable", kind == EncoderKind.JXL);
                    details.set_boolean_member ("intrinsically-lossless", kind == EncoderKind.PNG ||
                        kind == EncoderKind.TIFF);
                    details.set_boolean_member ("source-mastering-retention", direct_available &&
                        source_metadata_available && (kind == EncoderKind.PNG ||
                        (kind == EncoderKind.TIFF && tiff_static_hdr_available) ||
                        (heif_static_hdr_available && (kind == EncoderKind.HEIF ||
                            kind == EncoderKind.AVIF))));
                    details.set_boolean_member ("static-hdr-metadata", direct_available &&
                        extended_hdr_available && (kind == EncoderKind.PNG ||
                        (kind == EncoderKind.TIFF && tiff_static_hdr_available) ||
                        (heif_static_hdr_available && (kind == EncoderKind.HEIF ||
                            kind == EncoderKind.AVIF))));
                    details.set_boolean_member ("hlg-peak-cap-selectable", direct_available &&
                        extended_hdr_available && mode == "hlg");
                    var policies = new Json.Array ();
                    foreach (var policy in extended_hdr_available && direct_available ?
                        new string[] { "reject", "clip", "compress" } : new string[] { "reject" }) {
                        policies.add_string_element (policy);
                    }
                    details.set_array_member ("gamut-policies", policies);
                    details.set_boolean_member ("quality-selectable",
                        kind != EncoderKind.PNG && kind != EncoderKind.TIFF);
                    details.set_string_member ("metadata", "remove-all");
                    details.set_string_member ("profile", "rec2020");
                    details.set_int_member ("default-reference-white-nits", 203);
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
            } else if (supports_hdr () && kind != EncoderKind.PNG) {
                representations.set_object_member ("linear", describe_mode (true, hdr_available));
            }
            if (kind == EncoderKind.JXL || kind == EncoderKind.PNG) {
                foreach (var mode in new string[] { "gain-map", "gain-map-hdr-base",
                    "gain-map-rgb", "gain-map-hdr-base-rgb", "gain-map-hlg-base",
                    "gain-map-hlg-base-rgb" }) {
                    var legacy = mode == "gain-map";
                    var hlg = mode == "gain-map-hlg-base" || mode == "gain-map-hlg-base-rgb";
                    var backward = mode == "gain-map-hdr-base" || mode == "gain-map-hdr-base-rgb";
                    var rgb = mode == "gain-map-rgb" || mode == "gain-map-hdr-base-rgb" ||
                        mode == "gain-map-hlg-base-rgb";
                    var gain = new Json.Object ();
                    gain.set_boolean_member ("available", kind == EncoderKind.PNG ?
                        png_gain_map_available : jxl_gain_map_available &&
                        (hlg ? jxl_hlg_available : legacy || jxl_profiles_available));
                    gain.set_boolean_member ("required-baseline", kind == EncoderKind.PNG || legacy);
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
                animation.set_int_member ("delay-quantum-ms", kind == EncoderKind.GIF ? 10 : 1);
                animation.set_string_member ("profile", "srgb");
                animation.set_boolean_member ("direct-hdr", supports_direct_hdr ());
                animation.set_boolean_member ("direct-hdr-available", supports_direct_hdr () &&
                    direct_available && animation_available &&
                    (kind != EncoderKind.JXL || extended_sequence_hdr_available));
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
                    (kind == EncoderKind.ICNS ? 7 : sequence_image_limit ()) : MAX_SEQUENCE_IMAGES);
                multipage.set_int_member ("max-total-pixels", incremental_available ?
                    sequence_pixel_limit () : MAX_ANIMATION_PIXELS);
                multipage.set_int_member ("max-staging-bytes", incremental_available ?
                    sequence_byte_limit () : MAX_ANIMATION_BYTES);
                multipage.set_boolean_member ("incremental-output", incremental_available &&
                    kind in new EncoderKind[] { EncoderKind.TIFF, EncoderKind.ICO,
                        EncoderKind.ICNS, EncoderKind.KTX, EncoderKind.KTX2, EncoderKind.DDS });
                multipage.set_boolean_member ("variable-page-size", variable_page_size ());
                multipage.set_boolean_member ("sdr-available",
                    multipage_available && sdr_available);
                multipage.set_boolean_member ("hdr-available", multipage_available &&
                    (kind == EncoderKind.TIFF || kind == EncoderKind.EXR ? hdr_available :
                        (kind == EncoderKind.HEIF || kind == EncoderKind.AVIF) &&
                            direct_available));
                multipage.set_boolean_member ("direct-hdr-available", multipage_available &&
                    direct_available && (kind == EncoderKind.TIFF ? extended_sequence_hdr_available :
                        kind == EncoderKind.HEIF || kind == EncoderKind.AVIF));
                if (kind == EncoderKind.TIFF) {
                    multipage.set_boolean_member ("extended-hdr-policies", multipage_available &&
                        direct_available && extended_sequence_hdr_available);
                }
                multipage.set_string_member ("metadata", "remove-all");
                multipage.set_boolean_member ("page-metadata-retention",
                    source_metadata_available && multipage_available && kind == EncoderKind.TIFF);
            }
            entry.set_object_member ("multipage", multipage);
            // TurboJPEG is a mandatory dependency of the worker.
            entry.set_boolean_member ("lossless-jpeg-transform", kind == EncoderKind.JPEG);
            return entry;
        }

#if WORKER_PROCESS
        /** Maps gain-map families to the native JPEG, HEIF and AVIF container identifiers. */
        internal int gain_map_container () {
            return kind == EncoderKind.UHDR ? 0 : kind == EncoderKind.HEIF ? 1 : 2;
        }

        /** Checks the actual worker encoder dependency for the selected output mode. */
        internal bool available (bool hdr, string? identifier = null) {
            if (uses_raster_adapter ()) {
                return hdr ? (supports_advanced_textures () || kind == EncoderKind.ASTC) :
                    ImageNative.raster_available (id);
            }
            if (uses_portable_writer ()) {
                return (hdr ? hdr_depths.length > 0 : sdr_depths.length > 0) &&
                    ImageNative.portable_available (id);
            }
            if (!hdr) {
                return sdr_depths.length > 0 && ImageNative.encoder_available (identifier ?? id);
            }
            if (kind == EncoderKind.PNG) {
                return ImageNative.direct_hdr_available (id);
            }
            if (uses_gain_map ()) {
                return ImageNative.gain_map_encoder_available (gain_map_container ());
            }
            if (kind == EncoderKind.EXR || kind == EncoderKind.JXL) {
                return true; // Native encoders are mandatory build dependencies.
            }
            return kind == EncoderKind.TIFF && ImageNative.encoder_available (identifier ?? id);
        }

        /** Checks the selected representation, not the legacy aggregate HDR flag. */
        private bool available_for (ExportOptions options, bool hdr) {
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
        internal void validate_installed (ExportOptions options) throws Error {
            if (kind == EncoderKind.TIFF && uses_precision_layout (options) &&
                !ImageNative.encoder_available ("tiff-deflate")) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF sample layout is unavailable");
            }
            if (kind == EncoderKind.TIFF && options.compression in
                new string[] { "packbits", "zstd" } &&
                !ImageNative.encoder_available ("tiff-" + options.compression)) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF compression is unavailable");
            }
            if (is_coefficient_export (options)) {
                return;
            }
            if (options.dynamic_range == "preserve") {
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
                entry.set_boolean_member ("multipage", format.kind == EncoderKind.TIFF ?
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
                ImageNative.collection_available ("advanced-ktx-mip-array-bc7-mode6") &&
                ImageNative.collection_available ("advanced-ktx2-cube-array-mip-chain-none"));
            root.set_boolean_member ("bc-data-textures", true);
            root.set_boolean_member ("bc-signed-textures", true);
            root.set_boolean_member ("texture-layouts",
                ImageNative.collection_available ("dds-cubemap") &&
                ImageNative.collection_available ("ktx-cubemap") &&
                ImageNative.collection_available ("ktx2-cubemap") &&
                ImageNative.collection_available ("dds-mip-chain") &&
                ImageNative.collection_available ("ktx-mip-chain") &&
                ImageNative.collection_available ("ktx2-mip-chain"));
            root.set_boolean_member ("generated-mipmaps", true);
            root.set_boolean_member ("priority2-parity-closure",
                ImageNative.collection_available ("exr-channels:R,G,B,Z") &&
                ImageNative.collection_available ("advanced-ktx2-array-bc7-linear"));
            root.set_boolean_member ("priority2-advanced-profiles", true);
            root.set_boolean_member ("priority2-specialist-layouts", true);
            root.set_boolean_member ("priority2-final-layouts", true);
            root.set_boolean_member ("generated-bc-mipmaps",
                ImageNative.raster_available ("dds-bc1") &&
                ImageNative.raster_available ("dds-bc2") &&
                ImageNative.raster_available ("dds-bc3"));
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
            root.set_boolean_member ("texture-cube-arrays",
                ImageNative.collection_available ("dds-cube-array-bc5-snorm") &&
                ImageNative.collection_available ("ktx-cube-array-bc3") &&
                ImageNative.collection_available ("ktx2-cube-array-bc1"));
            root.set_boolean_member ("texture-layouts-v2",
                ImageNative.collection_available ("dds-cube-mip-chain-bc5-snorm") &&
                ImageNative.collection_available ("ktx-cube-mip-chain-bc3") &&
                ImageNative.collection_available ("ktx2-cube-mip-chain-bc1"));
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
            root.set_boolean_member ("png-gain-map-pair", true);
            root.set_boolean_member ("png-gain-map-pair-primaries", true);
            root.set_boolean_member ("exr-reference-white", true);
            root.set_boolean_member ("jxl-tone-metadata", true);
            root.set_boolean_member ("png-gain-map-pair-icc", true);
            root.set_boolean_member ("png-gain-map-pair-icc-hdr", true);
            root.set_boolean_member ("uhdr-gain-map-pair", ImageNative.gain_map_encoder_available (0));
            root.set_boolean_member ("heif-gain-map-pair", ImageNative.gain_map_encoder_available (1));
            root.set_boolean_member ("avif-gain-map-pair", ImageNative.gain_map_encoder_available (2));
            root.set_boolean_member ("uhdr-gain-map-pair-primaries", ImageNative.gain_map_encoder_available (0));
            root.set_boolean_member ("heif-gain-map-pair-primaries", ImageNative.gain_map_encoder_available (1));
            root.set_boolean_member ("avif-gain-map-pair-primaries", ImageNative.gain_map_encoder_available (2));
            root.set_boolean_member ("jxl-gain-map", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-profiles",
                ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-hlg", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-pair", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-pair-primaries", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-pair-icc", ImageNative.jxl_gain_map_available ());
            root.set_boolean_member ("jxl-gain-map-pair-icc-hdr", ImageNative.jxl_gain_map_available ());
            root.set_array_member ("encoders", entries);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (root);
            return Json.to_string (node, false);
        }
#endif
    }
}
