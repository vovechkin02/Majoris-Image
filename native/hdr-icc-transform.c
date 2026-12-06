#include "hdr-icc-transform.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <lcms2.h>

#include "hdr-icc-matrix.h"
#include "hdr-icc-mpe.h"
#include "hdr-icc-pcs.h"
#include "hdr-transfer.h"
#include "iccmax-transform.h"

#define MAX_PROFILE_BYTES (16u * 1024u * 1024u)
#define MAX_PROFILE_TAGS 1024u
#define WORKING_WHITE_NITS 203.0
#define MAX_PCS_MAGNITUDE 128.0

/** References one validated tag in the borrowed profile bytes. */
typedef struct {
    const uint8_t *data;
    size_t size;
} ProfileTag;

/** Holds the bounded profile envelope and the colorimetric tags used by the adapter. */
typedef struct {
    unsigned version;
    bool has_input_lut;
    ProfileTag cicp;
    ProfileTag luminance;
    ProfileTag white;
    ProfileTag colorimetric;
    ProfileTag mpe;
} ProfileInfo;

/** Owns either an ICC.1 floating-point CMM or an ICC.2 CMM with explicit units. */
struct ImageHdrIccTransform {
    cmsHTRANSFORM lcms;
    ImageIccMaxTransform *iccmax;
    double scale;
    int transfer;
    double source_peak_nits;
    double target_peak_nits;
    double target_gamma;
};

/** Reads a big-endian ICC integer. */
static uint32_t read_u32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Reads a signed ICC s15Fixed16 value. */
static double read_fixed(const uint8_t *data)
{
    uint32_t value = read_u32(data);
    return (value > INT32_MAX ? (double)value - 4294967296.0 : value) / 65536.0;
}

/** Checks all offsets, lengths, duplicate signatures and partially overlapping tags. */
static bool inspect_profile(const void *data, size_t size, ProfileInfo *info)
{
    const uint8_t *bytes = data;
    if (!bytes || !info || size < 132 || size > MAX_PROFILE_BYTES ||
        read_u32(bytes) != size || memcmp(bytes + 36, "acsp", 4) ||
        (bytes[8] != 2 && bytes[8] != 4 && bytes[8] != 5)) {
        return false;
    }
    memset(info, 0, sizeof(*info));
    info->version = bytes[8];
    unsigned count = read_u32(bytes + 128);
    if (!count || count > MAX_PROFILE_TAGS || count > (size - 132) / 12) {
        return false;
    }
    size_t table_end = 132 + (size_t)count * 12;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = bytes + 132 + 12 * i;
        size_t offset = read_u32(entry + 4);
        size_t length = read_u32(entry + 8);
        if (offset < table_end || offset > size || offset % 4 || length < 8 ||
            length > size - offset) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            const uint8_t *previous = bytes + 132 + 12 * j;
            size_t start = read_u32(previous + 4);
            size_t end = start + read_u32(previous + 8);
            if (!memcmp(entry, previous, 4) ||
                (offset < end && start < offset + length &&
                 (start != offset || end != offset + length))) {
                return false;
            }
        }
        ProfileTag tag = {bytes + offset, length};
        if (!memcmp(entry, "A2B", 3) || !memcmp(entry, "D2B", 3)) {
            info->has_input_lut = true;
        }
        if (!memcmp(entry, "cicp", 4)) {
            info->cicp = tag;
        } else if (!memcmp(entry, "lumi", 4)) {
            info->luminance = tag;
        } else if (!memcmp(entry, "wtpt", 4)) {
            info->white = tag;
        } else if (!memcmp(entry, "A2B1", 4)) {
            info->colorimetric = tag;
        } else if (!memcmp(entry, "D2B1", 4)) {
            info->mpe = tag;
        }
    }
    return true;
}

/** Reports explicit full-range RGB primaries and transfer without a matrix approximation. */
int image_hdr_icc_profile_color(const void *data, size_t size, int *primaries, int *transfer)
{
    ProfileInfo info;
    if (!primaries || !transfer || !inspect_profile(data, size, &info) ||
        memcmp((const uint8_t *)data + 16, "RGB ", 4)) {
        return -1;
    }
    if (!info.cicp.data) {
        return 0;
    }
    const uint8_t *tag = info.cicp.data;
    if (info.cicp.size != 12 || memcmp(tag, "cicp\0\0\0\0", 8) || tag[10] || tag[11] != 1 ||
        (tag[8] != 1 && tag[8] != 2 && tag[8] != 9 && tag[8] != 12) ||
        (tag[9] != 1 && tag[9] != 8 && tag[9] != 13 && tag[9] != 16 && tag[9] != 18)) {
        return -1;
    }
    *primaries = tag[8];
    *transfer = tag[9];
    return 1;
}

