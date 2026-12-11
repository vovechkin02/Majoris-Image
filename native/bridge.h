#pragma once
#include <gio/gio.h>
#include <stdint.h>

#include <vips/vips.h>

#include "hdr-icc-matrix.h"

G_BEGIN_DECLS
/**
 * image_codec_develop_raw:
 * @source: Source filename, GIO file or source pin as specified by the declaration.
 * @target: Destination filename used for the completed output.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Develops a RAW source using the default RAW conversion settings.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_develop_raw(const char *source, const char *target, GError **error);
/**
 * image_codec_pq_to_linear:
 * @value: Transfer-function input value in the expected normalized domain.
 *
 * Converts a normalized PQ transfer value into linear light.
 */
double image_codec_pq_to_linear(double value);
/**
 * image_codec_hlg_to_linear:
 * @value: Transfer-function input value in the expected normalized domain.
 *
 * Converts an HLG transfer value into linear light.
 */
double image_codec_hlg_to_linear(double value);
/**
 * image_codec_annotate_heif:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @source: Source filename, GIO file or source pin as specified by the declaration.
 *
 * Imports HEIF bit depth and color profile metadata into the decoded image.
 */
void image_codec_annotate_heif(VipsImage *image, const char *source);
/**
 * image_codec_tag_srgb:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 *
 * Attaches sRGB color characteristics to the image without changing its pixels.
 */
void image_codec_tag_srgb(VipsImage *image);
/**
 * image_codec_tag_linear:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 *
 * Tags the output image with linear-light sRGB profile metadata.
 */
void image_codec_tag_linear(VipsImage *image);
/**
 * image_codec_raw_info:
 * @source: Source filename, GIO file or source pin as specified by the declaration.
 *
 * Returns JSON metadata describing the RAW source or available camera information.
 *
 * Returns: An allocated JSON string; the caller must release it with g_free().
 */
char *image_codec_raw_info(const char *source);
/**
 * image_codec_raw_preview:
 * @source: Source filename, GIO file or source pin as specified by the declaration.
 * @target: Destination filename used for the completed output.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Extracts an available embedded RAW preview into the specified file.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_raw_preview(const char *source, const char *target, GError **error);
/**
 * image_codec_develop_raw_options:
 * @source: Source filename, GIO file or source pin as specified by the declaration.
 * @target: Destination filename used for the completed output.
 * @quality: Encoder or RAW-development quality setting, interpreted by the codec.
 * @camera_wb: Whether RAW development should use camera white balance.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Develops a RAW source using the requested quality and camera white balance settings.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_develop_raw_options(const char *source, const char *target, int quality,
                                         gboolean camera_wb, GError **error);
/**
 * image_codec_to_linear:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Converts image pixels to linear-light float samples while retaining color metadata.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_to_linear(VipsImage *image, GError **error);

/**
 * image_codec_tone_map:
 * @image: (transfer none): Original image, interpreted as working linear RGB(A).
 * @mode: Validated legacy luminance-placement mode, 0 through 2.
 * @error: Receives setup errors; lazy evaluation failures are libvips errors.
 *
 * Uses the shared SDR kernel for bounded, demand-driven pixel conversion.
 * Returns: (transfer full) (nullable): SDR linear RGB(A), or NULL on setup failure.
 */
VipsImage *image_codec_tone_map(VipsImage *image, int mode, GError **error);

/**
 * image_codec_tone_map_for_primaries:
 * @image: (transfer none): Canonical linear sRGB source.
 * @mode: Validated luminance-placement policy.
 * @primaries: Destination CICP primaries (1, 9 or 12).
 * @error: Receives setup errors; lazy evaluation failures are libvips errors.
 *
 * Maps in the destination gamut, then returns canonical working samples for
 * the existing ICC export transform. Extended working samples are not clipped.
 * Returns: (transfer full) (nullable): SDR working RGB(A), or NULL on error.
 */
VipsImage *image_codec_tone_map_for_primaries(VipsImage *image, int mode, int primaries,
                                             GError **error);

/** Maps in a validated destination matrix-shaper gamut, returning working RGB(A). */
VipsImage *image_codec_tone_map_for_matrix(VipsImage *image, int mode,
                                          const ImageHdrIccMatrix *matrix, GError **error);

/** Places luminance without clipping working chroma before a destination ICC LUT. */
VipsImage *image_codec_tone_map_for_lut(VipsImage *image, int mode, GError **error);

/** Maps using the actual encoder ICC profile, deferring non-matrix gamut conversion to its LUT. */
VipsImage *image_codec_tone_map_for_profile(VipsImage *image, int mode,
                                           const char *profile_name, GError **error);

