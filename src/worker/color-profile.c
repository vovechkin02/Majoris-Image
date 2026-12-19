#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <lcms2.h>

#include "decode-private.h"

/** Converts one decoded color channel to normalized floating-point storage. */
static float
sample_at(const Image *image, size_t index)
{
    if (image->storage_depth == 32) {
        return ((const float *)image->pixels)[index];
    }
    if (image->storage_depth == 16) {
        return ((const uint16_t *)image->pixels)[index] / 65535.0f;
    }
    return image->pixels[index] / 255.0f;
}

/** Builds an extended linear RGB destination, with supported RGB primaries and D65 white. */
static cmsHPROFILE
linear_rgb_profile(unsigned int color_primaries)
{
    cmsCIExyY white = {0.3127, 0.3290, 1.0};
    cmsCIExyYTRIPLE primaries = {{0.64, 0.33, 1.0}, {0.30, 0.60, 1.0}, {0.15, 0.06, 1.0}};
    if (color_primaries == 9) {
        primaries = (cmsCIExyYTRIPLE){{0.708, 0.292, 1.0}, {0.170, 0.797, 1.0}, {0.131, 0.046, 1.0}};
    } else if (color_primaries == 12) {
        primaries = (cmsCIExyYTRIPLE){{0.68, 0.32, 1.0}, {0.265, 0.690, 1.0}, {0.15, 0.06, 1.0}};
    } else if (color_primaries != 1) {
        return NULL;
    }
    cmsToneCurve *curve = cmsBuildGamma(NULL, 1.0);
    if (!curve) {
        return NULL;
    }
    cmsToneCurve *curves[] = {curve, curve, curve};
    cmsHPROFILE result = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    return result;
}

/** Transforms RGB, grayscale or packed CMYK to extended linear RGB; alpha is never transformed. */
static int
convert_profile_to(Image *image, cmsHPROFILE source, unsigned int channels, cmsHPROFILE destination)
{
    // An integer reader may admit more pixels than a float conversion can carry.
    int geometry_status = check_dimensions(image->width, image->height);
    if (geometry_status) {
        return geometry_status;
    }
    cmsColorSpaceSignature space = cmsGetColorSpace(source);
    if ((channels == 1 && space != cmsSigGrayData) ||
        (channels == 3 && space != cmsSigRgbData) ||
        (channels == 4 && (space != cmsSigCmykData || image->alpha))) {
        return STATUS_INVALID;
    }
    cmsUInt32Number type = channels == 1 ? TYPE_GRAY_FLT : channels == 4 ? TYPE_CMYK_FLT : TYPE_RGB_FLT;
    cmsHTRANSFORM transform = cmsCreateTransform(source, type, destination, TYPE_RGB_FLT,
        INTENT_RELATIVE_COLORIMETRIC, cmsFLAGS_NOOPTIMIZE | cmsFLAGS_NOCACHE);
    if (!transform) {
        return STATUS_INVALID;
    }
    size_t count = (size_t)image->width * image->height;
    float *pixels = image->storage_depth == 32 ? (float *)image->pixels :
        malloc(count * 4 * sizeof *pixels);
    if (!pixels) {
        cmsDeleteTransform(transform);
        return STATUS_LIMIT;
    }
    // Batch a small fixed number of tuples to avoid another full-size input copy.
    int status = 0;
    for (size_t offset = 0; offset < count && status == 0; offset += 256) {
        size_t length = count - offset < 256 ? count - offset : 256;
        float input[256 * 4];
        float output[256 * 3];
        for (size_t index = 0; index < length; index++) {
            for (unsigned int c = 0; c < channels; c++) {
                float value = sample_at(image, (offset + index) * 4 + c);
                input[index * channels + c] = channels == 4 ? value * 100.0f : value;
            }
        }
        cmsDoTransform(transform, input, output, (cmsUInt32Number)length);
        for (size_t index = 0; index < length; index++) {
            for (unsigned int c = 0; c < 3; c++) {
                float value = output[index * 3 + c];
                if (!isfinite(value)) {
                    status = STATUS_INVALID;
                }
                pixels[(offset + index) * 4 + c] = value;
            }
            pixels[(offset + index) * 4 + 3] = channels == 4 ? 1.0f :
                sample_at(image, (offset + index) * 4 + 3);
        }
    }
    cmsDeleteTransform(transform);
    if ((unsigned char *)pixels != image->pixels) {
        if (status != 0) {
            free(pixels);
            return status;
        }
        free(image->pixels);
        image->pixels = (unsigned char *)pixels;
    } else if (status != 0) {
        return status;
    }
    image->storage_depth = 32;
    return 0;
}