/** Identifies a relative-colorimetric input LUT after full ICC envelope validation. */
int image_hdr_icc_profile_lut(const void *data, size_t size)
{
    ProfileInfo info;
    if (!inspect_profile(data, size, &info)) {
        return -1;
    }
    return info.colorimetric.data || info.mpe.data ? 1 : info.has_input_lut ? -1 : 0;
}

/** Checks a single XYZ tag and extracts its finite luminance component. */
static bool xyz_tag(ProfileTag tag, double xyz[3])
{
    if (!tag.data || tag.size != 20 || memcmp(tag.data, "XYZ \0\0\0\0", 8)) {
        return false;
    }
    for (unsigned channel = 0; channel < 3; channel++) {
        xyz[channel] = read_fixed(tag.data + 8 + 4 * channel);
    }
    return true;
}

/** Requires an explicit colorimetric LUT and media-relative D50 luminance contract. */
static bool lut_contract(const uint8_t *bytes, const ProfileInfo *info, int transfer,
    double *scale)
{
    double white[3], luminance[3];
    bool projection = info->version == 5 &&
        image_hdr_icc_pcs_requires_projection(bytes, read_u32(bytes));
    if (memcmp(bytes + 12, "mntrRGB ", 8) ||
        (memcmp(bytes + 20, "XYZ ", 4) && memcmp(bytes + 20, "Lab ", 4)) ||
        !xyz_tag(info->white, white) || !xyz_tag(info->luminance, luminance) ||
        (!projection && (fabs(white[0] - .9642) > .005 || fabs(white[1] - 1) > .005 ||
                         fabs(white[2] - .8249) > .005)) ||
        luminance[1] < 100 || luminance[1] > 10000 ||
        (transfer != 16 && transfer != 18)) {
        return false;
    }
    // An HLG LUT already contains the reference display rendering. Validate
    // its declared peak before accepting it as an absolute-light transform.
    double gamma;
    if (transfer == 18 && !image_codec_hlg_resolve_gamma(luminance[1], 0, &gamma)) {
        return false;
    }
    if (info->version == 5) {
        if (projection) {
            size_t projected_size;
            uint8_t *projected = image_hdr_icc_pcs_project(bytes, read_u32(bytes),
                &projected_size);
            if (!projected) {
                return false;
            }
            free(projected);
        } else {
            const uint8_t standard_pcs[28] = {0};
            ProfileTag selected = info->colorimetric.data ? info->colorimetric : info->mpe;
            if (memcmp(bytes + 20, "XYZ ", 4) || memcmp(bytes + 100, standard_pcs, 28) ||
                !image_hdr_icc_mpe_supported(selected.data, selected.size, true)) {
                return false;
            }
            // Never pass an unvalidated alternative D2B1 to a CMM that prefers it.
            if (info->mpe.data && !image_hdr_icc_mpe_supported(info->mpe.data,
                    info->mpe.size, true)) {
                return false;
            }
        }
    } else if (info->mpe.data) {
        if (!image_hdr_icc_mpe_supported(info->mpe.data, info->mpe.size, info->version == 5)) {
            return false;
        }
    } else if (!info->colorimetric.data ||
        (memcmp(info->colorimetric.data, "mft1", 4) &&
         memcmp(info->colorimetric.data, "mft2", 4) &&
         memcmp(info->colorimetric.data, "mAB ", 4))) {
        return false;
    }
    *scale = luminance[1] / WORKING_WHITE_NITS;
    return true;
}

/** Inspects the explicit HDR declaration; unsupported HDR never becomes SDR silently. */
int image_hdr_icc_signaling(const void *data, size_t size, int *primaries, int *transfer)
{
    ProfileInfo info;
    if (!primaries || !transfer) {
        return -1;
    }
    if (!inspect_profile(data, size, &info)) {
        return -1;
    }
    if (!info.cicp.data) {
        return info.version == 5 ? -1 : 0;
    }
    const uint8_t *tag = info.cicp.data;
    if (info.cicp.size != 12 || memcmp(tag, "cicp\0\0\0\0", 8)) {
        return -1;
    }
    if (tag[9] != 16 && tag[9] != 18) {
        return info.version == 5 ? -1 : 0;
    }
    const uint8_t *bytes = data;
    if (memcmp(bytes + 16, "RGB ", 4) || tag[10] != 0 || tag[11] != 1) {
        return -1;
    }
    ImageHdrIccMatrix matrix;
    double scale;
    if (tag[8] != 1 && tag[8] != 9 && tag[8] != 12 &&
        (tag[8] != 2 || (!image_codec_hdr_icc_matrix(data, size, tag[9], &matrix) &&
                         !lut_contract(bytes, &info, tag[9], &scale)))) {
        return -1;
    }
    if (info.version == 5 && (tag[8] != 2 || !lut_contract(bytes, &info, tag[9], &scale))) {
        return -1;
    }
    *primaries = tag[8];
    *transfer = tag[9];
    return 1;
}