/**
 * image_codec_convert_profile:
 * @linear: Input image containing linear-light samples.
 * @profile_name: Target color profile identifier, including the source-profile policy.
 * @depth: Requested sample precision in bits per channel.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Converts linear-light samples into the requested output profile and precision.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_convert_profile(VipsImage *linear, const char *profile_name, int depth,
                                       GError **error);
/**
 * image_codec_portable_available:
 * @format: Canonical portable format identifier.
 *
 * Checks both native read and write operations.
 * Returns: whether the codec is installed.
 */
gboolean image_codec_portable_available(const char *format);
/**
 * image_codec_portable_write:
 * @image: Normalized integer SDR or linear float HDR image.
 * @path: Sandboxed output path.
 * @format: Canonical portable format identifier.
 * @error: Receives encoding failure details.
 *
 * Writes the selected portable format using its specific saver.
 * Returns: whether encoding succeeded.
 */
gboolean image_codec_portable_write(VipsImage *image, const char *path, const char *format,
                                     GError **error);
/**
 * image_codec_radiance_unpack:
 * @image: Radiance-coded native image.
 * @error: Receives decoding failure details.
 *
 * Converts packed RGBE to floating-point RGB samples.
 * Returns: (transfer full): unpacked image or NULL on failure.
 */
VipsImage *image_codec_radiance_unpack(VipsImage *image, GError **error);
/**
 * image_codec_floatmap_normalize:
 * @image: Decoded portable float map.
 * @error: Receives decoding failure details.
 *
 * Maps grayscale or RGB float samples to the linear RGB working interpretation.
 * Returns: (transfer full): normalized image or NULL on failure.
 */
VipsImage *image_codec_floatmap_normalize(VipsImage *image, GError **error);
/**
 * image_codec_xbm_signature:
 * @path: Private source path.
 *
 * Recognizes bounded XBM declarations before invoking its image decoder.
 *
 * Returns: TRUE if the expected XBM declarations are present.
 */
gboolean image_codec_xbm_signature(const char *path);
/**
 * image_codec_wbmp_signature:
 * @path: Private source path.
 *
 * Verifies a type-zero WBMP header and exact raster byte count.
 *
 * Returns: TRUE if the file has valid WBMP framing.
 */
gboolean image_codec_wbmp_signature(const char *path);
/**
 * image_codec_raster_available:
 * @format: Canonical raster identifier.
 *
 * Checks the required read and write coder entry points.
 * Returns: whether both operations are installed.
 */
gboolean image_codec_raster_available(const char *format);
/**
 * image_codec_raster_read:
 * @path: Sandboxed source path.
 * @format: Canonical raster identifier.
 * @page: Zero-based image index.
 * @error: Receives decoding or resource failure details.
 *
 * Decodes a bounded raster using the selected coder.
 * Returns: (transfer full): decoded image, or NULL on failure.
 */
VipsImage *image_codec_raster_read(const char *path, const char *format, int page, GError **error);
/** Writes explicit HDR or restricted BPTC samples using the native texture adapter. */
gboolean image_codec_advanced_texture_write(VipsImage *image, const char *path,
    const char *format, int depth, const char *compression, GError **error);
/**
 * image_codec_raster_write:
 * @image: Normalized SDR image.
 * @path: Sandboxed destination path.
 * @format: Canonical raster identifier.
 * @error: Receives encoding or resource failure details.
 *
 * Writes a single SDR raster without source metadata.
 * Returns: whether encoding succeeded.
 */
gboolean image_codec_raster_write(VipsImage *image, const char *path, const char *format,
                                   GError **error);
/**
 * image_codec_j2k_write:
 * @image: Normalized SDR RGB samples.
 * @target: Private worker output path.
 * @quality: JPEG 2000 quality setting.
 * @lossless: Whether to use the reversible transform.
 * @error: Receives staging, encoding or verification failures.
 *
 * Writes a raw JPEG 2000 codestream without container color or descriptive metadata.
 * Returns: whether encoding succeeded.
 */
gboolean image_codec_j2k_write(VipsImage *image, const char *target, int quality,
                               gboolean lossless, GError **error);
/** Reports maximum source component precision from a JPEG 2000 header. */
unsigned image_jp2_sample_depth(const char *path);
/** Writes an explicit SDR JPEG 2000 or SDR/linear HDR TIFF sample layout. */
gboolean image_codec_precision_write(VipsImage *image, const char *target, const char *format,
                                     int depth, const char *layout, GError **error);
/** Writes explicit layouts with an optional irreversible JPEG 2000 quality target. */
gboolean image_codec_precision_write_quality(VipsImage *image, const char *target,
                                             const char *format, int depth, const char *layout,
                                             gboolean lossless, int quality, GError **error);
/**
 * image_codec_encoder_available:
 * @extension: Output format extension used to select an encoder.
 *
 * Reports whether the codec can encode the requested output extension.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_encoder_available(const char *extension);
/**
 * image_codec_animation_encoder_available:
 * @extension: Canonical animation or multipage output extension.
 *
 * Checks the timed saver, its verification decoder, and PNG staging support.
 *
 * Returns: TRUE if all required operations are installed.
 */
