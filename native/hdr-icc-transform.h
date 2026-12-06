#ifndef IMAGE_HDR_ICC_TRANSFORM_H
#define IMAGE_HDR_ICC_TRANSFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Owns a validated colorimetric transform from RGB codes into linear working light. */
typedef struct ImageHdrIccTransform ImageHdrIccTransform;

/** Inspects ICC framing and the explicit HDR CICP declaration without opening a CMM. */
int image_hdr_icc_signaling(const void *data, size_t size, int *primaries, int *transfer);

/** Constructs a bounded ICC colorimetric LUT transform with explicit luminance units. */
ImageHdrIccTransform *image_hdr_icc_transform_new(const void *data, size_t size, int transfer);

/** Converts normalized straight RGB(A) samples, preserving alpha and extended light. */
bool image_hdr_icc_transform_apply(ImageHdrIccTransform *transform, const float *source,
    float *target, size_t count, unsigned bands, double code_max, double alpha_max);

/** Releases the CMM and all retained transform storage. */
void image_hdr_icc_transform_free(ImageHdrIccTransform *transform);

#ifdef __cplusplus
}
#endif
#endif
