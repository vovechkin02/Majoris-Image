#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <jxl/decode.h>
#include <jxl/encode.h>

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
#include <jxl/compressed_icc.h>
#include <jxl/gain_map.h>
#include <lcms2.h>
#endif

#include "bridge.h"
#include "gain-map.h"
#include "hdr-icc-matrix.h"
#include "hdr-icc-pair.h"
#include "hdr-icc-transform.h"
#include "hdr-transfer.h"
#include "icc-decode-budget.h"
#include "jxl-gain-box.h"

#define MAX_GAIN_MAP_PIXELS 16777216u
#define MAX_GAIN_MAP_BYTES 268435456u
#define MAX_GAIN_MAP_EDGE 32768u
#define MAX_AUTHOR_RASTER_BYTES (160u * 1024u * 1024u)
#define MAX_ALT_ICC_BYTES (16u * 1024u * 1024u)
#define ALT_ICC_ALLOCATION_BYTES (64u * 1024u * 1024u)

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
/** Owns decoded original integer samples and their structured color description. */
typedef struct {
    JxlBasicInfo info;
    JxlColorEncoding color;
    unsigned channels;
    uint16_t *pixels;
    uint8_t *icc;
    size_t icc_size;
} GainMapRaster;

/** Releases raster storage allocated by a bounded JPEG XL decode. */
static void clear_raster(GainMapRaster *raster)
{
    g_clear_pointer(&raster->pixels, g_free);
    g_clear_pointer(&raster->icc, g_free);
    raster->icc_size = 0;
}

#endif

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
/** Checks the original-sample raster contract before allocating output storage. */
static gboolean valid_raster(const JxlBasicInfo *info, gboolean gain_map)
{
    return !info->have_animation && info->uses_original_profile &&
        info->orientation == JXL_ORIENT_IDENTITY && !info->alpha_premultiplied &&
        info->xsize > 0 && info->ysize > 0 && info->xsize <= MAX_GAIN_MAP_EDGE &&
        info->ysize <= MAX_GAIN_MAP_EDGE &&
        (uint64_t)info->xsize * info->ysize <= MAX_GAIN_MAP_PIXELS &&
        info->bits_per_sample >= 8 && info->bits_per_sample <= 16 &&
        !info->exponent_bits_per_sample && !info->alpha_exponent_bits &&
        info->alpha_bits <= 16 &&
        (info->num_color_channels == 3 || (gain_map && info->num_color_channels == 1)) &&
        info->num_extra_channels == (info->alpha_bits ? 1u : 0u) &&
        (!gain_map || !info->num_extra_channels);
}

