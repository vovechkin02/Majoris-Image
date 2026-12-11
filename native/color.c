#include <math.h>
#include <string.h>

#include <lcms2.h>

#include "bridge.h"
#include "hdr-transfer.h"
#include "hdr-icc-device.h"
#include "hdr-icc-matrix.h"
#include "hdr-icc-transform.h"

/** Holds color-profile transfer state retained for lazy libvips generation. */
typedef struct {
    int transfer;
    int primaries;
    double divisor;
    double alpha;
    double luminance_scale;
    double hlg_peak_nits;
    double hlg_gamma;
    gboolean custom_hlg;
    cmsHTRANSFORM transform;
    ImageHdrIccTransform *hdr_transform;
    ImageHdrIccMatrix matrix;
    gboolean custom_matrix;
    unsigned material_channels;
    gboolean material_alpha;
} LinearContext;
/** Releases transform state and embedded profiles owned by the color conversion. */
static void free_context(void *data)
{
    LinearContext *ctx = data;
    if (ctx->transform) {
        cmsDeleteTransform(ctx->transform);
    }
    image_hdr_icc_transform_free(ctx->hdr_transform);
    g_free(ctx);
}

/** Matches the exact sRGB profile the encoder writes, apart from its creation date and ID. */
static gboolean is_reference_srgb(VipsImage *image)
{
    const void *data = NULL;
    size_t size = 0;
    guint8 expected[1024];
    if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &data, &size) || !data ||
        size < 132 || size > sizeof expected) {
        return FALSE;
    }
    cmsHPROFILE profile = cmsCreate_sRGBProfile();
    if (!profile) {
        return FALSE;
    }
    cmsUInt32Number length = 0;
    gboolean saved = cmsSaveProfileToMem(profile, NULL, &length) && length == size &&
        cmsSaveProfileToMem(profile, expected, &length);
    cmsCloseProfile(profile);
    const guint8 *bytes = data;
    return saved && memcmp(bytes, expected, 24) == 0 &&
        memcmp(bytes + 36, expected + 36, 48) == 0 &&
        memcmp(bytes + 100, expected + 100, size - 100) == 0;
}

/** Checks the original profile device signature before using the RGB adapter. */
static gboolean rgb_profile(VipsImage *image)
{
    const void *data = NULL;
    size_t size = 0;
    return !vips_image_get_blob(image, VIPS_META_ICC_NAME, &data, &size) &&
        size >= 132 && size <= 16u * 1024u * 1024u &&
        !memcmp((const uint8_t *)data + 16, "RGB ", 4);
}

/** Constructs a float-compatible LittleCMS profile transform. */
static cmsHTRANSFORM float_profile_transform(VipsImage *image)
{
    const void *data;
    size_t size;
    if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &data, &size) ||
        size < 132 || size > 16U * 1024 * 1024) {
        return NULL;
    }
    cmsHPROFILE source = cmsOpenProfileFromMem(data, size);
    if (!source) {
        return NULL;
    }
    cmsCIExyY white = {.3127, .3290, 1};
    cmsCIExyYTRIPLE primaries = {{.64, .33, 1}, {.30, .60, 1}, {.15, .06, 1}};
    cmsToneCurve *curve = cmsBuildGamma(NULL, 1);
    cmsToneCurve *curves[] = {curve, curve, curve};
    cmsHPROFILE destination = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    cmsUInt32Number format = image->Bands == 4 ? TYPE_RGBA_FLT : TYPE_RGB_FLT;
    cmsHTRANSFORM transform =
        destination
            ? cmsCreateTransform(source, format, destination, format, INTENT_RELATIVE_COLORIMETRIC,
                                 cmsFLAGS_NOOPTIMIZE | cmsFLAGS_NOCACHE | cmsFLAGS_COPY_ALPHA |
                                 (image->BandFmt == VIPS_FORMAT_USHORT ? cmsFLAGS_BLACKPOINTCOMPENSATION : 0))
            : NULL;
    cmsCloseProfile(source);
    if (destination) {
        cmsCloseProfile(destination);
    }
    return transform;
}

