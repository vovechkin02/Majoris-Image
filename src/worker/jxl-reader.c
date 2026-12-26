#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#include <jxl/decode.h>

#include "decode-private.h"

/** Selects the actual decoded RGB profile, not a guessed profile from bit depth. */
static int
jxl_color(JxlDecoder *decoder, Image *image)
{
    JxlColorEncoding encoding;
    if (JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                                          &encoding) != JXL_DEC_SUCCESS) {
        // ICC-only output requires the embedded profile path.
        return STATUS_UNSUPPORTED;
    }
    if (encoding.white_point != JXL_WHITE_POINT_D65 ||
        (encoding.color_space != JXL_COLOR_SPACE_RGB && encoding.color_space != JXL_COLOR_SPACE_GRAY)) {
        return STATUS_UNSUPPORTED;
    }
    unsigned int primaries = 1;
    if (encoding.color_space == JXL_COLOR_SPACE_RGB) {
        switch (encoding.primaries) {
            case JXL_PRIMARIES_SRGB:
                break;
            case JXL_PRIMARIES_2100:
                primaries = 9;
                break;
            case JXL_PRIMARIES_P3:
                primaries = 12;
                break;
            default:
                return STATUS_UNSUPPORTED;
        }
    }
    return set_color(image, primaries, (unsigned int)encoding.transfer_function);
}