gboolean image_codec_animation_encoder_available(const char *extension);
/**
 * image_codec_write_sequence:
 * @source: Private bounded IAS1 input stream.
 * @target: Worker-owned output path.
 * @format: Canonical PNG, AVIF, or TIFF identifier.
 * @depth: Requested encoded sample depth.
 * @transfer: CICP transfer identifier (13, 16, or 18; TIFF uses 13 as a sentinel).
 * @quality: Quality-controlled codec setting from 1 to 100.
 * @lossless: Whether to request lossless samples in a compatible encoder.
 * @compression: PNG or TIFF compression selection.
 * @error: Receives the encoding or verification failure.
 *
 * Encodes and verifies the staged sequence without publishing the destination.
 *
 * Returns: TRUE only when the complete output passes container validation.
 */
gboolean image_codec_write_sequence(const char *source, const char *target, const char *format,
                                    int depth, int transfer, int quality, gboolean lossless,
                                    const char *compression, GError **error);
/** Reports availability of a bounded independent image collection writer. */
gboolean image_codec_collection_available(const char *format);
/** Encodes a verified untimed collection into the private worker destination. */
gboolean image_codec_write_collection(const char *source, const char *target, const char *format,
                                      int depth, int transfer, int quality, gboolean lossless,
                                      GError **error);
/** Writes a direct HDR HEIF/AVIF collection with per-item metadata verification. */
gboolean image_codec_write_collection_hdr(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, const char *display,
    double minimum, double maximum, int cll, int fall, gboolean retain_mastering,
    GError **error);
/** Writes independent HEIF/AVIF descriptive tags with optional HDR metadata. */
gboolean image_codec_write_collection_descriptive(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, const char *display,
    double minimum, double maximum, int cll, int fall, gboolean retain_mastering,
    GError **error);
/**
 * image_codec_probe_apng:
 * @source: PNG filename.
 * @count: (out): Image count.
 * @loops: (out): Animation play count.
 * @transfer: (out): CICP transfer identifier.
 * @duration_us: (out): First default-image frame duration, when declared.
 *
 * Reads the bounded pre-IDAT control area.
 * Returns: 1 for APNG, 0 for still PNG, or -1 for invalid control framing.
 */
int image_codec_probe_apng(const char *source, int *count, int *loops, int *transfer,
                           gint64 *duration_us);
/**
 * image_codec_read_apng:
 * @source: APNG filename.
 * @page: Zero-based animation frame index.
 *
 * Decodes an independent or composited APNG retaining supported precision and color signaling.
 *
 * Returns: (transfer full) (nullable): Decoded frame, or NULL for unsupported layouts.
 */
VipsImage *image_codec_read_apng(const char *source, int page);
/** Receives a referenced raster for the duration of a synchronous range callback. */
typedef gboolean (*ImageApngVisitor)(VipsImage *image, int index, int count, int loops,
                                     gboolean hdr, gint64 duration_us, gpointer context);
/**
 * image_codec_visit_apng:
 * @source: Private APNG input.
 * @first: First displayed frame index.
 * @count: Number of displayed frames requested.
 * @visitor: (scope call): Synchronous frame consumer.
 * @context: Callback data.
 *
 * Processes an ascending range inside one worker and validates complete chunk framing.
 * Returns: TRUE if all requested frames were consumed and the source was valid.
 */
gboolean image_codec_visit_apng(const char *source, int first, int count,
                                 ImageApngVisitor visitor, gpointer context);
/**
 * image_codec_read_jxl_sequence:
 * @source: JPEG XL filename.
 * @page: Zero-based displayed frame index.
 * @status: (out): 1 for an animation, 0 for a still, or -1 for invalid/unsupported input.
 *
 * Decodes a coalesced integer sRGB, PQ, or HLG animation frame.
 *
 * Returns: (transfer full) (nullable): The selected animation raster, or NULL.
 */
VipsImage *image_codec_read_jxl_sequence(const char *source, int page, int *status);

/** Reopens a JPEG XL frame using the source document's verified frame count. */
VipsImage *image_codec_read_jxl_sequence_known(const char *source, int page, int count, int *status);
/**
 * image_codec_gain_map_encoder_available:
 * @format: Native gain-map container identifier (0 JPEG, 1 HEIF, 2 AVIF).
 *
 * Reports whether the compiled optional encoder exposes the requested container.
 *
 * Returns: TRUE if the container is compiled in; individual images may still fail.
 */
