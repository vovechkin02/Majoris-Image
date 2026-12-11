#include <unistd.h>
#include <stdlib.h>
#include <math.h>

#include <glib/gstdio.h>

#include <glib.h>

#include <lcms2.h>
#include <libheif/heif.h>

#ifdef IMAGE_CODEC_UHDR_AVAILABLE
#include <ultrahdr_api.h>
#endif

#include "advanced-texture.h"
#include "bridge.h"
#include "hdr-image-metadata.h"
#include "sequence-writer.h"
#include "collection-writer.h"
#include "jp2-codestream.h"
#include "jp2-precision.h"
#include "portable-samples.h"
#include "sequence-codecs.h"
#include "texture-codecs.h"
#include "tiff-compression.h"
#include "tiff-layout.h"

/** Constructs a linear-light sRGB ICC profile for floating-point output. */
static cmsHPROFILE create_linear_profile(void)
{
    cmsCIExyY white = {.3127, .3290, 1};
    cmsCIExyYTRIPLE primaries = {{.64, .33, 1}, {.30, .60, 1}, {.15, .06, 1}};
    cmsToneCurve *curve = cmsBuildGamma(NULL, 1.0), *curves[3] = {curve, curve, curve};
    cmsHPROFILE profile = curve ? cmsCreateRGBProfile(&white, &primaries, curves) : NULL;
    if (curve) {
        cmsFreeToneCurve(curve);
    }
    return profile;
}

/** Tags the output image with linear-light sRGB profile metadata. */
void image_codec_tag_linear(VipsImage *image)
{
    cmsHPROFILE profile = create_linear_profile();
    if (!profile) {
        return;
    }
    cmsUInt32Number size = 0;
    if (cmsSaveProfileToMem(profile, NULL, &size)) {
        void *data = g_malloc(size);
        if (cmsSaveProfileToMem(profile, data, &size)) {
            vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, data, size);
        }
        g_free(data);
    }
    cmsCloseProfile(profile);
}

/** Creates the common Rec.2020 SDR profile with the inverse BT.2020 OETF. */
cmsHPROFILE image_sequence_rec2020_profile(void)
{
    const double alpha = 1.099;
    const double beta = 0.018;
    cmsCIExyY white = {.3127, .3290, 1.0};
    cmsCIExyYTRIPLE primaries = {{.708, .292, 1}, {.170, .797, 1}, {.131, .046, 1}};
    double parameters[] = {1.0 / .45, 1.0 / alpha, (alpha - 1.0) / alpha,
                           1.0 / 4.5, 4.5 * beta};
    cmsToneCurve *curve = cmsBuildParametricToneCurve(NULL, 4, parameters);
    if (!curve) {
        return NULL;
    }
    cmsToneCurve *curves[3] = {curve, curve, curve};
    cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    return profile;
}

/** Identifies ICC LUT or multi-process-element transforms that supersede matrix colorants. */
static gboolean has_lut_tags(cmsHPROFILE profile)
{
    const cmsTagSignature tags[] = {cmsSigAToB0Tag, cmsSigAToB1Tag, cmsSigAToB2Tag,
        cmsSigBToA0Tag, cmsSigBToA1Tag, cmsSigBToA2Tag, cmsSigDToB0Tag, cmsSigDToB1Tag,
        cmsSigDToB2Tag, cmsSigDToB3Tag, cmsSigBToD0Tag, cmsSigBToD1Tag, cmsSigBToD2Tag,
        cmsSigBToD3Tag};
    for (unsigned index = 0; index < G_N_ELEMENTS(tags); index++) {
        if (cmsIsTag(profile, tags[index])) {
            return TRUE;
        }
    }
    return FALSE;
}

/** Rejects unrelated or LUT-based ICC profiles before copying normalized RGB codes. */
bool image_sequence_rec2020_profile_matches(const void *data, size_t size)
{
    if (!data || size < 132 || size > 4 * 1024 * 1024) {
        return false;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    cmsHPROFILE expected = image_sequence_rec2020_profile();
    bool ok = profile && expected && cmsGetColorSpace(profile) == cmsSigRgbData &&
        cmsGetPCS(profile) == cmsSigXYZData && cmsIsMatrixShaper(profile) &&
        !has_lut_tags(profile);
    const cmsTagSignature colors[] = {cmsSigRedColorantTag, cmsSigGreenColorantTag,
                                      cmsSigBlueColorantTag, cmsSigMediaWhitePointTag};
    const cmsTagSignature curves[] = {cmsSigRedTRCTag, cmsSigGreenTRCTag, cmsSigBlueTRCTag};
    // ICC XYZ values are stored with 16 fractional bits. Allow serialization rounding only.
    for (unsigned i = 0; ok && i < 4; i++) {
        const cmsCIEXYZ *a = cmsReadTag(profile, colors[i]);
        const cmsCIEXYZ *b = cmsReadTag(expected, colors[i]);
        ok = a && b && fabs(a->X - b->X) <= 0.00004 && fabs(a->Y - b->Y) <= 0.00004 &&
            fabs(a->Z - b->Z) <= 0.00004;
    }
    for (unsigned i = 0; ok && i < 3; i++) {
        const cmsToneCurve *a = cmsReadTag(profile, curves[i]);
        const cmsToneCurve *b = cmsReadTag(expected, curves[i]);
        ok = a && b && cmsIsToneCurveMonotonic(a);
        for (unsigned sample = 0; ok && sample <= 4096; sample++) {
            float code = sample / 4096.0f;
            ok = fabsf(cmsEvalToneCurveFloat(a, code) - cmsEvalToneCurveFloat(b, code)) <= 0.0001f;
        }
    }
    if (profile) {
        cmsCloseProfile(profile);
    }
    if (expected) {
        cmsCloseProfile(expected);
    }
    return ok;
}

/** Checks the actual ICC attached to a normalized raster. */
gboolean image_codec_verify_sequence_sdr_profile(VipsImage *image)
{
    const void *data = NULL;
    size_t size = 0;
    return image && !vips_image_get_blob(image, VIPS_META_ICC_NAME, &data, &size) &&
        image_sequence_rec2020_profile_matches(data, size);
}

/** Saves a wide-gamut WebP animation with the verified ICC profile as its only metadata. */
gboolean image_codec_write_wide_webp_animation(VipsImage *image, const char *target,
    int quality, gboolean lossless, GError **error)
{
    const void *profile = NULL;
    size_t size = 0;
    if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &size) ||
        !image_sequence_rec2020_profile_matches(profile, size)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid staged WebP color profile");
        return FALSE;
    }
    g_autofree char *profile_path = g_strconcat(target, ".icc", NULL);
    if (!g_file_set_contents(profile_path, profile, (gssize)size, error)) {
        return FALSE;
    }
    // libvips can synthesize EXIF when strip is off. Supply the ICC explicitly.
    int status = vips_webpsave(image, target, "Q", quality, "lossless", lossless,
                              "strip", TRUE, "profile", profile_path, NULL);
    g_unlink(profile_path);
    if (status) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", vips_error_buffer());
        vips_error_clear();
        return FALSE;
    }
    return TRUE;
}

