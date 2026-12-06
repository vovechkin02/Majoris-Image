#ifndef IMAGE_CODEC_HDR_TRANSFER_H
#define IMAGE_CODEC_HDR_TRANSFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * image_codec_hdr_codes:
 * @rgb: Three linear sRGB reference-white samples.
 * @transfer: CICP transfer identifier (16 PQ or 18 HLG).
 * @white_nits: Absolute luminance of a reference-white unit.
 * @peak_nits: Maximum allowed absolute channel luminance.
 * @codes: Receives three normalized Rec.2020 transfer-coded samples.
 *
 * Rejects unsupported gamut, luminance and nonfinite values.
 * Returns: whether conversion succeeded.
 */
bool image_codec_hdr_codes(const float rgb[3], int transfer, double white_nits,
                           double peak_nits, double codes[3]);

/**
 * image_codec_hdr_codes_policy:
 * @rgb: Three linear sRGB reference-white samples.
 * @transfer: CICP transfer identifier.
 * @white_nits: Reference white luminance.
 * @peak_nits: Absolute output luminance cap.
 * @policy: Reject, clip, or compress gamut excursions.
 * @codes: Receives normalized Rec.2020 samples.
 *
 * Applies the selected policy before transfer encoding.
 * Returns: whether conversion succeeded.
 */
bool image_codec_hdr_codes_policy(const float rgb[3], int transfer, double white_nits,
                                  double peak_nits, const char *policy, double codes[3]);

/**
 * image_codec_hlg_display_scale:
 * @scene: Three normalized scene-linear RGB samples.
 * @primaries: CICP primaries (1 BT.709, 9 BT.2020, or 12 Display P3).
 *
 * Uses the declared primaries' luminance weights and the interoperable
 * 1000-nit reference display, normalized to 203-nit working white.
 * Returns: the multiplier for the scene-linear channels.
 */
double image_codec_hlg_display_scale(const double scene[3], int primaries);

/** Resolves explicit or peak-derived (zero) gamma within the supported display range. */
bool image_codec_hlg_resolve_gamma(double peak_nits, double requested, double *gamma);

/**
 * image_codec_hlg_display_scale_configured:
 * @scene: Three normalized scene-linear RGB samples.
 * @primaries: CICP RGB primaries (1, 9, or 12).
 * @peak_nits: Reference-display peak luminance in nits (100..10000).
 * @gamma: HLG system gamma (1..2), or zero to derive it from peak luminance.
 * @scale: Receives the scene-to-working-light multiplier.
 *
 * Computes the OOTF for a caller-selected display without changing source signaling.
 * Returns: whether the parameters and samples are valid.
 */
bool image_codec_hlg_display_scale_configured(const double scene[3], int primaries,
                                               double peak_nits, double gamma, double *scale);

/** Derives the HLG reference-display system gamma from an explicit peak in nits.
 * Returns false for peaks outside the existing bounded gamma and luminance contract.
 */
bool image_codec_hlg_display_scale_for_peak(const double scene[3], int primaries,
                                             double peak_nits, double *scale);

/** Decodes SMPTE ST 2084 into absolute luminance in nits. */
double image_codec_pq_to_linear(double value);

/** Decodes a BT.2100 HLG code into scene-linear light. */
double image_codec_hlg_to_linear(double value);

/** Encodes absolute luminance in nits (0..10000) using SMPTE ST 2084. */
double image_codec_hdr_pq_encode(double nits);

/** Encodes Rec.2020 working-light RGB for a 1000-nit, gamma-1.2 HLG display.
 * Rejects unrepresentable channels instead of tone mapping or clipping them.
 */
bool image_codec_hdr_hlg_encode_rec2020(const double rgb[3], double codes[3]);

/** Converts D65 linear RGB between supported CICP primaries without gamut clipping. */
bool image_codec_hdr_convert_primaries(const double rgb[3], int source, int target,
                                       double output[3]);

/** Returns the standard gray HDR display-relative transfer table sample. */
uint16_t image_codec_hdr_gray_curve_sample(int transfer, unsigned index);
/** Recognizes the bounded grayscale ICC TRC/luminance contract without a CICP tag. */
int image_codec_hdr_gray_profile(const void *data, size_t size);

#endif