gboolean image_codec_gain_map_encoder_available(int format);
/**
 * image_codec_ultra_probe:
 * @path: Filesystem path to the source, temporary output or target resource.
 *
 * Checks whether a source has a supported Ultra HDR gain-map representation.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_ultra_probe(const char *path);
/**
 * image_codec_ultra_decode:
 * @path: Filesystem path to the source, temporary output or target resource.
 * @sdr: Whether the texture/output uses the recognized SDR state.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Decodes Ultra HDR content with HDR or SDR presentation as requested.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_ultra_decode(const char *path, gboolean sdr, GError **error);
/**
 * image_codec_direct_hdr_available:
 * @format: PNG, JPEG XL, TIFF, HEIF, HEIC, or AVIF identifier.
 *
 * Checks the direct HDR codec dependencies.
 * Returns: whether the codec operations are installed.
 */
gboolean image_codec_direct_hdr_available(const char *format);
/**
 * image_codec_direct_hdr_write:
 * @image: Linear float RGB or RGBA image.
 * @path: Private output path.
 * @format: Target container identifier.
 * @depth: Encoded bits per sample.
 * @transfer: CICP transfer identifier, PQ or HLG.
 * @white_nits: Absolute luminance of working reference white.
 * @peak_nits: Maximum permitted channel luminance.
 * @quality: HEIF/AVIF encoder quality.
 * @compression: PNG compression level.
 * @error: Return location for a diagnostic.
 *
 * Encodes direct HDR with authoritative color signaling.
 * Returns: whether encoding succeeded.
 */
gboolean image_codec_direct_hdr_write(VipsImage *image, const char *path, const char *format,
                                      int depth, int transfer, double white_nits, double peak_nits,
                                      int quality, int compression, GError **error);
/**
 * image_codec_direct_hdr_write_policy:
 * @image: Working-linear float RGB(A).
 * @path: Private output path.
 * @format: Target format identifier.
 * @depth: Encoded sample depth.
 * @transfer: CICP transfer identifier.
 * @white_nits: Reference white luminance.
 * @peak_nits: Output peak cap.
 * @quality: Encoder quality.
 * @compression: Compression selector.
 * @lossless: Lossless coding of quantized samples.
 * @policy: Gamut mapping policy.
 * @display: Mastering primaries preset or none.
 * @mastering_min: Mastering black luminance.
 * @mastering_max: Mastering peak luminance.
 * @max_cll: Maximum content light level.
 * @max_fall: Maximum frame-average light level.
 * @error: Return location for failure.
 *
 * Encodes transfer-coded HDR with explicit mapping and supported metadata.
 * Returns: whether encoding succeeded.
 */
gboolean image_codec_direct_hdr_write_policy(VipsImage *image, const char *path, const char *format,
    int depth, int transfer, double white_nits, double peak_nits, int quality, int compression,
    gboolean lossless, const char *policy, const char *display, double mastering_min,
    double mastering_max, int max_cll, int max_fall, GError **error);
/** Writes direct HDR retaining exact source mastering data, not source content-light values. */
gboolean image_codec_direct_hdr_write_retaining_mastering(VipsImage *image, const char *path,
    const char *format, int depth, int transfer, double white_nits, double peak_nits, int quality,
    int compression, gboolean lossless, const char *policy, const char *source,
    int max_cll, int max_fall, GError **error);
/** Writes direct HDR retaining exact selected HEIF/AVIF item mastering data. */
gboolean image_codec_direct_hdr_write_retaining_item_mastering(VipsImage *image, const char *path,
    const char *format, int depth, int transfer, double white_nits, double peak_nits, int quality,
    int compression, gboolean lossless, const char *policy, const char *source, int page,
    int max_cll, int max_fall, GError **error);
/** Retains validated mastering metadata from the original decoded frame. */
gboolean image_codec_direct_hdr_write_retaining_frame_mastering(VipsImage *image,
    const char *path, const char *format, int depth, int transfer, double white_nits,
    double peak_nits, int quality, int compression, gboolean lossless, const char *policy,
    VipsImage *frame, int max_cll, int max_fall, GError **error);
/**
 * image_codec_jxl_direct_encode:
 * @image: Working-linear image.
 * @path: Private destination.
 * @transfer: CICP transfer identifier.
 * @white_nits: Reference white luminance.
 * @peak_nits: Peak luminance cap.
 * @quality: Encoder quality.
 * @lossless: Preserve quantized samples.
 * @policy: Gamut policy.
 * @error: Return location for failure.
 *
 * Encodes a 16-bit direct HDR JPEG XL still image.
 * Returns: whether encoding succeeded.
 */
gboolean image_codec_jxl_direct_encode(VipsImage *image, const char *path, int transfer,
    double white_nits, double peak_nits, int quality, gboolean lossless, const char *policy,
    GError **error);
/** Attaches native JPEG XL luminance metadata without changing decoded color or pixels. */
gboolean image_codec_annotate_jxl_tone(VipsImage *image, const char *path);

/** Encodes direct JPEG XL with explicit native tone metadata. */
gboolean image_codec_jxl_direct_encode_tone(VipsImage *image, const char *path, int transfer,
    double white_nits, double peak_nits, int quality, gboolean lossless, const char *policy,
    double minimum, double threshold, gboolean relative, GError **error);

