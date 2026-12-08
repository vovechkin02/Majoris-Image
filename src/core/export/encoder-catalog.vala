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
            var advanced_textures = object.get_member ("advanced-still-textures");
            if (advanced_textures != null && advanced_textures.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid advanced texture capability");
            }
            var supports_advanced_textures = advanced_textures != null &&
                advanced_textures.get_boolean ();
            var bptc_modes = object.get_member ("bptc-all-mode-decode");
            if (bptc_modes != null && bptc_modes.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid BPTC decoder capability");
            }
            var supports_bptc_modes = supports_advanced_textures && bptc_modes != null &&
                bptc_modes.get_boolean ();
            var advanced_collections = object.get_member ("advanced-texture-collections");
            if (advanced_collections != null && advanced_collections.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid advanced texture collection capability");
            }
            var supports_advanced_collections = supports_advanced_textures &&
                advanced_collections != null && advanced_collections.get_boolean ();
            var compressed_ktx = object.get_member ("ktx2-collection-zlib");
            var zstd_ktx = object.get_member ("ktx2-zstd");
            var tiff_packbits = object.get_member ("tiff-packbits");
            var tiff_zstd = object.get_member ("tiff-zstd");
            var bc_data = object.get_member ("bc-data-textures");
            var bc_signed = object.get_member ("bc-signed-textures");
            var texture_layouts = object.get_member ("texture-layouts");
            var texture_layouts_v2 = object.get_member ("texture-layouts-v2");
            var cube_arrays = object.get_member ("texture-cube-arrays");
            var bc_supercompression = object.get_member ("ktx2-bc-supercompression");
            var generated_mipmaps = object.get_member ("generated-mipmaps");
            var parity_closure = object.get_member ("priority2-parity-closure");
            if (parity_closure != null && parity_closure.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid parity closure capability");
            }
            var supports_parity_closure = parity_closure != null && parity_closure.get_boolean ();
            var advanced_profiles = object.get_member ("priority2-advanced-profiles");
            if (advanced_profiles != null && advanced_profiles.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid advanced profile capability");
            }
            var supports_advanced_profiles = advanced_profiles != null && advanced_profiles.get_boolean ();
            var specialist_layouts = object.get_member ("priority2-specialist-layouts");
            if (specialist_layouts != null && specialist_layouts.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid specialist codec capability");
            }
            var supports_specialist_layouts = specialist_layouts != null && specialist_layouts.get_boolean ();
            var final_layouts = object.get_member ("priority2-final-layouts");
            if (final_layouts != null && final_layouts.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid final layout capability");
            }
            var supports_final_layouts = final_layouts != null && final_layouts.get_boolean ();
            var generated_bc_mipmaps = object.get_member ("generated-bc-mipmaps");
            var jp2_precision_layouts = object.get_member ("jp2-precision-layouts");
            var jp2_lossy_layouts = object.get_member ("jp2-lossy-precision-layouts");
            var tiff_sample_layouts = object.get_member ("tiff-sample-layouts");
            var tiff_linear_layouts = object.get_member ("tiff-linear-sample-layouts");
            var tiff_linear_gray = object.get_member ("tiff-linear-gray-layouts");
            var tiff_collection_layouts = object.get_member ("tiff-collection-layouts");
            var bmp_bitfields = object.get_member ("bmp-bitfield-variants");
            var pam_gray = object.get_member ("pam-gray");
            var bc_ktx = object.get_member ("ktx-bc");
            var bc_ktx2 = object.get_member ("ktx2-bc");
            var bc2 = object.get_member ("dds-bc2");
            var bc_collections = object.get_member ("dds-bc-collections");
            var jp2_icon = object.get_member ("icns-jp2");
            var icns_indexed = object.get_member ("icns-indexed");
            var legacy_icons = object.get_member ("legacy-icon-variants");
            var rgb565 = object.get_member ("bmp-rgb565");
            var bmp_rle = object.get_member ("bmp-rle");
            var indexed = object.get_member ("indexed-bitmap-variants");
            if ((generated_mipmaps != null && generated_mipmaps.get_value_type () != typeof (bool)) ||
                (generated_bc_mipmaps != null && generated_bc_mipmaps.get_value_type () != typeof (bool)) ||
                (jp2_precision_layouts != null && jp2_precision_layouts.get_value_type () != typeof (bool)) ||
                (jp2_lossy_layouts != null && jp2_lossy_layouts.get_value_type () != typeof (bool)) ||
                (tiff_sample_layouts != null && tiff_sample_layouts.get_value_type () != typeof (bool)) ||
                (tiff_linear_layouts != null && tiff_linear_layouts.get_value_type () != typeof (bool)) ||
                (tiff_linear_gray != null && tiff_linear_gray.get_value_type () != typeof (bool)) ||
                (tiff_collection_layouts != null &&
                    tiff_collection_layouts.get_value_type () != typeof (bool)) ||
                (bmp_bitfields != null && bmp_bitfields.get_value_type () != typeof (bool)) ||
                (pam_gray != null && pam_gray.get_value_type () != typeof (bool)) ||
                (compressed_ktx != null && compressed_ktx.get_value_type () != typeof (bool)) ||
                (zstd_ktx != null && zstd_ktx.get_value_type () != typeof (bool)) ||
                (tiff_packbits != null && tiff_packbits.get_value_type () != typeof (bool)) ||
                (tiff_zstd != null && tiff_zstd.get_value_type () != typeof (bool)) ||
                (bc_data != null && bc_data.get_value_type () != typeof (bool)) ||
                (bc_signed != null && bc_signed.get_value_type () != typeof (bool)) ||
                (texture_layouts != null && texture_layouts.get_value_type () != typeof (bool)) ||
                (texture_layouts_v2 != null && texture_layouts_v2.get_value_type () != typeof (bool)) ||
                (cube_arrays != null && cube_arrays.get_value_type () != typeof (bool)) ||
                (bc_supercompression != null &&
                    bc_supercompression.get_value_type () != typeof (bool)) ||
                (bc_ktx != null && bc_ktx.get_value_type () != typeof (bool)) ||
                (bc_ktx2 != null && bc_ktx2.get_value_type () != typeof (bool)) ||
                (bc2 != null && bc2.get_value_type () != typeof (bool)) ||
                (bc_collections != null && bc_collections.get_value_type () != typeof (bool)) ||
                (jp2_icon != null && jp2_icon.get_value_type () != typeof (bool)) ||
                (icns_indexed != null && icns_indexed.get_value_type () != typeof (bool)) ||
                (legacy_icons != null && legacy_icons.get_value_type () != typeof (bool)) ||
                (rgb565 != null && rgb565.get_value_type () != typeof (bool)) ||
                (bmp_rle != null && bmp_rle.get_value_type () != typeof (bool)) ||
                (indexed != null && indexed.get_value_type () != typeof (bool))) {
                throw new ImageError.INVALID_RESPONSE ("Invalid still variant capability");
            }
            var supports_cube_arrays = cube_arrays != null && cube_arrays.get_boolean ();
            var supports_bc_supercompression = bc_supercompression != null &&
                bc_supercompression.get_boolean ();
            var supports_generated_mipmaps = generated_mipmaps != null && generated_mipmaps.get_boolean ();
            var supports_generated_bc_mipmaps = supports_generated_mipmaps &&
                generated_bc_mipmaps != null && generated_bc_mipmaps.get_boolean ();
            var supports_jp2_lossy_layouts = jp2_lossy_layouts != null &&
                jp2_lossy_layouts.get_boolean ();
            var supports_jp2_precision_layouts = jp2_precision_layouts != null &&
                jp2_precision_layouts.get_boolean ();
            var supports_tiff_linear_gray = tiff_linear_gray != null && tiff_linear_gray.get_boolean ();
            var supports_tiff_collection_layouts = tiff_collection_layouts != null &&
                tiff_collection_layouts.get_boolean ();
            var supports_tiff_linear_layouts = tiff_linear_layouts != null &&
                tiff_linear_layouts.get_boolean ();
            var supports_tiff_sample_layouts = tiff_sample_layouts != null &&
                tiff_sample_layouts.get_boolean ();
            var supports_bmp_bitfields = bmp_bitfields != null && bmp_bitfields.get_boolean ();
            var supports_pam_gray = pam_gray != null && pam_gray.get_boolean ();
            var supports_ktx_zlib = compressed_ktx != null && compressed_ktx.get_boolean ();
            var supports_ktx_zstd = zstd_ktx != null && zstd_ktx.get_boolean ();
            var supports_tiff_packbits = tiff_packbits != null && tiff_packbits.get_boolean ();
            var supports_tiff_zstd = tiff_zstd != null && tiff_zstd.get_boolean ();
            var supports_bc_data = bc_data != null && bc_data.get_boolean ();
            var supports_texture_layouts = texture_layouts != null && texture_layouts.get_boolean ();
            var supports_texture_layouts_v2 = supports_texture_layouts &&
                texture_layouts_v2 != null && texture_layouts_v2.get_boolean ();
            var supports_bc_signed = supports_bc_data && bc_signed != null &&
                bc_signed.get_boolean ();
            var supports_ktx_bc = bc_ktx != null && bc_ktx.get_boolean ();
            var supports_ktx2_bc = bc_ktx2 != null && bc_ktx2.get_boolean ();
            var supports_bc2 = bc2 != null && bc2.get_boolean ();
            var supports_bc_collections = bc_collections != null && bc_collections.get_boolean ();
            var supports_icns_indexed = icns_indexed != null && icns_indexed.get_boolean ();
            var supports_icns_jp2 = jp2_icon != null && jp2_icon.get_boolean ();
            var supports_legacy_icons = legacy_icons != null && legacy_icons.get_boolean ();
            var supports_rgb565 = rgb565 != null && rgb565.get_boolean ();
            var supports_bmp_rle = bmp_rle != null && bmp_rle.get_boolean ();
            var supports_indexed = indexed != null && indexed.get_boolean ();
            var incremental = object.get_member ("incremental-sequence");
            if (incremental != null && incremental.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid incremental sequence capability");
            }
            var supports_incremental = incremental != null && incremental.get_boolean ();
            var extended_hdr = object.get_member ("extended-hdr");
            if (extended_hdr != null && extended_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid extended HDR capability");
            }
            var supports_extended_hdr = extended_hdr != null && extended_hdr.get_boolean ();
            var measured_light = object.get_member ("measured-hdr-light");
            if (measured_light != null && measured_light.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HDR measurement capability");
            }
            var measured_items = object.get_member ("measured-hdr-items");
            if (measured_items != null && measured_items.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HDR item measurement capability");
            }
            var extended_sequence = object.get_member ("extended-sequence-hdr");
            if (extended_sequence != null && extended_sequence.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid extended sequence HDR capability");
            }
            var supports_extended_sequence = supports_extended_hdr && extended_sequence != null &&
                extended_sequence.get_boolean ();
            var avif_light = object.get_member ("avif-sequence-content-light");
            if (avif_light != null && avif_light.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid AVIF content-light capability");
            }
            var avif_frame_hdr = object.get_member ("avif-sequence-frame-hdr");
            if (avif_frame_hdr != null && avif_frame_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid AVIF frame HDR capability");
            }
            var apng_static = object.get_member ("apng-static-hdr");
            if (apng_static != null && apng_static.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid APNG static HDR capability");
            }
            var apng_mastering = object.get_member ("apng-source-mastering");
            if (apng_mastering != null && apng_mastering.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid APNG mastering capability");
            }
            var heif_sequence_hdr = object.get_member ("heif-sequence-static-hdr");
            if (heif_sequence_hdr != null && heif_sequence_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HEIF sequence HDR capability");
            }
            var heif_collection_hdr = object.get_member ("heif-collection-static-hdr");
            if (heif_collection_hdr != null &&
                heif_collection_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HEIF collection HDR capability");
            }
            var apng_range = object.get_member ("apng-range");
            if (apng_range != null && apng_range.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid APNG range capability");
            }
            var source_metadata = object.get_member ("source-metadata");
            if (source_metadata != null && source_metadata.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid source metadata capability");
            }
            var supports_source_metadata = source_metadata != null && source_metadata.get_boolean ();
            var heif_static_hdr = object.get_member ("heif-static-hdr");
            if (heif_static_hdr != null && heif_static_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid HEIF static HDR capability");
            }
            var supports_heif_static_hdr = supports_extended_hdr && heif_static_hdr != null &&
                heif_static_hdr.get_boolean ();
            var tiff_static_hdr = object.get_member ("tiff-icc-static-hdr");
            if (tiff_static_hdr != null && tiff_static_hdr.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid TIFF ICC HDR metadata capability");
            }
            var supports_tiff_static_hdr = supports_extended_hdr && tiff_static_hdr != null &&
                tiff_static_hdr.get_boolean ();
            var png_gain_map = object.get_member ("png-gain-map");
            if (png_gain_map != null && png_gain_map.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid PNG gain-map capability");
            }
            var supports_png_gain_map = png_gain_map != null && png_gain_map.get_boolean ();
            var png_pair = object.get_member ("png-gain-map-pair");
            if (png_pair != null && png_pair.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid PNG rendition pair capability");
            }
            var supports_png_pair = supports_png_gain_map && png_pair != null &&
                png_pair.get_boolean ();
            var jxl_gain_map = object.get_member ("jxl-gain-map");
            if (jxl_gain_map != null && jxl_gain_map.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL gain-map capability");
            }
            var supports_jxl_gain_map = jxl_gain_map != null && jxl_gain_map.get_boolean ();
            var jxl_profiles = object.get_member ("jxl-gain-map-profiles");
            if (jxl_profiles != null && jxl_profiles.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE (
                    "Invalid JPEG XL gain-map profile capability");
            }
            var supports_jxl_profiles = supports_jxl_gain_map && jxl_profiles != null &&
                jxl_profiles.get_boolean ();
            var jxl_hlg = object.get_member ("jxl-gain-map-hlg");
            if (jxl_hlg != null && jxl_hlg.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL HLG gain-map capability");
            }
            var supports_jxl_hlg = supports_jxl_profiles && jxl_hlg != null &&
                jxl_hlg.get_boolean ();
            var jxl_pair = object.get_member ("jxl-gain-map-pair");
            if (jxl_pair != null && jxl_pair.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL rendition pair capability");
            }
            var supports_jxl_pair = supports_jxl_hlg && jxl_pair != null && jxl_pair.get_boolean ();
            foreach (var carrier in new string[] { "uhdr", "heif", "avif" }) {
                var capability = object.get_member (carrier + "-gain-map-pair");
                if (capability != null && capability.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid Ultra HDR pair capability");
                }
            }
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
                    multipage != null && multipage.get_boolean (), supports_incremental,
                    supports_extended_hdr, supports_source_metadata, supports_extended_sequence,
                    supports_heif_static_hdr, supports_jxl_gain_map, supports_jxl_profiles,
                    supports_jxl_hlg, supports_png_gain_map, supports_tiff_static_hdr);
                if (EncoderLayouts.supports_advanced_textures (format) && !supports_advanced_textures) {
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
                    collection.set_boolean_member ("named-float-channels", supports_parity_closure &&
                        collection.get_boolean_member ("available"));
                }
                if (format.kind in new EncoderKind[] { EncoderKind.ICO, EncoderKind.ICNS }) {
                    var icon_profiles = new Json.Array ();
                    if (supports_final_layouts && collection.get_boolean_member ("available")) {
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
                    collection.set_boolean_member ("cubemap", supports_texture_layouts &&
                        collection.get_boolean_member ("available"));
                    collection.set_boolean_member ("mip-chain", supports_texture_layouts &&
                        collection.get_boolean_member ("available"));
                    var expanded_layouts = supports_texture_layouts_v2 &&
                        collection.get_boolean_member ("available");
                    collection.set_boolean_member ("cube-mip-chain", expanded_layouts);
                    collection.set_boolean_member ("cube-array", expanded_layouts &&
                        supports_cube_arrays);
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
                    if (supports_advanced_profiles && advanced_available) {
                        hdr_layouts.add_string_element ("bc6h-ufloat-balanced");
                        hdr_layouts.add_string_element ("bc6h-sfloat-balanced");
                    }
                    collection.set_array_member ("hdr-layout-compression-options", hdr_layouts);
                    var layout_compression = new Json.Array ();
                    if (expanded_layouts) {
                        foreach (var block in new string[] { "none", "bc1", "bc2", "bc3",
                            "bc4", "bc5", "bc4-snorm", "bc5-snorm" }) {
                            layout_compression.add_string_element (block);
                        }
                    }
                    if (advanced_available) {
                        layout_compression.add_string_element ("bc7-mode6");
                    }
                    if (supports_specialist_layouts && format.kind == EncoderKind.KTX2 && expanded_layouts) {
                        foreach (var block in new string[] { "basis-etc1s", "basis-uastc", "basis-uastc-zstd" }) {
                            layout_compression.add_string_element (block);
                        }
                    }
                    if (supports_advanced_profiles && advanced_available) {
                        layout_compression.add_string_element ("bc7-balanced");
                        foreach (var block in EncoderLayouts.astc_sdr_compressions (format)) {
                            layout_compression.add_string_element (block);
                        }
                    }
                    if (supports_parity_closure && advanced_available) {
                        layout_compression.add_string_element ("bc7-linear");
                    }
                    collection.set_array_member ("layout-compression-options", layout_compression);
                }
                if (format.kind == EncoderKind.DDS) {
                    collection.set_boolean_member ("block-compression", supports_bc_collections &&
                        collection.get_boolean_member ("available"));
                }
                if (format.kind == EncoderKind.KTX) {
                    collection.set_boolean_member ("block-compression", supports_ktx_bc &&
                        collection.get_boolean_member ("available"));
                    if (!supports_ktx_bc) {
                        var mode = description.get_object_member ("sdr");
                        var compression = new Json.Array ();
                        compression.add_string_element ("none");
                        if (supports_generated_mipmaps) {
                            compression.add_string_element ("generate-mipmaps");
                        }
                        if (supports_advanced_textures) {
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
                    collection.set_boolean_member ("block-compression", supports_ktx2_bc &&
                        collection.get_boolean_member ("available"));
                    if (!supports_ktx2_bc) {
                        var mode = description.get_object_member ("sdr");
                        var original = mode.get_array_member ("compression-options");
                        var filtered = new Json.Array ();
                        for (uint option = 0; option < original.get_length (); option++) {
                            var token = original.get_string_element (option);
                            if (!token.has_prefix ("bc") ||
                                (supports_advanced_textures && token == "bc7-mode6")) {
                                filtered.add_string_element (token);
                            }
                        }
                        mode.set_array_member ("compression-options", filtered);
                        mode.remove_member ("block-compression-lossy");
                        mode.remove_member ("bc1-continuous-alpha");
                        mode.remove_member ("bc2-alpha-bits");
                        mode.remove_member ("bc3-continuous-alpha");
                    }
                    collection.set_boolean_member ("bc-supercompression", supports_bc_supercompression &&
                        collection.get_boolean_member ("available"));
                    if (!supports_bc_supercompression) {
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
                    collection.set_boolean_member ("zlib-compression", supports_ktx_zlib &&
                        collection.get_boolean_member ("available"));
                    collection.set_boolean_member ("zstd-compression", supports_ktx_zstd &&
                        collection.get_boolean_member ("available"));
                }
                if ((format.kind == EncoderKind.KTX2 && !supports_ktx_zstd) ||
                    (format.kind == EncoderKind.DDS && !supports_bc2) ||
                    (format.kind == EncoderKind.ICNS && !supports_icns_jp2)) {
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
                if ((!supports_legacy_icons && (format.kind == EncoderKind.ICO ||
                    format.kind == EncoderKind.ICNS)) ||
                    (!supports_rgb565 && format.kind == EncoderKind.BMP)) {
                    var compression = new Json.Array ();
                    description.get_object_member ("sdr").set_array_member (
                        "compression-options", compression);
                    description.get_object_member ("sdr").remove_member ("rgb565-lossy");
                    description.get_object_member ("sdr").remove_member ("mono-binary-samples-only");
                }
                if (!supports_icns_indexed && format.kind == EncoderKind.ICNS) {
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
                if (!supports_indexed && (format.kind == EncoderKind.BMP ||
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
                if (format.kind == EncoderKind.BMP && !supports_bmp_rle) {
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
                if ((!supports_bc_data || !supports_bc_signed) && (format.kind == EncoderKind.DDS ||
                    format.kind == EncoderKind.KTX || format.kind == EncoderKind.KTX2)) {
                    var mode = description.get_object_member ("sdr");
                    var original = mode.get_array_member ("compression-options");
                    var filtered = new Json.Array ();
                    for (uint option = 0; option < original.get_length (); option++) {
                        var token = original.get_string_element (option);
                        if ((supports_bc_data || (token != "bc4" && token != "bc5")) &&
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
                        if ((!supports_generated_mipmaps && token == "generate-mipmaps") ||
                            (!supports_generated_bc_mipmaps && token.has_prefix ("generate-mipmaps-")) ||
                            (!supports_bmp_bitfields && token in new string[] { "rgb555", "bgra" }) ||
                            (!supports_pam_gray && token in new string[] { "grayscale", "grayscale-alpha" })) {
                            continue;
                        }
                        filtered.add_string_element (token);
                    }
                    mode.set_array_member ("compression-options", filtered);
                    if (format.kind == EncoderKind.BMP) {
                        mode.set_boolean_member ("bgra-alpha", supports_bmp_bitfields &&
                            mode.get_boolean_member ("available"));
                    } else if (format.kind == EncoderKind.PAM) {
                        mode.set_boolean_member ("exact-gray-samples", supports_pam_gray &&
                            mode.get_boolean_member ("available"));
                    } else {
                        mode.set_boolean_member ("generated-mipmaps", supports_generated_mipmaps &&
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
                            if ((token != "packbits" || supports_tiff_packbits) &&
                                (token != "zstd" || supports_tiff_zstd) &&
                                (supports_tiff_sample_layouts || !(token in new string[] {
                                    "grayscale", "grayscale-alpha", "planar", "tiled" })) &&
                                (range != "hdr" || supports_tiff_linear_layouts ||
                                    !(token in new string[] { "planar", "tiled" })) &&
                                (range != "hdr" || supports_tiff_linear_gray ||
                                    !(token in new string[] { "grayscale", "grayscale-alpha" }))) {
                                filtered.add_string_element (token);
                            }
                        }
                        mode.set_array_member ("compression-options", filtered);
                    }
                }
                if (format.kind == EncoderKind.JP2 || format.kind == EncoderKind.J2K) {
                    var mode = description.get_object_member ("sdr");
                    mode.set_boolean_member ("precision-layouts", supports_jp2_precision_layouts &&
                        mode.get_boolean_member ("available"));
                    mode.set_boolean_member ("lossy-precision-layouts", supports_jp2_lossy_layouts &&
                        mode.get_boolean_member ("available"));
                    if (!supports_jp2_precision_layouts) {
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
                            "level-supercompression", supports_final_layouts);
                    }
                    description.get_object_member ("multipage").set_boolean_member (
                        "level-supercompression", supports_final_layouts);
                }
                if (!supports_final_layouts) {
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
                if (!supports_specialist_layouts) {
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
                if (!supports_parity_closure) {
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
                if (!supports_advanced_profiles) {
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
                    format.kind == EncoderKind.AVIF) && supports_source_metadata &&
                    supports_extended_sequence && supports_heif_static_hdr &&
                    heif_collection_hdr != null && heif_collection_hdr.get_boolean () &&
                    collection.get_boolean_member_with_default ("hdr-available", false));
                collection.set_boolean_member ("static-hdr-metadata", item_metadata);
                collection.set_boolean_member ("source-mastering-retention", item_metadata &&
                    supports_source_metadata);
                collection.set_boolean_member ("measured-hdr-light", item_metadata &&
                    (tiff_item_metadata ? measured_light != null && measured_light.get_boolean () :
                        measured_items != null && measured_items.get_boolean ()));
                if (format.kind == EncoderKind.HEIF || format.kind == EncoderKind.AVIF) {
                    collection.set_boolean_member ("extended-hdr-policies", item_metadata);
                }
                if (format.kind == EncoderKind.HEIF || format.kind == EncoderKind.AVIF) {
                    var sequence = description.get_object_member ("animation");
                    var frame_metadata = supports_source_metadata && supports_extended_sequence &&
                        (format.kind == EncoderKind.HEIF ?
                            heif_sequence_hdr != null && heif_sequence_hdr.get_boolean () :
                            avif_frame_hdr != null && avif_frame_hdr.get_boolean ()) &&
                        sequence.get_boolean_member_with_default ("hdr-available", false);
                    sequence.set_boolean_member ("static-hdr-metadata", frame_metadata);
                    sequence.set_boolean_member ("source-mastering-retention", frame_metadata);
                }
                result.add_object_element (description);
            }
            var catalog = new Json.Object ();
            catalog.set_int_member ("version", 1);
            catalog.set_boolean_member ("incremental-sequence", supports_incremental);
            catalog.set_boolean_member ("tiff-packbits", supports_tiff_packbits);
            catalog.set_boolean_member ("tiff-zstd", supports_tiff_zstd);
            catalog.set_boolean_member ("bc-data-textures", supports_bc_data);
            catalog.set_boolean_member ("bc-signed-textures", supports_bc_signed);
            catalog.set_boolean_member ("texture-layouts", supports_texture_layouts);
            catalog.set_boolean_member ("advanced-still-textures", supports_advanced_textures);
            catalog.set_boolean_member ("bptc-all-mode-decode", supports_bptc_modes);
            catalog.set_boolean_member ("advanced-texture-collections", supports_advanced_collections);
            catalog.set_boolean_member ("texture-layouts-v2", supports_texture_layouts_v2);
            catalog.set_boolean_member ("texture-cube-arrays", supports_cube_arrays);
            catalog.set_boolean_member ("ktx2-bc-supercompression", supports_bc_supercompression);
            catalog.set_boolean_member ("generated-mipmaps", supports_generated_mipmaps);
            catalog.set_boolean_member ("generated-bc-mipmaps", supports_generated_bc_mipmaps);
            catalog.set_boolean_member ("priority2-parity-closure", supports_parity_closure);
            catalog.set_boolean_member ("priority2-advanced-profiles", supports_advanced_profiles);
            catalog.set_boolean_member ("priority2-specialist-layouts", supports_specialist_layouts);
            catalog.set_boolean_member ("priority2-final-layouts", supports_final_layouts);
            catalog.set_boolean_member ("jp2-precision-layouts", supports_jp2_precision_layouts);
            catalog.set_boolean_member ("jp2-lossy-precision-layouts", supports_jp2_lossy_layouts);
            catalog.set_boolean_member ("tiff-sample-layouts", supports_tiff_sample_layouts);
            catalog.set_boolean_member ("tiff-linear-sample-layouts", supports_tiff_linear_layouts);
            catalog.set_boolean_member ("tiff-linear-gray-layouts", supports_tiff_linear_gray);
            catalog.set_boolean_member ("tiff-collection-layouts", supports_tiff_collection_layouts);
            catalog.set_boolean_member ("bmp-bitfield-variants", supports_bmp_bitfields);
            catalog.set_boolean_member ("pam-gray", supports_pam_gray);
            catalog.set_boolean_member ("ktx2-bc", supports_ktx2_bc);
            catalog.set_boolean_member ("bmp-rle", supports_bmp_rle);
            catalog.set_boolean_member ("icns-indexed", supports_icns_indexed);
            catalog.set_boolean_member ("apng-range", apng_range != null && apng_range.get_boolean ());
            catalog.set_boolean_member ("extended-hdr", supports_extended_hdr);
            catalog.set_boolean_member ("heif-static-hdr", supports_heif_static_hdr);
            catalog.set_boolean_member ("tiff-icc-static-hdr", supports_tiff_static_hdr);
            catalog.set_boolean_member ("extended-sequence-hdr", supports_extended_sequence);
            catalog.set_boolean_member ("measured-hdr-light", supports_extended_hdr &&
                measured_light != null && measured_light.get_boolean ());
            catalog.set_boolean_member ("avif-sequence-content-light", supports_extended_sequence &&
                avif_light != null && avif_light.get_boolean ());
            catalog.set_boolean_member ("avif-sequence-frame-hdr", supports_extended_sequence &&
                supports_source_metadata && avif_frame_hdr != null && avif_frame_hdr.get_boolean ());
            catalog.set_boolean_member ("apng-static-hdr", supports_extended_sequence &&
                apng_static != null && apng_static.get_boolean ());
            catalog.set_boolean_member ("apng-source-mastering", supports_source_metadata &&
                supports_extended_sequence && apng_mastering != null &&
                apng_mastering.get_boolean ());
            catalog.set_boolean_member ("heif-sequence-static-hdr", supports_source_metadata &&
                supports_extended_sequence && heif_sequence_hdr != null &&
                heif_sequence_hdr.get_boolean ());
            catalog.set_boolean_member ("measured-hdr-items", supports_extended_sequence &&
                supports_source_metadata && supports_heif_static_hdr &&
                heif_collection_hdr != null && heif_collection_hdr.get_boolean () &&
                measured_items != null && measured_items.get_boolean ());
            catalog.set_boolean_member ("heif-collection-static-hdr", supports_source_metadata &&
                supports_extended_sequence && supports_heif_static_hdr &&
                heif_collection_hdr != null && heif_collection_hdr.get_boolean ());
            catalog.set_boolean_member ("png-gain-map", supports_png_gain_map);
            catalog.set_boolean_member ("png-gain-map-pair", supports_png_pair);
            foreach (var carrier in new string[] { "uhdr", "heif", "avif" }) {
                var flag = carrier + "-gain-map-pair";
                var available = object.get_boolean_member_with_default (flag, false);
                catalog.set_boolean_member (flag, available);
                var gamut = object.get_member (flag + "-primaries");
                if (gamut != null && gamut.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid Ultra HDR rendition gamut capability");
                }
                catalog.set_boolean_member (flag + "-primaries", available && gamut != null &&
                    gamut.get_boolean ());
            }
            catalog.set_boolean_member ("jxl-gain-map", supports_jxl_gain_map);
            catalog.set_boolean_member ("jxl-gain-map-profiles", supports_jxl_profiles);
            catalog.set_boolean_member ("jxl-gain-map-hlg", supports_jxl_hlg);
            catalog.set_boolean_member ("jxl-gain-map-pair", supports_jxl_pair);
            foreach (var carrier in new string[] { "png", "jxl" }) {
                var flag = carrier + "-gain-map-pair-primaries";
                var capability = object.get_member (flag);
                if (capability != null && capability.get_value_type () != typeof (bool)) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid explicit rendition primaries capability");
                }
                catalog.set_boolean_member (flag, (carrier == "png" ? supports_png_pair :
                    supports_jxl_pair) && capability != null && capability.get_boolean ());
            }
            foreach (var carrier in new string[] { "png", "jxl" }) {
                foreach (var suffix in new string[] { "-icc", "-icc-hdr" }) {
                    var flag = carrier + "-gain-map-pair" + suffix;
                    var capability = object.get_member (flag);
                    if (capability != null && capability.get_value_type () != typeof (bool)) {
                        throw new ImageError.INVALID_RESPONSE ("Invalid custom rendition ICC capability");
                    }
                    catalog.set_boolean_member (flag, (carrier == "png" ? supports_png_pair :
                        supports_jxl_pair) && capability != null && capability.get_boolean ());
                }
            }
            var exr_white = object.get_member ("exr-reference-white");
            if (exr_white != null && exr_white.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid OpenEXR reference-white capability");
            }
            catalog.set_boolean_member ("exr-reference-white", exr_white != null &&
                exr_white.get_boolean ());
            var jxl_tone = object.get_member ("jxl-tone-metadata");
            if (jxl_tone != null && jxl_tone.get_value_type () != typeof (bool)) {
                throw new ImageError.INVALID_RESPONSE ("Invalid JPEG XL tone-metadata capability");
            }
            catalog.set_boolean_member ("jxl-tone-metadata", jxl_tone != null &&
                jxl_tone.get_boolean ());
            catalog.set_boolean_member ("source-metadata", supports_source_metadata);
            catalog.set_array_member ("encoders", result);
            var node = new Json.Node (Json.NodeType.OBJECT);
            node.set_object (catalog);
            return Json.to_string (node, false);
        }
    }
}
