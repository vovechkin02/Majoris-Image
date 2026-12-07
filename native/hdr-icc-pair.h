#ifndef IMAGE_HDR_ICC_PAIR_H
#define IMAGE_HDR_ICC_PAIR_H

#include "hdr-icc-matrix.h"

/** Evaluates one relative-colorimetric encoded or linear RGB triplet. */
typedef bool (*ImageIccPairEvaluate)(void *context, const double input[3], double output[3]);

/** Releases a private pair transform context. */
typedef void (*ImageIccPairDestroy)(void *context);

/** Owns validated colorants and matrix-shaper tables or paired colorimetric transforms. */
typedef struct {
    ImageHdrIccMatrix matrix;
    double inverse[3][3];
    double *tables;
    int transfer;
    int primaries;
    void *context;
    ImageIccPairEvaluate encode;
    ImageIccPairEvaluate decode;
    ImageIccPairDestroy destroy;
} ImageIccPairProfile;

/** Evaluates a bounded ICC.1 normalized curve without extrapolation. */
bool image_icc_curve_value(const uint8_t *curve, size_t size, double x, double *value);

/** Initializes a zeroed profile from a validated custom display matrix profile. */
bool image_icc_pair_init(ImageIccPairProfile *result, const uint8_t *profile,
    size_t size, int transfer);

/** Releases an initialized profile and resets its ownership state. */
void image_icc_pair_clear(ImageIccPairProfile *profile);

/** Decodes three normalized 16-bit codes into native reference-white light. */
bool image_icc_pair_decode(const ImageIccPairProfile *profile, const uint16_t codes[3],
    double native[3]);

/** Encodes independent working-light samples and quantization-aware signed gain. */
bool image_icc_pair_author(const ImageIccPairProfile *profile, const double sdr[3],
    const double hdr[3], uint16_t codes[3], uint16_t gain[3], double *peak);

#endif