/** Writes direct JPEG XL and verifies geometry, transfer and explicit tone metadata. */
gboolean image_codec_direct_jxl_write_tone(VipsImage *image, const char *path, int depth,
    int transfer, double white_nits, double peak_nits, int quality, gboolean lossless,
    const char *policy, double minimum, double threshold, gboolean relative, GError **error);
/**
 * image_codec_jxl_direct_read:
 * @path: Source JPEG XL file.
 * @error: Return location for failure.
 *
 * Reads the direct RGB PQ/HLG still profile, without changing the encoded samples.
 * Returns: (transfer full) (nullable): Image or NULL for other representations.
 */
VipsImage *image_codec_jxl_direct_read(const char *path, GError **error);
/**
 * image_codec_annotate_tiff_hdr:
 * @image: Decoded TIFF samples.
 * @error: Return location for failure.
 *
 * Imports full-range HDR ICC CICP signaling.
 * Returns: whether annotation succeeded.
 */
gboolean image_codec_annotate_tiff_hdr(VipsImage *image, GError **error);
/** Reads and visualizes an original multi-ink TIFF page; NULL for ordinary TIFF. */
VipsImage *image_codec_material_tiff_read(const char *path, int page, GError **error);
/**
 * image_codec_direct_heif_read:
 * @path: Source HEIF or AVIF file.
 * @error: Return location for direct HDR decoding failures.
 *
 * Decodes the primary PQ/HLG image with normalized integer RGB samples.
 * Returns: (transfer full) (nullable): HDR image, or NULL for other representations.
 */
VipsImage *image_codec_direct_heif_read(const char *path, GError **error);
/** Reads a normalized independent item from an untimed HEIF or AVIF collection. */
VipsImage *image_codec_heif_collection_read(const char *path, int page, GError **error);
/**
 * image_codec_annotate_png_hdr:
 * @image: Decoded PNG image.
 * @path: Original PNG file.
 * @error: Return location for an invalid color diagnostic.
 *
 * Imports validated HDR cICP signaling without modifying samples.
 * Returns: whether color inspection succeeded.
 */
gboolean image_codec_annotate_png_hdr(VipsImage *image, const char *path, GError **error);
/**
 * image_codec_ultra_encode:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @path: Filesystem path to the source, temporary output or target resource.
 * @format: Target codec or output image format.
 * @quality: Encoder or RAW-development quality setting, interpreted by the codec.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Encodes an image into the requested Ultra HDR output representation.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_ultra_encode(VipsImage *image, const char *path, int format, int quality,
                                  GError **error);

/** Encodes opaque Ultra HDR renditions in a selected supported gamut. */
gboolean image_codec_ultra_encode_pair_primaries(VipsImage *sdr, VipsImage *hdr,
    const char *path, int format, int primaries, GError **error);

/** Encodes independently supplied opaque SDR and HDR renditions in an Ultra HDR carrier. */
gboolean image_codec_ultra_encode_pair(VipsImage *sdr, VipsImage *hdr, const char *path,
    int format, GError **error);
/**
 * image_codec_desktop_baseline:
 *
 * Returns the baseline MIME types supported by the desktop image pipeline.
 *
 * Returns: A NULL-terminated owned MIME list; release it with g_strfreev().
 */
char **image_codec_desktop_baseline(void);
/**
 * image_codec_catalog_json:
 *
 * Generates the installed codec capability catalog in JSON.
 *
 * Returns: An allocated JSON string; release it with g_free().
 */
char *image_codec_catalog_json(void);
/**
 * image_codec_image_details:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 *
 * Extracts normalized image metadata and color details as JSON.
 *
 * Returns: An allocated JSON description; release it with g_free().
 */
char *image_codec_image_details(VipsImage *image);

/** Records a bounded embedded gain-map profile identity, not an output-profile assertion. */
void image_codec_annotate_gain_map_icc(VipsImage *image, const void *profile, size_t size,
    gboolean alternate);
/**
 * image_codec_sync_stream:
 * @stream: Writable GIO output stream whose completion must be verified.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Flushes and synchronizes an output stream before successful publication.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_sync_stream(GOutputStream *stream, GError **error);
/**
 * image_codec_exr_encode:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @path: Filesystem path to the source, temporary output or target resource.
 * @depth: Requested sample precision in bits per channel.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Writes a linear-light OpenEXR image with the requested half/float precision.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_exr_encode(VipsImage *image, const char *path, int depth, GError **error);
/** Returns nonbaseline JPEG source precision, or zero for ordinary JPEG. */
unsigned image_codec_jpeg_extended_depth(const char *path);
/** Decodes a nonbaseline JPEG into its normalized integer grid. */
VipsImage *image_codec_jpeg_precision_read(const char *path, GError **error);
/** Writes explicit high-precision or predictive lossless JPEG. */
gboolean image_codec_jpeg_precision_write(VipsImage *image, const char *path, int depth,
                                            int quality, gboolean lossless, GError **error);