/** Recognizes the D50 linear-gray ICC contract used by the TIFF layout writer. */
static gboolean is_linear_gray_profile(VipsImage *image)
{
    const void *data = NULL;
    size_t size = 0;
    if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &data, &size) ||
        size == 0 || size > 16U * 1024 * 1024) {
        return FALSE;
    }
    cmsHPROFILE profile = cmsOpenProfileFromMem(data, (cmsUInt32Number)size);
    if (!profile) {
        return FALSE;
    }
    const cmsToneCurve *curve = cmsReadTag(profile, cmsSigGrayTRCTag);
    const cmsCIEXYZ *white = cmsReadTag(profile, cmsSigMediaWhitePointTag);
    const cmsCIEXYZ *d50 = cmsD50_XYZ();
    gboolean valid = cmsGetColorSpace(profile) == cmsSigGrayData &&
        cmsGetDeviceClass(profile) == cmsSigDisplayClass && cmsGetPCS(profile) == cmsSigXYZData && curve && cmsIsToneCurveLinear(curve) && white &&
        fabs(white->X - d50->X) < 0.0001 && fabs(white->Y - d50->Y) < 0.0001 &&
        fabs(white->Z - d50->Z) < 0.0001 &&
        !cmsIsTag(profile, cmsSigAToB0Tag) && !cmsIsTag(profile, cmsSigAToB1Tag) &&
        !cmsIsTag(profile, cmsSigAToB2Tag) && !cmsIsTag(profile, cmsSigDToB0Tag) &&
        !cmsIsTag(profile, cmsSigDToB1Tag) && !cmsIsTag(profile, cmsSigDToB2Tag) &&
        !cmsIsTag(profile, cmsSigDToB3Tag);
    cmsCloseProfile(profile);
    return valid;
}