/** Decodes one original integer raster; gain-map samples never undergo color conversion. */
static gboolean decode_raster(const uint8_t *data, size_t length, gboolean gain_map,
                              GainMapRaster *raster)
{
    if (!data || !length || length > MAX_GAIN_MAP_BYTES ||
        (gain_map && (length < 2 || data[0] != 0xff || data[1] != 0x0a))) {
        return FALSE;
    }
    JxlDecoder *decoder = JxlDecoderCreate(NULL);
    gboolean success = FALSE;
    gboolean ready = FALSE;
    gboolean decoded = FALSE;
    JxlPixelFormat format = {0, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    if (!decoder || JxlDecoderSetKeepOrientation(decoder, JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING |
                                  JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(decoder, data, length) != JXL_DEC_SUCCESS) {
        goto done;
    }
    JxlDecoderCloseInput(decoder);
    for (;;) {
        JxlDecoderStatus status = JxlDecoderProcessInput(decoder);
        if (status == JXL_DEC_BASIC_INFO) {
            if (JxlDecoderGetBasicInfo(decoder, &raster->info) != JXL_DEC_SUCCESS ||
                !valid_raster(&raster->info, gain_map)) {
                break;
            }
            raster->channels = raster->info.num_color_channels +
                (raster->info.alpha_bits ? 1 : 0);
            format.num_channels = raster->channels;
        } else if (status == JXL_DEC_COLOR_ENCODING) {
            if (!gain_map && JxlDecoderGetColorAsEncodedProfile(decoder,
                JXL_COLOR_PROFILE_TARGET_DATA, &raster->color) != JXL_DEC_SUCCESS) {
                if (JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                        &raster->icc_size) != JXL_DEC_SUCCESS || !raster->icc_size ||
                    raster->icc_size > MAX_ALT_ICC_BYTES) {
                    break;
                }
                raster->icc = g_try_malloc(raster->icc_size);
                if (!raster->icc || JxlDecoderGetColorAsICCProfile(decoder,
                        JXL_COLOR_PROFILE_TARGET_DATA, raster->icc,
                        raster->icc_size) != JXL_DEC_SUCCESS) {
                    break;
                }
            }
            ready = TRUE;
        } else if (status == JXL_DEC_NEED_IMAGE_OUT_BUFFER && ready && !raster->pixels) {
            size_t bytes;
            size_t expected = (size_t)raster->info.xsize * raster->info.ysize *
                raster->channels * sizeof(uint16_t);
            if (JxlDecoderImageOutBufferSize(decoder, &format, &bytes) != JXL_DEC_SUCCESS ||
                bytes != expected) {
                break;
            }
            raster->pixels = g_try_malloc(bytes);
            if (!raster->pixels || JxlDecoderSetImageOutBuffer(decoder, &format, raster->pixels,
                                                             bytes) != JXL_DEC_SUCCESS) {
                break;
            }
        } else if (status == JXL_DEC_FULL_IMAGE && raster->pixels && !decoded) {
            decoded = TRUE;
        } else {
            success = status == JXL_DEC_SUCCESS && decoded;
            break;
        }
    }
done:
    if (decoder) {
        JxlDecoderDestroy(decoder);
    }
    if (!success) {
        clear_raster(raster);
    }
    return success;
}

/** Maps supported structured D65 color encodings to CICP RGB primaries. */
static int color_primaries(const JxlColorEncoding *color)
{
    if (color->color_space != JXL_COLOR_SPACE_RGB || color->white_point != JXL_WHITE_POINT_D65) {
        return 0;
    }
    if (color->primaries == JXL_PRIMARIES_SRGB) {
        return 1;
    }
    if (color->primaries == JXL_PRIMARIES_P3) {
        return 12;
    }
    return color->primaries == JXL_PRIMARIES_2100 ? 9 : 0;
}

/** Holds the validated alternate linear RGB math space, including custom colorants. */
typedef struct {
    int primaries;
    ImageHdrIccMatrix matrix;
    double inverse[3][3];
    char profile_digest[65];
    size_t profile_size;
} AlternateColor;

/** Recognizes a conventional RGB matrix-shaper profile with no CICP declaration.
 * Gain-map math uses linear colorants, not the encoded transfer curves.
 */
static gboolean resolve_matrix_profile(const uint8_t *profile, size_t size,
                                        AlternateColor *color)
{
    cmsHPROFILE handle = cmsOpenProfileFromMem(profile, (cmsUInt32Number)size);
    if (!handle) {
        return FALSE;
    }
    gboolean valid = cmsGetColorSpace(handle) == cmsSigRgbData &&
        !cmsIsTag(handle, (cmsTagSignature)0x63696370) && cmsIsMatrixShaper(handle);
    cmsCloseProfile(handle);
    return valid && image_codec_icc_linear_matrix(profile, size, false, &color->matrix) &&
        image_codec_hdr_invert_matrix(color->matrix.rgb, color->inverse);
}

/** Resolves a bounded compressed ICC with explicit CICP or linear matrix colorants. */
static gboolean resolve_alternate_color(const JxlGainMapBundle *bundle, AlternateColor *color)
{
    color->primaries = bundle->has_color_encoding ? color_primaries(&bundle->color_encoding) : 0;
    if (!bundle->alt_icc_size) {
        return !bundle->has_color_encoding || color->primaries != 0;
    }
    if (!bundle->alt_icc || bundle->alt_icc_size > MAX_ALT_ICC_BYTES) {
        return FALSE;
    }
    ImageIccDecodeBudget budget = {0, ALT_ICC_ALLOCATION_BYTES};
    JxlMemoryManager manager = {
        .opaque = &budget,
        .alloc = image_codec_icc_budget_allocate,
        .free = image_codec_icc_budget_free,
    };
    uint8_t *profile = NULL;
    size_t size = 0;
    int primaries = 0;
    int transfer = 0;
    gboolean valid = JxlICCProfileDecode(&manager, bundle->alt_icc, bundle->alt_icc_size,
                                         &profile, &size) && profile &&
        size >= 132 && size <= MAX_ALT_ICC_BYTES;
    if (valid) {
        int signaling = image_hdr_icc_profile_color(profile, size, &primaries, &transfer);
        if (signaling == 0 && !bundle->has_color_encoding) {
            valid = resolve_matrix_profile(profile, size, color);
            primaries = 2;
        } else {
            valid = signaling == 1;
        }
    }
    if (valid && bundle->has_color_encoding) {
        // Do not select between contradictory declarations of the alternate rendition.
        valid = color->primaries == primaries &&
            ((transfer == 16 && bundle->color_encoding.transfer_function ==
                                 JXL_TRANSFER_FUNCTION_PQ) ||
             (transfer == 18 && bundle->color_encoding.transfer_function ==
                                 JXL_TRANSFER_FUNCTION_HLG) ||
             (transfer == 13 && bundle->color_encoding.transfer_function ==
                                 JXL_TRANSFER_FUNCTION_SRGB) ||
             (transfer == 8 && bundle->color_encoding.transfer_function ==
                                JXL_TRANSFER_FUNCTION_LINEAR) ||
             (transfer == 1 && bundle->color_encoding.transfer_function ==
                                JXL_TRANSFER_FUNCTION_709));
    }
    if (valid && primaries == 2 && transfer != 0) {
        valid = image_codec_icc_linear_matrix(profile, size, transfer == 18, &color->matrix) &&
            image_codec_hdr_invert_matrix(color->matrix.rgb, color->inverse);
    }
    if (valid) {
        g_autofree char *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, profile, size);
        g_strlcpy(color->profile_digest, digest, sizeof(color->profile_digest));
        color->profile_size = size;
    }
    image_codec_icc_budget_free(&budget, profile);
    if (valid) {
        color->primaries = primaries;
    }
    return valid;
}

/** Resolves the embedded ICC base and its optional explicitly identified linear basis. */
static ImageHdrIccTransform *resolve_base_icc(const GainMapRaster *base,
    AlternateColor *basis, bool hdr)
{
    int primaries = 0, transfer = 0;
    int signaling = image_hdr_icc_signaling(base->icc, base->icc_size, &primaries, &transfer);
    if (signaling < 0 || ((signaling == 1) != hdr) ||
        image_hdr_icc_profile_lut(base->icc, base->icc_size) != 1) {
        return NULL;
    }
    int color = image_hdr_icc_profile_color(base->icc, base->icc_size, &primaries, &transfer);
    if (color < 0) {
        return NULL;
    }
    if (color == 1 && primaries != 2) {
        basis->primaries = primaries;
    } else if (color == 1 && image_codec_icc_linear_matrix(base->icc, base->icc_size,
            transfer == 18, &basis->matrix) &&
        image_codec_hdr_invert_matrix(basis->matrix.rgb, basis->inverse)) {
        basis->primaries = 2;
    }
    return signaling == 1 ? image_hdr_icc_transform_new(base->icc, base->icc_size, transfer) :
        image_hdr_icc_transform_new_sdr(base->icc, base->icc_size);
}

/** Converts encoded base samples to working RGB in bounded CMM batches. */
static bool decode_icc_base(const GainMapRaster *base, ImageHdrIccTransform *transform,
    float *pixels)
{
    enum { BATCH = 128 };
    float codes[BATCH * 4];
    size_t total = (size_t)base->info.xsize * base->info.ysize;
    for (size_t first = 0; first < total;) {
        size_t count = total - first < BATCH ? total - first : BATCH;
        for (size_t i = 0; i < count * base->channels; i++) {
            codes[i] = base->pixels[first * base->channels + i] / 65535.0f;
        }
        if (!image_hdr_icc_transform_apply(transform, codes, pixels + first * base->channels,
                count, base->channels, 1, 1)) {
            return false;
        }
        first += count;
    }
    return true;
}