/** Writes an OpenEXR layout with the selected standard whiteLuminance attribute. */
gboolean image_codec_exr_encode_layout_white(VipsImage *image, const char *path, int depth,
    const char *layout, double white_nits, GError **error);
/** Writes explicit tiled or grayscale OpenEXR layouts from normalized pixels. */
gboolean image_codec_exr_encode_layout(VipsImage *image, const char *path, int depth,
                                        const char *layout, GError **error);
/**
 * image_codec_exr_image:
 * @path: Filesystem path to the source, temporary output or target resource.
 * @page: Zero-based page or view index.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Creates a lazily decoded OpenEXR view while enforcing source dimensions and bounds.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_exr_image(const char *path, int page, GError **error);
/** Preserves every original channel, window and resolution level of a selected EXR part. */
gboolean image_codec_exr_copy_part(const char *source, const char *target, int page, GError **error);
/**
 * image_codec_hdr_icc_signaling:
 * @data: Original ICC profile bytes.
 * @size: Profile byte count.
 * @primaries: Receives supported CICP RGB primaries.
 * @transfer: Receives PQ or HLG transfer code.
 *
 * Returns: 1 for supported HDR signaling, 0 for no recognized HDR tag,
 * or -1 for malformed profiles or unsupported explicit HDR/ICC.2 representations.
 */
int image_codec_hdr_icc_signaling(const void *data, size_t size, int *primaries, int *transfer);

/** Reads a supported PNG gain map, returning null for an ordinary PNG. */
VipsImage *image_codec_png_gain_map_read(const char *path, GError **error);

/** Writes an independent PNG rendition pair from canonical working-light samples. */
gboolean image_codec_png_gain_map_write_pair(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, GError **error);

/** Writes independent PNG renditions with explicitly selected D65 RGB primaries. */
gboolean image_codec_png_gain_map_write_pair_primaries(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, int primaries, GError **error);

/** Writes custom PNG ICC pairs with an explicit base transfer. */
gboolean image_codec_png_gain_map_write_pair_icc_transfer(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, const uint8_t *profile, size_t profile_size, GError **error);

/** Writes independent PNG renditions using an explicit custom SDR ICC profile. */
gboolean image_codec_png_gain_map_write_pair_icc(VipsImage *sdr, VipsImage *hdr,
    const char *path, const uint8_t *profile, size_t profile_size, GError **error);

/** Writes a bounded PNG gain map using the selected base transfer and map channels. */
gboolean image_codec_png_gain_map_write(VipsImage *image, const char *path, int transfer,
    int channels, GError **error);

/**
 * image_codec_jxl_gain_map_available:
 *
 * Returns: whether the linked codec provides the gain-map bundle API.
 */
gboolean image_codec_jxl_gain_map_available(void);

/**
 * image_codec_jxl_gain_map_read:
 * @path: Pinned JPEG XL source.
 * @error: Return location for an error.
 *
 * Returns: (transfer full) (nullable): reconstructed HDR pixels, or NULL for an
 * ordinary still. Unsupported or malformed gain maps produce an error.
 */
VipsImage *image_codec_jxl_gain_map_read(const char *path, GError **error);

/**
 * image_codec_jxl_gain_map_write:
 * @image: Working-light image.
 * @path: Private staged destination.
 * @error: Return location for an error.
 *
 * Returns: whether the bounded gain-map output was written and reopened.
 */
gboolean image_codec_jxl_gain_map_write(VipsImage *image, const char *path, GError **error);

/**
 * image_codec_jxl_gain_map_write_profile:
 * @image: Borrowed working-light image with straight alpha, if present.
 * @path: Private staged destination.
 * @hdr_base: Write a PQ HDR base instead of an SDR base.
 * @rgb_map: Write three independent gain components instead of one.
 * @error: Return location for an error.
 *
 * Writes and reopens the selected fixed ISO 21496-1 authoring profile.
 * Unsupported samples or resource limits fail without changing the published destination.
 * Returns: whether the staged output passed native reopen validation.
 */
gboolean image_codec_jxl_gain_map_write_profile(VipsImage *image, const char *path,
                                               gboolean hdr_base, gboolean rgb_map,
                                               GError **error);

/**
 * image_codec_jxl_gain_map_write_hlg:
 * @image: Borrowed working-light image with optional straight alpha.
 * @path: Private staged destination.
 * @rgb_map: Whether to write three independent gain components.
 * @error: Return location for an error.
 *
 * Authors a Rec.2020 HLG base and SDR backward gain map for a 1000-nit
 * reference display. Rejects samples that cannot be represented.
 * Returns: whether staged encoding and native reopen succeeded.
 */