/** Generates a color-transformed libvips image region in bounded rows. */
static int linear_generate(VipsRegion *out, void *sequence, void *a, void *b, gboolean *stop)
{
    (void)a;
    (void)stop;
    VipsRegion *in = sequence;
    LinearContext *ctx = b;
    VipsRect area = out->valid;
    if (vips_region_prepare(in, &area)) {
        return -1;
    }
    int bands = out->im->Bands;
    for (int y = area.top; y < VIPS_RECT_BOTTOM(&area); y++) {
        const float *src = (const float *)VIPS_REGION_ADDR(in, area.left, y);
        float *dst = (float *)VIPS_REGION_ADDR(out, area.left, y);
        if (ctx->hdr_transform) {
            gboolean converted = ctx->material_channels ?
                image_hdr_icc_transform_apply_device(ctx->hdr_transform, src, dst,
                    area.width, ctx->material_channels, ctx->material_alpha,
                    ctx->divisor, ctx->alpha) :
                image_hdr_icc_transform_apply(ctx->hdr_transform, src, dst,
                    area.width, bands, ctx->divisor, ctx->alpha);
            if (!converted) {
                vips_error("ImageKit", "%s", "Invalid HDR ICC LUT sample");
                return -1;
            }
            continue;
        }
        if (ctx->transform) {
            cmsDoTransform(ctx->transform, src, dst, area.width);
            if (ctx->luminance_scale != 1) {
                for (int x = 0; x < area.width; x++) {
                    for (int c = 0; c < 3; c++) {
                        dst[x * bands + c] *= ctx->luminance_scale;
                    }
                }
            }
            continue;
        }
        for (int x = 0; x < area.width; x++, src += bands, dst += bands) {
            double rgb[3];
            for (int c = 0; c < 3; c++) {
                double value = src[c] / ctx->divisor;
                rgb[c] = ctx->transfer == 16   ? image_codec_pq_to_linear(value) / IMAGE_WORKING_WHITE_NITS
                         : ctx->transfer == 18 ? image_codec_hlg_to_linear(CLAMP(value, 0, 1))
                         : image_codec_sdr_transfer_decode(value, ctx->transfer);
            }
            if (ctx->transfer == 18) {
                double ootf;
                if (ctx->custom_matrix) {
                    double light = 0;
                    for (int c = 0; c < 3; c++) {
                        light += ctx->matrix.luminance[c] * rgb[c];
                    }
                    double gamma = ctx->custom_hlg ? ctx->hlg_gamma : 1.2;
                    double peak = ctx->custom_hlg ? ctx->hlg_peak_nits : 1000;
                    ootf = (gamma == 1 ? 1 : pow(fmax(0, light), gamma - 1)) * peak / IMAGE_WORKING_WHITE_NITS;
                } else if (ctx->custom_hlg) {
                    if (!image_codec_hlg_display_scale_configured(rgb, ctx->primaries,
                            ctx->hlg_peak_nits, ctx->hlg_gamma, &ootf)) {
                        vips_error("ImageKit", "%s", "Invalid HLG display sample");
                        return -1;
                    }
                } else {
                    ootf = image_codec_hlg_display_scale(rgb, ctx->primaries);
                }
                for (int c = 0; c < 3; c++) {
                    rgb[c] *= ootf;
                }
            }
            if (ctx->custom_matrix) {
                for (int row = 0; row < 3; row++) {
                    double value = 0;
                    for (int channel = 0; channel < 3; channel++) {
                        value += ctx->matrix.rgb[row][channel] * rgb[channel];
                    }
                    dst[row] = value;
                }
            } else if (ctx->primaries == 9) {
                dst[0] = 1.660491 * rgb[0] - .587641 * rgb[1] - .072850 * rgb[2];
                dst[1] = -.124550 * rgb[0] + 1.132900 * rgb[1] - .008349 * rgb[2];
                dst[2] = -.018151 * rgb[0] - .100579 * rgb[1] + 1.118730 * rgb[2];
            } else if (ctx->primaries == 12) {
                dst[0] = 1.224745 * rgb[0] - .224904 * rgb[1];
                dst[1] = -.042058 * rgb[0] + 1.042081 * rgb[1];
                dst[2] = -.019642 * rgb[0] - .078655 * rgb[1] + 1.098537 * rgb[2];
            } else {
                for (int c = 0; c < 3; c++) {
                    dst[c] = rgb[c];
                }
            }
            for (int c = 0; c < 3; c++) {
                dst[c] *= ctx->luminance_scale;
            }
            if (bands == 4) {
                dst[3] = src[3] / ctx->alpha;
            }
        }
    }
    return 0;
}