/** Converts base linear samples into the selected gain-map math space. */
static gboolean convert_math_space(double rgb[3], int base_primaries, int math_primaries,
                                   const AlternateColor *alternate)
{
    if (math_primaries != 2) {
        return image_codec_hdr_convert_primaries(rgb, base_primaries, math_primaries, rgb);
    }
    return image_codec_hdr_convert_primaries(rgb, base_primaries, 1, rgb) &&
        image_codec_hdr_apply_matrix(alternate->inverse, rgb, rgb);
}

/** Converts original base codes into linear RGB in 203-nit reference-white units. */
static gboolean linear_base_pixel(const GainMapRaster *base, size_t offset, int primaries,
                                  double linear[3])
{
    for (unsigned channel = 0; channel < 3; channel++) {
        double code = base->pixels[offset + channel] / 65535.0;
        switch (base->color.transfer_function) {
        case JXL_TRANSFER_FUNCTION_LINEAR:
            linear[channel] = code;
            break;
        case JXL_TRANSFER_FUNCTION_SRGB:
            linear[channel] = code <= .04045 ? code / 12.92 : pow((code + .055) / 1.055, 2.4);
            break;
        case JXL_TRANSFER_FUNCTION_709:
            linear[channel] = code < .081 ? code / 4.5 : pow((code + .099) / 1.099, 1 / .45);
            break;
        case JXL_TRANSFER_FUNCTION_GAMMA:
            if (!isfinite(base->color.gamma) || base->color.gamma < .1 ||
                base->color.gamma > 10) {
                return FALSE;
            }
            linear[channel] = pow(code, 1 / base->color.gamma);
            break;
        case JXL_TRANSFER_FUNCTION_PQ:
            linear[channel] = image_codec_pq_to_linear(code) / IMAGE_WORKING_WHITE_NITS;
            break;
        case JXL_TRANSFER_FUNCTION_HLG:
            linear[channel] = image_codec_hlg_to_linear(code);
            break;
        default:
            return FALSE;
        }
    }
    if (base->color.transfer_function == JXL_TRANSFER_FUNCTION_HLG) {
        double scale;
        double peak_nits = base->info.intensity_target == 0 ? 1000 :
            base->info.intensity_target;
        if (!image_codec_hlg_display_scale_for_peak(linear, primaries, peak_nits, &scale)) {
            return FALSE;
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            linear[channel] *= scale;
        }
    }
    return TRUE;
}

/** Bilinearly samples a gain-map channel at a center-aligned base pixel. */
static double sample_gain(const GainMapRaster *map, unsigned channel, uint32_t x, uint32_t y,
                          uint32_t width, uint32_t height)
{
    double sx = CLAMP((x + .5) * map->info.xsize / width - .5, 0, map->info.xsize - 1.0);
    double sy = CLAMP((y + .5) * map->info.ysize / height - .5, 0, map->info.ysize - 1.0);
    uint32_t left = (uint32_t)sx;
    uint32_t top = (uint32_t)sy;
    uint32_t right = MIN(left + 1, map->info.xsize - 1);
    uint32_t bottom = MIN(top + 1, map->info.ysize - 1);
    size_t stride = (size_t)map->info.xsize * map->channels;
    double a = map->pixels[top * stride + (size_t)left * map->channels + channel];
    double b = map->pixels[top * stride + (size_t)right * map->channels + channel];
    double c = map->pixels[bottom * stride + (size_t)left * map->channels + channel];
    double d = map->pixels[bottom * stride + (size_t)right * map->channels + channel];
    double horizontal = sx - left;
    double vertical = sy - top;
    return ((a + (b - a) * horizontal) * (1 - vertical) +
            (c + (d - c) * horizontal) * vertical) / 65535.0;
}

/** Selects the higher-headroom rendition, applying gain in the declared linear RGB space. */
static VipsImage *reconstruct(const GainMapRaster *base, const GainMapRaster *map,
                              const ImageGainMapMetadata *metadata, int base_primaries,
                              int math_primaries, const AlternateColor *alternate,
                              ImageHdrIccTransform *transform,
                              const ImageIccPairProfile *matrix_profile, GError **error)
{
    if (map->channels != metadata->channels) {
        return NULL;
    }
    double headroom = fmax(metadata->base_headroom, metadata->alternate_headroom);
    gboolean use_base = metadata->base_headroom > metadata->alternate_headroom;
    bool converted = transform || matrix_profile;
    int primaries = use_base ? (converted ? 1 : base_primaries) : math_primaries;
    size_t count = (size_t)base->info.xsize * base->info.ysize * base->channels;
    float *pixels = g_try_malloc_n(count, sizeof(float));
    if (!pixels) {
        return NULL;
    }
    if (transform && !decode_icc_base(base, transform, pixels)) {
        g_free(pixels);
        return NULL;
    }
    for (uint32_t y = 0; y < base->info.ysize; y++) {
        for (uint32_t x = 0; x < base->info.xsize; x++) {
            size_t offset = ((size_t)y * base->info.xsize + x) * base->channels;
            double linear[3];
            double gain[3];
            double output[3];
            if (matrix_profile) {
                if (!image_icc_pair_decode(matrix_profile, base->pixels + offset, linear) ||
                    !image_codec_hdr_apply_matrix(matrix_profile->matrix.rgb, linear, linear)) {
                    g_free(pixels);
                    return NULL;
                }
                if (use_base) {
                    for (unsigned c = 0; c < 3; c++) {
                        pixels[offset + c] = (float)linear[c];
                    }
                    if (base->channels == 4) {
                        pixels[offset + 3] = base->pixels[offset + 3] / 65535.0f;
                    }
                    continue;
                }
            } else if (transform) {
                for (unsigned channel = 0; channel < 3; channel++) {
                    linear[channel] = pixels[offset + channel];
                }
                // At base headroom the decoded base is already the requested rendition.
                if (use_base) {
                    continue;
                }
            }
            if ((!converted && !linear_base_pixel(base, offset, base_primaries, linear)) ||
                !convert_math_space(linear, converted ? 1 : base_primaries, primaries, alternate)) {
                g_free(pixels);
                return NULL;
            }
            for (unsigned channel = 0; channel < 3; channel++) {
                // Suppress matrix rounding noise only; out-of-gamut negative values fail.
                if (linear[channel] < 0 && linear[channel] >= -0.000001) {
                    linear[channel] = 0;
                }
                gain[channel] = sample_gain(map, map->channels == 1 ? 0 : channel,
                    x, y, base->info.xsize, base->info.ysize);
            }
            if (!image_codec_gain_map_apply(metadata, linear, gain, headroom, output)) {
                g_free(pixels);
                return NULL;
            }
            if (primaries == 2 &&
                !image_codec_hdr_apply_matrix(alternate->matrix.rgb, output, output)) {
                g_free(pixels);
                return NULL;
            }
            for (unsigned channel = 0; channel < 3; channel++) {
                pixels[offset + channel] = (float)output[channel];
            }
            if (base->channels == 4) {
                pixels[offset + 3] = base->pixels[offset + 3] / 65535.0f;
            }
        }
    }
    g_autoptr(VipsImage) image = vips_image_new_from_memory(pixels, count * sizeof(float),
        base->info.xsize, base->info.ysize, base->channels, VIPS_FORMAT_FLOAT);
    if (!image) {
        g_free(pixels);
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(image), "jxl-gain-map-pixels", pixels, g_free);
    image->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(image, "majoris-image-primaries", primaries == 2 ? 1 : primaries);
    vips_image_set_int(image, "majoris-image-transfer", 8);
    VipsImage *working = image_codec_to_linear(image, error);
    if (working) {
        vips_image_set_int(working, "majoris-image-gain-map", 1);
        vips_image_set_int(working, "majoris-image-hdr", 1);
        vips_image_set_int(working, "majoris-image-bit-depth", base->info.bits_per_sample);
        vips_image_set_double(working, "majoris-image-gainmap-capacity-min",
                              exp2(fmin(metadata->base_headroom, metadata->alternate_headroom)));
        vips_image_set_double(working, "majoris-image-gainmap-capacity-max", exp2(headroom));
        vips_image_set_double(working, "majoris-image-gainmap-gamma", metadata->gamma[0]);
        vips_image_set_string(working, "vips-loader", "jxl-gain-map-native");
    }
    return working;
}