gboolean image_codec_jxl_gain_map_write_hlg(VipsImage *image, const char *path,
                                           gboolean rgb_map, GError **error);

/** Encodes matching SDR/HDR working-light images with a signed RGB gain map.
 * Transfer is the base's CICP 13, 16 or 18. Both images remain borrowed.
 * The path must be private staging storage. Returns success after native reopen.
 */
gboolean image_codec_jxl_gain_map_write_pair(VipsImage *sdr, VipsImage *hdr, const char *path,
                                            int transfer, GError **error);

/** Writes custom JPEG XL ICC pairs with an explicit base transfer. */
gboolean image_codec_jxl_gain_map_write_pair_icc(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, const uint8_t *profile, size_t profile_size, GError **error);

/** Writes independent JXL renditions with explicitly selected D65 RGB primaries. */
gboolean image_codec_jxl_gain_map_write_pair_primaries(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, int primaries, GError **error);

/**
 * image_codec_jxl_encode:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @path: Filesystem path to the source, temporary output or target resource.
 * @depth: Requested sample precision in bits per channel.
 * @quality: Encoder or RAW-development quality setting, interpreted by the codec.
 * @lossless: Whether the encoder must preserve lossless compression.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Encodes a JPEG XL image using the requested bit depth, quality and lossless policy.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_jxl_encode(VipsImage *image, const char *path, int depth, int quality,
                                gboolean lossless, GError **error);
/** Encodes floating-point JPEG XL and verifies explicit native tone metadata. */
gboolean image_codec_jxl_encode_tone(VipsImage *image, const char *path, int depth, int quality,
    gboolean lossless, double minimum, double threshold, gboolean relative, GError **error);
/**
 * image_codec_svg_region:
 * @path: Filesystem path to the source, temporary output or target resource.
 * @x: Horizontal position in source-relative coordinates.
 * @y: Vertical position in source-relative coordinates.
 * @width: Width in pixels, a normalized region width, or an output width as declared.
 * @height: Height in pixels, a normalized region height, or an output height as declared.
 * @source_width: Source image width in pixels.
 * @source_height: Source image height in pixels.
 * @size: Requested output edge or buffer size according to the operation.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Renders a bounded region of SVG source to the requested raster size.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_svg_region(const char *path, double x, double y, double width, double height,
                                  int source_width, int source_height, int size, GError **error);

/**
 * image_codec_write_pixels:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @path: Filesystem path to the source, temporary output or target resource.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Writes a validated little-endian pixel transport buffer for the isolated worker.
 *
 * Returns: TRUE if the requested operation succeeds; FALSE if it fails or is unsupported.
 */
gboolean image_codec_write_pixels(VipsImage *image, const char *path, GError **error);

/**
 * image_codec_write_pixel_strips:
 * @image: Canonical float32 image with three or four bands.
 * @path: Private output prefix; numbered MIF1 files are written beside it.
 * @error: Receives the failure details.
 *
 * Evaluates one decoder pipeline into ordered full-width strips of at most 32 MiB.
 * The caller owns cleanup of all partial outputs on failure.
 *
 * Returns: TRUE when every row was written and closed successfully.
 */
gboolean image_codec_write_pixel_strips(VipsImage *image, const char *path, GError **error);
/**
 * image_codec_frame_duration:
 * @image: Image whose pixel data or metadata is inspected or transformed.
 * @page: Zero-based page or view index.
 *
 * Returns the animation frame duration in milliseconds for the selected page.
 *
 * Returns: An integer status or measurement as defined by the operation.
 */
int image_codec_frame_duration(VipsImage *image, int page);

/** Returns a caller-owned JSON timing array, or NULL when no fast timing path is available. */
char *image_codec_frame_timing(const char *path, gboolean heif_route);

/** Returns the number of AVIF track durations written, or zero if unavailable. */
unsigned image_codec_avif_timing(const char *path, uint64_t *durations, unsigned capacity);

/** Returns the number of HEIF track durations written, or zero if unavailable. */
unsigned image_codec_heif_timing(const char *path, uint64_t *durations, unsigned capacity);
/**
 * image_codec_sequence:
 * @path: Filesystem path to the source, temporary output or target resource.
 * @frame: Zero-based animation frame index.
 * @avif: Whether to select the AVIF sequence-decoding path.
 * @known_count: Known bounded number of source sequence frames.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Opens the specified HEIF/AVIF animation frame with sequence timing metadata.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_sequence(const char *path, int frame, gboolean avif, int known_count,
                                GError **error);
/**
 * image_codec_read_pixels:
 * @path: Filesystem path to the source, temporary output or target resource.
 * @error: Receives failure details when the operation cannot complete.
 *
 * Maps and validates pixel transport bytes before constructing an image.
 *
 * Returns: A newly referenced VipsImage or NULL on error; the caller unrefs it.
 */
