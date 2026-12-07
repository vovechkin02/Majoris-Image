namespace ImageKit {
    /** Coordinates encoding, source protection, and safe destination publication. */
    public sealed class EncoderRegistry : Object {
        private const int64 MAX_EXPORT_BYTES = 268435456;
        private const int64 MAX_GAIN_MAP_PAIR_PIXELS = 160 * 1024 * 1024 / 14;

        private WorkerClient worker = new WorkerClient ();

        /** Reports sequence staging and publication on the calling main context.
         * The destination (first destination for a batch) identifies the transaction;
         * completed counts staged images or published stills. Only "complete" means
         * the entire requested range has been published.
         */
        public signal void sequence_progress (File destination, int completed, int total,
                                               string phase);

        /** Pins and verifies a native source before beginning a destination transaction. */
        [CCode (cname = "image_export_prepare_async",
                finish_name = "image_export_prepare_finish",
                cheader_filename = "export-transfer.h")]
        private static extern async void* prepare_export (File source, File destination,
                                                           Cancellable stop) throws Error;

        /** Releases the source descriptor or token retained for export protection. */
        [CCode (cname = "image_export_source_free", cheader_filename = "export-transfer.h")]
        private static extern void release_export_source (void* protected_source);

        /** Returns a staging input referring to the original retained native inode. */
        [CCode (cname = "image_export_source_file", cheader_filename = "export-transfer.h")]
        private static extern File pinned_file (void* protected_source);

        /** Transfers a completed worker export using safe native/remote publication semantics. */
        [CCode (cname = "image_export_transfer_async",
                finish_name = "image_export_transfer_finish", cheader_filename = "export-transfer.h")]
        private static extern async Bytes? transfer_output (string path, File destination,
                                                             void* protected_source,
                                                             int64 limit, Cancellable stop)
            throws Error;

        /**
         * Queries the installed sandboxed worker for supported still-image and animation export modes.
         *
         * Returns a version-1 JSON catalog of format IDs, aliases, MIME types, extensions,
         * SDR/HDR availability and meaningful codec controls. This is a fresh snapshot, not a
         * guarantee that any particular source can be exported. Cancellation and worker errors
         * propagate to the caller; malformed or mismatched catalogs raise INVALID_RESPONSE.
         */
        public async string installed_encoders (Cancellable? cancel = null) throws Error {
            var stop = cancel ?? new Cancellable ();
            var output = yield worker.run (null, "encoders", null, stop);
            try {
                var response = yield WorkerClient.read_text (output, stop);
                stop.set_error_if_cancelled ();
                return describe_encoders (response);
            } finally {
                WorkerClient.cleanup (output);
            }
        }

        /** Validates installation facts before building the catalog from Core's format policy. */
        private static string describe_encoders (string response) throws Error {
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
                if (format.supports_advanced_textures () && !supports_advanced_textures) {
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
                if (format.supports_advanced_textures () && supports_bptc_modes) {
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
                        foreach (var block in format.astc_sdr_compressions ()) {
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

        /** Stages the pinned source and encodes full-resolution fallback pixels in isolation. */
        private async string encode_fallback (ImageSource source, void* protected_source,
                                              ExportOptions settings, RenderOptions recipe,
                                              Cancellable stop, Error original,
                                              ImageDocument? selection) throws Error {
#if HAVE_GLYCIN
            // Coefficient transforms must never degrade to pixel re-encoding.
            var capability = EncoderFormat.lookup (settings.format);
            if (recipe.version == 4 || capability.is_coefficient_export (settings) ||
                (settings.format == "exr" && settings.compression == "source-channels") ||
                GlycinFallback.installed ().length == 0) {
                throw original;
            }
            ImageProbe? animation = null;
            if (selection != null && selection.animated) {
                // Glycin exposes verified animation selection only for the known APNG route.
                if (selection.mime_type != "image/apng") {
                    throw original;
                }
                animation = selection.probe;
            } else if (selection != null && (selection.page != 0 || selection.page_count != 1)) {
                throw original;
            }
            var input = protected_source != null ? pinned_file (protected_source) : source.file;
            var identity = yield source.stamp (stop);
            var staged = yield snapshot_source (input, stop);
            var request = selection != null ? selection.export_decode_options ()
                : new DecodeOptions ();
            ImageDocument decoded;
            var output = yield encode_fallback_pixels (staged, request, animation, null,
                settings, recipe, stop, original, out decoded);
            try {
                if (selection != null && (decoded.animated != selection.animated ||
                    decoded.frame != selection.frame || decoded.page != selection.page ||
                    decoded.width != selection.width || decoded.height != selection.height)) {
                    throw new ImageError.INVALID_RESPONSE (
                        "Fallback export did not decode the selected image");
                }
                if (identity != "" && identity != (yield source.stamp (stop))) {
                    throw new ImageError.SOURCE_CHANGED (
                        "Image source changed during fallback export");
                }
                return output;
            } catch (Error error) {
                WorkerClient.cleanup (output);
                throw error;
            }
#else
            throw original;
#endif
        }

        /** Copies a source once into an owned, bounded private snapshot. */
        private static async ImageSource snapshot_source (File input, Cancellable stop)
                                                          throws Error {
            var stream = yield input.read_async (Priority.DEFAULT, stop);
            try {
                return yield ImageSource.from_stream (stream, stop);
            } finally {
                try {
                    yield stream.close_async (Priority.DEFAULT, null);
                } catch (Error error) {
                    debug ("Cannot close export staging input: %s", error.message);
                }
            }
        }

#if HAVE_GLYCIN
        /** Stages one original-resolution frame, optionally advancing an export-owned cursor. */
        private async string encode_fallback_pixels (ImageSource staged, DecodeOptions request,
                                                     ImageProbe? animation,
                                                     GlycinFrameCursor? cursor,
                                                     ExportOptions settings, RenderOptions recipe,
                                                     Cancellable stop, Error original,
                                                     out ImageDocument decoded) throws Error {
            request.preview_size = 0;
            FileIOStream storage;
            var pixels = ImageSource.own_temporary (File.new_tmp (
                "majoris-image-export-pixels-XXXXXX", out storage));
            try {
                decoded = yield GlycinFallback.open (staged, request, stop, original,
                    120, animation, null, false, cursor, storage.output_stream);
                if (settings.profile == "source") {
                    var parser = new Json.Parser ();
                    parser.load_from_data (decoded.metadata.json);
                    var color = parser.get_root ().get_object ()
                        .get_object_member ("colour-probe");
                    if (!color.get_boolean_member_with_default ("header-read", false) &&
                        color.get_int_member_with_default ("qoi-transfer", -1) < 0) {
                        throw new ImageError.COLOR_PROFILE (
                            "Unknown fallback source color; select an explicit output profile");
                    }
                }
                yield storage.close_async (Priority.DEFAULT, stop);
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        yield storage.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close fallback pixel storage: %s", error.message);
                    }
                }
            }
            var buffer_options = new DecodeOptions ();
            buffer_options.source_hdr = decoded.hdr ? 1 : 0;
            return yield worker.run (pixels.file, "export-staged", recipe, stop, 0,
                buffer_options, settings, false, null, "none", staged.file);
        }
#endif

        /**
         * Encodes a decoded media frame using the same isolated still-image pipeline.
         * Media supplies canonical linear pixels, not an encoded video or source metadata.
         * Requires explicit metadata removal and the 203-nit working reference-white contract.
         * Video timing is not written to the still; the caller retains the frame descriptor.
         */
        public async void encode_media_frame (MediaFrame frame, File destination,
                                             ExportOptions options, RenderOptions? transform = null,
                                             Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            if (settings.uses_conversion_policy ()) {
                settings.validate ();
                settings = EncoderFormat.lookup (settings.format).plan_conversion (settings,
                    frame.hdr, false, false, "srgb", true, true);
            }
            var recipe = validate_media_export (settings, transform);
            var stop = cancel ?? new Cancellable ();
            yield require_export_profile (settings, stop);
            var input = yield WorkerClient.stage_pixels (frame.pixels, stop);
            yield encode_media_input (input, frame.hdr, destination, settings, recipe, stop, false);
        }

        /**
         * Authors an RGB gain map from independently supplied, aligned SDR and HDR
         * linear RGBA buffers. Destination extensions select PNG, JPEG XL, JPEG Ultra HDR,
         * HEIF or AVIF. Ultra HDR containers require opaque inputs and an SDR base.
         * Samples use the 203-nit working-white convention; dimensions
         * and alpha must match. Base transfer is srgb, pq, or hlg (1000-nit reference display).
         * No resizing, tone mapping or source metadata is applied. The worker rejects invalid
         * samples and publishes only a successfully reopened staged result.
         */
        public async void encode_gain_map_pair (PixelBuffer sdr, PixelBuffer hdr,
                                               File destination, string base_transfer = "srgb",
                                               Cancellable? cancel = null) throws Error {
            yield encode_gain_map_pair_internal (sdr, hdr, destination, base_transfer, 0, "", cancel);
        }

        /** Authors an independent five-carrier pair with explicit conventional D65 RGB primaries. */
        public async void encode_gain_map_pair_with_primaries (PixelBuffer sdr, PixelBuffer hdr,
            File destination, string base_transfer, string primaries,
            Cancellable? cancel = null) throws Error {
            int selected = primaries == "srgb" ? 1 : primaries == "display-p3" ? 12 :
                primaries == "rec2020" ? 9 : 0;
            if (selected == 0 || (base_transfer == "hlg" && selected != 9)) {
                throw new ImageError.EXPORT ("Invalid gain-map base primaries");
            }
            yield encode_gain_map_pair_internal (sdr, hdr, destination, base_transfer, selected, "", cancel);
        }

        /** Authors a PNG or JPEG XL pair with an explicit supported colorimetric SDR ICC profile. */
        public async void encode_gain_map_pair_with_icc (PixelBuffer sdr, PixelBuffer hdr,
            File destination, Bytes profile, Cancellable? cancel = null) throws Error {
            yield encode_gain_map_pair_with_icc_transfer (sdr, hdr, destination, "srgb", profile, cancel);
        }

        /** Authors a supported custom colorimetric SDR, PQ or HLG base with explicit transfer selection. */
        public async void encode_gain_map_pair_with_icc_transfer (PixelBuffer sdr, PixelBuffer hdr,
            File destination, string base_transfer, Bytes profile, Cancellable? cancel = null) throws Error {
            if (profile.get_size () < 132 || profile.get_size () > 1024 * 1024) {
                throw new ImageError.COLOR_PROFILE ("Invalid custom gain-map ICC profile size");
            }
            yield encode_gain_map_pair_internal (sdr, hdr, destination, base_transfer, 0,
                Base64.encode (profile.get_data ()), cancel);
        }

        /** Stages and publishes the shared independent rendition-pair operation. */
        private async void encode_gain_map_pair_internal (PixelBuffer sdr, PixelBuffer hdr,
            File destination, string base_transfer, int pair_primaries, string pair_icc,
            Cancellable? cancel) throws Error {
            if (sdr.width != hdr.width || sdr.height != hdr.height ||
                (int64) sdr.width * sdr.height > MAX_GAIN_MAP_PAIR_PIXELS ||
                !(base_transfer in new string[] { "srgb", "pq", "hlg" })) {
                throw new ImageError.EXPORT ("Invalid gain-map rendition geometry or base transfer");
            }
            // Both input buffers are immutable and staged before binding into the sandbox.
            var stop = cancel ?? new Cancellable ();
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            var basename = destination.get_basename ();
            var name = basename == null ? "" : basename.down ();
            string format;
            if (name.has_suffix (".png")) {
                format = "png";
            } else if (name.has_suffix (".jxl")) {
                format = "jxl";
            } else if (name.has_suffix (".jpg") || name.has_suffix (".jpeg")) {
                format = "uhdr";
            } else if (name.has_suffix (".heif") || name.has_suffix (".heic")) {
                format = "heif";
            } else if (name.has_suffix (".avif")) {
                format = "avif";
            } else {
                throw new ImageError.EXPORT ("Unsupported gain-map rendition pair destination");
            }
            var ultra = format in new string[] { "uhdr", "heif", "avif" };
            if (pair_icc != "" && (ultra || pair_primaries != 0)) {
                throw new ImageError.EXPORT ("Custom ICC requires a PNG or JPEG XL rendition pair");
            }
            if (ultra && (base_transfer != "srgb" || sdr.width < 8 || sdr.height < 8 ||
                sdr.width > 8192 || sdr.height > 8192 ||
                (int64) sdr.width * sdr.height > 160 * 1024 * 1024 / 32)) {
                throw new ImageError.EXPORT ("Ultra HDR rendition pair geometry or transfer unsupported");
            }
            var flag = format + "-gain-map-pair" + (pair_icc != "" ?
                (base_transfer == "srgb" ? "-icc" : "-icc-hdr") :
                pair_primaries == 0 ? "" : "-primaries");
            if (!parser.get_root ().get_object ().get_boolean_member_with_default (flag, false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for the requested rendition pair");
            }
            var settings = new ExportOptions ();
            settings.format = format;
            settings.hdr = true;
            settings.bit_depth = 0;
            settings.metadata = "remove-all";
            settings.hdr_representation = ultra ? "gain-map" :
                base_transfer == "srgb" ? "gain-map-rgb" :
                base_transfer == "pq" ? "gain-map-hdr-base-rgb" : "gain-map-hlg-base-rgb";
            settings.validate ();
            var low = yield WorkerClient.stage_pixels (sdr, stop);
            var high = yield WorkerClient.stage_pixels (hdr, stop);
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield prepare_export (low.file, destination, stop);
                var operation = ultra ? "export-ultra-pair" :
                    format == "png" ? "export-png-pair" : "export-jxl-pair";
                output = yield worker.run (low.file, operation, null, stop, 0, null, settings,
                    false, protected_source, "none", high.file, pair_primaries, pair_icc);
                var payload = yield transfer_output (output + "." + settings.format, destination,
                    protected_source, MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield publish_non_native_async (destination, payload, stop);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                release_export_source (protected_source);
            }
        }

        /** Encodes a file-backed canonical frame without an intermediate PixelBuffer. */
        public async void encode_media_source (MediaFrameSource frame, File destination,
                                               ExportOptions options, RenderOptions? transform = null,
                                               Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            if (settings.uses_conversion_policy ()) {
                settings.validate ();
                settings = EncoderFormat.lookup (settings.format).plan_conversion (settings,
                    frame.hdr, false, false, "srgb", true, true);
            }
            var recipe = validate_media_export (settings, transform);
            var stop = cancel ?? new Cancellable ();
            yield require_export_profile (settings, stop);
            yield encode_media_input (frame.source, frame.hdr, destination, settings, recipe,
                stop, true);
        }

        /** Freezes and validates the common media still-export policy before staging. */
        private static RenderOptions validate_media_export (ExportOptions settings,
                                                            RenderOptions? transform) throws Error {
            settings.validate ();
            var capability = EncoderFormat.lookup (settings.format);
            if (settings.metadata != "remove-all" || settings.has_sequence_policy () ||
                capability.is_coefficient_export (settings) || settings.reference_white_nits != 203) {
                throw new ImageError.EXPORT (
                    "Media-frame export requires removed metadata and 203-nit reference white");
            }
            transform?.validate ();
            return (transform ?? new RenderOptions ()).copy ();
        }

        /** Publishes a validated in-memory or file-backed media transport through the worker. */
        private async void encode_media_input (ImageSource input, bool hdr, File destination,
                                                ExportOptions settings, RenderOptions recipe,
                                                Cancellable stop, bool staged) throws Error {
            var request = new DecodeOptions ();
            request.source_hdr = hdr ? 1 : 0;
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield prepare_export (input.file, destination, stop);
                output = yield worker.run (input.file, staged ? "export-media-source" :
                    "export-media-frame", recipe, stop, 0,
                    request, settings, false, protected_source);
                var extension = settings.format == "uhdr" ? "jpg" : settings.format;
                var payload = yield transfer_output (output + "." + extension, destination,
                    protected_source, MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield publish_non_native_async (destination, payload, stop);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                release_export_source (protected_source);
            }
        }

        /**
         * Returns the concrete still-export settings for a fidelity conversion of a document.
         * Applications can inspect the encoder, range, precision, profile and metadata
         * policy before saving. The original request is not modified. This is a policy plan,
         * not a promise that a particular codec, profile or set of pixels can be encoded.
         */
        public ExportOptions plan_conversion (ImageDocument document, ExportOptions options)
                                             throws Error {
            var settings = options.snapshot ();
            settings.validate ();
            if (!settings.uses_conversion_policy ()) {
                throw new ImageError.EXPORT ("A fidelity conversion policy is required");
            }
            return EncoderFormat.lookup (settings.format).plan_conversion (settings,
                document.hdr, false, false, conversion_profile (document), false, document.has_alpha,
                !document.animated && document.page_count > 1);
        }

        /** Selects a truthful RGB output profile when the source is not an RGB ICC image. */
        private static string conversion_profile (ImageDocument document) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (document.metadata.json);
            var root = parser.get_root ();
            if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                throw new ImageError.INVALID_RESPONSE ("Invalid source color metadata");
            }
            var color_node = root.get_object ().get_member ("colour");
            if (color_node == null || color_node.get_node_type () != Json.NodeType.OBJECT) {
                return document.hdr ? "rec2020-sdr" : "source";
            }
            var color = color_node.get_object ();
            var primaries = color.get_string_member_with_default ("primaries", "");
            if (primaries == "Rec.2020") {
                return "rec2020-sdr";
            }
            if (primaries == "Display P3") {
                return "display-p3";
            }
            if (primaries == "Rec.709 / sRGB") {
                return "srgb";
            }
            var space = color.get_string_member_with_default ("colour-space", "");
            // Never attach a CMYK, grayscale or device ICC profile to RGB output.
            if (space == "Gray") {
                return "srgb";
            }
            if ((space != "" && space != "RGB") ||
                (color.has_member ("rgb-output-profile-supported") &&
                    !color.get_boolean_member ("rgb-output-profile-supported")) ||
                color.get_string_member_with_default ("icc-version", "") == "5" ||
                primaries == "CICP-defined") {
                return "prophoto";
            }
            return document.hdr ? "rec2020-sdr" : "source";
        }

        /** Encode a separate file and publish the completed result to its destination. */
        public async void encode (ImageSource source, File destination, ExportOptions options,
                                  RenderOptions? transform = null, Cancellable? cancel = null)
                                  throws Error {
            yield encode_selected (source, destination, options, transform, cancel, null);
        }

        /**
         * Exports the selected document page or fully composited animation frame as a still.
         * Re-decodes original-resolution pixels, not the document's preview. The source must
         * still match the opened document. Unsupported selections fail without publishing.
         */
        public async void encode_document (ImageDocument document, File destination,
                                           ExportOptions options, RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            yield encode_selected (document.source, destination, options, transform, cancel,
                document);
        }

        /**
         * Exports a consecutive frame or page range to caller-provided destinations.
         * Each still is independently published; cancellation or failure leaves earlier
         * successful outputs intact. No animation timing is embedded in the still files.
         */
        public async void encode_sequence (ImageDocument document, int first_index,
                                           File[] destinations, ExportOptions options,
                                           RenderOptions? transform = null,
                                           Cancellable? cancel = null) throws Error {
            var total = document.animated ? document.frame_count : document.page_count;
            validate_range (first_index, destinations.length, total, 1,
                EncoderFormat.MAX_INCREMENTAL_IMAGES);
            var indices = new int[destinations.length];
            for (var index = 0; index < indices.length; index++) {
                indices[index] = first_index + index;
            }
            yield encode_indexed_sequence (document, indices, destinations, options, transform,
                cancel);
        }

        /** Exports distinct selected indices in caller order to separate still destinations. */
        public async void encode_indexed_sequence (ImageDocument document, int[] indices,
            File[] destinations, ExportOptions options, RenderOptions? transform = null,
            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            settings.validate ();
            if (settings.has_sequence_policy ()) {
                throw new ImageError.EXPORT ("Timing policies require animation export");
            }
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            var total = document.animated ? document.frame_count : document.page_count;
            if (indices.length != destinations.length || indices.length < 1 ||
                indices.length > EncoderFormat.MAX_INCREMENTAL_IMAGES) {
                throw new IOError.INVALID_ARGUMENT ("Invalid indexed export length");
            }
            var selected = new int[indices.length];
            var seen = new Gee.HashSet<int> ();
            for (var index = 0; index < selected.length; index++) {
                var value = indices[index];
                if (value < 0 || value >= total || !seen.add (value)) {
                    throw new IOError.INVALID_ARGUMENT ("Invalid or duplicate selected index");
                }
                selected[index] = value;
            }
            var targets = new File[destinations.length];
            for (var index = 0; index < targets.length; index++) {
                targets[index] = destinations[index];
                if (targets[index].equal (document.source.file)) {
                    throw new IOError.INVALID_ARGUMENT ("Choose separate sequence destinations");
                }
                for (var previous = 0; previous < index; previous++) {
                    if (targets[index].equal (targets[previous])) {
                        throw new IOError.INVALID_ARGUMENT ("Duplicate sequence destination");
                    }
                }
            }
            var stop = cancel ?? new Cancellable ();
            yield document.verify_export_source (stop);
            sequence_progress (targets[0], 0, targets.length, "staging");
            for (var index = 0; index < targets.length; index++) {
                stop.set_error_if_cancelled ();
                yield encode_selected (document.source, targets[index], settings, recipe, stop,
                    document, selected[index]);
                sequence_progress (targets[0], index + 1, targets.length,
                    index + 1 == targets.length ? "complete" : "publishing");
            }
        }

        /** Converts a timed range to GIF, WebP, APNG, AVIF, JPEG XL or HEIF. */
        public async void encode_animation (ImageDocument document, File destination,
                                            int first_frame, int frame_count,
                                            ExportOptions options, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            if (settings.format == "apng") {
                settings.format = "png";
            }
            if (!document.animated ||
                !EncoderFormat.lookup (settings.format).supports_animation ()) {
                throw new ImageError.EXPORT ("Animation requires a timed source and encoder");
            }
            yield encode_container (document, destination, first_frame, frame_count, settings,
                transform, cancel);
        }

        /** Combines consecutive pages or frames into one untimed image collection. */
        public async void encode_multipage (ImageDocument document, File destination,
                                            int first_index, int page_count,
                                            ExportOptions options, RenderOptions? transform = null,
                                            Cancellable? cancel = null) throws Error {
            var settings = options.snapshot ();
            if (!EncoderFormat.lookup (settings.format).supports_multipage ()) {
                throw new ImageError.EXPORT ("The format does not support image collections");
            }
            yield encode_container (document, destination, first_index, page_count, settings,
                transform, cancel, true);
        }

        /** Owns the full sequence transaction, including the original source pin. */
        private async void encode_container (ImageDocument document, File destination,
                                             int first, int count, ExportOptions settings,
                                             RenderOptions? transform, Cancellable? cancel,
                                             bool pages = false) throws Error {
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
            }
            if (settings.uses_conversion_policy ()) {
                settings.validate ();
                if (pages && document.mime_type == "image/tiff" && !document.animated &&
                    settings.metadata == "compatible" && !settings.retain_hdr_mastering &&
                    EncoderFormat.lookup (settings.format).kind == EncoderKind.TIFF &&
                    !EncoderFormat.lookup (settings.format).is_direct_hdr (settings)) {
                    settings.retain_page_metadata = true;
                }
                settings = EncoderFormat.lookup (settings.format).plan_conversion (settings,
                    document.hdr, true, pages, conversion_profile (document));
            }
            var capability = EncoderFormat.lookup (settings.format);
            if (pages) {
                capability.validate_collection (settings, document.hdr);
                if (capability.uses_named_exr_channels (settings) &&
                    (count != capability.named_exr_channel_count (settings) ||
                        (transform != null && !transform.is_default ()))) {
                    throw new ImageError.EXPORT ("Named OpenEXR requires one unedited source page per channel");
                }
                var layout = capability.texture_layout_name (settings);
                if ((layout == "cubemap" && count != 6) ||
                    (layout == "mip-chain" && (count < 2 || count > 15)) ||
                    (layout == "cube-mip-chain" && (count < 12 || count > 90 || count % 6 != 0)) ||
                    (layout == "cube-array" && (count < 12 || count > 126 || count % 6 != 0)) ||
                    (layout == "mip-array" && count < 4) ||
                    (layout == "cube-array-mip-chain" && (count < 24 || count % 6 != 0))) {
                    throw new ImageError.EXPORT ("Invalid texture layout image count");
                }
            } else {
                capability.validate_animation (settings, document.hdr);
            }
            if (settings.retain_page_metadata && (!pages || document.animated ||
                document.mime_type != "image/tiff")) {
                throw new ImageError.EXPORT ("Page metadata retention requires a TIFF page source");
            }
            var heif_items = pages && (capability.kind == EncoderKind.HEIF ||
                capability.kind == EncoderKind.AVIF);
            var apng_mastering = document.animated && document.decoder in new string[] {
                "apng-native", "libheif-sequence", "libavif-sequence"
            };
            var tiff_items = pages && capability.kind == EncoderKind.TIFF;
            var item_mastering = !document.animated &&
                (document.decoder == "libheif-collection" || document.mime_type == "image/tiff");
            if (settings.retain_hdr_mastering && (!document.hdr ||
                (pages && !heif_items && !tiff_items) || (!apng_mastering && !item_mastering))) {
                throw new ImageError.EXPORT ("Mastering retention requires native HDR frames or items");
            }
            var collection = pages && capability.uses_collection_writer ();
            var resolved = capability.resolve (settings, document.hdr);
            var linear_pages = pages && (capability.kind == EncoderKind.TIFF ||
                capability.kind == EncoderKind.EXR ||
                capability.uses_advanced_collection (settings, resolved.hdr)) &&
                !capability.is_direct_hdr (settings);
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            var loops = pages ? 0 : settings.sequence_loop_count >= 0 ?
                settings.sequence_loop_count : document.loop_count;
            if (loops < 0 || loops > 65535) {
                throw new ImageError.EXPORT ("Invalid animation loop count");
            }
            validate_range (first, count, document.animated ? document.frame_count :
                document.page_count, 2, capability.kind == EncoderKind.ICNS ? 7 :
                    capability.sequence_image_limit ());
            if (!pages && ((int64) document.width * document.height >
                capability.animation_frame_pixel_limit () ||
                (int64) document.width * document.height * count >
                capability.sequence_pixel_limit ())) {
                throw new ImageError.MEMORY ("Animation source exceeds the total pixel budget");
            }
            if (destination.equal (document.source.file)) {
                throw new IOError.INVALID_ARGUMENT ("Choose a separate sequence destination");
            }
            var stop = cancel ?? new Cancellable ();
            yield document.verify_export_source (stop);
            void* protected_source = null;
            string? staging = null;
            string? output = null;
            try {
                if (document.source.file.is_native ()) {
                    protected_source = yield prepare_export (document.source.file,
                        destination, stop);
                }
                yield document.verify_export_source (stop);
                var range_available = yield require_animation_encoder (capability.id, pages,
                    resolved.hdr, settings, stop);
                sequence_progress (destination, 0, count, "staging");
                stop.set_error_if_cancelled ();
                if (!pages && range_available && !settings.requires_extended_hdr_protocol () &&
                    !settings.has_jxl_tone_mapping () && !settings.retain_hdr_mastering &&
                    document.animated &&
                    document.decoder == "apng-native") {
                    staging = yield stage_apng_range (document, first, count, settings, recipe,
                        protected_source, stop);
                    sequence_progress (destination, count, count, "staging");
                } else {
                    var directory = DirUtils.make_tmp ("majoris-image-animation-XXXXXX");
                    staging = Path.build_filename (directory, "sequence");
                    yield stage_animation (document, first, count, staging,
                        settings, resolved, recipe, capability, loops, protected_source,
                        destination, stop, pages);
                }
                var normalized = new ExportOptions ();
                normalized.format = capability.id;
                normalized.bit_depth = resolved.bit_depth;
                normalized.dynamic_range = resolved.hdr ? "hdr" : "sdr";
                normalized.profile = resolved.hdr ?
                    (linear_pages ? "linear-srgb" : "rec2020") : "srgb";
                normalized.metadata = settings.retain_page_metadata ? settings.metadata : "remove-all";
                normalized.retain_page_metadata = settings.retain_page_metadata;
                // TIFF stages are already complete final pages with their own ICC dictionaries.
                normalized.retain_hdr_mastering = settings.retain_hdr_mastering && !tiff_items;
                normalized.quality = settings.quality;
                normalized.lossless = settings.lossless;
                normalized.compression = settings.compression;
                normalized.jxl_min_nits = settings.jxl_min_nits;
                normalized.jxl_linear_below = settings.jxl_linear_below;
                normalized.jxl_relative_to_max_display = settings.jxl_relative_to_max_display;
                if (resolved.hdr && !linear_pages) {
                    normalized.hdr_representation = capability.representation (settings);
                    normalized.reference_white_nits = settings.reference_white_nits;
                    normalized.peak_luminance_nits = settings.peak_luminance_nits;
                    normalized.hdr_gamut_policy = settings.hdr_gamut_policy;
                    if (!tiff_items) {
                        normalized.mastering_display = settings.mastering_display;
                        normalized.mastering_min_nits = settings.mastering_min_nits;
                        normalized.mastering_max_nits = settings.mastering_max_nits;
                        normalized.max_cll_nits = settings.max_cll_nits;
                        normalized.max_fall_nits = settings.max_fall_nits;
                    }
                }
                sequence_progress (destination, count, count, "encoding");
                stop.set_error_if_cancelled ();
                output = yield worker.run (File.new_for_path (staging), "export-animation",
                    null, stop, 0, null, normalized, false, null,
                    collection ? "collection" :
                        capability.uses_sequence_writer () ? "sequence" : "animation");
                yield document.verify_export_source (stop);
                sequence_progress (destination, count, count, "publishing");
                yield document.verify_export_source (stop);
                var payload = yield transfer_output (output + "." + capability.id, destination,
                    protected_source, MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield document.verify_export_source (stop);
                    yield publish_non_native_async (destination, payload, stop);
                }
                sequence_progress (destination, count, count, "complete");
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                if (staging != null) {
                    WorkerClient.cleanup (staging);
                }
                release_export_source (protected_source);
            }
        }

        /** Rejects invalid or excessive ranges before any destination is modified. */
        private static void validate_range (int first, int count, int total, int minimum,
                                            int maximum = EncoderFormat.MAX_SEQUENCE_IMAGES)
                                            throws Error {
            if (first < 0 || count < minimum || count > maximum ||
                first >= total || count > total - first) {
                throw new IOError.INVALID_ARGUMENT ("Image sequence range is outside its limits");
            }
        }

        /** Opens an actual frame or page, including compositing through the APNG decoder. */
        private static async ImageDocument select_index (ImageDocument document, int index,
                                                         Cancellable stop) throws Error {
            yield document.verify_export_source (stop);
            return yield document.open_preview_index (index, 1, stop);
        }

        /** Rejects negotiated export variants before staging if the worker lacks their implementation. */
        private async void require_export_profile (ExportOptions settings, Cancellable stop)
                                                    throws Error {
            if (EncoderFormat.lookup (settings.format).is_texture_layout (settings) ||
                EncoderFormat.lookup (settings.format).uses_named_exr_channels (settings)) {
                throw new ImageError.EXPORT ("Texture layouts and named channels require collection export");
            }
            var format = EncoderFormat.lookup (settings.format);
            if (format.kind == EncoderKind.TIFF && (settings.has_hdr_metadata () ||
                settings.retain_hdr_mastering)) {
                var metadata_parser = new Json.Parser ();
                metadata_parser.load_from_data (yield installed_encoders (stop));
                if (!metadata_parser.get_root ().get_object ().get_boolean_member_with_default (
                    "tiff-icc-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for TIFF HDR metadata");
                }
            }
            if (settings.has_jxl_tone_mapping ()) {
                var tone_parser = new Json.Parser ();
                tone_parser.load_from_data (yield installed_encoders (stop));
                if (!tone_parser.get_root ().get_object ().get_boolean_member_with_default (
                    "jxl-tone-metadata", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for JPEG XL tone metadata");
                }
            }
            if (format.kind == EncoderKind.EXR && settings.reference_white_nits != 203) {
                var white_parser = new Json.Parser ();
                white_parser.load_from_data (yield installed_encoders (stop));
                if (!white_parser.get_root ().get_object ().get_boolean_member_with_default (
                    "exr-reference-white", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for OpenEXR reference white");
                }
            }
            var advanced_texture = format.supports_advanced_textures () &&
                (settings.compression == "bc7-mode6" || settings.output_hdr (false) ||
                    settings.dynamic_range == "preserve");
            var mipmaps = format.generates_mipmaps (settings);
            var precision_layout = format.uses_precision_layout (settings);
            var parity_closure = format.needs_parity_closure (settings);
            var advanced_profiles = format.needs_advanced_profiles (settings);
            var specialist = format.needs_specialist_layouts (settings);
            var final_layout = format.needs_final_layouts (settings);
            var bc_supercompression = format.supercompressed_block (settings) != "";
            var bmp_bitfields = settings.format == "bmp" &&
                settings.compression in new string[] { "rgb555", "bgra" };
            var pam_gray = settings.format == "pam" &&
                settings.compression in new string[] { "grayscale", "grayscale-alpha" };
            var tiff_extended = EncoderFormat.lookup (settings.format).kind == EncoderKind.TIFF &&
                settings.compression in new string[] { "packbits", "zstd" };
            var bc_data = settings.format in new string[] { "dds", "ktx", "ktx2" } &&
                settings.compression in new string[] { "bc4", "bc5" };
            var bc_signed = settings.format in new string[] { "dds", "ktx", "ktx2" } &&
                settings.compression in new string[] { "bc4-snorm", "bc5-snorm" };
            var ktx2_bc = settings.format == "ktx2" &&
                settings.compression in new string[] { "bc1", "bc2", "bc3" };
            var bmp_rle = settings.format == "bmp" &&
                settings.compression in new string[] { "rle4", "rle8" };
            var icns_indexed = settings.format == "icns" &&
                settings.compression in new string[] { "indexed4", "indexed8" };
            if (!parity_closure && !advanced_profiles && !final_layout && !specialist && !advanced_texture && !precision_layout && !mipmaps && !bmp_bitfields && !pam_gray && !tiff_extended &&
                !bc_data && !bc_signed && !ktx2_bc && !bmp_rle && !bc_supercompression &&
                !icns_indexed &&
                !settings.measures_hdr_light () && !settings.uses_extended_gain_map_profile () &&
                !format.is_png_gain_map (settings)) {
                return;
            }
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            var root = parser.get_root ().get_object ();
            var linear_tiff_layout = format.kind == EncoderKind.TIFF &&
                precision_layout && (settings.output_hdr (false) || settings.dynamic_range == "preserve");
            var linear_gray = linear_tiff_layout &&
                settings.compression in new string[] { "grayscale", "grayscale-alpha" };
            unowned string precision_capability = format.kind == EncoderKind.TIFF ?
                (linear_gray ? "tiff-linear-gray-layouts" :
                    linear_tiff_layout ? "tiff-linear-sample-layouts" : "tiff-sample-layouts") :
                (settings.lossless ? "jp2-precision-layouts" : "jp2-lossy-precision-layouts");
            unowned string capability = settings.measures_hdr_light () ? "measured-hdr-light" :
                format.is_png_gain_map (settings) ? "png-gain-map" :
                parity_closure ? "priority2-parity-closure" : advanced_profiles ? "priority2-advanced-profiles" :
                final_layout ? "priority2-final-layouts" :
                specialist ? "priority2-specialist-layouts" : advanced_texture ? "advanced-still-textures" :
                bc_supercompression ? "ktx2-bc-supercompression" :
                precision_layout ? precision_capability : mipmaps ?
                (settings.compression == "generate-mipmaps" ? "generated-mipmaps" :
                    "generated-bc-mipmaps") : bmp_bitfields ? "bmp-bitfield-variants" :
                pam_gray ? "pam-gray" : tiff_extended ?
                (settings.compression == "packbits" ? "tiff-packbits" : "tiff-zstd") :
                bc_signed ? "bc-signed-textures" : bc_data ? "bc-data-textures" :
                ktx2_bc ? "ktx2-bc" : bmp_rle ? "bmp-rle" : icns_indexed ? "icns-indexed" :
                settings.uses_hlg_gain_map_profile () ? "jxl-gain-map-hlg" :
                    "jxl-gain-map-profiles";
            if (!root.get_boolean_member_with_default (capability, false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for %s".printf (capability));
            }
        }

        /** Confirms that the installed worker advertises the selected container operation. */
        private async bool require_animation_encoder (string id, bool pages, bool hdr,
                                                      ExportOptions settings, Cancellable stop) throws Error {
            var parser = new Json.Parser ();
            parser.load_from_data (yield installed_encoders (stop));
            var root = parser.get_root ().get_object ();
            if (settings.has_jxl_tone_mapping () &&
                !root.get_boolean_member_with_default ("jxl-tone-metadata", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for JPEG XL tone metadata");
            }
            if (pages && id == "exr" && settings.reference_white_nits != 203 &&
                !root.get_boolean_member_with_default ("exr-reference-white", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for OpenEXR reference white");
            }
            if (pages && EncoderFormat.lookup (id).needs_parity_closure (settings) &&
                !root.get_boolean_member_with_default ("priority2-parity-closure", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for named channels and linear BC7");
            }
            if (pages && EncoderFormat.lookup (id).needs_final_layouts (settings, true) &&
                !root.get_boolean_member_with_default ("priority2-final-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for final layouts");
            }
            if (pages && EncoderFormat.lookup (id).needs_advanced_profiles (settings) &&
                !root.get_boolean_member_with_default ("priority2-advanced-profiles", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for advanced profiles");
            }
            if (pages && EncoderFormat.lookup (id).needs_specialist_layouts (settings) &&
                !root.get_boolean_member_with_default ("priority2-specialist-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for specialist layouts");
            }
            if (!root.get_boolean_member_with_default ("incremental-sequence", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for incremental export");
            }
            if (settings.requires_extended_hdr_protocol () &&
                !root.get_boolean_member_with_default ("extended-sequence-hdr", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for extended sequence HDR");
            }
            var heif_items = pages && (id == "heif" || id == "avif");
            var tiff_items = pages && id == "tiff";
            if (settings.measures_hdr_light () &&
                !root.get_boolean_member_with_default (pages && !tiff_items ? "measured-hdr-items" :
                    "measured-hdr-light", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for measured HDR metadata");
            }
            if (tiff_items) {
                if ((settings.has_hdr_metadata () || settings.retain_hdr_mastering) &&
                    !root.get_boolean_member_with_default ("tiff-icc-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for TIFF page HDR metadata");
                }
            } else if (!pages && id == "avif" && (settings.retain_hdr_mastering ||
                settings.mastering_display != "none" || settings.measures_hdr_light ())) {
                if (!root.get_boolean_member_with_default ("avif-sequence-frame-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for AVIF frame HDR metadata");
                }
            } else if (!pages && id == "heif" && (settings.has_hdr_metadata () ||
                settings.retain_hdr_mastering)) {
                if (!root.get_boolean_member_with_default ("heif-sequence-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for HEIF frame HDR metadata");
                }
            } else if (heif_items && (settings.requires_extended_hdr_protocol () ||
                settings.retain_hdr_mastering)) {
                if (!root.get_boolean_member_with_default ("heif-collection-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for HEIF item HDR metadata");
                }
            } else {
                if (settings.has_hdr_metadata () &&
                    !root.get_boolean_member_with_default (id == "avif" ?
                        "avif-sequence-content-light" : "apng-static-hdr", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for sequence HDR metadata");
                }
                if (settings.retain_hdr_mastering &&
                    !root.get_boolean_member_with_default ("apng-source-mastering", false)) {
                    throw new ImageError.CODEC_MISSING ("Update the worker for APNG mastering retention");
                }
            }
            if (pages && id == "tiff" && EncoderFormat.lookup (id).uses_precision_layout (settings) &&
                !root.get_boolean_member_with_default ("tiff-collection-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for TIFF collection layouts");
            }
            if (pages && id == "tiff" && settings.compression in new string[] { "packbits", "zstd" } &&
                !root.get_boolean_member_with_default ("tiff-" + settings.compression, false)) {
                throw new ImageError.CODEC_MISSING ("Requested TIFF compression is unavailable");
            }
            if (pages && EncoderFormat.lookup (id).uses_advanced_collection (settings, hdr) &&
                !root.get_boolean_member_with_default ("advanced-texture-collections", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for advanced texture collections");
            }
            if (pages && EncoderFormat.lookup (id).is_texture_layout (settings) &&
                !root.get_boolean_member_with_default ("texture-layouts", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for texture layouts");
            }
            if (pages && EncoderFormat.lookup (id).supercompressed_block (settings) != "" &&
                !root.get_boolean_member_with_default ("ktx2-bc-supercompression", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for BC supercompression");
            }
            if (pages && EncoderFormat.lookup (id).texture_layout_name (settings) == "cube-array" &&
                !root.get_boolean_member_with_default ("texture-cube-arrays", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for cube arrays");
            }
            if (pages && EncoderFormat.lookup (id).is_extended_texture_layout (settings) &&
                !root.get_boolean_member_with_default ("texture-layouts-v2", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for compressed texture layouts");
            }
            if (pages && settings.compression in new string[] { "bc4-snorm", "bc5-snorm" } &&
                !root.get_boolean_member_with_default ("bc-signed-textures", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for signed BC textures");
            }
            if (pages && settings.compression in new string[] { "bc4", "bc5" } &&
                !root.get_boolean_member_with_default ("bc-data-textures", false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for BC4/BC5 textures");
            }
            var entries = root.get_array_member ("encoders");
            for (uint index = 0; index < entries.get_length (); index++) {
                var entry = entries.get_object_element (index);
                var mode = entry.get_object_member (pages ? "multipage" : "animation");
                var hdr_available = pages ? mode.get_boolean_member_with_default ("hdr-available",
                    id == "tiff" && entry.get_object_member ("hdr")
                        .get_boolean_member ("available")) :
                    mode.get_boolean_member_with_default ("direct-hdr-available", false);
                if (pages && hdr && EncoderFormat.lookup (id).is_direct_hdr (settings)) {
                    hdr_available = mode.get_boolean_member_with_default ("direct-hdr-available", false);
                }
                if (entry.get_string_member ("id") == id &&
                    mode.get_boolean_member ("available") && (hdr ? hdr_available :
                    !pages || mode.get_boolean_member_with_default ("sdr-available", true))) {
                    if (pages && id == "ktx2" && settings.compression == "zlib" &&
                        !mode.get_boolean_member_with_default ("zlib-compression", false)) {
                        throw new ImageError.CODEC_MISSING (
                            "Update the worker for compressed KTX2 arrays");
                    }
                    if (pages && (id == "dds" || id == "ktx" || id == "ktx2") &&
                        settings.compression in new string[] { "bc1", "bc2", "bc3" } &&
                        !mode.get_boolean_member_with_default ("block-compression", false)) {
                        throw new ImageError.CODEC_MISSING (
                            "Update the worker for block-compressed texture arrays");
                    }
                    if (pages && id == "ktx2" && settings.compression == "zstd" &&
                        !mode.get_boolean_member_with_default ("zstd-compression", false)) {
                        throw new ImageError.CODEC_MISSING (
                            "Update the worker for Zstandard KTX2 arrays");
                    }
                    return root.get_boolean_member_with_default ("apng-range", false);
                }
            }
            throw new ImageError.CODEC_MISSING ("The selected container encoder is unavailable");
        }

        /** Stages a native APNG range in one worker and checks its source identity manifest. */
        private async string stage_apng_range (ImageDocument document, int first, int count,
                                               ExportOptions settings, RenderOptions recipe,
                                               void* protected_source, Cancellable stop)
                                               throws Error {
            var request = document.export_decode_options ();
            request.page = first;
            request.sequence_frames = count;
            request.source_hdr = document.hdr ? 1 : 0;
            var path = yield worker.run (document.source.file, "export-apng-range", recipe,
                stop, 0, request, settings, false, protected_source, "range");
            try {
                var parser = new Json.Parser ();
                parser.load_from_data (yield WorkerClient.read_text (path + ".json", stop));
                var root = parser.get_root ();
                if (root == null || root.get_node_type () != Json.NodeType.OBJECT) {
                    throw new ImageError.INVALID_RESPONSE ("Invalid APNG range manifest");
                }
                var manifest = root.get_object ();
                foreach (var key in new string[] { "staged-count", "source-count", "source-loops",
                    "source-hdr" }) {
                    var value = manifest.get_member (key);
                    if (value == null || value.get_value_type () !=
                        (key == "source-hdr" ? typeof (bool) : typeof (int64))) {
                        throw new ImageError.INVALID_RESPONSE ("Incomplete APNG range manifest");
                    }
                }
                if (manifest.get_int_member ("staged-count") != count ||
                    manifest.get_int_member ("source-count") != document.frame_count ||
                    manifest.get_int_member ("source-loops") != document.loop_count ||
                    manifest.get_boolean_member ("source-hdr") != document.hdr) {
                    throw new ImageError.INVALID_RESPONSE ("APNG range source changed");
                }
                yield document.verify_export_source (stop);
                return path;
            } catch (Error error) {
                WorkerClient.cleanup (path);
                throw error;
            }
        }

        /** Writes a bounded IAS1 stream of normalized PNG, TIFF, or OpenEXR images. */
        private async void stage_animation (ImageDocument document, int first, int count,
                                            string path, ExportOptions settings,
                                            ExportOptions resolved, RenderOptions recipe,
                                            EncoderFormat capability, int loops,
                                            void* protected_source,
                                            File destination, Cancellable stop, bool pages)
                                            throws Error {
            var file = File.new_for_path (path);
            var storage = yield file.create_async (FileCreateFlags.PRIVATE, Priority.DEFAULT, stop);
            var stream = new DataOutputStream (storage);
            var still = capability.sequence_still_settings (settings, resolved, pages);
            int64 total_bytes = 12;
            int64 total_pixels = 0;
            ImageSource? staged = null;
#if HAVE_GLYCIN
            GlycinFrameCursor? cursor = null;
#endif
            var fallback = document.animated && document.mime_type == "image/apng" &&
                document.decoder != "apng-native";
            try {
                // Non-native inputs and composited APNG share one private snapshot for
                // the complete range. Native worker requests bind the original pinned inode.
                if (fallback || protected_source == null) {
                    var input = protected_source != null ? pinned_file (protected_source)
                        : document.source.file;
                    staged = yield snapshot_source (input, stop);
                    yield document.verify_export_source (stop);
                }
                stream.put_uint32 (EncoderFormat.ANIMATION_MAGIC, stop);
                stream.put_uint32 ((uint32) count, stop);
                stream.put_uint32 ((uint32) loops, stop);
                for (var offset = 0; offset < count; offset++) {
                    yield document.verify_export_source (stop);
                    var request = document.export_decode_options ();
                    request.page = first + offset;
                    string? frame_output = null;
                    ImageProbe probe;
                    try {
                        if (fallback) {
#if HAVE_GLYCIN
                            ImageDocument decoded;
                            frame_output = yield encode_fallback_pixels (staged, request,
                                document.probe, cursor, still, recipe, stop,
                                new ImageError.CODEC_MISSING ("APNG requires Glycin"), out decoded);
                            cursor = decoded.glycin_cursor;
                            probe = decoded.probe;
                            if (decoded.frame != request.page) {
                                throw new ImageError.INVALID_RESPONSE ("Wrong fallback frame");
                            }
#else
                            throw new ImageError.CODEC_MISSING ("APNG requires Glycin");
#endif
                        } else {
                            var input = staged != null ? staged.file : document.source.file;
                            frame_output = yield worker.run (input, "export-sequence-frame", recipe,
                                stop, 0, request, still, false, protected_source,
                                document.animated ? "frame" : "page");
                            probe = ImageProbe.deserialize (yield WorkerClient.read_text (
                                frame_output, stop));
                        }
                        if (probe.animated != document.animated ||
                            probe.pages != (document.animated ? document.frame_count :
                                document.page_count) ||
                            settings.output_hdr (probe.hdr) != resolved.hdr ||
                            (!pages && settings.sequence_loop_count == -1 &&
                             probe.loop_count != document.loop_count)) {
                            throw new ImageError.EXPORT ("Inconsistent source range or loop count");
                        }
                        int64 duration_us = probe.frame_duration_us > 0 ? probe.frame_duration_us :
                            (int64) probe.frame_duration_ms * 1000;
                        int64 duration_ms = pages ? 0 :
                            capability.sequence_delay (duration_us, settings);
                        int64 frame_pixels = (int64) probe.width * probe.height;
                        total_pixels += frame_pixels;
                        if (frame_pixels > (pages ? EncoderFormat.MAX_ANIMATION_PIXELS :
                            capability.animation_frame_pixel_limit ()) ||
                            total_pixels > capability.sequence_pixel_limit ()) {
                            throw new ImageError.MEMORY ("Sequence source exceeds the pixel budget");
                        }
                        // The native transfer pins and validates the worker output. No second
                        // complete encoded frame buffer or intermediate publication is needed.
                        var limit = int64.min (EncoderFormat.MAX_FRAME_BYTES,
                            capability.sequence_byte_limit () - total_bytes - 8);
                        total_bytes += 8 + (yield WorkerClient.append_sequence_frame (
                            frame_output + "." + still.format, stream, limit,
                            (uint32) duration_ms, stop));
                    } finally {
                        if (frame_output != null) {
                            WorkerClient.cleanup (frame_output);
                        }
                    }
                    sequence_progress (destination, offset + 1, count, "staging");
                    stop.set_error_if_cancelled ();
                }
                yield stream.close_async (Priority.DEFAULT, stop);
            } finally {
                if (!stream.is_closed ()) {
                    try {
                        yield stream.close_async (Priority.DEFAULT, null);
                    } catch (Error error) {
                        debug ("Cannot close animation staging stream: %s", error.message);
                    }
                }
            }
        }

        /** Owns one export transaction for the default image or a verified document index. */
        private async void encode_selected (ImageSource source, File destination,
                                            ExportOptions options, RenderOptions? transform,
                                            Cancellable? cancel, ImageDocument? selection,
                                            int selected_index = -1) throws Error {
            // Freeze the validated options before yielding to source preflight. The worker
            // request and publication suffix must refer to the same settings.
            var settings = options.snapshot ();
            settings.validate ();
            if (settings.has_sequence_policy ()) {
                throw new ImageError.EXPORT ("Timing policies require animation export");
            }
            transform?.validate ();
            var recipe = (transform ?? new RenderOptions ()).copy ();
            if (source.file.equal (destination)) {
                throw new IOError.INVALID_ARGUMENT ("Choose a separate destination for image export");
            }
            var stop = cancel ?? new Cancellable ();
            if (settings.uses_conversion_policy ()) {
                stop.set_error_if_cancelled ();
                // Open only a bounded preview to establish identity, range and color. The
                // existing pinned export path still decodes the full-resolution original.
                if (selection == null) {
                    var decode = new DecodeOptions ();
                    decode.preview_size = 1;
                    decode.raw_preview_first = false;
                    selection = yield new DecoderRegistry ().open (source, decode, stop);
                } else if (selected_index >= 0) {
                    selection = yield select_index (selection, selected_index, stop);
                    selected_index = -1;
                }
                yield selection.verify_export_source (stop);
                settings = plan_conversion (selection, settings);
            }
            yield require_export_profile (settings, stop);
            DecodeOptions? request = selection != null ? selection.export_decode_options () : null;
            if (selected_index >= 0) {
                if (request == null || selection == null || selected_index >=
                    (selection.animated ? selection.frame_count : selection.page_count)) {
                    throw new IOError.INVALID_ARGUMENT ("Image index is outside the document");
                }
                request.page = selected_index;
            }
            var selection_kind = selection == null ? "none" : selection.animated ? "frame" : "page";
            if (selection != null) {
                if (selection.timed_sequence && !selection.animated) {
                    throw new ImageError.UNSUPPORTED ("The decoder exposes only a sequence preview");
                }
                if (EncoderFormat.lookup (settings.format).is_coefficient_export (settings) &&
                    (selection.animated || selection.page_count != 1 || selection.page != 0)) {
                    throw new ImageError.EXPORT (
                        "JPEG coefficient export requires a single original JPEG image");
                }
                yield selection.verify_export_source (stop);
            }
            // Own the pin until worker execution, transfer, and publication have finished.
            void* protected_source = null;
            string? output = null;
            try {
                if (source.file.is_native ()) {
                    int64 started = OperationProfile.begin ();
                    try {
                        protected_source = yield prepare_export (source.file, destination, stop);
                    } finally {
                        OperationProfile.record ("export-preflight", started);
                    }
                }
                stop.set_error_if_cancelled ();
                if (selection != null) {
                    yield selection.verify_export_source (stop);
                }
                try {
                    output = yield worker.run (source.file, "export", recipe, stop, 0, request,
                        settings, false, protected_source, selection_kind);
                } catch (Error error) {
                    if (!(error is ExportSourceError.CODEC_MISSING) &&
                        !(error is ExportSourceError.UNSUPPORTED)) {
                        throw error;
                    }
                    Error original = (error is ExportSourceError.CODEC_MISSING)
                        ? (Error) new ImageError.CODEC_MISSING ("%s", error.message)
                        : new ImageError.UNSUPPORTED ("%s", error.message);
                    // Only the fallback path needs a selected document for its provenance.
                    var fallback_selection = selection;
                    if (selected_index >= 0 && selection != null) {
                        fallback_selection = yield select_index (selection, selected_index, stop);
                    }
                    output = yield encode_fallback (source, protected_source, settings,
                        recipe, stop, original, fallback_selection);
                }
                if (selection != null) {
                    yield selection.verify_export_source (stop);
                }
                var extension = settings.format == "uhdr" ? "jpg" : settings.format;
                int64 started = OperationProfile.begin ();
                try {
                    var payload = yield transfer_output (output + "." + extension, destination,
                        protected_source, MAX_EXPORT_BYTES, stop);
                    // Null means native publication completed. Bytes are validated for GIO.
                    if (payload != null) {
                        if (selection != null) {
                            yield selection.verify_export_source (stop);
                        }
                        yield publish_non_native_async (destination, payload, stop);
                    }
                } finally {
                    OperationProfile.record ("export-transfer", started);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                release_export_source (protected_source);
            }
        }
    }
}