#endif

/** Reports whether the linked JPEG XL library exposes gain-map bundle operations. */
gboolean image_codec_jxl_gain_map_available(void)
{
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
    return TRUE;
#else
    return FALSE;
#endif
}

/** Reads a JPEG XL gain map or explicitly fails an unsupported gain-map container. */
VipsImage *image_codec_jxl_gain_map_read(const char *path, GError **error)
{
    g_autoptr(GMappedFile) mapping = g_mapped_file_new(path, FALSE, error);
    if (!mapping) {
        return NULL;
    }
    const uint8_t *data = (const uint8_t *)g_mapped_file_get_contents(mapping);
    size_t length = g_mapped_file_get_length(mapping);
    const uint8_t *payload = NULL;
    size_t payload_size = 0;
    uint8_t *owned = NULL;
    int found = image_codec_jxl_gain_box(data, length, &payload, &payload_size, &owned);
    if (!found) {
        return NULL;
    }
#ifndef IMAGE_CODEC_JXL_GAIN_MAP
    g_free(owned);
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "JPEG XL gain-map bundle API is unavailable");
    return NULL;
#else
    JxlGainMapBundle bundle = {0};
    ImageGainMapMetadata metadata;
    GainMapRaster base = {0};
    GainMapRaster map = {0};
    size_t consumed = 0;
    VipsImage *result = NULL;
    ImageHdrIccTransform *transform = NULL;
    ImageIccPairProfile matrix_profile = {0};
    if (found < 0 || length > MAX_GAIN_MAP_BYTES ||
        !JxlGainMapReadBundle(&bundle, payload, payload_size, &consumed) ||
        consumed != payload_size || bundle.jhgm_version != 0 ||
        !image_codec_gain_map_parse(bundle.gain_map_metadata, bundle.gain_map_metadata_size,
                                    &metadata) ||
        !decode_raster(data, length, FALSE, &base) ||
        !decode_raster(bundle.gain_map, bundle.gain_map_size, TRUE, &map)) {
        goto done;
    }
    int primaries = color_primaries(&base.color);
    AlternateColor alternate = {0}, basis = {0};
    if (!resolve_alternate_color(&bundle, &alternate)) {
        goto done;
    }
    if (base.icc) {
        int lut = image_hdr_icc_profile_lut(base.icc, base.icc_size);
        if (lut == 0) {
            int declared_primaries, transfer;
            int signaling = image_hdr_icc_profile_color(base.icc, base.icc_size,
                &declared_primaries, &transfer);
            if (signaling == 0) {
                transfer = 13;
            } else if (signaling != 1 || declared_primaries != 2 ||
                (transfer != 16 && transfer != 18)) {
                goto done;
            }
            if ((metadata.base_headroom > 0) != (transfer != 13) ||
                (transfer == 18 && fabs(base.info.intensity_target - 1000) > .01) ||
                !image_icc_pair_init(&matrix_profile, base.icc, base.icc_size, transfer)) {
                goto done;
            }
            basis.primaries = 2;
            basis.matrix = matrix_profile.matrix;
            memcpy(basis.inverse, matrix_profile.inverse, sizeof(basis.inverse));
        } else {
            transform = resolve_base_icc(&base, &basis, metadata.base_headroom > 0);
            if (!transform) {
                goto done;
            }
        }
        primaries = basis.primaries;
    } else if (!primaries || (metadata.base_headroom > 0 &&
        base.color.transfer_function != JXL_TRANSFER_FUNCTION_PQ &&
        base.color.transfer_function != JXL_TRANSFER_FUNCTION_HLG)) {
        goto done;
    }
    int math_primaries = metadata.use_base_color_space ? primaries : alternate.primaries;
    if (!math_primaries) {
        goto done;
    }
    const AlternateColor *math = metadata.use_base_color_space && base.icc ? &basis : &alternate;
    result = reconstruct(&base, &map, &metadata, primaries, math_primaries, math, transform,
        matrix_profile.tables ? &matrix_profile : NULL, error);
    if (result) {
        image_codec_annotate_gain_map_icc(result, base.icc, base.icc_size, FALSE);
        if (alternate.profile_size) {
            vips_image_set_string(result, "majoris-image-gainmap-alternate-icc-sha256",
                alternate.profile_digest);
            vips_image_set_int(result, "majoris-image-gainmap-alternate-icc-bytes",
                (int)alternate.profile_size);
        }
    }