VipsImage *image_codec_read_pixels(const char *path, GError **error);
/**
 * image_codec_read_staged_pixels:
 * @path: Private MIF2 input file.
 * @error: Receives validation or mapping failure details.
 *
 * Maps bounded export-only linear RGBA rows without a full heap copy.
 *
 * Returns: (transfer full): A newly referenced image, or NULL on failure.
 */
VipsImage *image_codec_read_staged_pixels(const char *path, GError **error);
/**
 * image_codec_metadata_color_identity:
 * @path: Encoded image to inspect.
 * @error: Receives a decoder or profile inspection error.
 *
 * Fingerprints geometry, decoded samples, orientation and ICC bytes for metadata edit verification.
 *
 * Returns: (transfer full): An allocated identity string, or NULL on failure.
 */
char *image_codec_metadata_color_identity(const char *path, GError **error);

/** Captures compatible RGB source ICC bytes as bounded base64 text. */
char *image_codec_capture_editable_icc(VipsImage *image);
/** Restores compatible source ICC bytes on a canonical working raster. */
gboolean image_codec_restore_editable_icc(VipsImage *image, const guint8 *bytes, size_t size);

/** Attaches filtered metadata without modifying existing PNG or JPEG XL encoded pixels. */
gboolean image_codec_attach_descriptive_metadata(const char *donor, const char *target,
    const char *format, GError **error);
/** Reads selected HEIF/AVIF item metadata into a private PNG surrogate. */
gboolean image_codec_heif_metadata_surrogate(const char *source, int page, const char *target,
    GError **error);
/** Applies filtered EXIF/XMP fields to the SDR image saver input. */
gboolean image_codec_apply_metadata_donor(VipsImage *image, const char *donor, GError **error);
/** Reads JPEG XL descriptive metadata boxes into a private PNG surrogate. */
gboolean image_codec_jxl_metadata_surrogate(const char *source, const char *target, GError **error);
/** Extracts WebP animation EXIF/XMP into a private metadata-only PNG. */
gboolean image_codec_webp_animation_metadata_surrogate(const char *source, const char *target,
    GError **error);
/** Checks the selected decoded raster for a validated static mastering payload. */
gboolean image_codec_has_mastering_payload(VipsImage *image);
/** Transfers the selected TIFF page's allowlisted descriptive tags. */
gboolean image_codec_transfer_tiff_metadata(const char *source, int page, const char *target,
                                             const char *policy, GError **error);
/** Retains source PNG mastering-display metadata without changing the generated pixel stream. */
gboolean image_codec_retain_hdr_mastering(const char *source, const char *target, GError **error);
/** Verifies the encoded output retained the requested exact RGB ICC bytes. */
gboolean image_codec_verify_source_icc(VipsImage *image, const char *target, GError **error);

/** Checks that the encoded raster carries the normalized Rec.2020 SDR profile. */
gboolean image_codec_verify_sequence_sdr_profile(VipsImage *image);
/** Saves an animation with its verified Rec.2020 SDR ICC and no descriptive tags. */
gboolean image_codec_write_wide_webp_animation(VipsImage *image, const char *target,
    int quality, gboolean lossless, GError **error);
/** Encodes a sequence with optional selected TIFF page metadata retention. */
gboolean image_codec_write_sequence_metadata(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, gboolean lossless,
    const char *compression, gboolean retain_metadata, GError **error);

/** Writes HDR JPEG XL animation with verified native global tone metadata. */
gboolean image_codec_write_jxl_sequence_tone(const char *source, const char *target,
    int depth, int transfer, int quality, gboolean lossless, double minimum,
    double threshold, gboolean relative, GError **error);

/** Writes caller-supplied sequence-wide HDR APNG metadata. */
gboolean image_codec_write_apng_hdr(const char *source, const char *target, int transfer,
    const char *compression, const char *display, double minimum, double maximum,
    int cll, int fall, GError **error);

/** Reports availability of explicitly enabled AVIF sequence content-light metadata. */
gboolean image_codec_avif_sequence_hdr_available(void);

/** Writes verified AVIF sequence-wide content-light values. */
gboolean image_codec_write_avif_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, int cll, int fall, GError **error);

/** Writes validated per-sample AVIF mastering and content-light metadata. */
gboolean image_codec_write_avif_frames_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, gboolean retain_mastering, GError **error);

/** Writes validated per-sample HEIF mastering and content-light metadata. */
gboolean image_codec_write_heif_sequence_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, gboolean retain_mastering, GError **error);

/** Retains a common validated mastering payload in the assembled direct HDR APNG. */
gboolean image_codec_write_apng_retaining_mastering(const char *source, const char *target,
    int transfer, const char *compression, int cll, int fall, GError **error);

/** Reads the selected TIFF directory metadata as an allocated JSON string. */
char *image_codec_tiff_page_details(const char *source, int page, GError **error);

G_END_DECLS
