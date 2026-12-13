#ifndef IMAGE_CODEC_HDR_ICC_MATRIX_H
#define IMAGE_CODEC_HDR_ICC_MATRIX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <lcms2.h>

/** Constructs the linear sRGB matrix-shaper profile used for floating-point output. */
cmsHPROFILE image_codec_create_linear_profile(void);

/** Holds an ICC-derived linear RGB to working RGB matrix and native luminance weights. */
typedef struct {
    double rgb[3][3];
    double luminance[3];
} ImageHdrIccMatrix;

/** Extracts a bounded matrix-shaper RGB ICC colorant transform for explicit PQ/HLG.
 * For HLG the chromatic adaptation must establish a D65 source white.
 */
bool image_codec_hdr_icc_matrix(const uint8_t *profile, size_t size, int transfer,
                                ImageHdrIccMatrix *matrix);

/** Extracts matrix-shaper linear RGB colorants independently of encoded transfer curves. */
bool image_codec_icc_linear_matrix(const uint8_t *profile, size_t size, bool require_d65,
                                   ImageHdrIccMatrix *matrix);

/** Inverts a finite RGB matrix, rejecting singular or numerically unsafe transforms. */
bool image_codec_hdr_invert_matrix(const double matrix[3][3], double inverse[3][3]);

/** Applies a linear RGB matrix without clipping; input and output may alias. */
bool image_codec_hdr_apply_matrix(const double matrix[3][3], const double rgb[3],
                                  double output[3]);

#endif
