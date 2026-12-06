#include "iccmax-transform.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include <IccCmm.h>

/** Owns source bytes for lazy profile reads and serializes mutable CMM application. */
struct ImageIccMaxTransform {
    std::vector<icUInt8Number> profile;
    CIccCmm cmm{icSigRgbData, icSigXYZData, true};
    std::mutex mutex;
};

/** Constructs a single input colorimetric CMM, without a display or SDR transform. */
ImageIccMaxTransform *image_iccmax_transform_new(const void *data, size_t size)
{
    if (!data || size < 132 || size > 16u * 1024u * 1024u) {
        return nullptr;
    }
    try {
        auto transform = std::make_unique<ImageIccMaxTransform>();
        auto bytes = static_cast<const icUInt8Number *>(data);
        transform->profile.assign(bytes, bytes + size);
        if (transform->cmm.AddXform(transform->profile.data(),
                static_cast<icUInt32Number>(size), icRelativeColorimetric,
                icInterpTetrahedral, nullptr, icXformLutColorimetric, true) != icCmmStatOk ||
            transform->cmm.Begin() != icCmmStatOk ||
            transform->cmm.GetSourceSamples() != 3 || transform->cmm.GetDestSamples() != 3 ||
            transform->cmm.GetLastXformDest() != icSigXYZData) {
            return nullptr;
        }
        return transform.release();
    } catch (...) {
        return nullptr;
    }
}

/** Converts the CMM's internal PCS encoding into floating-point XYZ without clipping. */
bool image_iccmax_transform_apply(ImageIccMaxTransform *transform, const float *source,
    float *target, size_t count)
{
    if (!transform || !source || !target || count > 128) {
        return false;
    }
    try {
        std::lock_guard<std::mutex> lock(transform->mutex);
        for (size_t i = 0; i < count; i++) {
            icFloatNumber xyz[3];
            if (transform->cmm.Apply(xyz, source + i * 3) != icCmmStatOk) {
                return false;
            }
            icXyzFromPcs(xyz);
            for (unsigned c = 0; c < 3; c++) {
                if (!std::isfinite(xyz[c])) {
                    return false;
                }
                target[i * 3 + c] = xyz[c];
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

/** Disposes the CMM before its retained source buffer is destroyed. */
void image_iccmax_transform_free(ImageIccMaxTransform *transform)
{
    delete transform;
}