/** Opens a LittleCMS input transform with explicit colorimetric intent and no BPC. */
static cmsHTRANSFORM open_lcms(const void *data, size_t size)
{
    cmsHPROFILE input = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    cmsHPROFILE output = cmsCreateXYZProfile();
    cmsHTRANSFORM transform = NULL;
    if (input && output && cmsIsIntentSupported(input, INTENT_RELATIVE_COLORIMETRIC,
            LCMS_USED_AS_INPUT)) {
        transform = cmsCreateTransform(input, TYPE_RGB_FLT, output, TYPE_XYZ_FLT,
            INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOOPTIMIZE | cmsFLAGS_NOCACHE);
    }
    if (input) {
        cmsCloseProfile(input);
    }
    if (output) {
        cmsCloseProfile(output);
    }
    return transform;
}

/** Constructs an explicit ICC.1 relative-colorimetric SDR LUT, in working-white units. */
ImageHdrIccTransform *image_hdr_icc_transform_new_sdr(const void *data, size_t size)
{
    ProfileInfo info;
    const uint8_t *bytes = data;
    int primaries, transfer;
    if (!inspect_profile(data, size, &info) || info.version == 5 ||
        memcmp(bytes + 16, "RGB ", 4) ||
        (memcmp(bytes + 12, "mntr", 4) && memcmp(bytes + 12, "scnr", 4)) ||
        (memcmp(bytes + 20, "XYZ ", 4) && memcmp(bytes + 20, "Lab ", 4)) ||
        image_hdr_icc_signaling(data, size, &primaries, &transfer) != 0) {
        return NULL;
    }
    int color = image_hdr_icc_profile_color(data, size, &primaries, &transfer);
    if (color < 0 || (color == 1 && (transfer == 16 || transfer == 18))) {
        return NULL;
    }
    if (info.mpe.data) {
        if (!image_hdr_icc_mpe_supported(info.mpe.data, info.mpe.size, false)) {
            return NULL;
        }
    } else if (!info.colorimetric.data ||
        (memcmp(info.colorimetric.data, "mft1", 4) &&
         memcmp(info.colorimetric.data, "mft2", 4) &&
         memcmp(info.colorimetric.data, "mAB ", 4))) {
        return NULL;
    }
    ImageHdrIccTransform *result = calloc(1, sizeof(*result));
    if (!result) {
        return NULL;
    }
    result->scale = 1;
    result->lcms = open_lcms(data, size);
    if (!result->lcms) {
        image_hdr_icc_transform_free(result);
        return NULL;
    }
    return result;
}

/** Builds the selected colorimetric transform without perceptual fallback or BPC. */
ImageHdrIccTransform *image_hdr_icc_transform_new(const void *data, size_t size, int transfer)
{
    ProfileInfo info;
    double scale;
    int primaries, declared_transfer;
    if (image_hdr_icc_signaling(data, size, &primaries, &declared_transfer) != 1 ||
        declared_transfer != transfer || !inspect_profile(data, size, &info) ||
        !lut_contract(data, &info, transfer, &scale)) {
        return NULL;
    }
    ImageHdrIccTransform *result = calloc(1, sizeof(*result));
    if (!result) {
        return NULL;
    }
    result->scale = scale;
    result->transfer = transfer;
    result->source_peak_nits = scale * WORKING_WHITE_NITS;
    if (info.version == 5) {
        if (image_hdr_icc_pcs_requires_projection(data, size)) {
            size_t projected_size;
            uint8_t *projected = image_hdr_icc_pcs_project(data, size, &projected_size);
            if (projected) {
                result->iccmax = image_iccmax_transform_new(projected, projected_size);
                free(projected);
            }
        } else {
            result->iccmax = image_iccmax_transform_new(data, size);
        }
    } else {
        result->lcms = open_lcms(data, size);
    }
    if (!result->lcms && !result->iccmax) {
        image_hdr_icc_transform_free(result);
        return NULL;
    }
    return result;
}