done:
    image_icc_pair_clear(&matrix_profile);
    image_hdr_icc_transform_free(transform);
    g_free(owned);
    clear_raster(&base);
    clear_raster(&map);
    if (!result && (!error || !*error)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Unsupported or invalid JPEG XL gain-map representation");
    }
    return result;
#endif
}

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
/** Builds a lossless integer JPEG XL frame from a bounded original sample array. */
static JxlEncoder *create_encoder(const uint16_t *pixels, uint32_t width, uint32_t height,
                                  unsigned channels, gboolean gain_map,
                                  JxlTransferFunction base_transfer, int primaries,
                                  const uint8_t *icc, size_t icc_size)
{
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    if (!encoder) {
        return NULL;
    }
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = width;
    info.ysize = height;
    info.bits_per_sample = 16;
    info.num_color_channels = gain_map ? channels : 3;
    info.num_extra_channels = channels == 4 ? 1 : 0;
    info.alpha_bits = channels == 4 ? 16 : 0;
    info.uses_original_profile = JXL_TRUE;
    JxlColorEncoding color;
    if (gain_map) {
        JxlColorEncodingSetToLinearSRGB(&color, channels == 1 ? JXL_TRUE : JXL_FALSE);
    } else {
        JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
        color.transfer_function = base_transfer;
        color.primaries = primaries == 12 ? JXL_PRIMARIES_P3 :
            primaries == 9 ? JXL_PRIMARIES_2100 : JXL_PRIMARIES_SRGB;
        if (base_transfer == JXL_TRANSFER_FUNCTION_PQ) {
            info.intensity_target = 10000;
        } else if (base_transfer == JXL_TRANSFER_FUNCTION_HLG) {
            color.primaries = JXL_PRIMARIES_2100;
            info.intensity_target = 1000;
        }
    }
    JxlEncoderFrameSettings *settings = NULL;
    JxlPixelFormat format = {channels, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    if (JxlEncoderSetBasicInfo(encoder, &info) != JXL_ENC_SUCCESS ||
        (icc ? JxlEncoderSetICCProfile(encoder, icc, icc_size) :
            JxlEncoderSetColorEncoding(encoder, &color)) != JXL_ENC_SUCCESS ||
        (!gain_map && JxlEncoderUseBoxes(encoder) != JXL_ENC_SUCCESS) ||
        !(settings = JxlEncoderFrameSettingsCreate(encoder, NULL)) ||
        JxlEncoderSetFrameLossless(settings, JXL_TRUE) != JXL_ENC_SUCCESS ||
        JxlEncoderAddImageFrame(settings, &format, pixels,
            (size_t)width * height * channels * sizeof(uint16_t)) != JXL_ENC_SUCCESS) {
        JxlEncoderDestroy(encoder);
        return NULL;
    }
    return encoder;
}

/** Collects a bounded encoded codestream or container for the final publication transaction. */
static GByteArray *finish_encoder(JxlEncoder *encoder)
{
    GByteArray *bytes = g_byte_array_new();
    JxlEncoderCloseInput(encoder);
    JxlEncoderStatus status;
    do {
        uint8_t buffer[65536];
        uint8_t *next = buffer;
        size_t available = sizeof(buffer);
        status = JxlEncoderProcessOutput(encoder, &next, &available);
        size_t written = sizeof(buffer) - available;
        if ((status != JXL_ENC_SUCCESS && status != JXL_ENC_NEED_MORE_OUTPUT) ||
            written > MAX_GAIN_MAP_BYTES - bytes->len) {
            g_byte_array_unref(bytes);
            return NULL;
        }
        g_byte_array_append(bytes, buffer, (guint)written);
    } while (status == JXL_ENC_NEED_MORE_OUTPUT);
    return bytes;
}

/** Prepares SDR, PQ or HLG base samples and scalar or RGB gain samples. */
static gboolean prepare_rasters(VipsImage *linear, uint16_t *base, uint16_t *map,
                                JxlTransferFunction base_transfer, unsigned map_channels,
                                double *headroom)
{
    VipsRegion *region = vips_region_new(linear);
    if (!region) {
        return FALSE;
    }
    double maximum = 0;
    for (int y = 0; y < linear->Ysize; y++) {
        VipsRect rect = {0, y, linear->Xsize, 1};
        if (vips_region_prepare(region, &rect)) {
            g_object_unref(region);
            return FALSE;
        }
        const float *pixel = (const float *)VIPS_REGION_ADDR(region, 0, y);
        for (int x = 0; x < linear->Xsize; x++, pixel += linear->Bands) {
            double peak;
            const double rgb[] = {pixel[0], pixel[1], pixel[2]};
            size_t index = (size_t)y * linear->Xsize + x;
            uint16_t *base_pixel = base + index * linear->Bands;
            uint16_t *map_pixel = map + index * map_channels;
            gboolean valid = base_transfer == JXL_TRANSFER_FUNCTION_HLG ?
                image_codec_gain_map_author_hlg_pixel(rgb, map_channels, base_pixel,
                                                      map_pixel, &peak) :
                image_codec_gain_map_author_pixel(rgb, base_transfer == JXL_TRANSFER_FUNCTION_PQ,
                                                  map_channels, base_pixel, map_pixel, &peak);
            if (!valid ||
                (linear->Bands == 4 && (!isfinite(pixel[3]) || pixel[3] < 0 || pixel[3] > 1))) {
                g_object_unref(region);
                return FALSE;
            }
            maximum = fmax(maximum, peak);
            if (linear->Bands == 4) {
                base[index * 4 + 3] = (uint16_t)lround(pixel[3] * 65535);
            }
        }
    }
    g_object_unref(region);
    *headroom = fmax(1.0 / 65536, log2(fmax(1, maximum)));
    return TRUE;
}

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Prepares co-registered SDR/HDR rasters with matching straight-alpha samples. */
static gboolean prepare_pair_rasters(VipsImage *hdr, VipsImage *sdr, uint16_t *base,
                                    uint16_t *map, int transfer, int primaries, const ImageIccPairProfile *profile,
                                    double *headroom)
{
    VipsRegion *hdr_region = vips_region_new(hdr);
    VipsRegion *sdr_region = vips_region_new(sdr);
    gboolean valid = FALSE;
    if (!hdr_region || !sdr_region) {
        goto done;
    }
    double maximum = 0;
    for (int y = 0; y < hdr->Ysize; y++) {
        VipsRect rect = {0, y, hdr->Xsize, 1};
        if (vips_region_prepare(hdr_region, &rect) || vips_region_prepare(sdr_region, &rect)) {
            goto done;
        }
        const float *high = (const float *)VIPS_REGION_ADDR(hdr_region, 0, y);
        const float *low = (const float *)VIPS_REGION_ADDR(sdr_region, 0, y);
        for (int x = 0; x < hdr->Xsize; x++, high += hdr->Bands, low += sdr->Bands) {
            size_t index = (size_t)y * hdr->Xsize + x;
            const double high_rgb[] = {high[0], high[1], high[2]};
            const double low_rgb[] = {low[0], low[1], low[2]};
            double peak;
            gboolean authored = profile ? image_icc_pair_author(profile, low_rgb, high_rgb,
                base + index * hdr->Bands, map + index * 3, &peak) :
                primaries ? image_codec_gain_map_author_pair_primaries(
                low_rgb, high_rgb, transfer, primaries, base + index * hdr->Bands,
                map + index * 3, &peak) : image_codec_gain_map_author_pair(low_rgb, high_rgb,
                transfer, base + index * hdr->Bands, map + index * 3, &peak);
            if (!authored) {
                goto done;
            }
            if (hdr->Bands == 4) {
                if (!isfinite(high[3]) || high[3] < 0 || high[3] > 1 || high[3] != low[3]) {
                    goto done;
                }
                base[index * 4 + 3] = (uint16_t)lround(high[3] * UINT16_MAX);
            }
            maximum = fmax(maximum, peak);
        }
    }
    *headroom = fmax(1.0 / 65536, log2(fmax(1, maximum)));
    valid = TRUE;
done:
    g_clear_object(&hdr_region);
    g_clear_object(&sdr_region);
    return valid;
}
#endif

/** Returns the raw codestream from the single-frame encoder output. */
static gboolean gain_map_codestream(const GByteArray *encoded, const uint8_t **data,
                                    uint32_t *length)
{
    JxlSignature signature = JxlSignatureCheck(encoded->data, encoded->len);
    if (signature == JXL_SIG_CODESTREAM) {
        *data = encoded->data;
        *length = encoded->len;
        return TRUE;
    }
    if (signature != JXL_SIG_CONTAINER) {
        return FALSE;
    }
    // Level 10 wraps the single gain-map frame in a container with a jxlc box.
    for (size_t offset = 12; encoded->len - offset >= 8;) {
        const uint8_t *box = encoded->data + offset;
        uint32_t size = ((uint32_t)box[0] << 24) | ((uint32_t)box[1] << 16) |
            ((uint32_t)box[2] << 8) | box[3];
        if (size < 8 || size > encoded->len - offset) {
            return FALSE;
        }
        if (!memcmp(box + 4, "jxlc", 4)) {
            *data = box + 8;
            *length = size - 8;
            return JxlSignatureCheck(*data, *length) == JXL_SIG_CODESTREAM;
        }
        offset += size;
    }
    return FALSE;
}

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Derives an alternate ICC using the validated source colorants and explicit endpoint transfer. */
static bool alternate_icc(const uint8_t *icc, size_t icc_size, bool hdr_base,
    uint8_t **compressed, size_t *compressed_size)
{
    cmsHPROFILE profile = cmsOpenProfileFromMem(icc, (cmsUInt32Number)icc_size);
    if (!profile) {
        return false;
    }
    cmsUInt16Number samples[4096];
    for (unsigned i = 0; i < G_N_ELEMENTS(samples); i++) {
        double code = i / 4095.0;
        double light = hdr_base ? (code <= .04045 ? code / 12.92 :
            pow((code + .055) / 1.055, 2.4)) : image_codec_pq_to_linear(code) / 10000;
        samples[i] = (cmsUInt16Number)lround(fmin(1, fmax(0, light)) * UINT16_MAX);
    }
    cmsToneCurve *curve = cmsBuildTabulatedToneCurve16(NULL, G_N_ELEMENTS(samples), samples);
    cmsCIEXYZ luminance = {0, hdr_base ? IMAGE_WORKING_WHITE_NITS : 10000, 0};
    const uint8_t cicp[] = {'c', 'i', 'c', 'p', 0, 0, 0, 0, 2, 16, 0, 1};
    bool ok = curve && cmsWriteTag(profile, cmsSigRedTRCTag, curve) &&
        cmsWriteTag(profile, cmsSigGreenTRCTag, curve) &&
        cmsWriteTag(profile, cmsSigBlueTRCTag, curve) &&
        cmsWriteTag(profile, cmsSigLuminanceTag, &luminance);
    if (ok) {
        ok = hdr_base ? (!cmsIsTag(profile, (cmsTagSignature)0x63696370) ||
            cmsWriteTag(profile, (cmsTagSignature)0x63696370, NULL)) :
            cmsWriteRawTag(profile, (cmsTagSignature)0x63696370, cicp, sizeof(cicp));
    }
    cmsUInt32Number size = 0;
    cmsSetProfileVersion(profile, 4.4);
    ok = ok && cmsMD5computeID(profile) && cmsSaveProfileToMem(profile, NULL, &size) &&
        size >= 132 && size <= 1024u * 1024u;
    g_autofree uint8_t *bytes = ok ? g_try_malloc(size) : NULL;
    ok = ok && bytes && cmsSaveProfileToMem(profile, bytes, &size) &&
        JxlICCProfileEncode(NULL, bytes, size, compressed, compressed_size);
    if (curve) {
        cmsFreeToneCurve(curve);
    }
    cmsCloseProfile(profile);
    return ok;
}
#endif

/** Authors a selected base transfer with an ISO gain-map bundle, then reopens it. */
static gboolean write_profile(VipsImage *image, VipsImage *alternate_image, const char *path,
                              JxlTransferFunction base_transfer, gboolean rgb_map,
                              int primaries, const uint8_t *icc, size_t icc_size, GError **error)
{
    gboolean hdr_base = base_transfer != JXL_TRANSFER_FUNCTION_SRGB;
    int encoded_primaries = primaries ? primaries :
        base_transfer == JXL_TRANSFER_FUNCTION_HLG ? 9 : 1;
    g_autoptr(VipsImage) linear = image_codec_to_linear(image, error);
    if (!linear) {
        return FALSE;
    }
    if (linear->BandFmt != VIPS_FORMAT_FLOAT || (linear->Bands != 3 && linear->Bands != 4) ||
        linear->Xsize < 1 || linear->Ysize < 1 || linear->Xsize > MAX_GAIN_MAP_EDGE ||
        linear->Ysize > MAX_GAIN_MAP_EDGE ||
        (uint64_t)linear->Xsize * linear->Ysize > MAX_GAIN_MAP_PIXELS) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "JPEG XL gain-map output exceeds the supported raster budget");
        return FALSE;
    }
