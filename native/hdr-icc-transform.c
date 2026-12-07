#include "hdr-icc-device.h"
#include "hdr-icc-transform.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <lcms2.h>

#include "hdr-icc-matrix.h"
#include "hdr-icc-mpe.h"
#include "hdr-icc-multiplex.h"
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
    ProfileTag inverse;
    ProfileTag mpe;
    bool has_float_lut;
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
    unsigned device_channels;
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
        if (!memcmp(entry, "D2B", 3) || !memcmp(entry, "B2D", 3)) {
            info->has_float_lut = true;
        }
        if (!memcmp(entry, "cicp", 4)) {
            info->cicp = tag;
        } else if (!memcmp(entry, "lumi", 4)) {
            info->luminance = tag;
        } else if (!memcmp(entry, "wtpt", 4)) {
            info->white = tag;
        } else if (!memcmp(entry, "A2B1", 4)) {
            info->colorimetric = tag;
        } else if (!memcmp(entry, "B2A1", 4)) {
            info->inverse = tag;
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
    if (image_hdr_icc_multiplex_source(data, size)) {
        size_t resolved_size;
        uint8_t *resolved = image_hdr_icc_multiplex_resolve(data, size, &resolved_size);
        if (!resolved) {
            return -1;
        }
        free(resolved);
        return 1;
    }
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
    if (image_hdr_icc_multiplex_source(data, size)) {
        size_t resolved_size;
        uint8_t *resolved = image_hdr_icc_multiplex_resolve(data, size, &resolved_size);
        if (!resolved) {
            return -1;
        }
        int status = image_hdr_icc_signaling(resolved, resolved_size, primaries, transfer);
        free(resolved);
        return status;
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
    // CICP identifies the base primaries and transfer; it does not replace an
    // explicitly authored colorimetric transform. Never fall back to a generic
    // transfer curve when the embedded input LUT cannot be honored.
    if ((info.version == 5 && tag[8] != 2) ||
        ((info.version == 5 || info.has_input_lut) &&
         !lut_contract(bytes, &info, tag[9], &scale))) {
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
    if (image_hdr_icc_multiplex_source(data, size)) {
        size_t resolved_size;
        uint8_t *resolved = image_hdr_icc_multiplex_resolve(data, size, &resolved_size);
        if (!resolved) {
            return NULL;
        }
        ImageHdrIccTransform *result = image_hdr_icc_transform_new(resolved, resolved_size, transfer);
        free(resolved);
        return result;
    }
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

/** Resolves non-RGB material colorimetry without inventing CICP transfer signaling. */
ImageHdrIccTransform *image_hdr_icc_transform_new_material(const void *data, size_t size,
    unsigned *inputs, double *reference_nits)
{
    unsigned channels = image_hdr_icc_material_channels(data, size);
    if (!inputs || !reference_nits || !channels ||
        image_hdr_icc_multiplex_source(data, size)) {
        return NULL;
    }
    size_t resolved_size;
    uint8_t *resolved = image_hdr_icc_multiplex_resolve(data, size, &resolved_size);
    if (!resolved) {
        return NULL;
    }
    ProfileInfo info;
    double luminance[3], white[3];
    const uint8_t standard_pcs[28] = {0};
    bool valid = inspect_profile(resolved, resolved_size, &info) && info.version == 5 &&
        !info.cicp.data && !memcmp(resolved + 100, standard_pcs, sizeof(standard_pcs)) &&
        xyz_tag(info.white, white) && fabs(white[0] - .9642) <= .005 &&
        fabs(white[1] - 1) <= .005 && fabs(white[2] - .8249) <= .005 &&
        xyz_tag(info.luminance, luminance) && luminance[1] >= 100 && luminance[1] <= 10000 &&
        image_hdr_icc_mpe_supported_device(info.mpe.data, info.mpe.size, channels);
    ImageHdrIccTransform *result = valid ? calloc(1, sizeof(*result)) : NULL;
    if (result) {
        result->iccmax = image_iccmax_transform_new_device(resolved, resolved_size, channels);
        result->device_channels = channels;
        result->scale = luminance[1] / WORKING_WHITE_NITS;
        if (!result->iccmax) {
            image_hdr_icc_transform_free(result);
            result = NULL;
        }
    }
    free(resolved);
    if (result) {
        *inputs = channels;
        *reference_nits = luminance[1];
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

/** Evaluates bounded device batches, keeping source and destination alpha separate. */
bool image_hdr_icc_transform_apply_device(ImageHdrIccTransform *transform, const float *source,
    float *target, size_t count, unsigned inputs, bool alpha, double code_max, double alpha_max)
{
    if (!transform || !source || !target ||
        inputs != (transform->device_channels ? transform->device_channels : 3) ||
        (!inputs || inputs > IMAGE_HDR_MAX_DEVICE_CHANNELS) ||
        !isfinite(code_max) || code_max <= 0 || !isfinite(alpha_max) || alpha_max <= 0) {
        return false;
    }
    unsigned source_bands = inputs + alpha;
    unsigned target_bands = 3 + alpha;
    if (count > SIZE_MAX / source_bands || count > SIZE_MAX / target_bands ||
        (source == target && source_bands != target_bands)) {
        return false;
    }
    enum { BATCH = 128 };
    float codes[BATCH * IMAGE_HDR_MAX_DEVICE_CHANNELS], xyz[BATCH * 3];
    for (size_t offset = 0; offset < count;) {
        size_t length = count - offset < BATCH ? count - offset : BATCH;
        for (size_t i = 0; i < length; i++) {
            for (unsigned c = 0; c < source_bands; c++) {
                float sample = source[(offset + i) * source_bands + c];
                if (!isfinite(sample) || sample < 0 ||
                    sample > (c == inputs ? alpha_max : code_max)) {
                    return false;
                }
                if (c < inputs) {
                    codes[i * inputs + c] = (float)(sample / code_max);
                }
            }
        }
        if (transform->lcms) {
            cmsDoTransform(transform->lcms, codes, xyz, (cmsUInt32Number)length);
        } else if (!image_iccmax_transform_apply(transform->iccmax, codes, xyz, length)) {
            return false;
        }
        for (size_t i = 0; i < length; i++) {
            size_t index = (offset + i) * target_bands;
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
            if (alpha) {
                target[index + 3] = (float)(source[(offset + i) * source_bands + inputs] /
                    alpha_max);
            }
        }
        offset += length;
    }
    return true;
}

/** Preserves the existing packed RGB(A) input and output contract. */
bool image_hdr_icc_transform_apply(ImageHdrIccTransform *transform, const float *source,
    float *target, size_t count, unsigned bands, double code_max, double alpha_max)
{
    return transform && !transform->device_channels && (bands == 3 || bands == 4) &&
        image_hdr_icc_transform_apply_device(transform,
        source, target, count, 3, bands == 4, code_max, alpha_max);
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

/** Owns the explicitly paired relative-colorimetric forward and inverse CMMs. */
typedef struct {
    ImageHdrIccTransform *forward;
    cmsHTRANSFORM reverse;
    double native_to_pcs[3][3];
    int primaries;
    double scale;
} PairLut;

/** Releases both CMMs on success or partial initialization failure. */
static void pair_lut_free(void *context)
{
    PairLut *lut = context;
    if (lut) {
        image_hdr_icc_transform_free(lut->forward);
        if (lut->reverse) {
            cmsDeleteTransform(lut->reverse);
        }
        free(lut);
    }
}

/** Decodes the selected LUT and converts to its explicitly declared linear RGB basis. */
static bool pair_lut_decode(void *context, const double input[3], double output[3])
{
    PairLut *lut = context;
    float encoded[3], working[3];
    for (unsigned c = 0; c < 3; c++) {
        if (!isfinite(input[c]) || input[c] < 0 || input[c] > 1) {
            return false;
        }
        encoded[c] = (float)input[c];
    }
    if (!image_hdr_icc_transform_apply(lut->forward, encoded, working, 1, 3, 1, 1)) {
        return false;
    }
    const double rgb[] = {working[0], working[1], working[2]};
    return image_codec_hdr_convert_primaries(rgb, 1, lut->primaries, output);
}

/** Encodes a native-light sample through the profile's explicit relative inverse. */
static bool pair_lut_encode(void *context, const double input[3], double output[3])
{
    PairLut *lut = context;
    double relative[3], pcs[3];
    float xyz[3], codes[3];
    for (unsigned c = 0; c < 3; c++) {
        relative[c] = input[c] / lut->scale;
    }
    if (!image_codec_hdr_apply_matrix(lut->native_to_pcs, relative, pcs)) {
        return false;
    }
    for (unsigned c = 0; c < 3; c++) {
        if (pcs[c] < -1e-7 || pcs[c] > 1.9999) {
            return false;
        }
        xyz[c] = (float)fmax(0, pcs[c]);
    }
    cmsDoTransform(lut->reverse, xyz, codes, 1);
    for (unsigned c = 0; c < 3; c++) {
        if (!isfinite(codes[c]) || codes[c] < 0 || codes[c] > 1) {
            return false;
        }
        output[c] = codes[c];
    }
    return true;
}

/** Selects a real relative-colorimetric reverse transform without intent fallback. */
static cmsHTRANSFORM open_reverse(const uint8_t *profile, size_t size)
{
    cmsHPROFILE output = cmsOpenProfileFromMem(profile, (cmsUInt32Number)size);
    cmsHPROFILE input = cmsCreateXYZProfile();
    cmsHTRANSFORM transform = NULL;
    if (input && output && cmsIsIntentSupported(output, INTENT_RELATIVE_COLORIMETRIC,
            LCMS_USED_AS_OUTPUT)) {
        transform = cmsCreateTransform(input, TYPE_XYZ_FLT, output, TYPE_RGB_FLT,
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

/** Accepts only bounded classic RGB LUT types in the requested direction. */
static bool pair_lut_type(ProfileTag tag, bool inverse)
{
    return tag.data && tag.size >= 32 &&
        (!memcmp(tag.data, "mft1", 4) || !memcmp(tag.data, "mft2", 4) ||
            !memcmp(tag.data, inverse ? "mBA " : "mAB ", 4)) &&
        tag.data[8] == 3 && tag.data[9] == 3;
}

/** Initializes a reversible LUT pair with a known linear basis and explicit PCS units. */
bool image_icc_pair_init_colorimetric(ImageIccPairProfile *result, const uint8_t *profile,
    size_t size, int transfer)
{
    if (!result || result->tables || result->context) {
        return false;
    }
    int lut_kind = image_hdr_icc_profile_lut(profile, size);
    if (lut_kind == 0) {
        return image_icc_pair_init(result, profile, size, transfer);
    }
    ProfileInfo info;
    int primaries, declared;
    if (lut_kind != 1 || size > 1024u * 1024u || !inspect_profile(profile, size, &info) ||
        info.version == 5 || info.has_float_lut || memcmp(profile + 12, "mntr", 4) ||
        !pair_lut_type(info.colorimetric, false) || !pair_lut_type(info.inverse, true) ||
        image_hdr_icc_profile_color(profile, size, &primaries, &declared) != 1 ||
        primaries == 2 || declared != transfer ||
        (transfer != 13 && transfer != 16 && transfer != 18)) {
        return false;
    }
    PairLut *lut = calloc(1, sizeof(*lut));
    if (!lut) {
        return false;
    }
    ImageIccPairProfile candidate = {0};
    lut->primaries = primaries;
    lut->forward = transfer == 13 ? image_hdr_icc_transform_new_sdr(profile, size) :
        image_hdr_icc_transform_new(profile, size, transfer);
    lut->reverse = open_reverse(profile, size);
    lut->scale = transfer == 13 ? 1 : (transfer == 16 ? 10000 : 1000) / WORKING_WHITE_NITS;
    bool ok = lut->forward && lut->reverse && fabs(lut->forward->scale - lut->scale) < 1e-6;
    double pcs_to_native[3][3];
    for (unsigned c = 0; ok && c < 3; c++) {
        double native[3] = {0}, working[3], converted[3];
        native[c] = 1;
        ok = image_codec_hdr_convert_primaries(native, primaries, 1, working);
        float xyz[3] = {0}, rgb[3] = {0};
        xyz[c] = 1;
        ok = ok && working_rgb(xyz, 1, rgb);
        const double values[] = {rgb[0], rgb[1], rgb[2]};
        ok = ok && image_codec_hdr_convert_primaries(values, 1, primaries, converted);
        if (ok) {
            for (unsigned row = 0; row < 3; row++) {
                candidate.matrix.rgb[row][c] = working[row];
                pcs_to_native[row][c] = converted[row];
            }
        }
    }
    ok = ok && image_codec_hdr_invert_matrix(candidate.matrix.rgb, candidate.inverse) &&
        image_codec_hdr_invert_matrix(pcs_to_native, lut->native_to_pcs);
    if (!ok) {
        pair_lut_free(lut);
        return false;
    }
    candidate.transfer = transfer;
    candidate.primaries = primaries;
    candidate.context = lut;
    candidate.encode = pair_lut_encode;
    candidate.decode = pair_lut_decode;
    candidate.destroy = pair_lut_free;
    *result = candidate;
    return true;
}