/** Configures an explicit HLG target display before the transform is shared. */
bool image_hdr_icc_transform_configure_hlg(ImageHdrIccTransform *transform,
    double peak_nits, double gamma)
{
    if (!transform || transform->transfer != 18 ||
        !image_codec_hlg_resolve_gamma(peak_nits, gamma, &gamma)) {
        return false;
    }
    transform->target_peak_nits = peak_nits;
    transform->target_gamma = gamma;
    return true;
}

/** Converts D50 XYZ into D65 linear sRGB, without clipping or tone mapping. */
static bool working_rgb(const float xyz[3], double scale, float rgb[3])
{
    // Bradford: ICC PCS D50 (0.9642, 1, 0.8249) to D65 (0.3127, 0.3290).
    // Derive both matrices from the same reference whites, rather than mixing
    // rounded colorimetry constants with a different D50 illuminant.
    const double adapt[3][3] = {
        {.955512588928, -.023072975173, .063309084713},
        {-.028324759310, 1.009942926401, .021054438751},
        {.012328703175, -.020535307654, 1.330713689918}
    };
    const double working[3][3] = {
        {3.240969941905, -1.537383177570, -.498610760293},
        {-.969243636281, 1.875967501508, .041555057407},
        {.055630079697, -.203976958889, 1.056971514243}
    };
    double pcs[3], native[3], result[3];
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(xyz[i]) || fabs(xyz[i]) > MAX_PCS_MAGNITUDE) {
            return false;
        }
        pcs[i] = xyz[i];
    }
    if (!image_codec_hdr_apply_matrix(adapt, pcs, native) ||
        !image_codec_hdr_apply_matrix(working, native, result)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        rgb[i] = (float)(result[i] * scale);
    }
    return true;
}

/** Evaluates bounded batches with straight alpha outside the ICC transform. */
bool image_hdr_icc_transform_apply(ImageHdrIccTransform *transform, const float *source,
    float *target, size_t count, unsigned bands, double code_max, double alpha_max)
{
    if (!transform || !source || !target || (bands != 3 && bands != 4) ||
        !isfinite(code_max) || code_max <= 0 || !isfinite(alpha_max) || alpha_max <= 0 ||
        count > SIZE_MAX / bands) {
        return false;
    }
    enum { BATCH = 128 };
    float codes[BATCH * 3], xyz[BATCH * 3];
    for (size_t offset = 0; offset < count;) {
        size_t length = count - offset < BATCH ? count - offset : BATCH;
        for (size_t i = 0; i < length; i++) {
            for (unsigned c = 0; c < bands; c++) {
                float sample = source[(offset + i) * bands + c];
                if (!isfinite(sample) || sample < 0 || sample > (c == 3 ? alpha_max : code_max)) {
                    return false;
                }
                if (c < 3) {
                    codes[i * 3 + c] = (float)(sample / code_max);
                }
            }
        }
        if (transform->lcms) {
            cmsDoTransform(transform->lcms, codes, xyz, (cmsUInt32Number)length);
        } else if (!image_iccmax_transform_apply(transform->iccmax, codes, xyz, length)) {
            return false;
        }
        for (size_t i = 0; i < length; i++) {
            size_t index = (offset + i) * bands;
            double scale = transform->scale;
            if (transform->target_peak_nits) {
                double luminance = xyz[i * 3 + 1];
                double source_gamma;
                if (!isfinite(luminance) || luminance < 0 || luminance > 1.0001 ||
                    !image_codec_hlg_resolve_gamma(transform->source_peak_nits, 0,
                        &source_gamma)) {
                    return false;
                }
                // The LUT has already rendered display light. Invert the standard
                // source OOTF's luminance factor and apply the requested one,
                // preserving the PCS chromaticity. Never apply the HLG OETF again.
                if (luminance > 0) {
                    scale = transform->target_peak_nits / WORKING_WHITE_NITS *
                        pow(luminance, transform->target_gamma / source_gamma - 1);
                } else {
                    scale = 0;
                }
            }
            if (!working_rgb(xyz + i * 3, scale, target + index)) {
                return false;
            }
            if (bands == 4) {
                target[index + 3] = (float)(source[index + 3] / alpha_max);
            }
        }
        offset += length;
    }
    return true;
}

/** Releases the selected CMM and its wrapper. */
void image_hdr_icc_transform_free(ImageHdrIccTransform *transform)
{
    if (transform) {
        if (transform->lcms) {
            cmsDeleteTransform(transform->lcms);
        }
        image_iccmax_transform_free(transform->iccmax);
        free(transform);
    }
}