#ifdef IMAGE_CODEC_TEST_FIXTURES
    g_autoptr(VipsImage) alternate = NULL;
    if (alternate_image) {
        alternate = image_codec_to_linear(alternate_image, error);
        if (!alternate) {
            return FALSE;
        }
        if (alternate->BandFmt != VIPS_FORMAT_FLOAT || alternate->Bands != linear->Bands ||
            alternate->Xsize != linear->Xsize || alternate->Ysize != linear->Ysize) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "Gain-map renditions must have matching geometry and channels");
            return FALSE;
        }
    }
#else
    // Production callers supply one source; independent renditions are test-only.
    if (alternate_image || primaries || icc || icc_size) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Independent HDR rendition authoring was retired");
        return FALSE;
    }
#endif
    size_t count = (size_t)linear->Xsize * linear->Ysize;
#ifdef IMAGE_CODEC_TEST_FIXTURES
    unsigned map_channels = rgb_map || alternate ? 3 : 1;
#else
    unsigned map_channels = rgb_map ? 3 : 1;
#endif
    if (count > MAX_AUTHOR_RASTER_BYTES /
        ((linear->Bands + map_channels) * sizeof(uint16_t))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "JPEG XL gain-map raster allocation exceeds the authoring budget");
        return FALSE;
    }
    g_autofree uint16_t *base = g_try_malloc_n(count * linear->Bands, sizeof(uint16_t));
    g_autofree uint16_t *map = g_try_malloc_n(count * map_channels, sizeof(uint16_t));
    g_autoptr(GByteArray) encoded_map = NULL;
    g_autoptr(GByteArray) container = NULL;
    g_autofree uint8_t *bundle_bytes = NULL;
    g_autoptr(VipsImage) reopened = NULL;
    JxlEncoder *map_encoder = NULL;
    JxlEncoder *base_encoder = NULL;
    gboolean success = FALSE;