/** Decodes a selected coalesced JPEG XL frame in its native RGB color state. */
int
decode_jxl(const unsigned char *data, size_t size, Image *image)
{
    JxlDecoder *decoder = JxlDecoderCreate(NULL);
    if (!decoder) {
        return STATUS_LIMIT;
    }
    int status = STATUS_INVALID;
    uint8_t *scratch = NULL;
    unsigned char *profile = NULL;
    size_t profile_length = 0;
    if (JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING |
                                 JXL_DEC_FRAME | JXL_DEC_FULL_IMAGE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetUnpremultiplyAlpha(decoder, JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetCoalescing(decoder, JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(decoder, data, size) != JXL_DEC_SUCCESS) {
        goto done;
    }
    JxlDecoderCloseInput(decoder);
    JxlBasicInfo info = {0};
    JxlPixelFormat layout = {4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    uint32_t count = 0, delay = 0;
    uint32_t target = image->requested == DEFAULT_IMAGE ? 0 : image->requested;
    // Ordinary requests validate every frame. Only the host's retained, previously
    // validated immutable source can use this private indexed path.
    const uint32_t validated_count = image->validated_jxl_count;
    if (validated_count) {
        if (validated_count < 2 || validated_count > MAX_IMAGES ||
            image->requested >= validated_count) {
            goto done;
        }
        JxlDecoderSkipFrames(decoder, target);
        count = target;
    }
    int color_ready = 0;
    int use_icc = 0;
    for (;;) {
        JxlDecoderStatus event = JxlDecoderProcessInput(decoder);
        if (event == JXL_DEC_BASIC_INFO) {
            if (JxlDecoderGetBasicInfo(decoder, &info) != JXL_DEC_SUCCESS) {
                break;
            }
            if (validated_count && !info.have_animation) {
                break;
            }
            if (!isfinite(info.intensity_target) || !isfinite(info.min_nits) ||
                info.intensity_target < 0 || info.intensity_target > 10000 ||
                info.min_nits < 0 || info.min_nits > info.intensity_target) {
                break;
            }
            image->intensity_target = (uint32_t)lroundf(info.intensity_target * 10000);
            if (info.num_extra_channels > (info.alpha_bits ? 1U : 0U) ||
                !info.bits_per_sample || info.bits_per_sample > 32 || info.alpha_bits > 32) {
                status = STATUS_UNSUPPORTED;
                break;
            }
            status = check_raster_dimensions(info.xsize, info.ysize,
                !info.have_animation && !info.exponent_bits_per_sample &&
                !info.alpha_exponent_bits && info.bits_per_sample <= 16 && info.alpha_bits <= 16);
            if (status != 0) {
                break;
            }
            status = STATUS_INVALID;
        } else if (event == JXL_DEC_COLOR_ENCODING) {
            status = jxl_color(decoder, image);
            if (status != 0) {
                use_icc = 1;
            }
            if (use_icc) {
                if (JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                        &profile_length) != JXL_DEC_SUCCESS || !profile_length ||
                    profile_length > MAX_ICC_BYTES) {
                    status = STATUS_INVALID;
                    break;
                }
                profile = malloc(profile_length);
                if (!profile) {
                    status = STATUS_LIMIT;
                    break;
                }
                if (JxlDecoderGetColorAsICCProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                        profile, profile_length) != JXL_DEC_SUCCESS) {
                    status = STATUS_INVALID;
                    break;
                }
                if ((uint64_t)info.xsize * info.ysize > MAX_PIXELS &&
                    icc_is_srgb(profile, profile_length)) {
                    status = set_color(image, 1, 13);
                    use_icc = 0;
                } else {
                    status = check_dimensions(info.xsize, info.ysize);
                }
                if (status != 0) {
                    break;
                }
            }
            if (image->transfer == 8 && info.exponent_bits_per_sample) {
                image->hdr = 1;
            }
            color_ready = 1;
            status = STATUS_INVALID;
        } else if (event == JXL_DEC_FRAME) {
            JxlFrameHeader header;
            if (count >= MAX_IMAGES || JxlDecoderGetFrameHeader(decoder, &header) != JXL_DEC_SUCCESS) {
                status = count >= MAX_IMAGES ? STATUS_LIMIT : STATUS_INVALID;
                break;
            }
            if (info.have_animation) {
                if (!info.animation.tps_numerator || !info.animation.tps_denominator) {
                    break;
                }
                double duration = (double)header.duration * info.animation.tps_denominator *
                    1000 / info.animation.tps_numerator;
                if (duration > MAX_FRAME_MS) {
                    break;
                }
                delay = (uint32_t)fmax(1, round(duration));
            }
        } else if (event == JXL_DEC_NEED_IMAGE_OUT_BUFFER) {
            if (!color_ready) {
                break;
            }
            unsigned int storage = info.exponent_bits_per_sample || info.alpha_exponent_bits ||
                info.bits_per_sample > 16 || info.alpha_bits > 16 ? 32 :
                info.bits_per_sample > 8 || info.alpha_bits > 8 ? 16 : 8;
            layout.data_type = storage == 32 ? JXL_TYPE_FLOAT : storage == 16 ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8;
            size_t bytes = 0;
            if (JxlDecoderImageOutBufferSize(decoder, &layout, &bytes) != JXL_DEC_SUCCESS ||
                bytes != (size_t)info.xsize * info.ysize * storage / 2) {
                break;
            }
            if (count == target) {
                status = allocate_image(image, info.xsize, info.ysize, info.bits_per_sample,
                                        storage, info.alpha_bits != 0);
                if (status) {
                    break;
                }
            } else if (!scratch) {
                scratch = malloc(bytes);
                if (!scratch) {
                    status = STATUS_LIMIT;
                    break;
                }
            }
            status = STATUS_INVALID;
            if (JxlDecoderSetImageOutBuffer(decoder, &layout,
                    count == target ? image->pixels : scratch, bytes) != JXL_DEC_SUCCESS) {
                break;
            }
        } else if (event == JXL_DEC_FULL_IMAGE) {
            if (count == target) {
                image->duration = delay;
            }
            count++;
            if (validated_count) {
                count = validated_count;
                status = 0;
                break;
            }
        } else if (event == JXL_DEC_SUCCESS) {
            // An optimized request must actually produce its selected frame.
            if (!validated_count) {
                status = 0;
            }
            break;
        } else {
            break;
        }
    }
    if (status == 0) {
        status = select_image(image, count, 0);
        if (!status && info.have_animation) {
            image->plays = info.animation.num_loops;
        }
        if (!status && use_icc) {
            status = apply_icc(image, profile, profile_length, info.num_color_channels);
        }
    }
done:
    free(profile);
    free(scratch);
    JxlDecoderDestroy(decoder);
    return status;
}
