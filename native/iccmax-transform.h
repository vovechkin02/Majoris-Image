#ifndef IMAGE_ICCMAX_TRANSFORM_H
#define IMAGE_ICCMAX_TRANSFORM_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Retains the ICC.2 profile and its colorimetric CMM. */
typedef struct ImageIccMaxTransform ImageIccMaxTransform;

/** Creates a standard RGB to D50 XYZ ICC.2 colorimetric transform. */
ImageIccMaxTransform *image_iccmax_transform_new(const void *data, size_t size);

/** Creates a private material device transform with explicitly declared channel count. */
ImageIccMaxTransform *image_iccmax_transform_new_device(const void *data, size_t size,
    unsigned inputs);

/** Applies the transform to packed device samples and returns unencoded XYZ triples. */
bool image_iccmax_transform_apply(ImageIccMaxTransform *transform, const float *source,
    float *target, size_t count);

/** Releases all ICC.2 CMM state. */
void image_iccmax_transform_free(ImageIccMaxTransform *transform);

#ifdef __cplusplus
}
#endif
#endif