#ifdef IMAGE_CODEC_TEST_FIXTURES
    ImageIccPairProfile custom = {0};
    uint8_t *compressed_icc = NULL;
    size_t compressed_size = 0;
#endif
    double headroom;
    uint8_t metadata[77];
    size_t metadata_size = 17 + 20 * map_channels;
    if (!base || !map) {
        goto done;
    }
#ifdef IMAGE_CODEC_TEST_FIXTURES
    if (alternate) {
        int transfer = base_transfer == JXL_TRANSFER_FUNCTION_HLG ? 18 : hdr_base ? 16 : 13;
        if ((icc && !image_icc_pair_init_colorimetric(&custom, icc, icc_size, transfer)) ||
            !prepare_pair_rasters(linear, alternate, base, map, transfer, primaries,
                icc ? &custom : NULL, &headroom) ||
            !image_codec_gain_map_pack_pair(headroom, hdr_base, metadata)) {
            goto done;
        }
    } else
#endif
    if (!prepare_rasters(linear, base, map, base_transfer, map_channels, &headroom) ||
               !image_codec_gain_map_pack_rendition(headroom, 6, hdr_base, map_channels,
                                                   metadata, metadata_size)) {
        goto done;
    }
#ifdef IMAGE_CODEC_TEST_FIXTURES
    if (custom.primaries) {
        encoded_primaries = custom.primaries;
    }
#endif
    map_encoder = create_encoder(map, linear->Xsize, linear->Ysize, map_channels, TRUE,
                                 JXL_TRANSFER_FUNCTION_LINEAR, 1, NULL, 0);
    JxlGainMapBundle bundle = {0};
    if (!map_encoder || !(encoded_map = finish_encoder(map_encoder)) ||
        !gain_map_codestream(encoded_map, &bundle.gain_map, &bundle.gain_map_size)) {
        goto done;
    }
    JxlEncoderDestroy(map_encoder);
    map_encoder = NULL;
    g_clear_pointer(&map, g_free);
    bundle.gain_map_metadata = metadata;
    bundle.gain_map_metadata_size = metadata_size;
    bundle.has_color_encoding = JXL_TRUE;
    JxlColorEncodingSetToSRGB(&bundle.color_encoding, JXL_FALSE);
    bundle.color_encoding.primaries = encoded_primaries == 12 ? JXL_PRIMARIES_P3 :
        encoded_primaries == 9 ? JXL_PRIMARIES_2100 : JXL_PRIMARIES_SRGB;
    if (!hdr_base) {
        bundle.color_encoding.transfer_function = JXL_TRANSFER_FUNCTION_PQ;
    } else if (base_transfer == JXL_TRANSFER_FUNCTION_HLG && !icc) {
        bundle.color_encoding.primaries = JXL_PRIMARIES_2100;
        // The SDR alternate retains the conventional base's Rec.2020 linear math space.
    }
#ifdef IMAGE_CODEC_TEST_FIXTURES
    if (icc && !custom.primaries) {
        if (!alternate_icc(icc, icc_size, hdr_base, &compressed_icc, &compressed_size) ||
            !compressed_icc || !compressed_size || compressed_size > MAX_ALT_ICC_BYTES) {
            goto done;
        }
        bundle.has_color_encoding = JXL_FALSE;
        bundle.alt_icc = compressed_icc;
        bundle.alt_icc_size = (uint32_t)compressed_size;
    }
