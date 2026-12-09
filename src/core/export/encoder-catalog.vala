namespace ImageKit {
    /** Validates worker capabilities and preserves the public version-1 encoder catalog. */
    internal sealed class EncoderCatalog : Object {
        /** Validates installation facts before building the catalog from Core's format policy. */
        internal static string describe (string response) throws Error {
            var parser = new Json.Parser ();
            try {
                parser.load_from_data (response);
            } catch (Error error) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog JSON");
            }
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog root");
            }
            var object = root.get_object ();
            if (!object.has_member ("version") || !object.has_member ("encoders")) {
                throw new ImageError.INVALID_RESPONSE ("Incomplete encoder catalog envelope");
            }
            var version = object.get_member ("version");
            var encoders = object.get_member ("encoders");
            if (version == null || version.get_value_type () != typeof (int64) ||
                version.get_int () != 1 || encoders == null ||
                encoders.get_node_type () != Json.NodeType.ARRAY) {
                throw new ImageError.INVALID_RESPONSE ("Unsupported encoder catalog schema");
            }
            var advanced_textures = read_capability (object, "advanced-still-textures");
            var bptc_modes = read_capability (object, "bptc-all-mode-decode");
            var supports_bptc_modes = advanced_textures && bptc_modes;
            var advanced_collections = read_capability (object, "advanced-texture-collections");
            var supports_advanced_collections = advanced_textures &&
                advanced_collections;
            var compressed_ktx = read_capability (object, "ktx2-collection-zlib");
            var zstd_ktx = read_capability (object, "ktx2-zstd");
            var tiff_packbits = read_capability (object, "tiff-packbits");
            var tiff_zstd = read_capability (object, "tiff-zstd");
            var bc_data = read_capability (object, "bc-data-textures");
            var bc_signed = read_capability (object, "bc-signed-textures");
            var texture_layouts = read_capability (object, "texture-layouts");
            var texture_layouts_v2 = read_capability (object, "texture-layouts-v2");
            var cube_arrays = read_capability (object, "texture-cube-arrays");
            var bc_supercompression = read_capability (object, "ktx2-bc-supercompression");
            var generated_mipmaps = read_capability (object, "generated-mipmaps");
            var parity_closure = read_capability (object, "priority2-parity-closure");
            var advanced_profiles = read_capability (object, "priority2-advanced-profiles");
            var specialist_layouts = read_capability (object, "priority2-specialist-layouts");
            var final_layouts = read_capability (object, "priority2-final-layouts");
            var generated_bc_mipmaps = read_capability (object, "generated-bc-mipmaps");
            var jp2_precision_layouts = read_capability (object, "jp2-precision-layouts");
            var jp2_lossy_layouts = read_capability (object, "jp2-lossy-precision-layouts");
            var tiff_sample_layouts = read_capability (object, "tiff-sample-layouts");
            var tiff_linear_layouts = read_capability (object, "tiff-linear-sample-layouts");
            var tiff_linear_gray = read_capability (object, "tiff-linear-gray-layouts");
            var tiff_collection_layouts = read_capability (object, "tiff-collection-layouts");
            var bmp_bitfields = read_capability (object, "bmp-bitfield-variants");
            var pam_gray = read_capability (object, "pam-gray");
            var bc_ktx = read_capability (object, "ktx-bc");
            var bc_ktx2 = read_capability (object, "ktx2-bc");
            var bc2 = read_capability (object, "dds-bc2");
            var bc_collections = read_capability (object, "dds-bc-collections");
            var jp2_icon = read_capability (object, "icns-jp2");
            var icns_indexed = read_capability (object, "icns-indexed");
            var legacy_icons = read_capability (object, "legacy-icon-variants");
            var rgb565 = read_capability (object, "bmp-rgb565");
            var bmp_rle = read_capability (object, "bmp-rle");
            var indexed = read_capability (object, "indexed-bitmap-variants");
            var supports_generated_bc_mipmaps = generated_mipmaps &&
                generated_bc_mipmaps;
            var supports_texture_layouts_v2 = texture_layouts &&
                texture_layouts_v2;
            var supports_bc_signed = bc_data && bc_signed;
            var incremental = read_capability (object, "incremental-sequence");
            var extended_hdr = read_capability (object, "extended-hdr");
            var measured_light = read_capability (object, "measured-hdr-light");
            var measured_items = read_capability (object, "measured-hdr-items");
            var extended_sequence = read_capability (object, "extended-sequence-hdr");
            var supports_extended_sequence = extended_hdr && extended_sequence;
            var avif_light = read_capability (object, "avif-sequence-content-light");
            var avif_frame_hdr = read_capability (object, "avif-sequence-frame-hdr");
            var apng_static = read_capability (object, "apng-static-hdr");
            var apng_mastering = read_capability (object, "apng-source-mastering");
            var heif_sequence_hdr = read_capability (object, "heif-sequence-static-hdr");
            var heif_collection_hdr = read_capability (object, "heif-collection-static-hdr");
            var apng_range = read_capability (object, "apng-range");
            var source_metadata = read_capability (object, "source-metadata");
            var sequence_metadata = read_capability (object, "sequence-descriptive-metadata");
            var heif_static_hdr = read_capability (object, "heif-static-hdr");
            var supports_heif_static_hdr = extended_hdr && heif_static_hdr;
            var tiff_static_hdr = read_capability (object, "tiff-icc-static-hdr");
            var supports_tiff_static_hdr = extended_hdr && tiff_static_hdr;
            var png_gain_map = read_capability (object, "png-gain-map");
            var png_pair = read_capability (object, "png-gain-map-pair");
            var supports_png_pair = png_gain_map && png_pair;
            var jxl_gain_map = read_capability (object, "jxl-gain-map");
            var jxl_profiles = read_capability (object, "jxl-gain-map-profiles");
            var supports_jxl_profiles = jxl_gain_map && jxl_profiles;
            var jxl_hlg = read_capability (object, "jxl-gain-map-hlg");
            var supports_jxl_hlg = supports_jxl_profiles && jxl_hlg;
            var jxl_pair = read_capability (object, "jxl-gain-map-pair");
            var supports_jxl_pair = supports_jxl_hlg && jxl_pair;
            var entries = encoders.get_array ();
            var formats = EncoderFormat.all ();
            if (entries.get_length () != formats.length) {
                throw new ImageError.INVALID_RESPONSE ("Incomplete encoder catalog");
            }
            var result = new Json.Array ();
            for (uint index = 0; index < entries.get_length (); index++) {
                var entry = entries.get_element (index);
                if (entry.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid encoder catalog entry");
                }
                var facts = entry.get_object ();
                if (!facts.has_member ("id") || !facts.has_member ("sdr") ||
                    !facts.has_member ("hdr")) {
                    throw new ImageError.INVALID_RESPONSE ("Incomplete encoder availability facts");
                }
                var id = facts.get_member ("id");
                var sdr = facts.get_member ("sdr");
                var hdr = facts.get_member ("hdr");
                var format = formats[index];
                if (id == null || id.get_value_type () != typeof (string) ||
                    id.get_string () != format.id || sdr == null || hdr == null ||
                    sdr.get_value_type () != typeof (bool) ||
                    hdr.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid encoder availability facts");
                }
                if ((sdr.get_boolean () && format.sdr_depths.length == 0) ||
                    (hdr.get_boolean () && !format.supports_hdr ())) {
                    throw new ImageError.INVALID_RESPONSE ("Unimplemented encoder mode advertised");
                }
                // Legacy workers do not advertise the sequence protocol.
                var animation = facts.has_member ("animation") ? facts.get_member ("animation")
                    : null;
                if (animation != null && (animation.get_value_type () != typeof (bool) ||
                    (animation.get_boolean () && (!format.supports_animation () ||
                    !sdr.get_boolean ())))) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid animation availability fact");
                }
                var direct = facts.has_member ("direct-hdr") ? facts.get_member ("direct-hdr")
                    : null;
                if (direct != null && (direct.get_value_type () != typeof (bool) ||
                    (direct.get_boolean () && !format.supports_direct_hdr ()))) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid direct HDR availability fact");
                }
                var multipage = facts.has_member ("multipage") ? facts.get_member ("multipage")
                    : null;
                if (multipage != null && (multipage.get_value_type () != typeof (bool) ||
                    (multipage.get_boolean () && (!format.supports_multipage () ||
                    (!sdr.get_boolean () && !hdr.get_boolean ()))))) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid multipage availability fact");
                }
                var description = format.describe (sdr.get_boolean (), hdr.get_boolean (),
                    animation != null && animation.get_boolean (),
                    direct != null && direct.get_boolean (),
                    multipage != null && multipage.get_boolean (), incremental,
                    extended_hdr, source_metadata, supports_extended_sequence,
                    supports_heif_static_hdr, jxl_gain_map, supports_jxl_profiles,
                    supports_jxl_hlg, png_gain_map, supports_tiff_static_hdr);
                if (EncoderLayouts.supports_advanced_textures (format) && !advanced_textures) {
                    var hdr_mode = description.get_object_member ("hdr");
                    hdr_mode.set_boolean_member ("available", false);
                    hdr_mode.set_boolean_member ("implemented", false);
                    hdr_mode.set_boolean_member ("required-baseline", false);
                    hdr_mode.set_boolean_member ("advanced-still-textures", false);
                    hdr_mode.set_boolean_member ("hdr-astc", false);
                    hdr_mode.remove_member ("bptc-decoder-scope");
                    hdr_mode.remove_member ("half-float-quantized");
                    hdr_mode.remove_member ("bc6h-alpha");
                    hdr_mode.set_array_member ("bit-depths", new Json.Array ());
                    hdr_mode.set_array_member ("compression-options", new Json.Array ());
                    hdr_mode.set_array_member ("profiles", new Json.Array ());
                    hdr_mode.set_int_member ("automatic-bit-depth", 0);
                    hdr_mode.set_boolean_member ("continuous-alpha", false);
                    hdr_mode.set_string_member ("lossless", "unsupported");
                    hdr_mode.set_string_member ("sample-type", "none");
                    description.get_object_member ("hdr-representations").remove_member ("linear");
                    var sdr_mode = description.get_object_member ("sdr");
                    var original = sdr_mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if (token != "bc7-mode6") {
                            filtered.add_string_element (token);
                        }
                    }
                    sdr_mode.set_array_member ("compression-options", filtered);
                    sdr_mode.set_boolean_member ("advanced-still-textures", false);
                    sdr_mode.remove_member ("bptc-decoder-scope");
                }
                if (EncoderLayouts.supports_advanced_textures (format) && supports_bptc_modes) {
                    description.get_object_member ("hdr").set_string_member (
                        "bptc-decoder-scope", "bc6h-all-modes");
                    description.get_object_member ("sdr").set_string_member (
                        "bptc-decoder-scope", "bc7-all-modes");
                }
                var collection = description.get_object_member ("multipage");
                if (format.kind == EncoderKind.EXR) {
                    collection.set_boolean_member ("named-float-channels", parity_closure &&
                        collection.get_boolean_member ("available"));
                }
                if (format.kind in new EncoderKind[] { EncoderKind.ICO, EncoderKind.ICNS }) {
                    var icon_profiles = new Json.Array ();
                    if (final_layouts && collection.get_boolean_member ("available")) {
                        foreach (var token in format.kind == EncoderKind.ICO ?
                            new string[] { "dib", "indexed1", "indexed4", "indexed8" } :
                            new string[] { "mono", "jp2", "indexed4", "indexed8" }) {
                            icon_profiles.add_string_element (token);
                        }
                    }
                    collection.set_array_member ("legacy-layout-options", icon_profiles);
                }
                if (format.kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX,
                    EncoderKind.KTX2 }) {
                    collection.set_boolean_member ("cubemap", texture_layouts &&
                        collection.get_boolean_member ("available"));
                    collection.set_boolean_member ("mip-chain", texture_layouts &&
                        collection.get_boolean_member ("available"));
                    var expanded_layouts = supports_texture_layouts_v2 &&
                        collection.get_boolean_member ("available");
                    collection.set_boolean_member ("cube-mip-chain", expanded_layouts);
                    collection.set_boolean_member ("cube-array", expanded_layouts &&
                        cube_arrays);
                    var advanced_available = supports_advanced_collections &&
                        collection.get_boolean_member ("available");
                    collection.set_boolean_member ("advanced-texture-collections", advanced_available);
                    collection.set_boolean_member ("hdr-available", advanced_available && hdr.get_boolean ());
                    collection.set_boolean_member ("mip-array", advanced_available);
                    collection.set_boolean_member ("cube-array-mip-chain", advanced_available);
                    var hdr_layouts = new Json.Array ();
                    if (advanced_available) {
                        foreach (var block in new string[] { "none", "bc6h-ufloat-mode11",
                            "bc6h-sfloat-mode11" }) {
                            hdr_layouts.add_string_element (block);
                        }
                        if (format.kind == EncoderKind.KTX2) {
                            foreach (var footprint in new string[] { "4x4", "5x4", "5x5", "6x5",
                                "6x6", "8x5", "8x6", "8x8", "10x5", "10x6", "10x8", "10x10",
                                "12x10", "12x12" }) {
                                hdr_layouts.add_string_element ("astc-hdr-" + footprint);
                            }
                        }
                    }
                    if (advanced_profiles && advanced_available) {
                        hdr_layouts.add_string_element ("bc6h-ufloat-balanced");
                        hdr_layouts.add_string_element ("bc6h-sfloat-balanced");
                    }
                    collection.set_array_member ("hdr-layout-compression-options", hdr_layouts);
                    var layout_compression = new Json.Array ();
                    if (expanded_layouts) {
                        layout_compression.add_string_element ("none");
                        foreach (var block in EncoderLayouts.bc_compressions ()) {
                            layout_compression.add_string_element (block);
                        }
                    }
                    if (advanced_available) {
                        layout_compression.add_string_element ("bc7-mode6");
                    }
                    if (specialist_layouts && format.kind == EncoderKind.KTX2 && expanded_layouts) {
                        foreach (var block in new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" }) {
                            layout_compression.add_string_element (block);
                        }
                    }
                    if (advanced_profiles && advanced_available) {
                        layout_compression.add_string_element ("bc7-balanced");
                        foreach (var block in EncoderLayouts.astc_sdr_compressions (format)) {
                            layout_compression.add_string_element (block);
                        }
                    }
                    if (parity_closure && advanced_available) {
                        layout_compression.add_string_element ("bc7-linear");
                    }
                    collection.set_array_member ("layout-compression-options", layout_compression);
                }
                if (format.kind == EncoderKind.DDS) {
                    collection.set_boolean_member ("block-compression", bc_collections &&
                        collection.get_boolean_member ("available"));
                }
                if (format.kind == EncoderKind.KTX) {
                    collection.set_boolean_member ("block-compression", bc_ktx &&
                        collection.get_boolean_member ("available"));
                    if (!bc_ktx) {
                        var mode = description.get_object_member ("sdr");
                        var compression = new Json.Array ();
                        compression.add_string_element ("none");
                        if (generated_mipmaps) {
                            compression.add_string_element ("generate-mipmaps");
                        }
                        if (advanced_textures) {
                            compression.add_string_element ("bc7-mode6");
                        }
                        mode.set_array_member ("compression-options", compression);
                        mode.remove_member ("block-compression-lossy");
                        mode.remove_member ("bc1-continuous-alpha");
                        mode.remove_member ("bc2-alpha-bits");
                        mode.remove_member ("bc3-continuous-alpha");
                    }
                }
                if (format.kind == EncoderKind.KTX2) {
                    collection.set_boolean_member ("block-compression", bc_ktx2 &&
                        collection.get_boolean_member ("available"));
                    if (!bc_ktx2) {
                        var mode = description.get_object_member ("sdr");
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if (!token.has_prefix ("bc") ||
                                (advanced_textures && token == "bc7-mode6")) {
                                filtered.add_string_element (token);
                            }
                        }
                        mode.set_array_member ("compression-options", filtered);
                        mode.remove_member ("block-compression-lossy");
                        mode.remove_member ("bc1-continuous-alpha");
                        mode.remove_member ("bc2-alpha-bits");
                        mode.remove_member ("bc3-continuous-alpha");
                    }
                    collection.set_boolean_member ("bc-supercompression", bc_supercompression &&
                        collection.get_boolean_member ("available"));
                    if (!bc_supercompression) {
                        var mode = description.get_object_member ("sdr");
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if (token.has_prefix ("bc") && (token.has_suffix ("-zlib") ||
                                token.has_suffix ("-zstd"))) {
                                continue;
                            }
                            filtered.add_string_element (token);
                        }
                        mode.set_array_member ("compression-options", filtered);
                    }
                    collection.set_boolean_member ("zlib-compression", compressed_ktx &&
                        collection.get_boolean_member ("available"));
                    collection.set_boolean_member ("zstd-compression", zstd_ktx &&
                        collection.get_boolean_member ("available"));
                }
                if ((format.kind == EncoderKind.KTX2 && !zstd_ktx) ||
                    (format.kind == EncoderKind.DDS && !bc2) ||
                    (format.kind == EncoderKind.ICNS && !jp2_icon)) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    var unavailable = format.kind == EncoderKind.KTX2 ? "zstd" :
                        format.kind == EncoderKind.DDS ? "bc2" : "jp2";
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if (token != unavailable) {
                            filtered.add_string_element (token);
                        }
                    }
                    mode.set_array_member ("compression-options", filtered);
                    if (format.kind == EncoderKind.DDS) {
                        mode.remove_member ("bc2-alpha-bits");
                    }
                }
                if ((!legacy_icons && (format.kind == EncoderKind.ICO ||
                    format.kind == EncoderKind.ICNS)) ||
                    (!rgb565 && format.kind == EncoderKind.BMP)) {
                    var compression = new Json.Array ();
                    description.get_object_member ("sdr").set_array_member (
                        "compression-options", compression);
                    description.get_object_member ("sdr").remove_member ("rgb565-lossy");
                    description.get_object_member ("sdr").remove_member ("mono-binary-samples-only");
                }
                if (!icns_indexed && format.kind == EncoderKind.ICNS) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if (!token.has_prefix ("indexed")) {
                            filtered.add_string_element (token);
                        }
                    }
                    mode.set_array_member ("compression-options", filtered);
                    mode.remove_member ("indexed-fixed-palette-only");
                    mode.remove_member ("indexed-mini-binary-alpha");
                }
                if (!indexed && (format.kind == EncoderKind.BMP ||
                    format.kind == EncoderKind.ICO)) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if (!token.has_prefix ("indexed")) {
                            filtered.add_string_element (token);
                        }
                    }
                    mode.set_array_member ("compression-options", filtered);
                    mode.remove_member ("indexed-exact-palette-only");
                    mode.remove_member ("indexed-binary-alpha");
                }
                if (format.kind == EncoderKind.BMP && !bmp_rle) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if (token != "rle4" && token != "rle8") {
                            filtered.add_string_element (token);
                        }
                    }
                    mode.set_array_member ("compression-options", filtered);
                }
                if ((!bc_data || !supports_bc_signed) && (format.kind == EncoderKind.DDS ||
                    format.kind == EncoderKind.KTX || format.kind == EncoderKind.KTX2)) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if ((bc_data || (token != "bc4" && token != "bc5")) &&
                            (supports_bc_signed || (token != "bc4-snorm" && token != "bc5-snorm"))) {
                            filtered.add_string_element (token);
                        }
                    }
                    mode.set_array_member ("compression-options", filtered);
                }
                if (format.kind in new EncoderKind[] { EncoderKind.DDS, EncoderKind.KTX,
                    EncoderKind.KTX2, EncoderKind.BMP, EncoderKind.PAM }) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if ((!generated_mipmaps && token == "generate-mipmaps") ||
                            (!supports_generated_bc_mipmaps && token.has_prefix ("generate-mipmaps-")) ||
                            (!bmp_bitfields && token in new string[] { "rgb555", "bgra" }) ||
                            (!pam_gray && token in new string[] { "grayscale", "grayscale-alpha" })) {
                            continue;
                        }
                        filtered.add_string_element (token);
                    }
                    mode.set_array_member ("compression-options", filtered);
                    if (format.kind == EncoderKind.BMP) {
                        mode.set_boolean_member ("bgra-alpha", bmp_bitfields &&
                            mode.get_boolean_member ("available"));
                    } else if (format.kind == EncoderKind.PAM) {
                        mode.set_boolean_member ("exact-gray-samples", pam_gray &&
                            mode.get_boolean_member ("available"));
                    } else {
                        mode.set_boolean_member ("generated-mipmaps", generated_mipmaps &&
                            mode.get_boolean_member ("available"));
                    }
                }
                if (format.kind == EncoderKind.TIFF) {
                    foreach (var range in new string[] { "sdr", "hdr" }) {
                        var mode = description.get_object_member (range);
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if ((token != "packbits" || tiff_packbits) &&
                                (token != "zstd" || tiff_zstd) &&
                                (tiff_sample_layouts || !(token in new string[] {
                                    "grayscale", "grayscale-alpha", "planar", "tiled" })) &&
                                (range != "hdr" || tiff_linear_layouts ||
                                    !(token in new string[] { "planar", "tiled" })) &&
                                (range != "hdr" || tiff_linear_gray ||
                                    !(token in new string[] { "grayscale", "grayscale-alpha" }))) {
                                filtered.add_string_element (token);
                            }
                        }
                        mode.set_array_member ("compression-options", filtered);
                    }
                }
                if (format.kind == EncoderKind.JP2 || format.kind == EncoderKind.J2K) {
                    var mode = description.get_object_member ("sdr");
                    mode.set_boolean_member ("precision-layouts", jp2_precision_layouts &&
                        mode.get_boolean_member ("available"));
                    mode.set_boolean_member ("lossy-precision-layouts", jp2_lossy_layouts &&
                        mode.get_boolean_member ("available"));
                    if (!jp2_precision_layouts) {
                        var depths = new Json.Array ();
                        depths.add_int_element (8);
                        depths.add_int_element (16);
                        mode.set_array_member ("bit-depths", depths);
                        var compression = new Json.Array ();
                        foreach (var token in new string[] { "none", "deflate", "lzw" }) {
                            compression.add_string_element (token);
                        }
                        mode.set_array_member ("compression-options", compression);
                    }
                }
                if (format.kind == EncoderKind.KTX2) {
                    foreach (var range in new string[] { "sdr", "hdr" }) {
                        description.get_object_member (range).set_boolean_member (
                            "level-supercompression", final_layouts);
                    }
                    description.get_object_member ("multipage").set_boolean_member (
                        "level-supercompression", final_layouts);
                }
                if (!final_layouts) {
                    foreach (var range in new string[] { "sdr", "hdr" }) {
                        var mode = description.get_object_member (range);
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if (token.has_prefix ("signed-") || token.has_prefix ("ycbcr") ||
                                token.contains ("maxval-") || token.has_prefix ("blackandwhite")) {
                                continue;
                            }
                            filtered.add_string_element (token);
                        }
                        mode.set_array_member ("compression-options", filtered);
                    }
                }
                if (!specialist_layouts) {
                    foreach (var range in new string[] { "sdr", "hdr" }) {
                        var mode = description.get_object_member (range);
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if (token == "predictive" || token.has_prefix ("basis-") ||
                                token == "generate-mipmaps-bc7-mode6" ||
                                (range == "hdr" && token.has_prefix ("generate-mipmaps")) ||
                                (format.kind == EncoderKind.EXR && !(token in
                                    new string[] { "none", "deflate", "lzw" })) ||
                                (format.kind == EncoderKind.PFM && token == "grayscale")) {
                                continue;
                            }
                            filtered.add_string_element (token);
                        }
                        mode.set_array_member ("compression-options", filtered);
                    }
                    if (format.kind == EncoderKind.JPEG) {
                        var depths = new Json.Array ();
                        depths.add_int_element (8);
                        description.get_object_member ("sdr").set_array_member ("bit-depths", depths);
                    }
                }
                if (!parity_closure) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if (token != "bc7-linear" && token != "generate-mipmaps-bc7-linear") {
                            filtered.add_string_element (token);
                        }
                    }
                    mode.set_array_member ("compression-options", filtered);
                }
                if (!advanced_profiles) {
                    foreach (var range in new string[] { "sdr", "hdr" }) {
                        var mode = description.get_object_member (range);
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if (token.contains ("astc-srgb-") || token.contains ("astc-linear-") ||
                                token.has_suffix ("-balanced") ||
                                token in new string[] { "source-channels", "tiled-mipmaps", "tiled-ripmaps" }) {
                                continue;
                            }
                            filtered.add_string_element (token);
                        }
                        mode.set_array_member ("compression-options", filtered);
                    }
                    if (format.kind == EncoderKind.ASTC) {
                        var mode = description.get_object_member ("hdr");
                        mode.set_boolean_member ("available", false);
                        mode.set_boolean_member ("implemented", false);
                        mode.set_boolean_member ("required-baseline", false);
                        mode.set_array_member ("bit-depths", new Json.Array ());
                        mode.set_array_member ("compression-options", new Json.Array ());
                        description.get_object_member ("hdr-representations").remove_member ("linear");
                    } else {
                        var representations = description.get_object_member ("hdr-representations");
                        if (representations.has_member ("linear")) {
                            representations.get_object_member ("linear").set_array_member (
                                "compression-options", description.get_object_member ("hdr")
                                    .get_array_member ("compression-options"));
                        }
                    }
                }
                var tiff_item_metadata = format.kind == EncoderKind.TIFF &&
                    supports_tiff_static_hdr && supports_extended_sequence &&
                    collection.get_boolean_member_with_default ("direct-hdr-available", false);
                var item_metadata = tiff_item_metadata || ((format.kind == EncoderKind.HEIF ||
                    format.kind == EncoderKind.AVIF) && source_metadata &&
                    supports_extended_sequence && supports_heif_static_hdr &&
                    heif_collection_hdr &&
                    collection.get_boolean_member_with_default ("hdr-available", false));
                collection.set_boolean_member ("static-hdr-metadata", item_metadata);
                collection.set_boolean_member ("source-mastering-retention", item_metadata &&
                    source_metadata);
                collection.set_boolean_member ("measured-hdr-light", item_metadata &&
                    (tiff_item_metadata ? measured_light :
                        measured_items));
                if (format.kind == EncoderKind.HEIF || format.kind == EncoderKind.AVIF) {
                    collection.set_boolean_member ("extended-hdr-policies", item_metadata);
                }
                if (format.kind == EncoderKind.HEIF || format.kind == EncoderKind.AVIF) {
                    var sequence = description.get_object_member ("animation");
                    var frame_metadata = source_metadata && supports_extended_sequence &&
                        (format.kind == EncoderKind.HEIF ?
                            heif_sequence_hdr :
                            avif_frame_hdr) &&
                        sequence.get_boolean_member_with_default ("hdr-available", false);
                    sequence.set_boolean_member ("static-hdr-metadata", frame_metadata);
                    sequence.set_boolean_member ("source-mastering-retention", frame_metadata);
                }
                result.add_object_element (description);
            }
            var catalog = new Json.Object ();
            catalog.set_int_member ("version", 1);
            catalog.set_boolean_member ("incremental-sequence", incremental);
            catalog.set_boolean_member ("tiff-packbits", tiff_packbits);
            catalog.set_boolean_member ("tiff-zstd", tiff_zstd);
            catalog.set_boolean_member ("bc-data-textures", bc_data);
            catalog.set_boolean_member ("bc-signed-textures", supports_bc_signed);
            catalog.set_boolean_member ("texture-layouts", texture_layouts);
            catalog.set_boolean_member ("advanced-still-textures", advanced_textures);
            catalog.set_boolean_member ("bptc-all-mode-decode", supports_bptc_modes);
            catalog.set_boolean_member ("advanced-texture-collections", supports_advanced_collections);
            catalog.set_boolean_member ("texture-layouts-v2", supports_texture_layouts_v2);
            catalog.set_boolean_member ("texture-cube-arrays", cube_arrays);
            catalog.set_boolean_member ("ktx2-bc-supercompression", bc_supercompression);
            catalog.set_boolean_member ("generated-mipmaps", generated_mipmaps);
            catalog.set_boolean_member ("generated-bc-mipmaps", supports_generated_bc_mipmaps);
            catalog.set_boolean_member ("priority2-parity-closure", parity_closure);
            catalog.set_boolean_member ("priority2-advanced-profiles", advanced_profiles);
            catalog.set_boolean_member ("priority2-specialist-layouts", specialist_layouts);
            catalog.set_boolean_member ("priority2-final-layouts", final_layouts);
            catalog.set_boolean_member ("jp2-precision-layouts", jp2_precision_layouts);
            catalog.set_boolean_member ("jp2-lossy-precision-layouts", jp2_lossy_layouts);
            catalog.set_boolean_member ("tiff-sample-layouts", tiff_sample_layouts);
            catalog.set_boolean_member ("tiff-linear-sample-layouts", tiff_linear_layouts);
            catalog.set_boolean_member ("tiff-linear-gray-layouts", tiff_linear_gray);
            catalog.set_boolean_member ("tiff-collection-layouts", tiff_collection_layouts);
            catalog.set_boolean_member ("bmp-bitfield-variants", bmp_bitfields);
            catalog.set_boolean_member ("pam-gray", pam_gray);
            catalog.set_boolean_member ("ktx2-bc", bc_ktx2);
            catalog.set_boolean_member ("bmp-rle", bmp_rle);
            catalog.set_boolean_member ("icns-indexed", icns_indexed);
            catalog.set_boolean_member ("apng-range", apng_range);
            catalog.set_boolean_member ("sequence-descriptive-metadata", sequence_metadata);
            catalog.set_boolean_member ("extended-hdr", extended_hdr);
            catalog.set_boolean_member ("heif-static-hdr", supports_heif_static_hdr);
            catalog.set_boolean_member ("tiff-icc-static-hdr", supports_tiff_static_hdr);
            catalog.set_boolean_member ("extended-sequence-hdr", supports_extended_sequence);
            catalog.set_boolean_member ("measured-hdr-light", extended_hdr &&
                measured_light);
            catalog.set_boolean_member ("avif-sequence-content-light", supports_extended_sequence &&
                avif_light);
            catalog.set_boolean_member ("avif-sequence-frame-hdr", supports_extended_sequence &&
                source_metadata && avif_frame_hdr);
            catalog.set_boolean_member ("apng-static-hdr", supports_extended_sequence &&
                apng_static);
            catalog.set_boolean_member ("apng-source-mastering", source_metadata &&
                supports_extended_sequence && apng_mastering);
            catalog.set_boolean_member ("heif-sequence-static-hdr", source_metadata &&
                supports_extended_sequence && heif_sequence_hdr);
            catalog.set_boolean_member ("measured-hdr-items", supports_extended_sequence &&
                source_metadata && supports_heif_static_hdr &&
                heif_collection_hdr &&
                measured_items);
            catalog.set_boolean_member ("heif-collection-static-hdr", source_metadata &&
                supports_extended_sequence && supports_heif_static_hdr &&
                heif_collection_hdr);
            catalog.set_boolean_member ("png-gain-map", png_gain_map);
            catalog.set_boolean_member ("png-gain-map-pair", supports_png_pair);
            foreach (var carrier in new string[] { "uhdr", "heif", "avif" }) {
                var flag = carrier + "-gain-map-pair";
                var available = read_capability (object, flag);
                catalog.set_boolean_member (flag, available);
                var gamut = read_capability (object, flag + "-primaries");
                catalog.set_boolean_member (flag + "-primaries", available && gamut);
            }
            catalog.set_boolean_member ("jxl-gain-map", jxl_gain_map);
            catalog.set_boolean_member ("jxl-gain-map-profiles", supports_jxl_profiles);
            catalog.set_boolean_member ("jxl-gain-map-hlg", supports_jxl_hlg);
            catalog.set_boolean_member ("jxl-gain-map-pair", supports_jxl_pair);
            foreach (var carrier in new string[] { "png", "jxl" }) {
                describe_pair_flag (object, catalog, carrier, "-primaries",
                    carrier == "png" ? supports_png_pair : supports_jxl_pair);
            }
            foreach (var carrier in new string[] { "png", "jxl" }) {
                foreach (var suffix in new string[] { "-icc", "-icc-hdr" }) {
                    describe_pair_flag (object, catalog, carrier, suffix,
                        carrier == "png" ? supports_png_pair : supports_jxl_pair);
                }
            }
            foreach (var flag in new string[] { "exr-reference-white", "jxl-tone-metadata" }) {
                catalog.set_boolean_member (flag, read_capability (object, flag));
            }
            catalog.set_boolean_member ("source-metadata", source_metadata);
            catalog.set_array_member ("encoders", result);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (catalog);
            return Json.to_string (node, false);
        }

        /** Reads an optional worker flag without accepting non-Boolean JSON values. */
        private static bool read_capability (Json.Object object, string key) throws Error {
            var node = object.get_member (key);
            if (node == null) {
                return false;
            }
            if (node.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid encoder capability: %s", key);
            }
            return node.get_boolean ();
        }

        /** Validates an independent rendition option even when its parent is unavailable. */
        private static void describe_pair_flag (Json.Object source, Json.Object catalog,
                                                string carrier, string suffix,
                                                bool available) throws Error {
            var flag = carrier + "-gain-map-pair" + suffix;
            var capability = read_capability (source, flag);
            catalog.set_boolean_member (flag, available && capability);
        }
    }
}
