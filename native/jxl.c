#include <math.h>
#include <stdio.h>

#include <jxl/color_encoding.h>
#include <jxl/encode.h>
#include <jxl/decode.h>
#include "hdr-transfer.h"
#include "hdr-icc-transform.h"

#include "bridge.h"

/** Reads the bounded JPEG XL basic header without decoding the raster. */
static gboolean read_basic_info(const char *path, JxlBasicInfo *info)
{
    g_autoptr(GMappedFile) input = g_mapped_file_new(path, FALSE, NULL);
    if (!input || g_mapped_file_get_length(input) > 268435456) {
        return FALSE;
    }
    JxlDecoder *decoder = JxlDecoderCreate(NULL);
    if (!decoder) {
        return FALSE;
    }
    gboolean ok = JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO) == JXL_DEC_SUCCESS &&
        JxlDecoderSetInput(decoder, (const uint8_t *)g_mapped_file_get_contents(input),
            g_mapped_file_get_length(input)) == JXL_DEC_SUCCESS;
    if (ok) {
        JxlDecoderCloseInput(decoder);
        ok = JxlDecoderProcessInput(decoder) == JXL_DEC_BASIC_INFO &&
            JxlDecoderGetBasicInfo(decoder, info) == JXL_DEC_SUCCESS;
    }
    JxlDecoderDestroy(decoder);
    return ok;
}

/** Verifies explicitly authored tone metadata using the actual encoded basic header. */
static gboolean verify_tone(const char *path, const JxlBasicInfo *expected)
{
    JxlBasicInfo actual = {0};
    return read_basic_info(path, &actual) && actual.xsize == expected->xsize &&
        actual.ysize == expected->ysize && actual.bits_per_sample == expected->bits_per_sample &&
        actual.exponent_bits_per_sample == expected->exponent_bits_per_sample &&
        image_codec_jxl_tone_matches(expected->intensity_target, actual.intensity_target) &&
        image_codec_jxl_tone_matches(expected->min_nits, actual.min_nits) &&
        actual.min_nits <= expected->min_nits &&
        image_codec_jxl_tone_matches(expected->linear_below, actual.linear_below) &&
        expected->relative_to_max_display == actual.relative_to_max_display;
}

/** Attaches native luminance metadata to a decoded still without asserting its color state. */
gboolean image_codec_annotate_jxl_tone(VipsImage *image, const char *path)
{
    JxlBasicInfo info = {0};
    if (!image || !path || !read_basic_info(path, &info) || info.have_animation ||
        info.xsize != (unsigned)image->Xsize || info.ysize != (unsigned)image->Ysize ||
        !isfinite(info.intensity_target) || info.intensity_target <= 0 ||
        !isfinite(info.min_nits) || info.min_nits < 0 || info.min_nits > info.intensity_target ||
        !isfinite(info.linear_below) || info.linear_below < 0) {
        return FALSE;
    }
    vips_image_set_double(image, "hdr-jxl-intensity-target-nits", info.intensity_target);
    vips_image_set_double(image, "hdr-jxl-minimum-nits", info.min_nits);
    vips_image_set_double(image, "hdr-jxl-linear-below", info.linear_below);
    vips_image_set_int(image, "hdr-jxl-relative-to-max-display", info.relative_to_max_display);
    return TRUE;
}