/** Creates the output ICC profile corresponding to the requested color mode. */
static cmsHPROFILE make_profile(const char *name)
{
    if (!strcmp(name, "srgb") || !strcmp(name, "source")) {
        return cmsCreate_sRGBProfile();
    }
    cmsCIExyY white = {.3127, .3290, 1.0};
    cmsCIExyYTRIPLE primaries;
    cmsToneCurve *curve;
    if (!strcmp(name, "display-p3")) {
        primaries = (cmsCIExyYTRIPLE){{.68, .32, 1}, {.265, .69, 1}, {.15, .06, 1}};
        cmsHPROFILE srgb = cmsCreate_sRGBProfile();
        if (!srgb) {
            return NULL;
        }
        const cmsToneCurve *source_curve = cmsReadTag(srgb, cmsSigRedTRCTag);
        curve = source_curve ? cmsDupToneCurve(source_curve) : NULL;
        cmsCloseProfile(srgb);
    } else if (!strcmp(name, "rec2020-sdr")) {
        cmsHPROFILE result = image_sequence_rec2020_profile();
        if (result) {
            cmsMLU *label = cmsMLUalloc(NULL, 1);
            if (label) {
                cmsMLUsetASCII(label, "en", "US", name);
                cmsWriteTag(result, cmsSigProfileDescriptionTag, label);
                cmsMLUfree(label);
            }
        }
        return result;
    } else if (!strcmp(name, "adobe-rgb")) {
        primaries = (cmsCIExyYTRIPLE){{.64, .33, 1}, {.21, .71, 1}, {.15, .06, 1}};
        curve = cmsBuildGamma(NULL, 2.19921875);
    } else if (!strcmp(name, "prophoto")) {
        white = *cmsD50_xyY();
        primaries = (cmsCIExyYTRIPLE){{.7347, .2653, 1}, {.1596, .8404, 1}, {.0366, .0001, 1}};
        curve = cmsBuildGamma(NULL, 1.8);
    } else {
        return NULL;
    }
    if (!curve) {
        return NULL;
    }
    cmsToneCurve *curves[3] = {curve, curve, curve};
    cmsHPROFILE result = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    if (result) {
        cmsMLU *label = cmsMLUalloc(NULL, 1);
        if (label) {
            cmsMLUsetASCII(label, "en", "US", name);
            cmsWriteTag(result, cmsSigProfileDescriptionTag, label);
            cmsMLUfree(label);
        }
    }
    return result;
}

/** Resolves the encoder profile and borrows the source ICC bytes when requested. */
static cmsHPROFILE resolve_output_profile(VipsImage *linear, const char *name,
                                         const void **bytes, size_t *size)
{
    *bytes = NULL;
    *size = 0;
    cmsHPROFILE profile;
    if (!strcmp(name, "source") && vips_image_get_typeof(linear, "majoris-image-source-icc")) {
        if (vips_image_get_blob(linear, "majoris-image-source-icc", bytes, size) ||
            !*bytes || !*size || *size > 4 * 1024 * 1024) {
            return NULL;
        }
        profile = cmsOpenProfileFromMem(*bytes, (cmsUInt32Number)*size);
    } else {
        profile = make_profile(name);
    }
    if (profile && (cmsGetColorSpace(profile) != cmsSigRgbData ||
        !cmsIsIntentSupported(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_OUTPUT))) {
        cmsCloseProfile(profile);
        return NULL;
    }
    return profile;
}

