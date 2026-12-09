namespace ImageKit {
    /** Resolves explicit storage layouts and legacy codec selectors without changing pixels. */
    internal sealed class EncoderLayouts : Object {
        /** Resolves outer KTX2 level compression independently of the payload codec. */
        internal static string texture_outer_compression (EncoderFormat format, ExportOptions options) {
            if (format.kind != EncoderKind.KTX2 || options.compression.contains ("basis-")) {
                return "";
            }
            return options.compression.has_suffix ("-zstd") ? "-zstd" :
                options.compression.has_suffix ("-zlib") ? "-zlib" : "";
        }

        /** Returns the selector before optional lossless level compression. */
        internal static string texture_selector_without_outer (EncoderFormat format, ExportOptions options) {
            var suffix = texture_outer_compression (format, options);
            return suffix == "" ? options.compression :
                options.compression.substring (0, options.compression.length - suffix.length);
        }

        /** Returns the legacy BC1–BC5 payload selectors in catalog order. */
        internal static string[] bc_compressions () {
            return { "bc1", "bc2", "bc3", "bc4", "bc5", "bc4-snorm", "bc5-snorm" };
        }

        /** Returns all supported SDR BC payload selectors in catalog order. */
        private static string[] sdr_bc_compressions () {
            var selectors = bc_compressions ();
            foreach (var block in new string[] { "bc7-mode6", "bc7-balanced", "bc7-linear" }) {
                selectors += block;
            }
            return selectors;
        }

        /** Returns the geometry selector for a supported texture layout, or an empty string. */
        internal static string texture_layout_name (EncoderFormat format, ExportOptions options) {
            if (!(format.kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX,
                EncoderKind.KTX2 })) {
                return "";
            }
            var token = texture_selector_without_outer (format, options);
            foreach (var layout in new string[] { "cubemap", "mip-chain", "cube-mip-chain",
                "cube-array", "mip-array", "cube-array-mip-chain" }) {
                if (token == layout || token == layout + "-none") {
                    return layout;
                }
                foreach (var block in sdr_bc_compressions ()) {
                    if (token == layout + "-" + block) {
                        return layout;
                    }
                }
                foreach (var block in astc_sdr_compressions (format)) {
                    if (token == layout + "-" + block) {
                        return layout;
                    }
                }
                if (format.kind == EncoderKind.KTX2) {
                    foreach (var block in new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" }) {
                        if (token == layout + "-" + block) {
                            return layout;
                        }
                    }
                }
                foreach (var block in hdr_texture_compressions (format)) {
                    if (block != "none" && token == layout + "-" + block) {
                        return layout;
                    }
                }
            }
            return "";
        }

        /** Recognizes bounded canonical portable-image sample-grid selectors. */
        internal static bool uses_portable_samples (EncoderFormat format, ExportOptions options) {
            if (!(format.kind in new EncoderKind[] { EncoderKind.PGM, EncoderKind.PPM, EncoderKind.PAM })) {
                return false;
            }
            var token = options.compression;
            if (format.kind == EncoderKind.PAM && token in new string[] { "blackandwhite",
                "blackandwhite-alpha" }) {
                return true;
            }
            var prefix = token.has_prefix ("maxval-") ? "maxval-" :
                format.kind == EncoderKind.PAM && token.has_prefix ("gray-maxval-") ? "gray-maxval-" :
                format.kind == EncoderKind.PAM && token.has_prefix ("gray-alpha-maxval-") ?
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
        internal static bool uses_jp2_components (EncoderFormat format, ExportOptions options) {
            return format.kind in new EncoderKind[] { EncoderKind.JP2, EncoderKind.J2K } &&
                options.compression in new string[] { "signed-rgb", "signed-gray", "ycbcr422", "ycbcr420" };
        }

        /** Identifies icon collections whose staging payload already contains the encoded icon. */
        internal static bool uses_icon_collection_profile (EncoderFormat format, ExportOptions options) {
            return (format.kind == EncoderKind.ICO && options.compression in new string[] { "dib",
                "indexed1", "indexed4", "indexed8" }) ||
                (format.kind == EncoderKind.ICNS && options.compression in new string[] { "mono", "jp2",
                    "indexed4", "indexed8" });
        }

        /** Gates the added sample and collection representations on the matching worker. */
        internal static bool needs_final_layouts (EncoderFormat format, ExportOptions options, bool pages = false) {
            return uses_portable_samples (format, options) || uses_jp2_components (format, options) ||
                (texture_outer_compression (format, options) != "" && supercompressed_block (format, options) == "") ||
                (pages && uses_icon_collection_profile (format, options)) ||
                (format.kind == EncoderKind.TIFF && format.is_direct_hdr (options) &&
                    options.compression in new string[] { "grayscale", "grayscale-alpha" });
        }

        /** Identifies explicit TIFF and JPEG 2000 sample layouts. */
        internal static bool uses_precision_layout (EncoderFormat format, ExportOptions options) {
            if (uses_portable_samples (format, options) || uses_jp2_components (format, options)) {
                return true;
            }
            if (format.kind == EncoderKind.TIFF) {
                return options.compression in new string[] { "grayscale", "grayscale-alpha",
                    "planar", "tiled" };
            }
            return (format.kind == EncoderKind.JP2 || format.kind == EncoderKind.J2K) &&
                (options.bit_depth == 10 || options.bit_depth == 12 ||
                 options.compression in new string[] { "grayscale", "grayscale-alpha", "rgba" });
        }

        /** Returns the component arrangement for a selected precision profile. */
        internal static string precision_layout (EncoderFormat format, ExportOptions options) {
            return uses_portable_samples (format, options) || uses_jp2_components (format, options) ||
                options.compression in new string[] { "grayscale", "grayscale-alpha", "rgba",
                    "planar", "tiled" } ? options.compression : "rgb";
        }

        /** Identifies generated mip-chain requests separately from explicit collections. */
        internal static bool generates_mipmaps (EncoderFormat format, ExportOptions options) {
            return format.kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX, EncoderKind.KTX2 } &&
                (options.compression == "generate-mipmaps" ||
                 options.compression.has_prefix ("generate-mipmaps-"));
        }

        /** Returns standardized two-dimensional ASTC footprints. */
        internal static string[] astc_footprints () {
            return { "4x4", "5x4", "5x5", "6x5", "6x6", "8x5", "8x6", "8x8",
                "10x5", "10x6", "10x8", "10x10", "12x10", "12x12" };
        }

        /** Returns explicit LDR ASTC selectors, excluding ambiguous raw linear output. */
        internal static string[] astc_sdr_compressions (EncoderFormat format) {
            string[] selectors = {};
            if (!(format.kind in new EncoderKind[] { EncoderKind.ASTC, EncoderKind.KTX, EncoderKind.KTX2 })) {
                return selectors;
            }
            foreach (var footprint in astc_footprints ()) {
                selectors += "astc-srgb-" + footprint;
                if (format.kind != EncoderKind.ASTC) {
                    selectors += "astc-linear-" + footprint;
                }
            }
            return selectors;
        }

        /** Recognizes explicit ASTC output and distinguishes it from the raw legacy default. */
        internal static bool uses_astc_profile (EncoderFormat format, ExportOptions options) {
            var block = texture_compression (format, options);
            return block in astc_sdr_compressions (format) ||
                ((format.kind == EncoderKind.ASTC || format.kind == EncoderKind.KTX2) &&
                    block.has_prefix ("astc-hdr-") && block in hdr_texture_compressions (format));
        }

        /** Identifies the named-plane EXR selector, including invalid requests to be rejected. */
        internal static bool uses_named_exr_channels (EncoderFormat format, ExportOptions options) {
            return format.kind == EncoderKind.EXR && options.compression.has_prefix ("channels:");
        }

        /** Returns the number of unique bounded ASCII channel names or rejects the selector. */
        internal static int named_exr_channel_count (EncoderFormat format, ExportOptions options) throws Error {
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
        internal static bool needs_parity_closure (EncoderFormat format, ExportOptions options) {
            return uses_named_exr_channels (format, options) ||
                (supports_advanced_textures (format) && texture_compression (format, options) == "bc7-linear");
        }

        /** Identifies selectors added by the advanced profile and EXR layout continuation. */
        internal static bool needs_advanced_profiles (EncoderFormat format, ExportOptions options) {
            return (uses_astc_profile (format, options) && (format.kind == EncoderKind.ASTC ||
                !is_hdr_texture_block (format, options))) ||
                (supports_advanced_textures (format) && texture_compression (format, options) in new string[] {
                    "bc7-balanced", "bc6h-ufloat-balanced", "bc6h-sfloat-balanced" }) ||
                (format.kind == EncoderKind.EXR &&
                options.compression in new string[] { "source-channels", "tiled-mipmaps", "tiled-ripmaps" });
        }

        /** Identifies the three containers that carry explicit advanced texture representations. */
        internal static bool supports_advanced_textures (EncoderFormat format) {
            return format.kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX, EncoderKind.KTX2 };
        }

        /** Lists the explicit linear HDR compression choices for this texture container. */
        internal static string[] hdr_texture_compressions (EncoderFormat format) {
            string[] selectors = {};
            if (format.kind != EncoderKind.ASTC) {
                selectors = new string[] { "none", "bc6h-ufloat-mode11", "bc6h-sfloat-mode11",
                    "bc6h-ufloat-balanced", "bc6h-sfloat-balanced" };
            }
            if (format.kind == EncoderKind.ASTC || format.kind == EncoderKind.KTX2) {
                foreach (var footprint in astc_footprints ()) {
                    selectors += "astc-hdr-" + footprint;
                }
            }
            return selectors;
        }

        /** Identifies block-compressed HDR texture choices, which consume half-float precision. */
        internal static bool is_hdr_texture_block (EncoderFormat format, ExportOptions options) {
            var compression = texture_compression (format, options);
            return (supports_advanced_textures (format) || format.kind == EncoderKind.ASTC) && compression != "none" &&
                compression in hdr_texture_compressions (format);
        }

        /** Identifies the ETC1S/UASTC Basis texture payload. */
        internal static bool uses_basis (EncoderFormat format, ExportOptions options) {
            return format.kind == EncoderKind.KTX2 && texture_compression (format, options) in
                new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" };
        }

        /** Identifies normalized advanced texture surfaces carried in an untimed collection. */
        internal static bool uses_advanced_collection (EncoderFormat format, ExportOptions options, bool hdr) {
            return supports_advanced_textures (format) && (hdr || uses_astc_profile (format, options) ||
                texture_compression (format, options) in new string[] { "bc7-mode6", "bc7-balanced", "bc7-linear" });
        }

        /** Builds the exact private collection mode from the chosen geometry and codec. */
        internal static string advanced_collection_id (EncoderFormat format, ExportOptions options) {
            var layout = texture_layout_name (format, options);
            return "advanced-" + format.id + "-" + (layout == "" ? "array" : layout) + "-" +
                texture_compression (format, options) + texture_outer_compression (format, options);
        }

        /** Identifies explicit collection-only GPU texture layouts. */
        internal static bool is_texture_layout (EncoderFormat format, ExportOptions options) {
            return texture_layout_name (format, options) != "";
        }

        /** Resolves an exact KTX2 block plus lossless supercompression option. */
        internal static string supercompressed_block (EncoderFormat format, ExportOptions options) {
            if (format.kind != EncoderKind.KTX2) {
                return "";
            }
            foreach (var block in bc_compressions ()) {
                if (options.compression == block + "-zlib" ||
                    options.compression == block + "-zstd") {
                    return block;
                }
            }
            return "";
        }

        /** Returns the block codec independently of the selected texture geometry. */
        internal static string texture_compression (EncoderFormat format, ExportOptions options) {
            var token = texture_selector_without_outer (format, options);
            if (generates_mipmaps (format, options)) {
                return token == "generate-mipmaps" ? "none" :
                    token.substring ("generate-mipmaps-".length);
            }
            var layout = texture_layout_name (format, options);
            if (layout == "") {
                return token;
            }
            return token == layout ? "none" : token.substring (layout.length + 1);
        }

        /** Identifies layout modes that require a worker with the expanded writer. */
        internal static bool is_extended_texture_layout (EncoderFormat format, ExportOptions options) {
            return is_texture_layout (format, options) &&
                !(options.compression in new string[] { "cubemap", "mip-chain" });
        }

        /** Distinguishes explicit sample encoding from the existing JPEG coefficient path. */
        internal static bool uses_extended_jpeg (EncoderFormat format, ExportOptions options) {
            return format.kind == EncoderKind.JPEG && (options.compression == "predictive" ||
                (!options.lossless && options.bit_depth == 12));
        }

        /** Identifies selectors requiring the specialist codec implementation generation. */
        internal static bool needs_specialist_layouts (EncoderFormat format, ExportOptions options) {
            return uses_extended_jpeg (format, options) || uses_basis (format, options) ||
                (format.kind == EncoderKind.TIFF && format.is_direct_hdr (options) &&
                    options.compression in new string[] { "planar", "tiled" }) ||
                (format.kind == EncoderKind.EXR && !(options.compression in
                    new string[] { "none", "deflate", "lzw" })) ||
                (format.kind == EncoderKind.PFM && options.compression == "grayscale") ||
                (generates_mipmaps (format, options) && (options.output_hdr (false) ||
                    options.dynamic_range == "preserve" || texture_compression (format, options) in new string[] { "bc7-mode6", "bc7-balanced", "bc7-linear" })) ||
                (texture_layout_name (format, options) in new string[] { "mip-array", "cube-array-mip-chain" } &&
                    !uses_advanced_collection (format, options, options.output_hdr (false)));
        }

        /** Returns meaningful compression choices; other codecs ignore the legacy field. */
        internal static string[] compression_options (EncoderFormat format) {
            if (format.kind == EncoderKind.JPEG) {
                return { "none", "deflate", "lzw", "predictive" };
            }
            if (format.kind == EncoderKind.EXR) {
                return { "none", "deflate", "lzw", "tiled", "grayscale", "grayscale-alpha",
                    "tiled-grayscale", "tiled-grayscale-alpha", "tiled-source-window",
                    "tiled-mipmaps", "tiled-ripmaps", "source-channels" };
            }
            if (format.kind == EncoderKind.PFM) {
                return { "none", "deflate", "lzw", "grayscale" };
            }
            if (format.kind == EncoderKind.PNG) {
                return { "none", "deflate" };
            }
            if (format.kind == EncoderKind.TIFF) {
                return { "none", "deflate", "lzw", "packbits", "zstd", "grayscale",
                    "grayscale-alpha", "planar", "tiled" };
            }
            if (supports_advanced_textures (format)) {
                var ktx2 = format.kind == EncoderKind.KTX2;
                string[] selectors = ktx2 ? new string[] { "none", "zlib", "zstd" } :
                    new string[] { "none" };
                foreach (var block in sdr_bc_compressions ()) {
                    // Preserve the historical KTX2 ordering of the signed BC5 choice.
                    if (!ktx2 || block != "bc5-snorm") {
                        selectors += block;
                    }
                }
                if (ktx2) {
                    selectors += "bc5-snorm";
                }
                selectors += "generate-mipmaps";
                foreach (var block in sdr_bc_compressions ()) {
                    selectors += "generate-mipmaps-" + block;
                }
                if (ktx2) {
                    foreach (var suffix in new string[] { "-zlib", "-zstd" }) {
                        foreach (var block in bc_compressions ()) {
                            selectors += block + suffix;
                        }
                    }
                    foreach (var block in new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" }) {
                        selectors += block;
                    }
                }
                return selectors;
            }
            if (format.kind == EncoderKind.JP2) {
                return { "none", "deflate", "lzw", "grayscale", "grayscale-alpha", "rgba",
                    "signed-rgb", "signed-gray", "ycbcr422", "ycbcr420" };
            }
            if (format.kind == EncoderKind.J2K) {
                return { "none", "deflate", "lzw", "grayscale", "signed-rgb", "signed-gray" };
            }
            if (format.kind == EncoderKind.PGM || format.kind == EncoderKind.PPM) {
                return { "none", "deflate", "lzw", "maxval-15", "maxval-31", "maxval-100",
                    "maxval-1023", "maxval-4095", "maxval-10000" };
            }
            if (format.kind == EncoderKind.PAM) {
                return { "none", "grayscale", "grayscale-alpha", "blackandwhite",
                    "blackandwhite-alpha", "maxval-1023", "maxval-4095", "gray-maxval-1023",
                    "gray-alpha-maxval-1023" };
            }
            if (format.kind == EncoderKind.BMP) {
                return { "none", "rgb565", "indexed1", "indexed4", "indexed8", "rle4", "rle8",
                    "rgb555", "bgra" };
            }
            if (format.kind == EncoderKind.ICO) {
                return { "none", "dib", "indexed1", "indexed4", "indexed8" };
            }
            if (format.kind == EncoderKind.ICNS) {
                return { "none", "mono", "jp2", "indexed4", "indexed8" };
            }
            return {};
        }

        /** Validates explicit channel, component and storage layouts before range checks. */
        internal static void validate_sample_layout (EncoderFormat format, ExportOptions options,
                                                        bool hdr) throws Error {
            if (uses_named_exr_channels (format, options)) {
                named_exr_channel_count (format, options);
                if (!hdr || !options.lossless || options.bit_depth != 32 ||
                    options.metadata != "remove-all" || options.alpha_mode != "legacy" ||
                    options.width != 0 || options.height != 0 || options.scale != 1 ||
                    options.profile != "linear-srgb" || format.is_direct_hdr (options) ||
                    options.retain_page_metadata || options.retain_hdr_mastering ||
                    options.has_hdr_metadata () || options.reference_white_nits != 203 ||
                    options.peak_luminance_nits != 0 || options.hdr_gamut_policy != "reject") {
                    throw new ImageError.EXPORT ("Named EXR channels require unchanged linear FLOAT planes");
                }
            }
            if (format.kind == EncoderKind.EXR && options.compression == "source-channels" &&
                (!hdr || !options.lossless || options.profile != "source" ||
                    options.bit_depth != 0 || options.metadata != "remove-all" ||
                    options.alpha_mode != "legacy" || options.width != 0 || options.height != 0 ||
                    options.scale != 1 || options.retain_page_metadata || options.retain_hdr_mastering ||
                    options.has_hdr_metadata () || options.reference_white_nits != 203)) {
                throw new ImageError.EXPORT ("Source-channel EXR requires unchanged source samples and geometry");
            }
            if (format.kind == EncoderKind.EXR && options.compression == "tiled-source-window" &&
                (options.width != 0 || options.height != 0 || options.scale != 1)) {
                throw new ImageError.EXPORT ("Source-window EXR output requires unchanged geometry");
            }
            if (uses_extended_jpeg (format, options) && (hdr || options.metadata != "remove-all" ||
                !(options.profile in new string[] { "source", "srgb" }) ||
                (options.compression == "predictive" && !options.lossless) ||
                (options.lossless && options.bit_depth == 0))) {
                throw new ImageError.EXPORT ("Extended JPEG requires explicit SDR sample and privacy policy");
            }
            if (format.kind == EncoderKind.JPEG && !options.lossless && options.bit_depth == 16) {
                throw new ImageError.EXPORT ("16-bit JPEG requires predictive lossless coding");
            }
            var linear_tiff_layout = hdr && format.kind == EncoderKind.TIFF &&
                !format.is_direct_hdr (options) && uses_precision_layout (format, options);
            var direct_tiff_layout = hdr && format.kind == EncoderKind.TIFF && format.is_direct_hdr (options) &&
                uses_precision_layout (format, options);
            if (uses_precision_layout (format, options) && ((hdr && !linear_tiff_layout && !direct_tiff_layout) ||
                options.metadata != "remove-all" || !(options.profile in (direct_tiff_layout ?
                    new string[] { "source", "rec2020" } : linear_tiff_layout ?
                    new string[] { "source", "linear-srgb" } : new string[] { "source", "srgb" })) ||
                (format.kind != EncoderKind.TIFF && !options.lossless &&
                    precision_layout (format, options) in new string[] { "rgba", "grayscale-alpha" }) ||
                (format.kind == EncoderKind.J2K && options.compression in
                    new string[] { "rgba", "grayscale-alpha" }))) {
                throw new ImageError.EXPORT ("Explicit layouts require a compatible SDR or linear HDR profile, " +
                    "metadata removal; JPEG 2000 alpha layouts require reversible coding");
            }
            if (uses_jp2_components (format, options) && options.compression in
                new string[] { "ycbcr422", "ycbcr420" } && (format.kind == EncoderKind.J2K || options.lossless)) {
                throw new ImageError.EXPORT ("Subsampled sYCC requires boxed JP2 and lossy output");
            }
        }

        /** Validates codec compression and explicit texture encodings after common fidelity checks. */
        internal static void validate_compression (EncoderFormat format, ExportOptions options,
                                                  bool hdr) throws Error {
            if (format.kind == EncoderKind.ASTC && hdr) {
                if (!uses_astc_profile (format, options) || !is_hdr_texture_block (format, options) ||
                    options.lossless || !(options.bit_depth in new int[] { 0, 16 })) {
                    throw new ImageError.EXPORT ("Raw HDR ASTC requires an explicit footprint and lossy HDR output");
                }
                return;
            }
            if (hdr && supports_advanced_textures (format)) {
                var block = texture_compression (format, options);
                if (!(block in hdr_texture_compressions (format) ||
                    block in new string[] { "deflate", "lzw" }) ||
                    (is_hdr_texture_block (format, options) && (options.lossless ||
                        !(options.bit_depth in new int[] { 0, 16 }))) ||
                    (!is_hdr_texture_block (format, options) && options.lossless && options.bit_depth == 16)) {
                    throw new ImageError.EXPORT ("Invalid advanced HDR texture precision or compression");
                }
                return;
            }
            if (uses_basis (format, options) && (options.lossless || generates_mipmaps (format, options))) {
                throw new ImageError.EXPORT ("Basis requires explicit lossy still or collection output");
            }
            if ((supports_advanced_textures (format) || format.kind == EncoderKind.ASTC) && is_hdr_texture_block (format, options)) {
                throw new ImageError.EXPORT ("HDR texture blocks require linear HDR output");
            }
            var compression = compression_options (format);
            var legacy_compression = (format.kind == EncoderKind.DDS || format.kind == EncoderKind.KTX ||
                format.kind == EncoderKind.KTX2 ||
                format.kind == EncoderKind.ICO || format.kind == EncoderKind.ICNS || format.kind == EncoderKind.BMP ||
                format.kind == EncoderKind.PAM) &&
                options.compression in new string[] { "deflate", "lzw" };
            if (uses_astc_profile (format, options) && options.lossless) {
                throw new ImageError.EXPORT ("ASTC block compression is lossy");
            }
            if (!is_texture_layout (format, options) && !uses_named_exr_channels (format, options) &&
                !uses_portable_samples (format, options) &&
                !uses_astc_profile (format, options) &&
                !legacy_compression && (compression.length > 0 ?
                !(texture_selector_without_outer (format, options) in compression) :
                !(options.compression in new string[] { "none", "deflate", "lzw" }))) {
                throw new ImageError.EXPORT (_("Unsupported compression option."));
            }
            if (format.kind == EncoderKind.BMP && options.lossless &&
                options.compression in new string[] { "rgb565", "rgb555" }) {
                throw new ImageError.EXPORT (_("16-bit BMP bitfields quantize color samples."));
            }
            if ((format.kind == EncoderKind.DDS || format.kind == EncoderKind.KTX ||
                format.kind == EncoderKind.KTX2) && options.lossless &&
                texture_compression (format, options) in sdr_bc_compressions ()) {
                throw new ImageError.EXPORT (_("Block-compressed textures cannot guarantee lossless pixels."));
            }
        }
    }
}