/** Encodes floating-point JPEG XL with optional native tone-mapping metadata. */
gboolean image_codec_jxl_encode_tone(VipsImage *image, const char *path, int depth, int quality,
    gboolean lossless, double minimum, double threshold, gboolean relative, GError **error)
{
    if (!image || !path) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Missing floating-point JPEG XL encoder argument");
        return FALSE;
    }
    VipsImage *linear = image_codec_to_linear(image, error);
    if (!linear) {
        return FALSE;
    }
    if (!path || (depth != 16 && depth != 32) || quality < 1 || quality > 100 ||
        linear->BandFmt != VIPS_FORMAT_FLOAT || (linear->Bands != 3 && linear->Bands != 4) ||
        linear->Xsize < 1 || linear->Ysize < 1 ||
        (guint64)linear->Xsize * linear->Ysize > 33554432) {
        g_object_unref(linear);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid floating-point JPEG XL raster or settings");
        return FALSE;
    }
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    void *pixels = NULL;
    FILE *file = NULL;
    gboolean ok = FALSE;
    if (!encoder) {
        goto fail;
    }
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = linear->Xsize;
    info.ysize = linear->Ysize;
    info.bits_per_sample = depth;
    info.exponent_bits_per_sample = depth == 16 ? 5 : 8;
    info.num_color_channels = 3;
    info.num_extra_channels = linear->Bands == 4 ? 1 : 0;
    if (linear->Bands == 4) {
        info.alpha_bits = depth;
        info.alpha_exponent_bits = info.exponent_bits_per_sample;
    }
    size_t size = 0;
    pixels = vips_image_write_to_memory(linear, &size);
    if (!pixels) {
        goto fail;
    }
    float peak = 1;
    const float *samples = pixels;
    for (size_t i = 0; i < size / sizeof(float); i++) {
        if (!isfinite(samples[i]) || (depth == 16 && fabsf(samples[i]) > 65504)) {
            goto fail;
        }
        if (i % linear->Bands < 3) {
            peak = fmaxf(peak, samples[i]);
        }
    }
    info.uses_original_profile = JXL_TRUE;
    info.intensity_target = IMAGE_WORKING_WHITE_NITS * peak;
    if ((minimum > 0 && (!lossless || depth != 32)) ||
        !image_codec_jxl_tone_valid(info.intensity_target, minimum, threshold, relative)) {
        goto fail;
    }
    if (minimum > 0) {
        for (size_t i = 0; i < size / sizeof(float); i += linear->Bands) {
            double light = IMAGE_WORKING_WHITE_NITS * (.2126 * samples[i] + .7152 * samples[i + 1] +
                .0722 * samples[i + 2]);
            if (light < minimum) {
                goto fail;
            }
        }
    }
    info.min_nits = minimum;
    info.linear_below = threshold;
    info.relative_to_max_display = relative;
    if (JxlEncoderSetBasicInfo(encoder, &info) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    JxlColorEncoding color;
    JxlColorEncodingSetToLinearSRGB(&color, JXL_FALSE);
    if (JxlEncoderSetColorEncoding(encoder, &color) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
    if (!settings || JxlEncoderSetFrameLossless(settings, lossless) != JXL_ENC_SUCCESS ||
        JxlEncoderSetFrameDistance(
            settings, lossless ? 0 : JxlEncoderDistanceFromQuality(quality)) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    JxlPixelFormat format = {(uint32_t)linear->Bands, JXL_TYPE_FLOAT, JXL_NATIVE_ENDIAN, 0};
    if (JxlEncoderAddImageFrame(settings, &format, pixels, size) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    // AddImageFrame copies the caller's pixels before returning.
    g_clear_pointer(&pixels, g_free);
    JxlEncoderCloseInput(encoder);
    file = fopen(path, "wb");
    if (!file) {
        goto fail;
    }
    JxlEncoderStatus status;
    do {
        guint8 buffer[65536];
        guint8 *next = buffer;
        size_t available = sizeof(buffer);
        status = JxlEncoderProcessOutput(encoder, &next, &available);
        if (status == JXL_ENC_ERROR ||
            fwrite(buffer, 1, sizeof(buffer) - available, file) != sizeof(buffer) - available) {
            goto fail;
        }
    } while (status == JXL_ENC_NEED_MORE_OUTPUT);
    if (status != JXL_ENC_SUCCESS || fflush(file) != 0) {
        goto fail;
    }
    ok = TRUE;
    goto done;
fail:
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                        "JPEG XL floating-point encoding failed");
done:
    if (file && fclose(file) != 0 && ok) {
        ok = FALSE;
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "JPEG XL output could not be closed");
    }
    if (ok && (minimum != 0 || threshold != 0 || relative) && !verify_tone(path, &info)) {
        ok = FALSE;
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "JPEG XL tone-mapping metadata changed during encoding");
    }
    if (encoder) {
        JxlEncoderDestroy(encoder);
    }
    g_free(pixels);
    g_object_unref(linear);
    return ok;
}

/** Preserves the original floating-point encoder and its default metadata. */
gboolean image_codec_jxl_encode(VipsImage *image, const char *path, int depth, int quality,
                                gboolean lossless, GError **error)
{
    return image_codec_jxl_encode_tone(image, path, depth, quality, lossless, 0, 0, FALSE, error);
}