/** Validates a bounded RGB ICC profile for ordinary output conversion. */
static gboolean editable_icc_valid(const void *bytes, size_t size)
{
    if (!bytes || size < 128 || size > 4 * 1024 * 1024) {
        return FALSE;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(bytes, (cmsUInt32Number)size);
    if (!profile) {
        return FALSE;
    }
    gboolean valid = cmsGetColorSpace(profile) == cmsSigRgbData &&
        cmsGetDeviceClass(profile) != cmsSigLinkClass &&
        cmsIsIntentSupported(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_INPUT) &&
        cmsIsIntentSupported(profile, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_OUTPUT);
    cmsCloseProfile(profile);
    return valid;
}

/** Captures a source ICC identity from already color-managed canonical pixels. */
char *image_codec_capture_editable_icc(VipsImage *image)
{
    const void *bytes = NULL;
    size_t size = 0;
    if (!image || !vips_image_get_typeof(image, "majoris-image-source-icc") ||
        vips_image_get_blob(image, "majoris-image-source-icc", &bytes, &size) ||
        !editable_icc_valid(bytes, size)) {
        return g_strdup("");
    }
    return g_base64_encode(bytes, size);
}

/** Restores a validated source ICC on canonical pixels, never as an input transfer. */
gboolean image_codec_restore_editable_icc(VipsImage *image, const guint8 *bytes, size_t size)
{
    if (!image || !editable_icc_valid(bytes, size) ||
        !vips_image_get_typeof(image, "majoris-image-working-linear")) {
        return FALSE;
    }
    vips_image_set_blob_copy(image, "majoris-image-source-icc", bytes, size);
    return TRUE;
}

/** Uses the same bounded profile and colorants as the subsequent ICC encode. */
VipsImage *image_codec_tone_map_for_profile(VipsImage *image, int mode,
                                           const char *profile_name, GError **error)
{
    if (!image || !profile_name || mode < 0 || mode > 2) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid destination tone-mapping profile or mode");
        return NULL;
    }
    g_autoptr(VipsImage) linear = image_codec_to_linear(image, error);
    if (!linear) {
        return NULL;
    }
    if (!strcmp(profile_name, "source") &&
        !vips_image_get_typeof(linear, "majoris-image-source-icc")) {
        return image_codec_tone_map(linear, mode, error);
    }
    const void *bytes;
    size_t size;
    cmsHPROFILE profile = resolve_output_profile(linear, profile_name, &bytes, &size);
    if (!profile) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot use the requested RGB output profile");
        return NULL;
    }
    // Do not derive a matrix gamut from a LUT profile, even if it has fallback colorants.
    gboolean matrix_profile = cmsIsMatrixShaper(profile) && cmsGetPCS(profile) == cmsSigXYZData &&
        !has_lut_tags(profile);
    g_autofree uint8_t *owned = NULL;
    if (matrix_profile && !bytes) {
        cmsUInt32Number length = 0;
        if (cmsSaveProfileToMem(profile, NULL, &length) && length && length <= 4 * 1024 * 1024) {
            owned = g_try_malloc(length);
            if (owned && cmsSaveProfileToMem(profile, owned, &length)) {
                bytes = owned;
                size = length;
            }
        }
    }
    ImageHdrIccMatrix matrix;
    gboolean valid = matrix_profile && bytes &&
        image_codec_icc_linear_matrix(bytes, size, false, &matrix);
    cmsCloseProfile(profile);
    if (valid) {
        return image_codec_tone_map_for_matrix(linear, mode, &matrix, error);
    }
    if (!matrix_profile && !strcmp(profile_name, "source")) {
        // The actual relative-colorimetric output LUT is applied by export_profile.
        // Do not first discard colors outside sRGB or infer primaries from a LUT.
        return image_codec_tone_map_for_lut(linear, mode, error);
    }
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "Cannot derive destination ICC colorants for tone mapping");
    return NULL;
}

/** Converts one bounded region directly from working linear RGB to encoded RGB. */
static int export_profile_generate(VipsRegion *output, void *sequence, void *input,
                                   void *state, gboolean *stop)
{
    (void)input;
    (void)stop;
    VipsRegion *source = sequence;
    VipsRect area = output->valid;
    if (vips_region_prepare(source, &area)) {
        return -1;
    }
    for (int y = area.top; y < VIPS_RECT_BOTTOM(&area); y++) {
        cmsDoTransform((cmsHTRANSFORM)state, VIPS_REGION_ADDR(source, area.left, y),
            VIPS_REGION_ADDR(output, area.left, y), (cmsUInt32Number)area.width);
    }
    return 0;
}

/** Releases the direct ICC export transform after its last lazy region. */
static void free_export_transform(void *state)
{
    cmsDeleteTransform((cmsHTRANSFORM)state);
}

/** Exports original precision linear RGB without an intermediate rounded XYZ raster. */
static VipsImage *export_profile(VipsImage *linear, cmsHPROFILE destination, int depth)
{
    g_autoptr(VipsImage) color = NULL;
    g_autoptr(VipsImage) floating = NULL;
    g_autoptr(VipsImage) encoded = NULL;
    gboolean has_alpha = vips_image_hasalpha(linear);
    if (has_alpha && vips_extract_band(linear, &color, 0, "n", linear->Bands - 1, NULL)) {
        return NULL;
    }
    VipsImage *rgb = color ? color : linear;
    if (rgb->Bands != 3 || vips_cast(rgb, &floating, VIPS_FORMAT_FLOAT, NULL)) {
        return NULL;
    }
    cmsHPROFILE source = create_linear_profile();
    cmsHTRANSFORM transform = source ? cmsCreateTransform(source, TYPE_RGB_FLT, destination,
        depth == 16 ? TYPE_RGB_16 : TYPE_RGB_8, INTENT_RELATIVE_COLORIMETRIC,
        cmsFLAGS_NOOPTIMIZE | cmsFLAGS_NOCACHE | cmsFLAGS_BLACKPOINTCOMPENSATION) : NULL;
    if (source) {
        cmsCloseProfile(source);
    }
    if (!transform) {
        return NULL;
    }
    encoded = vips_image_new();
    if (vips_image_pipelinev(encoded, VIPS_DEMAND_STYLE_THINSTRIP, floating, NULL)) {
        cmsDeleteTransform(transform);
        return NULL;
    }
    encoded->BandFmt = depth == 16 ? VIPS_FORMAT_USHORT : VIPS_FORMAT_UCHAR;
    encoded->Type = depth == 16 ? VIPS_INTERPRETATION_RGB16 : VIPS_INTERPRETATION_sRGB;
    g_object_set_data_full(G_OBJECT(encoded), "imagekit-export-transform", transform,
        free_export_transform);
    g_object_set_data_full(G_OBJECT(encoded), "imagekit-export-input", g_object_ref(floating),
        g_object_unref);
    vips_image_remove(encoded, "majoris-image-working-linear");
    if (vips_image_generate(encoded, vips_start_one, export_profile_generate, vips_stop_one,
            floating, transform)) {
        return NULL;
    }
    if (!has_alpha) {
        return g_steal_pointer(&encoded);
    }

    // Keep straight alpha out of the ICC transform and quantize it in the
    // destination sample range. The input alpha is normalized float data.
    g_autoptr(VipsImage) alpha = NULL;
    g_autoptr(VipsImage) scaled = NULL;
    g_autoptr(VipsImage) quantized = NULL;
    VipsImage *output = NULL;
    if (vips_extract_band(linear, &alpha, linear->Bands - 1, NULL) ||
        vips_linear1(alpha, &scaled, depth == 16 ? 65535.0 : 255.0, 0.5, NULL) ||
        vips_cast(scaled, &quantized, encoded->BandFmt, NULL) ||
        vips_bandjoin2(encoded, quantized, &output, NULL)) {
        return NULL;
    }
    return output;
}