#endif
    size_t bundle_size;
    size_t written;
    if (!JxlGainMapGetBundleSize(&bundle, &bundle_size) || bundle_size > MAX_GAIN_MAP_BYTES ||
        !(bundle_bytes = g_try_malloc(bundle_size)) ||
        !JxlGainMapWriteBundle(&bundle, bundle_bytes, bundle_size, &written) ||
        written != bundle_size) {
        goto done;
    }
    base_encoder = create_encoder(base, linear->Xsize, linear->Ysize, linear->Bands,
                                  FALSE, base_transfer, encoded_primaries, icc, icc_size);
    if (!base_encoder || JxlEncoderAddBox(base_encoder, "jhgm", bundle_bytes, bundle_size,
                                         JXL_FALSE) != JXL_ENC_SUCCESS) {
        goto done;
    }
    g_clear_pointer(&base, g_free);
    if (!(container = finish_encoder(base_encoder)) ||
        !g_file_set_contents(path, (const char *)container->data, container->len, error)) {
        goto done;
    }
    JxlEncoderDestroy(base_encoder);
    base_encoder = NULL;
    g_clear_pointer(&container, g_byte_array_unref);
    g_clear_pointer(&encoded_map, g_byte_array_unref);
    g_clear_pointer(&bundle_bytes, g_free);
    reopened = image_codec_jxl_gain_map_read(path, error);
    success = reopened && reopened->Xsize == linear->Xsize && reopened->Ysize == linear->Ysize &&
        reopened->Bands == linear->Bands;
done:
#ifdef IMAGE_CODEC_TEST_FIXTURES
    image_icc_pair_clear(&custom);
    // JxlICCProfileEncode(NULL, ...) uses the libjxl default C allocator.
    free(compressed_icc);
#endif
    if (map_encoder) {
        JxlEncoderDestroy(map_encoder);
    }
    if (base_encoder) {
        JxlEncoderDestroy(base_encoder);
    }
    if (!success && (!error || !*error)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "JPEG XL gain-map encoding or validation failed");
    }
    return success;
}

/** Preserves the existing SDR/PQ authoring API. */
gboolean image_codec_jxl_gain_map_write_profile(VipsImage *image, const char *path,
                                               gboolean hdr_base, gboolean rgb_map,
                                               GError **error)
{
    return write_profile(image, NULL, path, hdr_base ? JXL_TRANSFER_FUNCTION_PQ :
                         JXL_TRANSFER_FUNCTION_SRGB, rgb_map, 0, NULL, 0, error);
}

/** Authors a Rec.2020 HLG base with an SDR backward gain map. */
gboolean image_codec_jxl_gain_map_write_hlg(VipsImage *image, const char *path,
                                           gboolean rgb_map, GError **error)
{
    return write_profile(image, NULL, path, JXL_TRANSFER_FUNCTION_HLG, rgb_map, 0, NULL, 0, error);
}

#else
/** Rejects gain-map export when the linked codec lacks the bundle interface. */
gboolean image_codec_jxl_gain_map_write_profile(VipsImage *image, const char *path,
                                               gboolean hdr_base, gboolean rgb_map,
                                               GError **error)
{
    (void)image;
    (void)path;
    (void)hdr_base;
    (void)rgb_map;
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                        "JPEG XL gain-map bundle API is unavailable");
    return FALSE;
}
/** Rejects HLG gain-map export when the bundle interface is unavailable. */
gboolean image_codec_jxl_gain_map_write_hlg(VipsImage *image, const char *path,
                                           gboolean rgb_map, GError **error)
{
    return image_codec_jxl_gain_map_write_profile(image, path, TRUE, rgb_map, error);
}
#endif

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Encodes independently supplied SDR/HDR working-light renditions with a signed RGB map. */
gboolean image_codec_jxl_gain_map_write_pair_primaries(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, int primaries, GError **error)
{
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
    if (!sdr || !hdr || (transfer != 13 && transfer != 16 && transfer != 18)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid JPEG XL rendition pair or base transfer");
        return FALSE;
    }
    JxlTransferFunction base_transfer = transfer == 13 ? JXL_TRANSFER_FUNCTION_SRGB :
        transfer == 16 ? JXL_TRANSFER_FUNCTION_PQ : JXL_TRANSFER_FUNCTION_HLG;
    return write_profile(hdr, sdr, path, base_transfer, TRUE, primaries, NULL, 0, error);
#else
    (void)sdr;
    (void)hdr;
    (void)path;
    (void)transfer;
    (void)primaries;
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                        "JPEG XL gain-map bundle API is unavailable");
    return FALSE;
#endif
}

/** Encodes custom ICC independent pairs using the same native basis as PNG. */
gboolean image_codec_jxl_gain_map_write_pair_icc(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, const uint8_t *profile, size_t profile_size, GError **error)
{
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
    if (!sdr || !hdr || !profile || !profile_size ||
        (transfer != 13 && transfer != 16 && transfer != 18)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Invalid custom JPEG XL rendition profile");
        return FALSE;
    }
    JxlTransferFunction base_transfer = transfer == 13 ? JXL_TRANSFER_FUNCTION_SRGB :
        transfer == 16 ? JXL_TRANSFER_FUNCTION_PQ : JXL_TRANSFER_FUNCTION_HLG;
    return write_profile(hdr, sdr, path, base_transfer, TRUE, 0, profile, profile_size, error);
#else
    (void)sdr;
    (void)hdr;
    (void)path;
    (void)transfer;
    (void)profile;
    (void)profile_size;
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
        "JPEG XL gain-map bundle API is unavailable");
    return FALSE;
#endif
}

/** Preserves the default independent JPEG XL rendition-pair contract. */
gboolean image_codec_jxl_gain_map_write_pair(VipsImage *sdr, VipsImage *hdr, const char *path,
    int transfer, GError **error)
{
    return image_codec_jxl_gain_map_write_pair_primaries(sdr, hdr, path, transfer, 0, error);
}
#endif

/** Preserves the original SDR-base authoring contract for existing callers. */
gboolean image_codec_jxl_gain_map_write(VipsImage *image, const char *path, GError **error)
{
    return image_codec_jxl_gain_map_write_profile(image, path, FALSE, FALSE, error);
}