/** Encodes transfer-coded JPEG XL with optional native tone-mapping metadata. */
gboolean image_codec_jxl_direct_encode_tone(VipsImage *image, const char *path, int transfer,
    double white_nits, double peak_nits, int quality, gboolean lossless, const char *policy,
    double minimum, double threshold, gboolean relative, GError **error)
{
    double target = transfer == 16 ? 10000 : 1000;
    if (!image || !path || !policy || (transfer != 16 && transfer != 18) ||
        quality < 1 || quality > 100 || image->BandFmt != VIPS_FORMAT_FLOAT ||
        (image->Bands != 3 && image->Bands != 4) || image->Xsize < 1 || image->Ysize < 1 ||
        image->Xsize > 32768 || image->Ysize > 32768 ||
        (guint64)image->Xsize * image->Ysize > 33554432 ||
        (minimum > 0 && !lossless) ||
        !image_codec_jxl_tone_valid(target, minimum, threshold, relative)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid direct JPEG XL raster or tone-mapping metadata");
        return FALSE;
    }
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    VipsRegion *region = vips_region_new(image);
    size_t count = (size_t)image->Xsize * image->Ysize * image->Bands;
    guint16 *samples = g_try_malloc_n(count, sizeof(guint16));
    FILE *file = NULL;
    gboolean ok = FALSE;
    if (!encoder || !region || !samples) {
        goto done;
    }
    for (int y = 0; y < image->Ysize; y++) {
        VipsRect rect = {0, y, image->Xsize, 1};
        if (vips_region_prepare(region, &rect)) {
            goto done;
        }
        const float *pixel = (const float *)VIPS_REGION_ADDR(region, 0, y);
        guint16 *out = samples + (size_t)y * image->Xsize * image->Bands;
        for (int x = 0; x < image->Xsize; x++, pixel += image->Bands) {
            double codes[3];
            if (!image_codec_hdr_codes_policy(pixel, transfer, white_nits, peak_nits,
                                              policy, codes) ||
                (image->Bands == 4 && !isfinite(pixel[3]))) {
                goto done;
            }
            for (int c = 0; c < 3; c++) {
                guint16 code = (guint16)lround(codes[c] * 65535);
                *out++ = code;
                codes[c] = code / 65535.0;
            }
            if (minimum > 0 && image_codec_hdr_code_luminance(codes, transfer) < minimum) {
                goto done;
            }
            if (image->Bands == 4) {
                *out++ = (guint16)lround(CLAMP(pixel[3], 0, 1) * 65535);
            }
        }
    }
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = image->Xsize;
    info.ysize = image->Ysize;
    info.bits_per_sample = 16;
    info.num_color_channels = 3;
    info.num_extra_channels = image->Bands == 4 ? 1 : 0;
    info.alpha_bits = image->Bands == 4 ? 16 : 0;
    info.uses_original_profile = JXL_TRUE;
    info.intensity_target = target;
    info.min_nits = minimum;
    info.linear_below = threshold;
    info.relative_to_max_display = relative;
    JxlColorEncoding color;
    JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
    color.primaries = JXL_PRIMARIES_2100;
    color.transfer_function = transfer == 16 ? JXL_TRANSFER_FUNCTION_PQ :
        JXL_TRANSFER_FUNCTION_HLG;
    if (JxlEncoderSetBasicInfo(encoder, &info) != JXL_ENC_SUCCESS ||
        JxlEncoderSetColorEncoding(encoder, &color) != JXL_ENC_SUCCESS) {
        goto done;
    }
    JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
    JxlPixelFormat format = {(uint32_t)image->Bands, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    if (!settings || JxlEncoderSetFrameLossless(settings, lossless) != JXL_ENC_SUCCESS ||
        JxlEncoderSetFrameDistance(settings, lossless ? 0 :
            JxlEncoderDistanceFromQuality(quality)) != JXL_ENC_SUCCESS ||
        JxlEncoderAddImageFrame(settings, &format, samples,
                                count * sizeof(guint16)) != JXL_ENC_SUCCESS) {
        goto done;
    }
    g_clear_pointer(&samples, g_free);
    JxlEncoderCloseInput(encoder);
    file = fopen(path, "wb");
    if (!file) {
        goto done;
    }
    JxlEncoderStatus status;
    do {
        guint8 buffer[65536];
        guint8 *next = buffer;
        size_t available = sizeof(buffer);
        status = JxlEncoderProcessOutput(encoder, &next, &available);
        if (status == JXL_ENC_ERROR ||
            fwrite(buffer, 1, sizeof(buffer) - available, file) != sizeof(buffer) - available) {
            goto done;
        }
    } while (status == JXL_ENC_NEED_MORE_OUTPUT);
    ok = status == JXL_ENC_SUCCESS && fflush(file) == 0;
done:
    if (file && fclose(file)) {
        ok = FALSE;
    }
    if (ok && (minimum != 0 || threshold != 0 || relative)) {
        ok = verify_tone(path, &info);
    }
    if (encoder) {
        JxlEncoderDestroy(encoder);
    }
    g_clear_object(&region);
    g_free(samples);
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Direct HDR JPEG XL encoding failed");
    }
    return ok;
}