/** Converts samples using the legacy or explicitly configured HLG display contract. */
static VipsImage *to_linear(VipsImage *image, gboolean custom_hlg, double peak_nits,
                            double gamma, GError **error)
{
    if (custom_hlg) {
        if (!image_codec_hlg_resolve_gamma(peak_nits, gamma, &gamma)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Invalid HLG reference-display gamma");
            return NULL;
        }
        int transfer = 0;
        int primaries = 0;
        double black[3] = {0};
        double scale;
        if (vips_image_get_typeof(image, "majoris-image-working-linear") ||
            !vips_image_get_typeof(image, "majoris-image-transfer") ||
            vips_image_get_int(image, "majoris-image-transfer", &transfer) || transfer != 18 ||
            vips_image_get_int(image, "majoris-image-primaries", &primaries) ||
            !image_codec_hlg_display_scale_configured(black, primaries == 2 ? 1 : primaries,
                                                      peak_nits, gamma, &scale)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Configured HLG display requires original supported HLG samples");
            return NULL;
        }
    }
    if (vips_image_get_typeof(image, "majoris-image-working-linear")) {
        return g_object_ref(image);
    }
    VipsImage *rgb = NULL;
    VipsImage *floating = NULL;
    VipsImage *out = NULL;
    cmsHTRANSFORM transform = NULL;
    ImageHdrIccTransform *hdr_transform = NULL;
    int transfer = 0;
    int primaries = 1;
    gboolean encoded = vips_image_get_typeof(image, "majoris-image-transfer") != 0;
    gboolean reference_srgb = !encoded && (image->BandFmt == VIPS_FORMAT_UCHAR ||
        image->BandFmt == VIPS_FORMAT_USHORT) && (image->Bands == 3 || image->Bands == 4) &&
        vips_image_get_typeof(image, VIPS_META_ICC_NAME) && is_reference_srgb(image);
    ImageHdrIccMatrix matrix = {0};
    gboolean custom_matrix = FALSE;
    int material_channels = 0;
    gboolean material_alpha = FALSE;
    if (vips_image_get_typeof(image, "majoris-image-icc-material-channels") &&
        (vips_image_get_int(image, "majoris-image-icc-material-channels", &material_channels) ||
         (material_channels < 1 || material_channels > (int)IMAGE_HDR_MAX_DEVICE_CHANNELS))) {
        vips_error("ImageKit", "%s", "Invalid material device channel declaration");
        goto fail;
    }
    double max = image->BandFmt == VIPS_FORMAT_USHORT  ? 65535.0
                 : image->BandFmt == VIPS_FORMAT_UCHAR ? 255.0
                                                       : 1.0;
    if (!encoded && !material_channels && vips_image_get_typeof(image, VIPS_META_ICC_NAME)) {
        const void *profile = NULL;
        size_t size = 0;
        if (!vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &size) &&
            size >= 132 && ((const unsigned char *)profile)[8] == 5) {
            vips_error("ImageKit", "%s", "Unsupported unannotated ICC.2 profile");
            goto fail;
        }
    }
    if (material_channels) {
        const void *profile = NULL;
        size_t profile_size = 0;
        unsigned inputs;
        double reference_nits;
        int alpha = 0;
        if (vips_image_get_int(image, "majoris-image-icc-material-alpha", &alpha) ||
            (alpha != 0 && alpha != 1)) {
            vips_error("ImageKit", "%s", "Invalid material alpha declaration");
            goto fail;
        }
        material_alpha = alpha != 0;
        if (encoded || image->Bands != material_channels + material_alpha ||
            (image->BandFmt != VIPS_FORMAT_UCHAR && image->BandFmt != VIPS_FORMAT_USHORT) ||
            vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &profile_size)) {
            vips_error("ImageKit", "%s", "Original material device samples are unavailable");
            goto fail;
        }
        hdr_transform = image_hdr_icc_transform_new_material(profile, profile_size,
            &inputs, &reference_nits);
        if (!hdr_transform || inputs != (unsigned)material_channels) {
            vips_error("ImageKit", "%s", "Invalid material visualization transform");
            goto fail;
        }
        rgb = g_object_ref(image);
    } else if (encoded) {
        if (vips_image_get_int(image, "majoris-image-transfer", &transfer) ||
            vips_image_get_int(image, "majoris-image-primaries", &primaries)) {
            goto fail;
        }
        if ((transfer != 16 && transfer != 18 &&
             !isfinite(image_codec_sdr_transfer_decode(.5, transfer))) ||
            (primaries != 1 && primaries != 9 && primaries != 12 && primaries != 2) ||
            (primaries == 2 && transfer != 16 && transfer != 18)) {
            vips_error("ImageKit", "%s", "Unsupported encoded transfer or primaries");
            goto fail;
        }
        if (!custom_hlg && transfer == 18 && primaries != 2 &&
            vips_image_get_typeof(image, "majoris-image-hlg-source-peak")) {
            if (vips_image_get_double(image, "majoris-image-hlg-source-peak", &peak_nits) ||
                !image_codec_hlg_resolve_gamma(peak_nits, 0, &gamma)) {
                vips_error("ImageKit", "%s", "Unsupported source HLG display peak");
                goto fail;
            }
            custom_hlg = TRUE;
        }
        if ((transfer == 16 || transfer == 18) &&
            (primaries == 2 || vips_image_get_typeof(image, "majoris-image-icc-lut"))) {
            const void *profile = NULL;
            size_t profile_size = 0;
            if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &profile_size)) {
                goto fail;
            }
            int lut = image_hdr_icc_profile_lut(profile, profile_size);
            if (primaries == 2) {
                custom_matrix = image_codec_hdr_icc_matrix(profile, profile_size, transfer,
                    &matrix);
            }
            if (lut == 1 || (primaries == 2 && !custom_matrix)) {
                hdr_transform = image_hdr_icc_transform_new(profile, profile_size, transfer);
                if (!hdr_transform || (custom_hlg &&
                    !image_hdr_icc_transform_configure_hlg(hdr_transform, peak_nits, gamma))) {
                    vips_error("ImageKit", "%s", "Unsupported HDR ICC colorimetric transform");
                    goto fail;
                }
                custom_matrix = FALSE;
            } else if (lut < 0 && primaries == 2) {
                goto fail;
            }
        }
        if (image->Bands == 1 || image->Bands == 2) {
            g_autoptr(VipsImage) gray = NULL;
            g_autoptr(VipsImage) alpha = NULL;
            g_autoptr(VipsImage) neutral = NULL;
            if (vips_extract_band(image, &gray, 0, NULL)) {
                goto fail;
            }
            VipsImage *channels[] = {gray, gray, gray};
            if (vips_bandjoin(channels, &neutral, 3, NULL)) {
                goto fail;
            }
            if (image->Bands == 2) {
                if (vips_extract_band(image, &alpha, 1, NULL) ||
                    vips_bandjoin2(neutral, alpha, &rgb, NULL)) {
                    goto fail;
                }
            } else {
                rgb = g_steal_pointer(&neutral);
            }
        } else {
            rgb = g_object_ref(image);
        }
    } else if (vips_image_get_typeof(image, VIPS_META_ICC_NAME) &&
               (image->BandFmt == VIPS_FORMAT_FLOAT || image->BandFmt == VIPS_FORMAT_DOUBLE) &&
               (image->Bands == 1 || image->Bands == 2) && is_linear_gray_profile(image)) {
        g_autoptr(VipsImage) gray = NULL;
        g_autoptr(VipsImage) alpha = NULL;
        g_autoptr(VipsImage) neutral = NULL;
        if (vips_extract_band(image, &gray, 0, NULL)) {
            goto fail;
        }
        VipsImage *channels[] = {gray, gray, gray};
        if (vips_bandjoin(channels, &neutral, 3, NULL)) {
            goto fail;
        }
        if (image->Bands == 2) {
            if (vips_extract_band(image, &alpha, 1, NULL) ||
                vips_bandjoin2(neutral, alpha, &rgb, NULL)) {
                goto fail;
            }
        } else {
            rgb = g_steal_pointer(&neutral);
        }
    } else if (!reference_srgb && vips_image_get_typeof(image, VIPS_META_ICC_NAME) &&
               (image->BandFmt == VIPS_FORMAT_FLOAT || image->BandFmt == VIPS_FORMAT_DOUBLE ||
                image->BandFmt == VIPS_FORMAT_USHORT) &&
               (image->Bands == 3 || image->Bands == 4) && rgb_profile(image)) {
        transform = float_profile_transform(image);
        if (!transform) {
            vips_error("ImageKit", "%s", "Invalid floating-point RGB profile");
            goto fail;
        }
        // Normalize high-precision integer RGBA once, including straight alpha.
        // The float CMM preserves precision and avoids a second XYZ conversion.
        if (image->BandFmt == VIPS_FORMAT_USHORT) {
            if (vips_linear1(image, &rgb, 1.0 / 65535.0, 0, NULL)) {
                goto fail;
            }
        } else {
            rgb = g_object_ref(image);
        }
    } else {
        g_autoptr(VipsImage) color = NULL;
        g_autoptr(VipsImage) alpha = NULL;
        g_autoptr(VipsImage) pcs = NULL;
        g_autoptr(VipsImage) linear = NULL;
        if (vips_image_hasalpha(image) &&
            (vips_extract_band(image, &color, 0, "n", image->Bands - 1, NULL) ||
             vips_extract_band(image, &alpha, image->Bands - 1, NULL))) {
            goto fail;
        }
        VipsImage *input = color ? color : image;
        if (vips_image_get_typeof(input, VIPS_META_ICC_NAME) && !reference_srgb) {
            if (vips_icc_import(input, &pcs, "embedded", TRUE, "pcs", VIPS_PCS_XYZ,
                                "black_point_compensation", TRUE, NULL)) {
                goto fail;
            }
            input = pcs;
        }
        if (vips_colourspace(input, &linear, VIPS_INTERPRETATION_scRGB, NULL)) {
            goto fail;
        }
        // The color conversion can normalize or clamp extra bands. Preserve
        // the original straight alpha so the generator normalizes it once.
        if (alpha) {
            if (vips_bandjoin2(linear, alpha, &rgb, NULL)) {
                goto fail;
            }
        } else {
            rgb = g_steal_pointer(&linear);
        }
    }
    if (vips_cast(rgb, &floating, VIPS_FORMAT_FLOAT, NULL)) {
        goto fail;
    }
    if (!material_channels && floating->Bands != 3 && floating->Bands != 4) {
        vips_error("ImageKit", "%s", "Expected RGB or RGBA color data");
        goto fail;
    }
    out = vips_image_new();
    if (vips_image_pipelinev(out, VIPS_DEMAND_STYLE_THINSTRIP, floating, NULL)) {
        goto fail;
    }
    out->BandFmt = VIPS_FORMAT_FLOAT;
    out->Type = VIPS_INTERPRETATION_scRGB;
    if (material_channels) {
        out->Bands = 3 + material_alpha;
    }
    LinearContext *ctx = g_new0(LinearContext, 1);
    ctx->custom_matrix = custom_matrix;
    ctx->matrix = matrix;
    ctx->transfer = transfer;
    ctx->primaries = primaries;
    ctx->divisor = encoded || material_channels ? max : 1.0;
    ctx->material_channels = (unsigned)material_channels;
    ctx->material_alpha = material_alpha;
    ctx->alpha = max;
    ctx->luminance_scale = 1;
    ctx->custom_hlg = custom_hlg;
    ctx->hlg_peak_nits = peak_nits;
    ctx->hlg_gamma = gamma;
    double white_nits = IMAGE_WORKING_WHITE_NITS;
    if (vips_image_get_typeof(image, "majoris-image-linear-white-nits") &&
        !vips_image_get_double(image, "majoris-image-linear-white-nits", &white_nits)) {
        ctx->luminance_scale = white_nits / IMAGE_WORKING_WHITE_NITS;
    }
    int code_max = 0;
    if (encoded && vips_image_get_typeof(image, "majoris-image-code-max") &&
        !vips_image_get_int(image, "majoris-image-code-max", &code_max) && code_max > 0) {
        ctx->divisor = code_max;
    }
    ctx->transform = transform;
    transform = NULL;
    ctx->hdr_transform = hdr_transform;
    hdr_transform = NULL;
    g_object_set_data_full(G_OBJECT(out), "majoris-image-linear-context", ctx, free_context);
    // The generator's input must outlive every lazy region request, including
    // when the libvips operation cache is disabled or evicts the cast operation.
    g_object_set_data_full(G_OBJECT(out), "majoris-image-linear-input", g_object_ref(floating),
                           g_object_unref);
    // An authoritative CICP signal, not a conflicting ICC blob, defines these samples.
    if (!encoded &&
        vips_image_get_typeof(image, VIPS_META_ICC_NAME)) {
        const void *profile;
        size_t size;
        if (!vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &size)) {
            vips_image_set_blob_copy(out, "majoris-image-source-icc", profile, size);
        }
    }
    vips_image_remove(out, VIPS_META_ICC_NAME);
    vips_image_remove(out, "majoris-image-transfer");
    vips_image_remove(out, "majoris-image-primaries");
    vips_image_set_int(out, "majoris-image-working-linear", 1);
    if (encoded) {
        vips_image_set_int(out, "majoris-image-source-transfer", transfer);
        vips_image_set_int(out, "majoris-image-source-primaries", primaries);
    }
    if (vips_image_generate(out, vips_start_one, linear_generate, vips_stop_one, floating, ctx)) {
        goto fail;
    }
    g_object_unref(rgb);
    g_object_unref(floating);
    return out;
