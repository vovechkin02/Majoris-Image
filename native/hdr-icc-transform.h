#ifndef IMAGE_HDR_ICC_TRANSFORM_H
#define IMAGE_HDR_ICC_TRANSFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hdr-icc-pair.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Owns a validated colorimetric transform from RGB codes into linear working light. */
typedef struct ImageHdrIccTransform ImageHdrIccTransform;

/** Inspects ICC framing and the explicit HDR CICP declaration without opening a CMM. */
int image_hdr_icc_signaling(const void *data, size_t size, int *primaries, int *transfer);

/** Reports a validated explicit RGB CICP declaration, without inferring primaries. */
int image_hdr_icc_profile_color(const void *data, size_t size, int *primaries, int *transfer);

/** Reports a validated relative-colorimetric LUT, or an invalid profile. */
int image_hdr_icc_profile_lut(const void *data, size_t size);

/** Initializes a matrix or explicitly reversible ICC.1 LUT rendition profile. */
bool image_icc_pair_init_colorimetric(ImageIccPairProfile *result, const uint8_t *profile,
    size_t size, int transfer);

/** Constructs an ICC.1 SDR relative-colorimetric LUT in reference-white units. */
ImageHdrIccTransform *image_hdr_icc_transform_new_sdr(const void *data, size_t size);

/** Constructs a bounded ICC colorimetric LUT transform with explicit luminance units. */
ImageHdrIccTransform *image_hdr_icc_transform_new(const void *data, size_t size, int transfer);

/** Creates a non-RGB material transform using the explicit visualization luminance. */
ImageHdrIccTransform *image_hdr_icc_transform_new_material(const void *data, size_t size,
    unsigned *inputs, double *reference_nits);

/** Converts packed device samples into working RGB(A), preserving independent alpha. */
bool image_hdr_icc_transform_apply_device(ImageHdrIccTransform *transform, const float *source,
    float *target, size_t count, unsigned inputs, bool alpha, double code_max, double alpha_max);

/** Re-targets standard HLG reference-display light before evaluation begins. */
bool image_hdr_icc_transform_configure_hlg(ImageHdrIccTransform *transform,
    double peak_nits, double gamma);

/** Converts normalized straight RGB(A) samples, preserving alpha and extended light. */
bool image_hdr_icc_transform_apply(ImageHdrIccTransform *transform, const float *source,
    float *target, size_t count, unsigned bands, double code_max, double alpha_max);

/** Releases the CMM and all retained transform storage. */
void image_hdr_icc_transform_free(ImageHdrIccTransform *transform);

#ifdef __cplusplus
}
#endif
#endif
