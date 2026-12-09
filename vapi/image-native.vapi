[CCode (cheader_filename = "bridge.h")]
namespace ImageNative {
    /** Installs the explicit one-request ICC.2 calculator environment. */
    [CCode (cname = "image_hdr_icc_environment_configure", cheader_filename = "hdr-icc-mpe.h")]
    public bool configure_icc_environment (string specification);
    /** Installs the explicit one-request ICC.2 visualization profile. */
    [CCode (cname = "image_hdr_icc_multiplex_configure", cheader_filename = "hdr-icc-multiplex.h")]
    public bool configure_icc_visualization ([CCode (array_length_type = "size_t")] uint8[] profile);
    /** Discovers a structural embedded motion range without decoding media tracks. */
    [CCode (cname = "image_motion_probe", cheader_filename = "motion-photo.h")]
    public int motion_probe (string path, out int64 offset, out int64 length,
        out int64 timestamp_us, out int kind);
    /** Extracts a still-side Apple ContentIdentifier with an explicit status. */
    [CCode (cname = "image_motion_identifier", cheader_filename = "motion-photo.h")]
    public string? motion_identifier (string path, out int status);
    /** Validates framing of an explicitly provided companion. */
    [CCode (cname = "image_motion_companion_size", cheader_filename = "motion-photo.h")]
    public int64 motion_companion_size (string path);
    /** Validates the geometry, finite samples and alpha of a transported media frame. */
    [CCode (cname = "image_media_validate_pixels", cheader_filename = "motion-photo.h")]
    public int media_validate_pixels (string path);
    /** Validates file-backed media samples without materializing a second raster. */
    [CCode (cname = "image_media_validate_staged_pixels", cheader_filename = "motion-photo.h")]
    public int media_validate_staged_pixels (string path);
    [CCode (cname = "image_codec_exr_image")]
    public Vips.Image exr_image (string path, int page) throws GLib.Error;
    /** Copies the selected original EXR part with all channels and windows intact. */
    [CCode (cname = "image_codec_exr_copy_part")]
    public bool exr_copy_part (string source, string target, int page) throws GLib.Error;
    [CCode (cname = "image_codec_image_details")]
    public string image_details (Vips.Image image);
    [CCode (cname = "image_codec_svg_region")]
    public Vips.Image svg_region (string path, double x, double y, double width, double height,
        int source_width, int source_height, int size) throws GLib.Error;
    /** Reads the supported embedded PNG gain-map representation. */
    [CCode (cname = "image_codec_png_gain_map_read")]
    public Vips.Image? png_gain_map_read (string path) throws GLib.Error;
    /** Writes an independent PNG rendition pair from canonical working-light samples. */
    [CCode (cname = "image_codec_png_gain_map_write_pair")]
    public bool png_gain_map_write_pair (Vips.Image sdr, Vips.Image hdr, string path,
        int transfer) throws GLib.Error;
    /** Encodes independent PNG renditions in explicit D65 RGB primaries. */
    [CCode (cname = "image_codec_png_gain_map_write_pair_primaries")]
    public bool png_gain_map_write_pair_primaries (Vips.Image sdr, Vips.Image hdr,
        string path, int transfer, int primaries) throws GLib.Error;
    /** Encodes custom PNG ICC pairs with an explicit base transfer. */
    [CCode (cname = "image_codec_png_gain_map_write_pair_icc_transfer")]
    public bool png_gain_map_write_pair_icc_transfer (Vips.Image sdr, Vips.Image hdr, string path, int transfer,
        [CCode (array_length_type = "size_t")] uint8[] profile) throws GLib.Error;
    /** Writes independent PNG renditions using an explicit custom SDR ICC profile. */
    [CCode (cname = "image_codec_png_gain_map_write_pair_icc")]
    public bool png_gain_map_write_pair_icc (Vips.Image sdr, Vips.Image hdr, string path,
        [CCode (array_length_type = "size_t")] uint8[] profile) throws GLib.Error;
    /** Writes the requested PNG gain-map profile. */
    [CCode (cname = "image_codec_png_gain_map_write")]
    public bool png_gain_map_write (Vips.Image image, string path, int transfer,
        int channels) throws GLib.Error;
    [CCode (cname = "image_codec_jxl_gain_map_available")]
    public bool jxl_gain_map_available ();
    [CCode (cname = "image_codec_jxl_gain_map_read")]
    public Vips.Image? jxl_gain_map_read (string path) throws GLib.Error;
    [CCode (cname = "image_codec_jxl_gain_map_write")]
    public bool jxl_gain_map_write (Vips.Image image, string path) throws GLib.Error;
    [CCode (cname = "image_codec_jxl_gain_map_write_profile")]
    public bool jxl_gain_map_write_profile (Vips.Image image, string path, bool hdr_base,
        bool rgb_map) throws GLib.Error;
    /** Encodes independent SDR and HDR renditions in an isolated worker. */
    [CCode (cname = "image_codec_jxl_gain_map_write_pair")]
    public bool jxl_gain_map_write_pair (Vips.Image sdr, Vips.Image hdr, string path,
                                         int transfer) throws GLib.Error;
    /** Encodes custom JPEG XL ICC pairs with an explicit base transfer. */
    [CCode (cname = "image_codec_jxl_gain_map_write_pair_icc")]
    public bool jxl_gain_map_write_pair_icc (Vips.Image sdr, Vips.Image hdr, string path, int transfer,
        [CCode (array_length_type = "size_t")] uint8[] profile) throws GLib.Error;
    /** Encodes independent JXL renditions in explicit D65 RGB primaries. */
    [CCode (cname = "image_codec_jxl_gain_map_write_pair_primaries")]
    public bool jxl_gain_map_write_pair_primaries (Vips.Image sdr, Vips.Image hdr,
        string path, int transfer, int primaries) throws GLib.Error;
    [CCode (cname = "image_codec_jxl_gain_map_write_hlg")]
    public bool jxl_gain_map_write_hlg (Vips.Image image, string path, bool rgb_map)
        throws GLib.Error;
    [CCode (cname = "image_codec_jxl_encode")]
    public bool jxl_encode (Vips.Image image, string path, int depth, int quality,
        bool lossless) throws GLib.Error;
    /** Attaches native still-image luminance metadata without altering its color state. */
    [CCode (cname = "image_codec_annotate_jxl_tone")]
    public bool annotate_jxl_tone (Vips.Image image, string path);
    /** Encodes floating-point JPEG XL with verified native tone metadata. */
    [CCode (cname = "image_codec_jxl_encode_tone")]
    public bool jxl_encode_tone (Vips.Image image, string path, int depth, int quality,
        bool lossless, double minimum, double threshold, bool relative) throws GLib.Error;
    /** Encodes direct PQ/HLG JPEG XL with verified native tone metadata. */
    [CCode (cname = "image_codec_direct_jxl_write_tone")]
    public bool direct_jxl_write_tone (Vips.Image image, string path, int depth, int transfer,
        double white_nits, double peak_nits, int quality, bool lossless, string policy,
        double minimum, double threshold, bool relative) throws GLib.Error;
    [CCode (cname = "image_codec_tag_linear")]
    public void tag_linear (Vips.Image image);
    [CCode (cname = "image_codec_exr_encode")]
    public bool exr_encode (Vips.Image image, string path, int depth) throws GLib.Error;
    /** Detects a JPEG frame requiring the multi-precision decoder. */
    [CCode (cname = "image_codec_jpeg_extended_depth")]
    public uint jpeg_extended_depth (string path);
    /** Opens an extended JPEG without reducing its source precision. */
    [CCode (cname = "image_codec_jpeg_precision_read")]
    public Vips.Image jpeg_precision_read (string path) throws GLib.Error;
    /** Encodes a high-precision or predictive JPEG. */
    [CCode (cname = "image_codec_jpeg_precision_write")]
    public bool jpeg_precision_write (Vips.Image image, string path, int depth,
        int quality, bool lossless) throws GLib.Error;
    /** Writes an OpenEXR layout with an explicit reference-white luminance. */
    [CCode (cname = "image_codec_exr_encode_layout_white")]
    public bool exr_encode_layout_white (Vips.Image image, string path, int depth,
        string layout, double white_nits) throws GLib.Error;
    /** Writes an explicit OpenEXR sample and storage layout. */
    [CCode (cname = "image_codec_exr_encode_layout")]
    public bool exr_encode_layout (Vips.Image image, string path, int depth,
        string layout) throws GLib.Error;
    [CCode (cname = "image_codec_catalog_json")]
    public string codec_catalog_json ();
    [CCode (cname = "image_codec_ultra_probe")]
    public bool ultra_probe (string path);
    [CCode (cname = "image_codec_ultra_decode")]
    public Vips.Image ultra_decode (string path, bool sdr) throws GLib.Error;
    /** Checks direct HDR codec installation. */
    [CCode (cname = "image_codec_direct_hdr_available")]
    public bool direct_hdr_available (string format);
    /** Writes direct PQ or HLG with explicit Rec.2020 signaling. */
    [CCode (cname = "image_codec_direct_hdr_write")]
    public bool direct_hdr_write (Vips.Image image, string path, string format, int depth,
        int transfer, double white_nits, double peak_nits, int quality, int compression)
        throws GLib.Error;
    /** Encodes direct HDR with explicit gamut and static metadata policies. */
    [CCode (cname = "image_codec_direct_hdr_write_policy")]
    public bool direct_hdr_write_policy (Vips.Image image, string path, string format, int depth,
        int transfer, double white_nits, double peak_nits, int quality, int compression,
        bool lossless, string policy, string display, double mastering_min,
        double mastering_max, int max_cll, int max_fall) throws GLib.Error;
    /** Writes direct HDR with validated source mastering metadata. */
    [CCode (cname = "image_codec_direct_hdr_write_retaining_mastering")]
    public bool direct_hdr_write_retaining_mastering (Vips.Image image, string path,
        string format, int depth, int transfer, double white_nits, double peak_nits,
        int quality, int compression, bool lossless, string policy, string source,
        int max_cll, int max_fall) throws GLib.Error;
    /** Writes direct HDR with mastering metadata from the selected HEIF/AVIF item. */
    [CCode (cname = "image_codec_direct_hdr_write_retaining_item_mastering")]
    public bool direct_hdr_write_retaining_item_mastering (Vips.Image image, string path,
        string format, int depth, int transfer, double white_nits, double peak_nits,
        int quality, int compression, bool lossless, string policy, string source, int page,
        int max_cll, int max_fall) throws GLib.Error;
    /** Retains mastering metadata from the original native-decoded frame. */
    [CCode (cname = "image_codec_direct_hdr_write_retaining_frame_mastering")]
    public bool direct_hdr_write_retaining_frame_mastering (Vips.Image image, string path,
        string format, int depth, int transfer, double white_nits, double peak_nits,
        int quality, int compression, bool lossless, string policy, Vips.Image frame,
        int max_cll, int max_fall) throws GLib.Error;
    /** Reads a direct PQ/HLG JPEG XL still or returns null for other representations. */
    [CCode (cname = "image_codec_jxl_direct_read")]
    public Vips.Image? direct_jxl_read (string path) throws GLib.Error;
    /** Imports full-range TIFF HDR ICC CICP signaling. */
    [CCode (cname = "image_codec_annotate_tiff_hdr")]
    public bool annotate_tiff_hdr (Vips.Image image) throws GLib.Error;
    [CCode (cname = "image_codec_material_tiff_read")]
    public Vips.Image? material_tiff_read (string path, int page) throws GLib.Error;
    /** Decodes a primary direct PQ/HLG HEIF image, or returns null for other representations. */
    [CCode (cname = "image_codec_direct_heif_read")]
    public Vips.Image? direct_heif_read (string path) throws GLib.Error;
    /** Reads a normalized independent HEIF or AVIF collection item. */
    [CCode (cname = "image_codec_heif_collection_read")]
    public Vips.Image? heif_collection_read (string path, int page) throws GLib.Error;
    /** Imports validated PNG HDR signaling. */
    [CCode (cname = "image_codec_annotate_png_hdr")]
    public bool annotate_png_hdr (Vips.Image image, string path) throws GLib.Error;
    [CCode (cname = "image_codec_ultra_encode")]
    public bool ultra_encode (Vips.Image image, string path, int format,
        int quality) throws GLib.Error;
    /** Encodes opaque Ultra HDR renditions using the selected RGB gamut. */
    [CCode (cname = "image_codec_ultra_encode_pair_primaries")]
    public bool ultra_encode_pair_primaries (Vips.Image sdr, Vips.Image hdr, string path,
        int format, int primaries) throws GLib.Error;
    /** Encodes independent opaque SDR/HDR renditions using the Ultra HDR backend. */
    [CCode (cname = "image_codec_ultra_encode_pair")]
    public bool ultra_encode_pair (Vips.Image sdr, Vips.Image hdr, string path,
        int format) throws GLib.Error;
    [CCode (cname = "image_codec_convert_profile")]
    public Vips.Image convert_profile (Vips.Image linear, string profile,
        int depth) throws GLib.Error;
    /** Checks the explicit portable reader and writer. */
    [CCode (cname = "image_codec_portable_available")]
    public bool portable_available (string format);
    /** Writes portable integer or linear floating-point samples. */
    [CCode (cname = "image_codec_portable_write")]
    public bool portable_write (Vips.Image image, string path, string format) throws GLib.Error;
    /** Unpacks Radiance-coded samples to linear float RGB. */
    [CCode (cname = "image_codec_radiance_unpack")]
    public Vips.Image radiance_unpack (Vips.Image image) throws GLib.Error;
    /** Normalizes a grayscale or RGB PFM to linear RGB. */
    [CCode (cname = "image_codec_floatmap_normalize")]
    public Vips.Image floatmap_normalize (Vips.Image image) throws GLib.Error;
    /** Recognizes bounded XBM declarations when MIME discovery reports plain text. */
    [CCode (cname = "image_codec_xbm_signature")]
    public bool xbm_signature (string path);
    /** Checks exact type-zero WBMP framing when MIME discovery is inconclusive. */
    [CCode (cname = "image_codec_wbmp_signature")]
    public bool wbmp_signature (string path);
    /** Checks both read and write operations for a supported raster coder. */
    [CCode (cname = "image_codec_raster_available")]
    public bool raster_available (string format);
    /** Decodes a bounded raster with the explicit coder. */
    [CCode (cname = "image_codec_raster_read")]
    public Vips.Image raster_read (string path, string format, int page) throws GLib.Error;
    /** Writes explicit HDR or restricted BPTC samples through the native texture adapter. */
    [CCode (cname = "image_codec_advanced_texture_write")]
    public bool advanced_texture_write (Vips.Image image, string target, string format,
        int depth, string compression) throws GLib.Error;
    /** Encodes normalized SDR pixels with the explicit coder. */
    [CCode (cname = "image_codec_raster_write")]
    public bool raster_write (Vips.Image image, string path, string format) throws GLib.Error;
    /** Writes a raw JPEG 2000 codestream from normalized SDR samples. */
    [CCode (cname = "image_codec_j2k_write")]
    public bool j2k_write (Vips.Image image, string path, int quality, bool lossless)
        throws GLib.Error;
    /** Reads the maximum JPEG 2000 source component precision without decoding pixels. */
    [CCode (cname = "image_jp2_sample_depth")]
    public uint jp2_sample_depth (string path);
    /** Writes explicit SDR JPEG 2000 or SDR/linear HDR TIFF sample layouts. */
    [CCode (cname = "image_codec_precision_write")]
    public bool precision_write (Vips.Image image, string target, string format, int depth,
        string layout) throws GLib.Error;
    /** Writes explicit JPEG 2000 samples using the requested quality and reversibility. */
    [CCode (cname = "image_codec_precision_write_quality")]
    public bool precision_write_quality (Vips.Image image, string target, string format,
        int depth, string layout, bool lossless, int quality) throws GLib.Error;
    [CCode (cname = "image_codec_encoder_available")]
    public bool encoder_available (string extension);
    /** Checks the timed saver, verification decoder, and PNG staging support. */
    [CCode (cname = "image_codec_animation_encoder_available")]
    public bool animation_encoder_available (string extension);
    /** Writes and verifies a bounded native animation or multipage container. */
    [CCode (cname = "image_codec_write_sequence")]
    public bool write_sequence (string source, string target, string format, int depth,
                                int transfer, int quality, bool lossless, string compression)
                                throws GLib.Error;
    /** Checks the independent collection writer and its staging codec. */
    [CCode (cname = "image_codec_collection_available")]
    public bool collection_available (string format);
    /** Writes a bounded untimed collection into the private worker output. */
    [CCode (cname = "image_codec_write_collection")]
    public bool write_collection (string source, string target, string format, int depth,
                                  int transfer, int quality, bool lossless) throws GLib.Error;
    /** Writes a direct HDR collection with verified static metadata on every item. */
    [CCode (cname = "image_codec_write_collection_hdr")]
    public bool write_collection_hdr (string source, string target, string format, int depth,
        int transfer, int quality, string display, double minimum, double maximum,
        int cll, int fall, bool retain_mastering) throws GLib.Error;
    /** Writes independent HEIF/AVIF descriptive tags with optional HDR metadata. */
    [CCode (cname = "image_codec_write_collection_descriptive")]
    public bool write_collection_descriptive (string source, string target, string format,
        int depth, int transfer, int quality, string display, double minimum, double maximum,
        int cll, int fall, bool retain_mastering) throws GLib.Error;
    /** Inspects PNG animation controls beyond the MIME sniff prefix. */
    [CCode (cname = "image_codec_probe_apng")]
    public int probe_apng (string source, out int count, out int loops, out int transfer,
                           out int64 duration_us);
    /** Reads a native independent or composited APNG frame. */
    [CCode (cname = "image_codec_read_apng")]
    public Vips.Image? read_apng (string source, int page);
    /** Synchronously consumes a displayed APNG frame while its native range is active. */
    [CCode (cname = "ImageApngVisitor")]
    public delegate bool ApngVisitor (Vips.Image image, int index, int count, int loops,
                                      bool hdr, int64 duration_us);
    /** Visits an ascending APNG range in one native decoding traversal. */
    [CCode (cname = "image_codec_visit_apng")]
    public bool visit_apng (string source, int first, int count, ApngVisitor visitor);
    /** Reads a coalesced JPEG XL frame with an explicit still/animation result. */
    [CCode (cname = "image_codec_read_jxl_sequence")]
    public Vips.Image? read_jxl_sequence (string source, int page, out int status);
    /** Reopens a verified JPEG XL animation up to the selected frame. */
    [CCode (cname = "image_codec_read_jxl_sequence_known")]
    public Vips.Image? read_jxl_sequence_known (string source, int page, int count, out int status);
    /** Checks the compiled gain-map encoder container capability. */
    [CCode (cname = "image_codec_gain_map_encoder_available")]
    public bool gain_map_encoder_available (int format);
    [CCode (cname = "image_codec_to_linear")]
    public Vips.Image to_linear (Vips.Image image) throws GLib.Error;
    /** Interprets original HLG samples with an explicit reference display. */
    [CCode (cname = "image_codec_to_linear_hlg")]
    public Vips.Image to_linear_hlg (Vips.Image image, double peak_nits, double gamma)
        throws GLib.Error;
    [CCode (cname = "image_codec_develop_raw_options")]
    public bool develop_raw_options (string source, string target, int quality,
        bool camera_wb) throws GLib.Error;
    [CCode (cname = "image_codec_raw_info")]
    public string raw_info (string source);
    [CCode (cname = "image_codec_raw_preview")]
    public bool raw_preview (string source, string target) throws GLib.Error;
    [CCode (cname = "image_codec_worker_path")]
    public unowned string worker_path ();
    [CCode (cname = "image_codec_tag_srgb")]
    public void tag_srgb (Vips.Image image);
    [CCode (cname = "image_codec_annotate_heif")]
    public void annotate_heif (Vips.Image image, string source);
    [CCode (cname = "image_codec_develop_raw")]
    public bool develop_raw (string source, string target) throws GLib.Error;
    [CCode (cname = "image_codec_pq_to_linear")]
    public double pq_to_linear (double value);
    [CCode (cname = "image_codec_hlg_to_linear")]
    public double hlg_to_linear (double value);
    [CCode (cname = "image_codec_write_pixels")]
    public bool write_pixels (Vips.Image image, string path) throws GLib.Error;
    [CCode (cname = "image_codec_frame_duration")]
    public int frame_duration (Vips.Image image, int page);
    /** Reads container timing without materializing any frame pixels. */
    [CCode (cname = "image_codec_frame_timing")]
    public string? frame_timing (string source, bool heif_route);
    [CCode (cname = "image_codec_sequence")]
    public Vips.Image? sequence (string path, int page, bool avif,
        int known_count) throws GLib.Error;
    [CCode (cname = "image_codec_read_pixels")]
    public Vips.Image read_pixels (string path) throws GLib.Error;
    /** Reads the export-only disk-backed linear pixel transport. */
    [CCode (cname = "image_codec_read_staged_pixels")]
    public Vips.Image read_staged_pixels (string path) throws GLib.Error;
    /** Fingerprints output geometry, decoded samples and exact ICC bytes for metadata verification. */
    [CCode (cname = "image_codec_metadata_color_identity")]
    public string metadata_color_identity (string path) throws GLib.Error;
    /** Inserts filtered descriptive metadata without changing the encoded raster. */
    [CCode (cname = "image_codec_attach_descriptive_metadata")]
    public bool attach_descriptive_metadata (string donor, string target, string format)
                                             throws GLib.Error;
    /** Reads descriptive metadata from the exact selected HEIF/AVIF item. */
    [CCode (cname = "image_codec_heif_metadata_surrogate")]
    public bool heif_metadata_surrogate (string source, int page, string target) throws GLib.Error;
    /** Supplies only filtered EXIF/XMP to the SDR HEIF saver. */
    [CCode (cname = "image_codec_apply_metadata_donor")]
    public bool apply_metadata_donor (Vips.Image image, string donor) throws GLib.Error;
    /** Reads standard JPEG XL EXIF/XML boxes without decoding pixels. */
    [CCode (cname = "image_codec_jxl_metadata_surrogate")]
    public bool jxl_metadata_surrogate (string source, string target) throws GLib.Error;
    /** Checks the selected decoded raster for validated mastering metadata. */
    [CCode (cname = "image_codec_has_mastering_payload")]
    public bool has_mastering_payload (Vips.Image image);
    /** Transfers selected TIFF page-local descriptive metadata. */
    [CCode (cname = "image_codec_transfer_tiff_metadata")]
    public bool transfer_tiff_metadata (string source, int page, string target, string policy)
                                        throws GLib.Error;
    /** Preserves original PNG mastering metadata without copying stale content-light values. */
    [CCode (cname = "image_codec_retain_hdr_mastering")]
    public bool retain_hdr_mastering (string source, string target) throws GLib.Error;
    /** Verifies exact source ICC bytes in the encoded output. */
    [CCode (cname = "image_codec_verify_source_icc")]
    public bool verify_source_icc (Vips.Image image, string target) throws GLib.Error;
    [CCode (cname = "image_codec_verify_sequence_sdr_profile")]
    public bool verify_sequence_sdr_profile (Vips.Image image);
    /** Assembles a sequence with optional TIFF page-local metadata. */
    /** Assembles a direct HDR JPEG XL animation with verified global tone metadata. */
    [CCode (cname = "image_codec_write_jxl_sequence_tone")]
    public bool write_jxl_sequence_tone (string source, string target, int depth, int transfer,
        int quality, bool lossless, double minimum, double threshold, bool relative) throws GLib.Error;
    [CCode (cname = "image_codec_write_sequence_metadata")]
    public bool write_sequence_metadata (string source, string target, string format, int depth,
        int transfer, int quality, bool lossless, string compression, bool retain_metadata)
        throws GLib.Error;
    /** Writes explicit global static metadata into the final direct HDR APNG container. */
    [CCode (cname = "image_codec_write_apng_hdr")]
    public bool write_apng_hdr (string source, string target, int transfer, string compression,
        string display, double minimum, double maximum, int cll, int fall) throws GLib.Error;
    /** Reports the qualified AVIF sequence content-light capability. */
    [CCode (cname = "image_codec_avif_sequence_hdr_available")]
    public bool avif_sequence_hdr_available ();
    /** Writes explicit content-light metadata into the final AVIF animation. */
    [CCode (cname = "image_codec_write_avif_hdr")]
    public bool write_avif_hdr (string source, string target, int depth, int transfer,
        int quality, int cll, int fall) throws GLib.Error;
    /** Writes independent standard AVIF sample-description HDR metadata. */
    [CCode (cname = "image_codec_write_avif_frames_hdr")]
    public bool write_avif_frames_hdr (string source, string target, int depth, int transfer,
        int quality, string display, double minimum, double maximum, int cll, int fall,
        bool retain_mastering) throws GLib.Error;
    /** Writes independent standard HEIF sample-description HDR metadata. */
    [CCode (cname = "image_codec_write_heif_sequence_hdr")]
    public bool write_heif_sequence_hdr (string source, string target, int depth, int transfer,
        int quality, string display, double minimum, double maximum, int cll, int fall,
        bool retain_mastering) throws GLib.Error;
    /** Retains common source mastering metadata across staged HDR PNG frames. */
    [CCode (cname = "image_codec_write_apng_retaining_mastering")]
    public bool write_apng_retaining_mastering (string source, string target, int transfer,
        string compression, int cll, int fall) throws GLib.Error;
    /** Returns descriptive metadata from the selected TIFF directory. */
    [CCode (cname = "image_codec_tiff_page_details")]
    public string tiff_page_details (string source, int page) throws GLib.Error;
}