fail:
    image_hdr_icc_transform_free(hdr_transform);
    if (transform) {
        cmsDeleteTransform(transform);
    }
    g_clear_object(&rgb);
    g_clear_object(&floating);
    g_clear_object(&out);
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
    vips_error_clear();
    return NULL;
}

/** Converts pixels with the legacy 1000-nit HLG reference display. */
VipsImage *image_codec_to_linear(VipsImage *image, GError **error)
{
    return to_linear(image, FALSE, 1000, 1.2, error);
}

/** Converts original HLG pixels using explicit reference-display parameters. */
VipsImage *image_codec_to_linear_hlg(VipsImage *image, double peak_nits, double gamma,
                                     GError **error)
{
    return to_linear(image, TRUE, peak_nits, gamma, error);
}

/** Holds the immutable destination gamut and tone policy for lazy evaluation. */
typedef struct {
    int mode;
    int primaries;
    gboolean custom;
    gboolean defer_gamut;
    ImageHdrIccMatrix matrix;
    double inverse[3][3];
} ToneMapContext;

/** Maps in the resolved destination space, returning unclipped working samples. */
static gboolean tone_map_sample(const ToneMapContext *policy, const double rgb[3],
                                 double working[3])
{
    if (policy->defer_gamut) {
        return image_codec_tone_map_unbounded_rgb(rgb, policy->mode, working);
    }
    if (!policy->custom) {
        return image_codec_tone_map_working_rgb(rgb, policy->primaries, policy->mode, working);
    }
    double target[3];
    double mapped[3];
    if (!image_codec_hdr_apply_matrix(policy->inverse, rgb, target)) {
        return FALSE;
    }
    const double *weights = policy->matrix.luminance;
    double luminance = fmax(0, weights[0] * target[0] + weights[1] * target[1] +
        weights[2] * target[2]);
    double peak = fmax(target[0], fmax(target[1], target[2]));
    // Keep destination primaries saturated when the tone curve would put their peak above one.
    double headroom = image_codec_tone_placement(policy->mode) * (peak - luminance);
    if (headroom > 1) {
        for (unsigned channel = 0; channel < 3; channel++) {
            target[channel] /= headroom;
        }
    }
    return image_codec_tone_map_weighted_rgb(target, weights, policy->mode, mapped) &&
        image_codec_hdr_apply_matrix(policy->matrix.rgb, mapped, working);
}