/** Preserves the original direct encoder and its transfer-defined defaults. */
gboolean image_codec_jxl_direct_encode(VipsImage *image, const char *path, int transfer,
    double white_nits, double peak_nits, int quality, gboolean lossless, const char *policy,
    GError **error)
{
    return image_codec_jxl_direct_encode_tone(image, path, transfer, white_nits, peak_nits,
        quality, lossless, policy, 0, 0, FALSE, error);
}

/** Reads a still JPEG XL carrying an original PQ or HLG RGB color encoding. */
VipsImage *image_codec_jxl_direct_read(const char *path, GError **error)
{
    g_autoptr(GMappedFile) input = g_mapped_file_new(path, FALSE, error);
    if (!input) {
        return NULL;
    }
    size_t length = g_mapped_file_get_length(input);
    if (length > 268435456) {
        return NULL;
    }
    JxlDecoder *decoder = JxlDecoderCreate(NULL);
    VipsImage *image = NULL;
    guint16 *pixels = NULL;
    g_autofree guint8 *source_icc = NULL;
    size_t source_icc_size = 0;
    size_t size = 0;
    JxlBasicInfo info = {0};
    JxlColorEncoding color = {0};
    JxlPixelFormat format = {0, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    gboolean direct = FALSE;
    int primaries = 0;
    int transfer = 0;
    if (!decoder || JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO |
        JXL_DEC_COLOR_ENCODING | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(decoder, (const uint8_t *)g_mapped_file_get_contents(input),
                           length) != JXL_DEC_SUCCESS) {
        goto done;
    }
    JxlDecoderCloseInput(decoder);
    for (;;) {
        JxlDecoderStatus status = JxlDecoderProcessInput(decoder);
        if (status == JXL_DEC_BASIC_INFO) {
            if (JxlDecoderGetBasicInfo(decoder, &info) != JXL_DEC_SUCCESS ||
                info.have_animation) {
                break;
            }
        } else if (status == JXL_DEC_COLOR_ENCODING) {
            if (JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                &color) == JXL_DEC_SUCCESS) {
                if (color.transfer_function != JXL_TRANSFER_FUNCTION_PQ &&
                    color.transfer_function != JXL_TRANSFER_FUNCTION_HLG) {
                    break;
                }
                direct = TRUE;
                if (color.white_point != JXL_WHITE_POINT_D65 ||
                    color.color_space != JXL_COLOR_SPACE_RGB ||
                    (color.primaries != JXL_PRIMARIES_2100 &&
                     color.primaries != JXL_PRIMARIES_SRGB && color.primaries != JXL_PRIMARIES_P3)) {
                    break;
                }
                primaries = color.primaries == JXL_PRIMARIES_2100 ? 9 :
                    color.primaries == JXL_PRIMARIES_P3 ? 12 : 1;
                transfer = color.transfer_function == JXL_TRANSFER_FUNCTION_PQ ? 16 : 18;
            } else if (info.uses_original_profile) {
                size_t profile_size;
                if (JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                    &profile_size) != JXL_DEC_SUCCESS || !profile_size ||
                    profile_size > 16777216) {
                    break;
                }
                g_autofree guint8 *profile = g_try_malloc(profile_size);
                if (!profile || JxlDecoderGetColorAsICCProfile(decoder,
                    JXL_COLOR_PROFILE_TARGET_DATA, profile, profile_size) != JXL_DEC_SUCCESS) {
                    break;
                }
                int signaling = image_codec_hdr_icc_signaling(profile, profile_size,
                                                                &primaries, &transfer);
                if (!signaling) {
                    break;
                }
                direct = TRUE;
                if (signaling < 0) {
                    break;
                }
                int lut = image_hdr_icc_profile_lut(profile, profile_size);
                if (lut < 0) {
                    break;
                }
                if (primaries == 2 || lut == 1) {
                    source_icc = g_steal_pointer(&profile);
                    source_icc_size = profile_size;
                }
            } else {
                break;
            }
            if (!info.uses_original_profile || info.num_color_channels != 3 ||
                info.bits_per_sample < 8 ||
                info.bits_per_sample > 16 || info.exponent_bits_per_sample != 0 ||
                info.num_extra_channels != (info.alpha_bits ? 1u : 0u) ||
                info.alpha_premultiplied || info.xsize == 0 || info.ysize == 0 ||
                info.xsize > 32768 || info.ysize > 32768 ||
                (uint64_t)info.xsize * info.ysize > 33554432) {
                break;
            }
            format.num_channels = info.alpha_bits ? 4 : 3;
        } else if (status == JXL_DEC_NEED_IMAGE_OUT_BUFFER && direct) {
            if (JxlDecoderImageOutBufferSize(decoder, &format, &size) != JXL_DEC_SUCCESS ||
                size != (size_t)info.xsize * info.ysize * format.num_channels * 2) {
                break;
            }
            pixels = g_try_malloc(size);
            if (!pixels || JxlDecoderSetImageOutBuffer(decoder, &format, pixels, size) !=
                JXL_DEC_SUCCESS) {
                break;
            }
        } else if (status == JXL_DEC_FULL_IMAGE && pixels) {
            if (JxlDecoderProcessInput(decoder) != JXL_DEC_SUCCESS) {
                break;
            }
            image = vips_image_new_from_memory(pixels, size, info.xsize, info.ysize,
                                               format.num_channels, VIPS_FORMAT_USHORT);
            if (image) {
                g_object_set_data_full(G_OBJECT(image), "hdr-jxl-samples",
                                       g_steal_pointer(&pixels), g_free);
                image->Type = VIPS_INTERPRETATION_RGB16;
                if (source_icc) {
                    vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, source_icc,
                                             source_icc_size);
                    if (primaries != 2) {
                        vips_image_set_int(image, "majoris-image-icc-lut", 1);
                    }
                }
                vips_image_set_int(image, "majoris-image-hdr", 1);
                vips_image_set_int(image, "majoris-image-primaries", primaries);
                vips_image_set_int(image, "majoris-image-transfer", transfer);
                if (transfer == 18 && primaries != 2 && info.intensity_target > 0) {
                    vips_image_set_double(image, "majoris-image-hlg-source-peak", info.intensity_target);
                }
                if (isfinite(info.intensity_target) && info.intensity_target > 0 &&
                    isfinite(info.min_nits) && info.min_nits >= 0 &&
                    info.min_nits <= info.intensity_target && isfinite(info.linear_below) &&
                    info.linear_below >= 0) {
                    vips_image_set_double(image, "hdr-jxl-intensity-target-nits", info.intensity_target);
                    vips_image_set_double(image, "hdr-jxl-minimum-nits", info.min_nits);
                    vips_image_set_double(image, "hdr-jxl-linear-below", info.linear_below);
                    vips_image_set_int(image, "hdr-jxl-relative-to-max-display", info.relative_to_max_display);
                }
                vips_image_set_int(image, "majoris-image-bit-depth", info.bits_per_sample);
                vips_image_set_string(image, "vips-loader", "jxl-direct-hdr");
            }
            break;
        } else {
            break;
        }
    }
done:
    if (decoder) {
        JxlDecoderDestroy(decoder);
    }
    g_free(pixels);
    if (!image && direct) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Unsupported or invalid direct HDR JPEG XL image");
    }
    return image;
}