/** Converts into a named linear RGB space and records the resulting color state. */
static int
convert_profile(Image *image, cmsHPROFILE source, unsigned int channels, unsigned int primaries)
{
    cmsHPROFILE destination = linear_rgb_profile(primaries);
    if (!destination) {
        return STATUS_LIMIT;
    }
    int status = convert_profile_to(image, source, channels, destination);
    cmsCloseProfile(destination);
    if (status == 0) {
        image->primaries = primaries;
        image->transfer = 8;
        image->gamma = 0;
    }
    return status;
}

/** Reads a valid RGB CICP declaration, when present, without guessing profile axes. */
static int
profile_cicp(cmsHPROFILE profile, unsigned int *primaries, unsigned int *transfer)
{
    uint8_t tag[12];
    cmsUInt32Number size = cmsReadRawTag(profile, (cmsTagSignature)0x63696370U, NULL, 0);
    if (!size) {
        return 0;
    }
    if (size != sizeof tag || cmsReadRawTag(profile, (cmsTagSignature)0x63696370U,
        tag, sizeof tag) != sizeof tag || memcmp(tag, "cicp\0\0\0\0", 8) || tag[10] || tag[11] != 1) {
        return STATUS_INVALID;
    }
    *primaries = tag[8];
    *transfer = tag[9];
    return 0;
}

/** Validates invertible matrix-shaper axes without rewriting the opened ICC profile. */
static int
has_linear_axes(cmsHPROFILE profile)
{
    if (cmsGetColorSpace(profile) != cmsSigRgbData || !cmsIsMatrixShaper(profile) ||
        cmsIsCLUT(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_INPUT) ||
        cmsIsCLUT(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_OUTPUT)) {
        return 0;
    }
    const cmsTagSignature tags[] = {cmsSigRedColorantTag, cmsSigGreenColorantTag, cmsSigBlueColorantTag};
    const cmsCIEXYZ *r = cmsReadTag(profile, tags[0]);
    const cmsCIEXYZ *g = cmsReadTag(profile, tags[1]);
    const cmsCIEXYZ *b = cmsReadTag(profile, tags[2]);
    double determinant = r && g && b ? r->X * (g->Y * b->Z - g->Z * b->Y) -
        g->X * (r->Y * b->Z - r->Z * b->Y) + b->X * (r->Y * g->Z - r->Z * g->Y) : 0;
    if (!isfinite(determinant) || fabs(determinant) < 1e-8) {
        return 0;
    }
    return 1;
}