/** Evaluates SDR output on demand using the same bounded kernel as GTK presentation. */
static int tone_map_generate(VipsRegion *output, void *sequence, void *input,
                             void *context, gboolean *stop)
{
    (void)input;
    (void)stop;
    VipsRegion *source = sequence;
    const ToneMapContext *policy = context;
    VipsRect area = output->valid;
    if (vips_region_prepare(source, &area)) {
        return -1;
    }
    const int bands = output->im->Bands;
    for (int y = area.top; y < VIPS_RECT_BOTTOM(&area); y++) {
        const float *src = (const float *)VIPS_REGION_ADDR(source, area.left, y);
        float *dst = (float *)VIPS_REGION_ADDR(output, area.left, y);
        for (int x = 0; x < area.width; x++, src += bands, dst += bands) {
            const double rgb[] = {src[0], src[1], src[2]};
            double working[3];
            if (!tone_map_sample(policy, rgb, working)) {
                vips_error("ImageKit", "%s", "Invalid HDR tone-mapping sample");
                return -1;
            }
            for (int channel = 0; channel < 3; channel++) {
                dst[channel] = (float)working[channel];
            }
            if (bands == 4) {
                dst[3] = src[3];
            }
        }
    }
    return 0;
}

/** Creates a lazy SDR image without modifying the source or its straight alpha. */
static VipsImage *tone_map_image(VipsImage *image, int mode, int primaries,
                                 const ImageHdrIccMatrix *matrix, gboolean defer_gamut,
                                 GError **error)
{
    if (!image || mode < 0 || mode > 2 ||
        (!defer_gamut && !matrix && primaries != 1 && primaries != 9 && primaries != 12)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid tone-mapping input or mode");
        return NULL;
    }
    g_autoptr(VipsImage) linear = image_codec_to_linear(image, error);
    if (!linear) {
        return NULL;
    }
    if (linear->BandFmt != VIPS_FORMAT_FLOAT || (linear->Bands != 3 && linear->Bands != 4)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Expected float32 RGB or RGBA working samples");
        return NULL;
    }
    g_autofree ToneMapContext *policy = g_try_new0(ToneMapContext, 1);
    if (!policy) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Cannot allocate tone-mapping policy");
        return NULL;
    }
    policy->mode = mode;
    policy->primaries = primaries;
    policy->defer_gamut = defer_gamut;
    if (matrix) {
        double total = 0;
        for (unsigned channel = 0; channel < 3; channel++) {
            double weight = matrix->luminance[channel];
            if (!isfinite(weight) || fabs(weight) > 8) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                    "Invalid destination ICC luminance weights");
                return NULL;
            }
            total += weight;
        }
        if (fabs(total - 1) > 0.000001) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Destination ICC luminance weights are not normalized");
            return NULL;
        }
        policy->matrix = *matrix;
        policy->custom = TRUE;
        if (!image_codec_hdr_invert_matrix(matrix->rgb, policy->inverse)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Destination ICC colorants are not invertible");
            return NULL;
        }
    }
    g_autoptr(VipsImage) result = vips_image_new();
    if (vips_image_pipelinev(result, VIPS_DEMAND_STYLE_THINSTRIP, linear, NULL)) {
        goto fail;
    }
    result->Type = VIPS_INTERPRETATION_scRGB;
    g_object_set_data_full(G_OBJECT(result), "imagekit-tone-map-input", g_object_ref(linear),
                           g_object_unref);
    vips_image_set_int(result, "majoris-image-working-linear", 1);
    vips_image_set_int(result, "majoris-image-tone-mapped", 1);
    vips_image_set_int(result, "majoris-image-hdr", 0);
    ToneMapContext *context = policy;
    g_object_set_data_full(G_OBJECT(result), "imagekit-tone-map-policy",
                           g_steal_pointer(&policy), g_free);
    if (vips_image_generate(result, vips_start_one, tone_map_generate, vips_stop_one,
                            linear, context)) {
        goto fail;
    }
    return g_steal_pointer(&result);
fail:
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Cannot prepare SDR image: %s",
                vips_error_buffer());
    vips_error_clear();
    return NULL;
}

/** Uses the established CICP destination gamut. */
VipsImage *image_codec_tone_map_for_primaries(VipsImage *image, int mode, int primaries,
                                             GError **error)
{
    return tone_map_image(image, mode, primaries, NULL, FALSE, error);
}

/** Uses validated ICC matrix colorants without altering the working pixel contract. */
VipsImage *image_codec_tone_map_for_matrix(VipsImage *image, int mode,
                                          const ImageHdrIccMatrix *matrix, GError **error)
{
    if (!matrix) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Missing destination ICC colorants");
        return NULL;
    }
    return tone_map_image(image, mode, 0, matrix, FALSE, error);
}

/** Places luminance before an actual destination ICC LUT performs gamut conversion. */
VipsImage *image_codec_tone_map_for_lut(VipsImage *image, int mode, GError **error)
{
    return tone_map_image(image, mode, 0, NULL, TRUE, error);
}

/** Preserves the existing sRGB preview and thumbnail tone-mapping contract. */
VipsImage *image_codec_tone_map(VipsImage *image, int mode, GError **error)
{
    return image_codec_tone_map_for_primaries(image, mode, 1, error);
}