/** Converts linear-light samples into the requested output profile and precision. */
VipsImage *image_codec_convert_profile(VipsImage *linear, const char *profile_name, int depth,
                                       GError **error)
{
    const void *source_profile = NULL;
    size_t source_size = 0;
    cmsHPROFILE profile = NULL;
    void *owned = NULL;
    VipsImage *output = NULL;
    profile = resolve_output_profile(linear, profile_name, &source_profile, &source_size);
    if (!profile) {
        vips_error("ImageKit", "%s", "Cannot use the requested RGB output profile");
        goto fail;
    }
    cmsUInt32Number size = 0;
    if (source_profile) {
        size = (cmsUInt32Number)source_size;
        owned = g_memdup2(source_profile, size);
    } else {
        if (!cmsSaveProfileToMem(profile, NULL, &size) || !size || size > 4 * 1024 * 1024) {
            goto fail;
        }
        owned = g_malloc(size);
        if (!cmsSaveProfileToMem(profile, owned, &size)) {
            goto fail;
        }
    }
    output = export_profile(linear, profile, depth);
    if (output) {
        vips_image_set_blob_copy(output, VIPS_META_ICC_NAME, owned, size);
    }
    g_free(owned);
    cmsCloseProfile(profile);
    if (output) {
        return output;
    }
    if (!error || !*error) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
    }
    vips_error_clear();
    return NULL;
fail:
    if (profile) {
        cmsCloseProfile(profile);
    }
    g_free(owned);
    if (!error || !*error) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
    }
    vips_error_clear();
    return NULL;
}

/** Writes a raw JPEG 2000 stream from the established JP2 encoder without container metadata. */
gboolean image_codec_j2k_write(VipsImage *image, const char *target, int quality,
                               gboolean lossless, GError **error)
{
    g_autofree char *stage = g_strconcat(target, ".jp2-XXXXXX", NULL);
    int descriptor = g_mkstemp(stage);
    if (descriptor < 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Cannot create JPEG 2000 staging file");
        return FALSE;
    }
    gboolean success = g_close(descriptor, NULL) &&
        !vips_jp2ksave(image, stage, "Q", quality, "lossless", lossless, "strip", TRUE, NULL) &&
        image_jp2_extract_codestream(stage, target);
    g_unlink(stage);
    if (!success) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot encode or extract raw JPEG 2000 codestream");
        vips_error_clear();
    }
    return success;
}

/** Builds the standard color profile for a neutral-gray, encoded RGB, or linear RGB TIFF. */
static void *create_layout_icc(bool gray, bool floating, cmsUInt32Number *length)
{
    cmsHPROFILE rgb = floating ? create_linear_profile() : cmsCreate_sRGBProfile();
    if (!rgb) {
        return NULL;
    }
    cmsHPROFILE profile = rgb;
    if (gray) {
        const cmsToneCurve *curve = cmsReadTag(rgb, cmsSigRedTRCTag);
        profile = curve ? cmsCreateGrayProfile(cmsD50_xyY(), curve) : NULL;
    }
    void *bytes = NULL;
    if (profile && cmsSaveProfileToMem(profile, NULL, length) && *length) {
        bytes = g_try_malloc(*length);
        if (bytes && !cmsSaveProfileToMem(profile, bytes, length)) {
            g_clear_pointer(&bytes, g_free);
        }
    }
    if (profile && profile != rgb) {
        cmsCloseProfile(profile);
    }
    cmsCloseProfile(rgb);
    return bytes;
}