/** Makes a private linear matrix-shaper profile with the source's actual PCS colorants. */
static cmsHPROFILE
custom_linear_profile(const void *data, size_t size)
{
    if (!data || size < 128 || size > MAX_ICC_BYTES) {
        return NULL;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    if (!profile) {
        return NULL;
    }
    if (!has_linear_axes(profile)) {
        cmsCloseProfile(profile);
        return NULL;
    }
    cmsToneCurve *curve = cmsBuildGamma(NULL, 1.0);
    int valid = curve && cmsWriteTag(profile, cmsSigRedTRCTag, curve) &&
        cmsWriteTag(profile, cmsSigGreenTRCTag, curve) && cmsWriteTag(profile, cmsSigBlueTRCTag, curve);
    if (curve) {
        cmsFreeToneCurve(curve);
    }
    if (!valid) {
        cmsCloseProfile(profile);
        return NULL;
    }
    return profile;
}

/** Resolves the actual RGB application axes using one already-opened profile. */
static int
profile_gain_primaries(cmsHPROFILE profile, unsigned int declared, unsigned int transfer,
                       unsigned int *primaries)
{
    int status = STATUS_UNSUPPORTED;
    // The per-channel gain math must use the actual profile's RGB axes, not a guessed CICP tag.
    if (cmsGetColorSpace(profile) == cmsSigRgbData && cmsIsMatrixShaper(profile) &&
        !cmsIsCLUT(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_INPUT)) {
        const unsigned int candidates[] = {1, 9, 12};
        const cmsTagSignature tags[] = {cmsSigRedColorantTag, cmsSigGreenColorantTag,
            cmsSigBlueColorantTag};
        for (unsigned int index = 0; index < sizeof candidates / sizeof candidates[0]; index++) {
            cmsHPROFILE reference = linear_rgb_profile(candidates[index]);
            if (!reference) {
                status = STATUS_LIMIT;
                break;
            }
            int matches = 1;
            for (unsigned int channel = 0; channel < 3; channel++) {
                const cmsCIEXYZ *actual = cmsReadTag(profile, tags[channel]);
                const cmsCIEXYZ *expected = cmsReadTag(reference, tags[channel]);
                if (!actual || !expected || !isfinite(actual->X) || !isfinite(actual->Y) ||
                    !isfinite(actual->Z) || fabs(actual->X - expected->X) > 0.002 ||
                    fabs(actual->Y - expected->Y) > 0.002 || fabs(actual->Z - expected->Z) > 0.002) {
                    matches = 0;
                    break;
                }
            }
            cmsCloseProfile(reference);
            if (matches) {
                *primaries = candidates[index];
                status = 0;
                break;
            }
        }
    }
    if (status == 0 && declared && declared != 2 && declared != *primaries) {
        return STATUS_INVALID;
    }
    if (status == STATUS_UNSUPPORTED && cmsGetColorSpace(profile) == cmsSigRgbData) {
        if (has_linear_axes(profile)) {
            if (declared && declared != 2) {
                return STATUS_INVALID;
            }
            *primaries = 0; // Custom axes, never a public wire identifier.
            status = 0;
        } else if ((declared == 1 || declared == 9 || declared == 12) &&
            (transfer == 1 || transfer == 8 || transfer == 13 || transfer == 16 || transfer == 18)) {
            *primaries = declared;
            status = 0;
        }
    }
    return status;
}

/** Identifies an alternate rendition's qualified RGB application axes. */
int
icc_gain_primaries(const void *data, size_t size, unsigned int *primaries)
{
    if (!data || size < 128 || size > MAX_ICC_BYTES) {
        return STATUS_INVALID;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    if (!profile) {
        return STATUS_INVALID;
    }
    unsigned int declared = 0, transfer = 0;
    int status = profile_cicp(profile, &declared, &transfer);
    if (status == 0) {
        status = profile_gain_primaries(profile, declared, transfer, primaries);
    }
    cmsCloseProfile(profile);
    return status;
}

/** Converts RGB chromaticities and three supplied transfer curves to extended linear RGB. */
int
apply_calibrated_rgb(Image *image, const double xy[8], const double gamma[3],
                     const uint16_t *const tables[3], unsigned int entries)
{
    for (unsigned int index = 0; index < 8; index += 2) {
        if (!isfinite(xy[index]) || !isfinite(xy[index + 1]) || xy[index] < 0 ||
            xy[index + 1] <= 0 || xy[index] + xy[index + 1] > 1.00001) {
            return STATUS_INVALID;
        }
    }
    cmsCIExyY white = {xy[0], xy[1], 1.0};
    cmsCIExyYTRIPLE primaries = {{xy[2], xy[3], 1.0}, {xy[4], xy[5], 1.0}, {xy[6], xy[7], 1.0}};
    cmsToneCurve *curves[3] = {NULL, NULL, NULL};
    int status = STATUS_INVALID;
    for (unsigned int channel = 0; channel < 3; channel++) {
        if (tables) {
            if (!tables[channel] || entries < 2 || entries > 65536) {
                goto done;
            }
            for (unsigned int index = 1; index < entries; index++) {
                if (tables[channel][index] < tables[channel][index - 1]) {
                    goto done;
                }
            }
            curves[channel] = cmsBuildTabulatedToneCurve16(NULL, entries, tables[channel]);
        } else {
            if (!isfinite(gamma[channel]) || gamma[channel] <= 0 || gamma[channel] > 16) {
                goto done;
            }
            curves[channel] = cmsBuildGamma(NULL, gamma[channel]);
        }
        if (!curves[channel]) {
            status = STATUS_LIMIT;
            goto done;
        }
    }
    cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
    if (profile) {
        status = convert_profile(image, profile, 3, 1);
        cmsCloseProfile(profile);
    }
done:
    for (unsigned int channel = 0; channel < 3; channel++) {
        if (curves[channel]) {
            cmsFreeToneCurve(curves[channel]);
        }
    }
    return status;
}

/** Applies calibrated RGB chromaticities and a common power transfer using Little CMS. */
int
apply_chromaticities(Image *image, const double xy[8], double gamma)
{
    const double exponents[3] = {gamma, gamma, gamma};
    return apply_calibrated_rgb(image, xy, exponents, NULL, 0);
}

/** Decodes the qualified named SDR or PQ source transfer in relative linear units. */
static double
gain_linear_sample(double sample, unsigned int transfer)
{
    if (transfer == 8) {
        return sample;
    }
    if (transfer == 1 || transfer == 14 || transfer == 15) {
        return sample < 0.081 ? sample / 4.5 : pow((sample + 0.099) / 1.099, 1.0 / 0.45);
    }
    if (transfer == 18) {
        // HLG inverse OETF; the RGB-coupled display OOTF is applied below.
        return sample <= 0.5 ? sample * sample / 3.0 :
            (exp((sample - 0.55991073) / 0.17883277) + 0.28466892) / 12.0;
    }
    if (transfer == 16) {
        double power = pow(sample, 1.0 / 78.84375);
        return pow(fmax(power - 0.8359375, 0.0) / (18.8515625 - 18.6875 * power),
            1.0 / 0.1593017578125) * (10000.0 / 203.0);
    }
    return sample <= 0.04045 ? sample / 12.92 : pow((sample + 0.055) / 1.055, 2.4);
}

/** Creates the linear gain application profile from a named space or actual ICC matrix. */
static cmsHPROFILE
gain_linear_profile(unsigned int primaries, const void *icc, size_t size)
{
    return primaries ? linear_rgb_profile(primaries) : custom_linear_profile(icc, size);
}

/** Converts the base into floating-point linear samples in the gain application space. */
int
prepare_gain_linear(Image *base, unsigned int primaries, unsigned int transfer,
                    const void *icc, size_t icc_size, unsigned int application,
                    const void *application_icc, size_t application_size)
{
    int geometry_status = check_dimensions(base->width, base->height);
    if (geometry_status) {
        return geometry_status;
    }
    cmsHPROFILE destination = gain_linear_profile(application, application_icc, application_size);
    if (!destination) {
        return STATUS_UNSUPPORTED;
    }
    cmsHPROFILE source = NULL;
    int status = 0;
    if (icc_size && transfer != 16 && transfer != 18) {
        source = cmsOpenProfileFromMem(icc, (cmsUInt32Number)icc_size);
    } else if ((primaries || (icc_size && transfer == 16)) &&
        (transfer == 1 || transfer == 8 || transfer == 13 || transfer == 14 ||
         transfer == 15 || transfer == 16 || transfer == 18)) {
        source = gain_linear_profile(primaries, icc, icc_size);
        if (source) {
            size_t count = (size_t)base->width * base->height * 4;
            float *linear = base->storage_depth == 32 ? (float *)base->pixels :
                malloc(count * sizeof *linear);
            if (!linear) {
                status = STATUS_LIMIT;
            } else {
                if (transfer == 8 && (base->storage_depth == 8 || base->storage_depth == 16)) {
                    for (size_t index = 0; index < count; index++) {
                        linear[index] = sample_at(base, index);
                    }
                } else if (base->storage_depth == 8 && count / 4 > 256 / 3) {
                    // Evaluate the exact transfer once per possible encoded sample.
                    float table[256];
                    for (unsigned int index = 0; index < 256; index++) {
                        table[index] = (float)gain_linear_sample(index / 255.0f, transfer);
                    }
                    for (size_t index = 0; index < count; index += 4) {
                        for (unsigned int channel = 0; channel < 3; channel++) {
                            linear[index + channel] = table[base->pixels[index + channel]];
                        }
                        linear[index + 3] = sample_at(base, index + 3);
                    }
                } else {
                    for (size_t index = 0; index < count; index++) {
                        float sample = sample_at(base, index);
                        linear[index] = index % 4 == 3 ? sample : (float)gain_linear_sample(sample, transfer);
                    }
                }
                if (transfer == 18) {
                    // BT.2100 reference display: 1000 nits, system gamma 1.2,
                    // reference white 203 nits. Preserve the coupled RGB OOTF.
                    double red = primaries == 9 ? 0.2627 : primaries == 12 ? 0.228975 : 0.2126;
                    double green = primaries == 9 ? 0.6780 : primaries == 12 ? 0.691739 : 0.7152;
                    for (size_t index = 0; index < count; index += 4) {
                        double luminance = red * linear[index] + green * linear[index + 1] +
                            (1 - red - green) * linear[index + 2];
                        double scale = pow(luminance, 0.2) * (1000.0 / 203.0);
                        for (unsigned int channel = 0; channel < 3; channel++) {
                            linear[index + channel] *= (float)scale;
                        }
                    }
                }
                if ((unsigned char *)linear != base->pixels) {
                    free(base->pixels);
                    base->pixels = (unsigned char *)linear;
                }
                base->storage_depth = 32;
            }
        }
    }
    if (status == 0) {
        if (!source) {
            status = STATUS_UNSUPPORTED;
        } else if (!(base->storage_depth == 32 && primaries == application && primaries != 0 &&
            (!icc_size || transfer == 16 || transfer == 18))) {
            status = convert_profile_to(base, source, 3, destination);
        }
    }
    if (source) {
        cmsCloseProfile(source);
    }
    cmsCloseProfile(destination);
    return status;
}

/** Converts reconstructed float samples from the application axes to extended linear BT.2020. */
int
finish_gain_linear(Image *image, unsigned int application, const void *icc, size_t size)
{
    if (application == 9) {
        image->primaries = 9;
        image->transfer = 8;
        image->gamma = 0;
        return 0;
    }
    cmsHPROFILE source = gain_linear_profile(application, icc, size);
    if (!source) {
        return STATUS_UNSUPPORTED;
    }
    int status = convert_profile(image, source, 3, 9);
    cmsCloseProfile(source);
    return status;
}

/** Resolves an opened profile consistently for ordinary HDR and gain-map sources. */
static int
resolve_profile_encoding(cmsHPROFILE profile, unsigned int declared, unsigned int encoding,
                         unsigned int *primaries, unsigned int *transfer)
{
    unsigned int container_primaries = *primaries;
    unsigned int container_transfer = *transfer;
    int status = profile_gain_primaries(profile, declared, encoding, primaries);
    if (status != 0) {
        return status;
    }
    if (declared && declared != 2 && declared != *primaries) {
        return STATUS_INVALID;
    }
    if (encoding == 16 || encoding == 18) {
        // CICP is required to be equivalent to the ICC encoding. Do not infer
        // absolute luminance from a relative ICC curve or an unrelated NCLX hint.
        if ((declared != 2 && declared != *primaries) ||
            (!*primaries && encoding != 16)) {
            return STATUS_UNSUPPORTED;
        }
        if ((container_transfer == 16 || container_transfer == 18) &&
            (container_transfer != encoding || (container_primaries != 2 && container_primaries &&
             *primaries != container_primaries))) {
            return STATUS_INVALID;
        }
        *transfer = encoding;
    } else if (*transfer == 16 || *transfer == 18) {
        return STATUS_UNSUPPORTED;
    } else {
        *transfer = 13; // The actual SDR transfer is evaluated by Little CMS.
    }
    return 0;
}

/** Resolves a named source encoding or the actual embedded RGB profile. */
int
resolve_gain_encoding(const void *icc, size_t size, unsigned int *primaries, unsigned int *transfer)
{
    if (!size) {
        Image color = {0};
        int status = set_color(&color, *primaries, *transfer);
        if (status == 0) {
            *primaries = color.primaries;
            *transfer = color.transfer;
        }
        return status;
    }
    if (!icc || size < 128 || size > MAX_ICC_BYTES) {
        return STATUS_INVALID;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(icc, (cmsUInt32Number)size);
    if (!profile) {
        return STATUS_INVALID;
    }
    unsigned int declared = 0, encoding = 0;
    int status = profile_cicp(profile, &declared, &encoding);
    if (status == 0) {
        status = resolve_profile_encoding(profile, declared, encoding, primaries, transfer);
    }
    cmsCloseProfile(profile);
    return status;
}

/** Recognizes reference ICC v2 and equivalent v4 sRGB matrix-shaper encodings without changing sample precision. */
int
icc_is_srgb(const void *data, size_t size)
{
    if (!data || size < 128 || size > MAX_ICC_BYTES) {
        return 0;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    if (!profile) {
        return 0;
    }
    cmsHPROFILE reference = cmsCreate_sRGBProfile();
    // Compare v2 only against the actual v2 serialization of the reference;
    // v4 uses the reference parametric curves. Never compare names or fit curves.
    cmsUInt32Number version = cmsGetEncodedICCversion(profile);
    int v2 = version >= 0x02100000U && version <= 0x02400000U;
    int v4 = version >= 0x04000000U && version <= 0x04400000U;
    unsigned char serialized[16384];
    if (reference && v2) {
        // Little CMS writes a sampled curve when serializing the v2 profile.
        // Reopen that serialized encoding rather than comparing its in-memory
        // parametric representation or accepting a v4 profile with a v2 header.
        cmsSetProfileVersion(reference, 2.1);
        cmsUInt32Number length = sizeof serialized;
        int saved = cmsSaveProfileToMem(reference, serialized, &length);
        cmsCloseProfile(reference);
        reference = saved && length <= sizeof serialized ?
            cmsOpenProfileFromMem(serialized, length) : NULL;
    }
    int matches = reference && (v2 || v4) && !(version & 0xffffU) && cmsGetColorSpace(profile) == cmsSigRgbData &&
        cmsGetPCS(profile) == cmsGetPCS(reference) &&
        cmsGetDeviceClass(profile) == cmsGetDeviceClass(reference) &&
        (cmsGetEncodedICCversion(reference) >> 24) == (v2 ? 2U : 4U) &&
        cmsIsMatrixShaper(profile) &&
        !cmsIsCLUT(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_INPUT);
    // Reject extra tags (including CICP, LUTs and alternative transforms).
    // Compare serialized color tags, not profile names or approximate primaries.
    if (matches) {
        for (cmsInt32Number index = 0; index < cmsGetTagCount(profile); index++) {
            cmsTagSignature tag = cmsGetTagSignature(profile, index);
            // Manufacturer and model descriptions are informational only.
            if (!cmsIsTag(reference, tag) && tag != cmsSigDeviceMfgDescTag &&
                tag != cmsSigDeviceModelDescTag) {
                matches = 0;
                break;
            }
        }
    }
    if (matches) {
        for (cmsInt32Number index = 0; index < cmsGetTagCount(reference); index++) {
            cmsTagSignature tag = cmsGetTagSignature(reference, index);
            if (tag == cmsSigProfileDescriptionTag || tag == cmsSigCopyrightTag ||
                (tag == cmsSigChromaticityTag && !cmsIsTag(profile, tag))) {
                // Chromaticity is optional; the actual PCS matrix and TRCs
                // below remain mandatory. If supplied, it must also match.
                continue;
            }
            // The canonical v2 sampled curve is 8204 bytes; no unbounded tag allocation.
            unsigned char actual[8204], expected[8204];
            cmsUInt32Number length = cmsReadRawTag(reference, tag, NULL, 0);
            if (!length || length > sizeof expected ||
                cmsReadRawTag(profile, tag, NULL, 0) != length ||
                cmsReadRawTag(reference, tag, expected, sizeof expected) != length ||
                cmsReadRawTag(profile, tag, actual, sizeof actual) != length ||
                memcmp(actual, expected, length)) {
                matches = 0;
                break;
            }
        }
    }
    if (reference) {
        cmsCloseProfile(reference);
    }
    cmsCloseProfile(profile);
    return matches;
}

/** Opens a bounded embedded ICC profile and applies its device-to-PCS transform. */
int
apply_icc(Image *image, const void *data, size_t size, unsigned int channels)
{
    if (!data || size < 128 || size > MAX_ICC_BYTES) {
        return STATUS_INVALID;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    if (!profile) {
        return STATUS_INVALID;
    }
    // Some grayscale files are tagged with an RGB profile after channel expansion.
    if (channels == 1 && cmsGetColorSpace(profile) == cmsSigRgbData) {
        channels = 3;
    }
    unsigned int declared = 0, transfer = 0;
    int status = channels == 3 ? profile_cicp(profile, &declared, &transfer) : 0;
    if (status != 0) {
        cmsCloseProfile(profile);
        return status;
    }
    if (transfer == 16 || transfer == 18 || image->transfer == 16 || image->transfer == 18) {
        if (channels != 3 || (transfer != 16 && transfer != 18)) {
            cmsCloseProfile(profile);
            return STATUS_UNSUPPORTED;
        }
        unsigned int primaries = image->primaries;
        unsigned int encoding = image->transfer;
        status = resolve_profile_encoding(profile, declared, transfer, &primaries, &encoding);
        cmsCloseProfile(profile);
        if (status == 0) {
            status = prepare_gain_linear(image, primaries, encoding, data, size, 9, NULL, 0);
        }
        if (status == 0) {
            image->primaries = 9;
            image->transfer = 8;
            image->hdr = 1;
            image->gamma = 0;
        }
        return status;
    }
    status = convert_profile(image, profile, channels, 1);
    cmsCloseProfile(profile);
    return status;
}