/** Bridges normalized SDR or linear HDR pixels to explicit still layouts. */
gboolean image_codec_precision_write_quality(VipsImage *image, const char *target,
                                             const char *format, int depth, const char *layout,
                                             gboolean lossless, int quality, GError **error)
{
    gboolean tiff = !strcmp(format, "tiff");
    gboolean raw = !strcmp(format, "j2k");
    gboolean portable = !strcmp(format, "pgm") || !strcmp(format, "ppm") ||
        !strcmp(format, "pam");
    gboolean wide = image->BandFmt == VIPS_FORMAT_USHORT;
    gboolean floating = tiff && image->BandFmt == VIPS_FORMAT_FLOAT;
    unsigned input_depth = floating ? 32 : wide ? 16 : 8;
    guint64 pixel_limit = (floating ? 16ULL : tiff ? 32ULL : 8ULL) * 1024 * 1024;
    if ((!tiff && !raw && !portable && strcmp(format, "jp2")) || image->Xsize <= 0 || image->Ysize <= 0 ||
        (guint64)image->Xsize * image->Ysize > pixel_limit ||
        (image->Bands != 3 && image->Bands != 4) ||
        (!wide && !floating && image->BandFmt != VIPS_FORMAT_UCHAR) || depth <= 0 ||
        (tiff && (unsigned)depth != input_depth)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Explicit sample layout exceeds its normalized raster contract");
        return FALSE;
    }
    size_t length = 0;
    g_autofree void *pixels = vips_image_write_to_memory(image, &length);
    gboolean valid = pixels && length == (size_t)image->Xsize * image->Ysize * image->Bands *
        (input_depth / 8);
    if (valid) {
        if (tiff) {
            cmsUInt32Number icc_size = 0;
            g_autofree void *icc = create_layout_icc(!strncmp(layout, "grayscale", 9), floating,
                                                       &icc_size);
            valid = icc && image_tiff_write_layout(target, image->Xsize, image->Ysize,
                image->Bands, input_depth, pixels, layout, icc, icc_size);
        } else if (portable) {
            valid = image_portable_write_samples(target, format, layout, image->Xsize,
                image->Ysize, image->Bands, input_depth, pixels, lossless);
        } else {
            valid = image_jp2_write_samples_quality(target, image->Xsize, image->Ysize,
                image->Bands, input_depth, pixels, depth, layout, raw, lossless, quality);
        }
    }
    if (!valid) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot encode requested sample layout");
    }
    return valid;
}

/** Preserves the original reversible sample-layout adapter. */
gboolean image_codec_precision_write(VipsImage *image, const char *target, const char *format,
                                     int depth, const char *layout, GError **error)
{
    return image_codec_precision_write_quality(image, target, format, depth, layout, TRUE, 100,
                                                error);
}

/** Reports whether the codec can encode the requested output extension. */
gboolean image_codec_encoder_available(const char *extension)
{
    if (!strcmp(extension, "tiff-packbits") || !strcmp(extension, "tiff-zstd") ||
        !strcmp(extension, "tiff-deflate")) {
        return image_tiff_compression_from_name(extension + 5) &&
            image_codec_encoder_available("tiff");
    }
    if (!strcmp(extension, "avif") && !heif_have_encoder_for_format(heif_compression_AV1)) {
        return FALSE;
    }
    if ((!strcmp(extension, "heif") || !strcmp(extension, "heic")) &&
        !heif_have_encoder_for_format(heif_compression_HEVC)) {
        return FALSE;
    }
    const char *required_saver = NULL;
    const char *required_loader = NULL;
    if (!strcmp(extension, "jpeg") || !strcmp(extension, "jpg")) {
        required_saver = "jpegsave";
        required_loader = "jpegload";
    } else if (!strcmp(extension, "png")) {
        required_saver = "pngsave";
        required_loader = "pngload";
    } else if (!strcmp(extension, "tiff") || !strcmp(extension, "tif")) {
        required_saver = "tiffsave";
        required_loader = "tiffload";
    } else if (!strcmp(extension, "webp")) {
        required_saver = "webpsave";
        required_loader = "webpload";
    } else if (!strcmp(extension, "gif")) {
        required_saver = "gifsave";
        required_loader = "gifload";
    } else if (!strcmp(extension, "jp2") || !strcmp(extension, "j2k")) {
        required_saver = "jp2ksave";
        required_loader = "jp2kload";
    } else if (!strcmp(extension, "jxl")) {
        required_saver = "jxlsave";
        required_loader = "jxlload";
    } else if (!strcmp(extension, "avif") || !strcmp(extension, "heif") ||
               !strcmp(extension, "heic")) {
        required_saver = "heifsave";
        required_loader = "heifload";
        enum heif_compression_format compression = !strcmp(extension, "avif") ?
            heif_compression_AV1 : heif_compression_HEVC;
        if (!heif_have_decoder_for_format(compression)) {
            return FALSE;
        }
    }
    if (!required_loader || !vips_type_find("VipsOperation", required_loader)) {
        return FALSE;
    }
    GType required_type = required_saver ? vips_type_find("VipsOperation", required_saver) : 0;
    if (required_saver && !required_type) {
        return FALSE;
    }
    char *filename = g_strconcat("output.", !strcmp(extension, "j2k") ? "jp2" : extension, NULL);
    const char *operation = vips_foreign_find_save(filename);
    g_free(filename);
    gboolean result = operation != NULL && (!required_type ||
        !strcmp(operation, g_type_name(required_type)) || !strcmp(operation, required_saver));
    vips_error_clear();
    return result;
}

/** Checks that the actual timed saver and its verification decoder are installed. */
gboolean image_codec_animation_encoder_available(const char *extension)
{
    if (image_sequence_writer_available(extension)) {
        return image_codec_encoder_available(!strcmp(extension, "tiff") ? "tiff" : "png");
    }
    const char *saver = NULL;
    const char *loader = NULL;
    if (!strcmp(extension, "gif")) {
        saver = "gifsave";
        loader = "gifload";
    } else if (!strcmp(extension, "webp")) {
        saver = "webpsave";
        loader = "webpload";
    } else {
        return FALSE;
    }
    GType type = vips_type_find("VipsOperation", saver);
    if (!type || !vips_type_find("VipsOperation", loader) ||
        !vips_type_find("VipsOperation", "pngload") ||
        !image_codec_encoder_available("png")) {
        return FALSE;
    }
    g_autofree char *filename = g_strconcat("output.", extension, NULL);
    const char *operation = vips_foreign_find_save(filename);
    gboolean available = operation && (!strcmp(operation, g_type_name(type)) ||
                                       !strcmp(operation, saver));
    vips_error_clear();
    return available;
}

/** Encodes the normalized sequence inside the worker, with container read-back validation. */
gboolean image_codec_write_sequence(const char *source, const char *target, const char *format,
                                    int depth, int transfer, int quality, gboolean lossless,
                                    const char *compression, GError **error)
{
    if (!image_sequence_write(source, target, format, depth, transfer, quality, lossless,
                              compression)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Sequence encoding or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Assembles TIFF pages with optional verified page-local metadata. */
gboolean image_codec_write_sequence_metadata(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, gboolean lossless,
    const char *compression, gboolean retain_metadata, GError **error)
{
    if (!image_sequence_write_metadata(source, target, format, depth, transfer, quality,
                                      lossless, compression, retain_metadata)) {
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                    "Sequence encoding or verification failed: %s, depth %d, transfer %d",
                    format, depth, transfer);
        return FALSE;
    }
    return TRUE;
}

/** Encodes direct HDR JPEG XL animation with explicit global tone metadata. */
gboolean image_codec_write_jxl_sequence_tone(const char *source, const char *target,
    int depth, int transfer, int quality, gboolean lossless, double minimum,
    double threshold, gboolean relative, GError **error)
{
    if (!image_sequence_write_jxl_tone(source, target, depth, transfer, quality,
            lossless, minimum, threshold, relative)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "JPEG XL animation tone metadata or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Writes explicit static HDR metadata in the final APNG header. */
gboolean image_codec_write_apng_hdr(const char *source, const char *target, int transfer,
    const char *compression, const char *display, double minimum, double maximum,
    int cll, int fall, GError **error)
{
    if (!image_sequence_write_apng_hdr(source, target, transfer, compression, display,
                                      minimum, maximum, cll, fall)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "HDR APNG metadata or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Reports the qualified AVIF sequence metadata capability to the worker catalog. */
gboolean image_codec_avif_sequence_hdr_available(void)
{
    return image_sequence_avif_hdr_available() && image_codec_animation_encoder_available("avif");
}

/** Writes explicit global content-light metadata into the final AVIF animation. */
gboolean image_codec_write_avif_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, int cll, int fall, GError **error)
{
    if (!image_codec_avif_sequence_hdr_available()) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "AVIF sequence content-light metadata is not qualified");
        return FALSE;
    }
    if (!image_sequence_write_avif_hdr(source, target, depth, transfer, quality, cll, fall)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "HDR AVIF content-light metadata or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Writes and verifies standard per-sample AVIF HDR metadata before publication. */
gboolean image_codec_write_avif_frames_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, gboolean retain_mastering, GError **error)
{
    if (!image_sequence_write_avif_frames_hdr(source, target, depth, transfer, quality, display,
            minimum, maximum, cll, fall, retain_mastering)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "AVIF sequence HDR metadata or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Writes and verifies standard per-sample HEIF HDR metadata before publication. */
gboolean image_codec_write_heif_sequence_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, gboolean retain_mastering, GError **error)
{
    if (!image_sequence_write_heif_hdr(source, target, depth, transfer, quality, display,
            minimum, maximum, cll, fall, retain_mastering)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "HEIF sequence HDR metadata or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Retains common mastering metadata from verified staged HDR PNG records. */
gboolean image_codec_write_apng_retaining_mastering(const char *source, const char *target,
    int transfer, const char *compression, int cll, int fall, GError **error)
{
    if (!image_sequence_write_apng_retaining_mastering(source, target, transfer, compression,
                                                        cll, fall)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "APNG source mastering retention or verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Checks the independent collection encoder and required normalized staging backend. */
gboolean image_codec_collection_available(const char *format)
{
    if (image_advanced_collection_available(format) || image_exr_channels_available(format)) {
        return TRUE;
    }
    char payload[24];
    bool cube, mip;
    bool zstd;
    const char *codec = image_collection_texture_layout(format, payload, &cube, &mip) ||
        image_texture_supercompressed_bc(format, payload, &zstd) ? payload : format;
    return image_collection_available(format) &&
        ((strncmp(codec, "dds-bc", 6) && strncmp(codec, "ktx-bc", 6) &&
          strncmp(codec, "ktx2-bc", 7)) || image_codec_raster_available(codec)) &&
        (!strcmp(format, "exr") || image_codec_encoder_available("png"));
}

/** Assembles an untimed collection inside the worker without publishing its destination. */
gboolean image_codec_write_collection(const char *source, const char *target, const char *format,
                                      int depth, int transfer, int quality, gboolean lossless,
                                      GError **error)
{
    if (!image_codec_collection_available(format) ||
        !image_collection_write(source, target, format, depth, transfer, quality, lossless)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Collection encoding or container verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Assembles a direct HDR collection with verified static metadata for every item. */
gboolean image_codec_write_collection_hdr(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, const char *display,
    double minimum, double maximum, int cll, int fall, gboolean retain_mastering,
    GError **error)
{
    ImageHdrPngMetadata expected = {0};
    gboolean measure_light = cll == -1 && fall == -1;
    if (!image_codec_hdr_metadata_pack(display, minimum, maximum,
        measure_light ? 0 : cll, measure_light ? 0 : fall, expected.mdcv, expected.clli)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid collection HDR metadata");
        return FALSE;
    }
    expected.has_mdcv = strcmp(display, "none") != 0;
    expected.has_clli = !measure_light && cll != 0;
    if (!image_collection_write_hdr(source, target, format, depth, transfer, quality,
        &expected, retain_mastering, measure_light)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "HDR collection metadata encoding or verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Encodes independent item tags without changing the static HDR metadata contract. */
gboolean image_codec_write_collection_descriptive(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, const char *display,
    double minimum, double maximum, int cll, int fall, gboolean retain_mastering,
    GError **error)
{
    ImageHdrPngMetadata expected = {0};
    gboolean measure_light = cll == -1 && fall == -1;
    if (!image_codec_hdr_metadata_pack(display, minimum, maximum,
        measure_light ? 0 : cll, measure_light ? 0 : fall, expected.mdcv, expected.clli)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid collection HDR metadata");
        return FALSE;
    }
    expected.has_mdcv = strcmp(display, "none") != 0;
    expected.has_clli = !measure_light && cll != 0;
    gboolean static_metadata = expected.has_mdcv || expected.has_clli ||
        retain_mastering || measure_light;
    if (!image_collection_write_items(source, target, format, depth, transfer, quality,
        static_metadata ? &expected : NULL, retain_mastering, measure_light, true)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Collection descriptive metadata encoding or verification failed");
        return FALSE;
    }
    return TRUE;
}

/** Wraps owned big-endian sequence samples in a native Vips image with verified timing. */
static VipsImage *sequence_raster(ImageSequenceFrame *frame, const char *loader)
{
    size_t size = (size_t)frame->width * frame->height * 4 *
        (frame->working_linear ? sizeof(float) : frame->depth / 8);
    if (!frame->working_linear && frame->depth == 16) {
        for (size_t offset = 0; offset < size; offset += 2) {
            guint16 value = ((guint16)frame->pixels[offset] << 8) | frame->pixels[offset + 1];
            memcpy(frame->pixels + offset, &value, sizeof(value));
        }
    }
    VipsImage *image = vips_image_new_from_memory(frame->pixels, size, frame->width, frame->height,
        4, frame->working_linear ? VIPS_FORMAT_FLOAT :
            frame->depth == 16 ? VIPS_FORMAT_USHORT : VIPS_FORMAT_UCHAR);
    if (!image) {
        g_free(frame->pixels);
        g_free(frame->icc);
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(image), "sequence-pixels", frame->pixels, g_free);
    image->Type = frame->working_linear ? VIPS_INTERPRETATION_scRGB :
        frame->depth == 16 ? VIPS_INTERPRETATION_RGB16 : VIPS_INTERPRETATION_sRGB;
    vips_image_set_string(image, "vips-loader", loader);
    vips_image_set_int(image, "majoris-image-bit-depth", frame->depth);
    vips_image_set_int(image, "majoris-image-hdr", frame->working_linear ? frame->source_hdr :
        frame->transfer == 16 || frame->transfer == 18);
    if (frame->working_linear) {
        vips_image_set_int(image, "majoris-image-working-linear", 1);
    } else if (frame->icc) {
        vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, frame->icc, frame->icc_size);
    } else {
        vips_image_set_int(image, "majoris-image-transfer", frame->transfer);
        vips_image_set_int(image, "majoris-image-primaries",
            frame->primaries ? frame->primaries : frame->transfer == 13 ? 1 : 9);
    }
    g_free(frame->icc);
    frame->icc = NULL;
    frame->icc_size = 0;
    if (frame->transfer == 18 && frame->hlg_peak_nits > 0) {
        vips_image_set_double(image, "majoris-image-hlg-source-peak", frame->hlg_peak_nits);
    }
    if (frame->jxl_intensity_target > 0) {
        vips_image_set_double(image, "hdr-jxl-intensity-target-nits", frame->jxl_intensity_target);
        vips_image_set_double(image, "hdr-jxl-minimum-nits", frame->jxl_min_nits);
        vips_image_set_double(image, "hdr-jxl-linear-below", frame->jxl_linear_below);
        vips_image_set_int(image, "hdr-jxl-relative-to-max-display", frame->jxl_relative_to_max_display);
    }
    vips_image_set_int(image, "n-pages", frame->count);
    vips_image_set_int(image, "loop", frame->loops);
    vips_image_set_double(image, "majoris-image-frame-pts", frame->timestamp_us / 1000000.0);
    vips_image_set_double(image, "majoris-image-frame-seconds", frame->duration_us / 1000000.0);
    return image;
}

/** Reads the bounded PNG control area for safe native/fallback route selection. */
int image_codec_probe_apng(const char *source, int *count, int *loops, int *transfer,
                           gint64 *duration_us)
{
    ImageSequenceFrame frame;
    int status = image_sequence_probe_apng(source, &frame);
    *count = status == 1 ? (int)frame.count : 1;
    *loops = status == 1 ? (int)frame.loops : 0;
    *transfer = frame.transfer;
    *duration_us = (gint64)frame.duration_us;
    return status;
}

/** Retains source color identity separately from already transformed APNG samples. */
static gboolean annotate_apng_working_source(VipsImage *image, VipsImage *source)
{
    if (!source) {
        return FALSE;
    }
    const void *profile = NULL;
    size_t size = 0;
    int transfer = 0, primaries = 0;
    if (vips_image_get_typeof(source, "majoris-image-transfer")) {
        if (vips_image_get_int(source, "majoris-image-transfer", &transfer) ||
            vips_image_get_int(source, "majoris-image-primaries", &primaries)) {
            return FALSE;
        }
        vips_image_set_int(image, "majoris-image-source-transfer", transfer);
        vips_image_set_int(image, "majoris-image-source-primaries", primaries);
    } else if (vips_image_get_typeof(source, VIPS_META_ICC_NAME)) {
        if (vips_image_get_blob(source, VIPS_META_ICC_NAME, &profile, &size)) {
            return FALSE;
        }
        vips_image_set_blob_copy(image, "majoris-image-source-icc", profile, size);
        if (vips_image_get_typeof(source, "majoris-image-synthesized-icc")) {
            vips_image_set_int(image, "majoris-image-synthesized-icc", 1);
        }
    }
    return TRUE;
}

/** Opens original APNG source declarations without decoding the preview into working RGB. */
static VipsImage *apng_color_source(const char *path)
{
    g_autoptr(VipsImage) source = vips_image_new_from_file(path, NULL);
    if (!source || !image_codec_annotate_png_hdr(source, path, NULL)) {
        return NULL;
    }
    return g_steal_pointer(&source);
}

/** Converts an independent or composited APNG frame without reducing precision. */
VipsImage *image_codec_read_apng(const char *source, int page)
{
    ImageSequenceFrame frame;
    if (page < 0 || (!image_sequence_read_apng(source, (unsigned)page, &frame) &&
        !image_sequence_read_apng_composited(source, (unsigned)page, &frame))) {
        return NULL;
    }
    VipsImage *image = sequence_raster(&frame, "apng-native");
    if (image && frame.working_linear) {
        g_autoptr(VipsImage) original = apng_color_source(source);
        if (!annotate_apng_working_source(image, original)) {
            g_object_unref(image);
            return NULL;
        }
        ImageHdrPngMetadata metadata;
        if (frame.source_hdr && image_codec_hdr_png_metadata(source, &metadata)) {
            image_codec_annotate_static_metadata(image, &metadata);
        }
    } else if (image && frame.transfer != 13 &&
        !image_codec_annotate_png_hdr(image, source, NULL)) {
        g_object_unref(image);
        return NULL;
    }
    return image;
}

/** Adapts the native visitor to a synchronous consumer of owned Vips rasters. */
typedef struct {
    ImageApngVisitor visitor;
    gpointer context;
    ImageHdrPngMetadata metadata;
    const char *source;
    VipsImage *color_source;
} ApngVisitContext;

/** Gives the Vips graph a private frame copy, never a pointer to a mutable canvas. */
static bool visit_apng_frame(const ImageSequenceFrame *frame, unsigned index, void *context)
{
    ApngVisitContext *visit = context;
    ImageSequenceFrame copy = *frame;
    size_t size = (size_t)frame->width * frame->height * 4 *
        (frame->working_linear ? sizeof(float) : frame->depth / 8);
    copy.pixels = g_try_malloc(size);
    if (!copy.pixels) {
        return false;
    }
    memcpy(copy.pixels, frame->pixels, size);
    VipsImage *image = sequence_raster(&copy, "apng-native");
    if (!image) {
        return false;
    }
    if (frame->working_linear) {
        if (!visit->color_source) {
            visit->color_source = apng_color_source(visit->source);
        }
        if (!annotate_apng_working_source(image, visit->color_source)) {
            g_object_unref(image);
            return false;
        }
    }
    gboolean hdr = frame->working_linear ? frame->source_hdr :
        frame->transfer == 16 || frame->transfer == 18;
    if (hdr) {
        image_codec_annotate_static_metadata(image, &visit->metadata);
    }
    gboolean ok = visit->visitor(image, index, frame->count, frame->loops,
                                 hdr, (gint64)frame->duration_us,
                                 visit->context);
    g_object_unref(image);
    return ok;
}

/** Processes a forward APNG range with no repeated source open or prefix reconstruction. */
gboolean image_codec_visit_apng(const char *source, int first, int count,
                                 ImageApngVisitor visitor, gpointer context)
{
    ApngVisitContext visit = {.visitor = visitor, .context = context, .source = source};
    gboolean ok = first >= 0 && count > 0 && visitor &&
        image_codec_hdr_png_metadata(source, &visit.metadata) && image_sequence_visit_apng(source,
        (unsigned)first, (unsigned)count, visit_apng_frame, &visit);
    g_clear_object(&visit.color_source);
    return ok;
}

/** Returns a coalesced JPEG XL frame, distinguishing stills from invalid animations. */
VipsImage *image_codec_read_jxl_sequence(const char *source, int page, int *status)
{
    ImageSequenceFrame frame;
    *status = page < 0 ? -1 : image_sequence_read_jxl(source, (unsigned)page, &frame);
    if (*status != 1) {
        return NULL;
    }
    VipsImage *image = sequence_raster(&frame, "jxl-sequence-native");
    if (!image) {
        *status = -1;
    }
    return image;
}

/** Reuses a verified frame count to stop decoding at the requested JPEG XL frame. */
VipsImage *image_codec_read_jxl_sequence_known(const char *source, int page, int count, int *status)
{
    ImageSequenceFrame frame;
    *status = page < 0 || count < 2 ? -1 :
        image_sequence_read_jxl_known(source, (unsigned)page, (unsigned)count, &frame);
    if (*status != 1) {
        return NULL;
    }
    VipsImage *image = sequence_raster(&frame, "jxl-sequence-native");
    if (!image) {
        *status = -1;
    }
    return image;
}

/** Reports whether the compiled gain-map encoder supports a container identifier. */
gboolean image_codec_gain_map_encoder_available(int format)
{
    (void)format;
#ifdef IMAGE_CODEC_UHDR_AVAILABLE
    uhdr_codec_t container = UHDR_CODEC_JPG;
    if (format != 0) {
#ifdef IMAGE_CODEC_UHDR_CONTAINERS
        if (format != 1 && format != 2) {
            return FALSE;
        }
        enum heif_compression_format codec = format == 1 ?
            heif_compression_HEVC : heif_compression_AV1;
        if (!heif_have_encoder_for_format(codec) || !heif_have_decoder_for_format(codec)) {
            return FALSE;
        }
        container = format == 1 ? UHDR_CODEC_HEIF : UHDR_CODEC_AVIF;
#else
        return FALSE;
#endif
    }
    uhdr_codec_private_t *encoder = uhdr_create_encoder();
    if (!encoder) {
        return FALSE;
    }
    uhdr_error_info_t result = uhdr_enc_set_output_format(encoder, container);
    uhdr_release_encoder(encoder);
    return result.error_code == UHDR_CODEC_OK;
#else
    return FALSE;
#endif
}
