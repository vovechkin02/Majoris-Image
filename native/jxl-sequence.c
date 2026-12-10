#include "sequence-codecs.h"
#include "hdr-transfer.h"
#include "bridge.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib.h>

#include <jxl/decode.h>
#include <jxl/encode.h>


#define JXL_SEQUENCE_MAX_PIXELS 33554432u
#define JXL_SEQUENCE_MAX_WORK 536870912u
#define JXL_SEQUENCE_MAX_BYTES 268435456u
#define JXL_SEQUENCE_MAX_FRAMES 1024u
#define JXL_SEQUENCE_MAX_EDGE 16383u

/** Owns the JPEG XL codec state and immutable canvas/transfer contract. */
struct JxlSequenceWriter {
    JxlEncoder *encoder;
    JxlEncoderFrameSettings *settings;
    unsigned width, height, depth, transfer, loops;
    double minimum, threshold;
    bool relative;
};

/** Returns the checked byte length of one canonical RGBA canvas. */
static size_t canvas_size(unsigned width, unsigned height, unsigned depth)
{
    if (!width || !height || width > JXL_SEQUENCE_MAX_EDGE || height > JXL_SEQUENCE_MAX_EDGE ||
        (uint64_t)width * height > JXL_SEQUENCE_MAX_PIXELS || (depth != 8 && depth != 16)) {
        return 0;
    }
    return (size_t)width * height * 4 * (depth / 8);
}

/** Computes rounded microseconds from JPEG XL ticks without integer overflow. */
static bool tick_time(uint64_t ticks, const JxlAnimationHeader *animation, uint64_t *time_us)
{
    if (!animation->tps_numerator || !animation->tps_denominator) {
        return false;
    }
    long double value = (long double)ticks * animation->tps_denominator * 1000000 /
                        animation->tps_numerator;
    if (value > 86400000000000.0L) {
        return false;
    }
    *time_us = (uint64_t)(value + .5L);
    return true;
}

/** Validates the declared integer SDR/PQ/HLG color contract of a coalesced animation. */
static bool decode_profile(JxlDecoder *decoder, const JxlBasicInfo *info, ImageSequenceFrame *frame)
{
    JxlColorEncoding color = {0};
    bool structured = JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
        &color) == JXL_DEC_SUCCESS;
    if (structured && color.color_space == JXL_COLOR_SPACE_RGB &&
        color.white_point == JXL_WHITE_POINT_D65) {
        unsigned primaries = color.primaries == JXL_PRIMARIES_SRGB ? 1 :
            color.primaries == JXL_PRIMARIES_2100 ? 9 : color.primaries == JXL_PRIMARIES_P3 ? 12 : 0;
        if (primaries && (color.transfer_function == JXL_TRANSFER_FUNCTION_SRGB ||
            color.transfer_function == JXL_TRANSFER_FUNCTION_LINEAR)) {
            frame->primaries = primaries;
            frame->transfer = color.transfer_function == JXL_TRANSFER_FUNCTION_SRGB ? 13 : 8;
            return true;
        }
        if (primaries && info->bits_per_sample == 16 &&
            (color.transfer_function == JXL_TRANSFER_FUNCTION_PQ ||
             color.transfer_function == JXL_TRANSFER_FUNCTION_HLG)) {
            frame->primaries = primaries;
            frame->transfer = color.transfer_function == JXL_TRANSFER_FUNCTION_PQ ? 16 : 18;
            return true;
        }
    }
    if (structured && (color.transfer_function == JXL_TRANSFER_FUNCTION_PQ ||
        color.transfer_function == JXL_TRANSFER_FUNCTION_HLG)) {
        return false;
    }
    // Check the actual decoder output ICC, not the source profile name or a guessed transfer.
    size_t size = 0;
    if (JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_DATA, &size) != JXL_DEC_SUCCESS ||
        !size || size > 4 * 1024 * 1024) {
        return false;
    }
    unsigned char *profile = g_try_malloc(size);
    if (!profile || JxlDecoderGetColorAsICCProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
        profile, size) != JXL_DEC_SUCCESS) {
        g_free(profile);
        return false;
    }
    if (image_sequence_rec2020_profile_matches(profile, size)) {
        frame->primaries = 9;
        frame->transfer = 14;
        g_free(profile);
        return true;
    }
    // A verified decoder-output RGB ICC can use the existing worker CMM. Do not
    // infer its primaries from the profile name or accept unhandled HDR signaling.
    int primaries = 0, transfer = 0;
    cmsHPROFILE icc = image_codec_hdr_icc_signaling(profile, size, &primaries, &transfer) == 0 ?
        cmsOpenProfileFromMem(profile, (cmsUInt32Number)size) : NULL;
    bool ok = icc && cmsGetColorSpace(icc) == cmsSigRgbData &&
        cmsIsIntentSupported(icc, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_INPUT);
    if (icc) {
        cmsCloseProfile(icc);
    }
    if (ok) {
        frame->icc = profile;
        frame->icc_size = size;
    } else {
        g_free(profile);
    }
    return ok;
}

/** Decodes the coalesced displayed frames and optionally verifies every expected delay. */
static int decode_animation(const char *path, unsigned index, ImageSequenceFrame *frame,
                             unsigned expected_count, const uint32_t *delays, unsigned known_count,
                             uint64_t *timing, unsigned timing_capacity)
{
    memset(frame, 0, sizeof(*frame));
    FILE *file = fopen(path, "rb");
    if (!file) {
        return -1;
    }
    struct stat status;
    void *input = MAP_FAILED;
    size_t length = 0, size = 0;
    unsigned char *pixels = NULL;
    JxlDecoder *decoder = NULL;
    JxlBasicInfo info = {0};
    JxlFrameHeader header = {0};
    JxlPixelFormat format = {4, JXL_TYPE_UINT8, JXL_BIG_ENDIAN, 0};
    uint64_t ticks = 0, timestamp = 0, duration = 0;
    unsigned count = 0;
    bool have_frame = false, color = false;
    int result = -1;
    if (fstat(fileno(file), &status) || status.st_size <= 0) {
        goto done;
    }
    // Inspect still headers without imposing the animation input-size limit on still decoding.
    length = (uint64_t)status.st_size > JXL_SEQUENCE_MAX_BYTES ?
        JXL_SEQUENCE_MAX_BYTES : (size_t)status.st_size;
    input = mmap(NULL, length, PROT_READ, MAP_PRIVATE, fileno(file), 0);
    decoder = JxlDecoderCreate(NULL);
    if (input == MAP_FAILED || !decoder ||
        JxlDecoderSetCoalescing(decoder, JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSubscribeEvents(decoder, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING |
            JXL_DEC_FRAME | (timing ? 0 : JXL_DEC_FULL_IMAGE)) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(decoder, input, length) != JXL_DEC_SUCCESS) {
        goto done;
    }
    JxlDecoderCloseInput(decoder);
    for (;;) {
        JxlDecoderStatus event = JxlDecoderProcessInput(decoder);
        if (event == JXL_DEC_BASIC_INFO) {
            if (JxlDecoderGetBasicInfo(decoder, &info) != JXL_DEC_SUCCESS) {
                break;
            }
            if (!info.have_animation) {
                result = 0;
                break;
            }
            if (isfinite(info.intensity_target) && info.intensity_target > 0 &&
                isfinite(info.min_nits) && info.min_nits >= 0 &&
                info.min_nits <= info.intensity_target && isfinite(info.linear_below) &&
                info.linear_below >= 0) {
                frame->jxl_intensity_target = info.intensity_target;
                frame->jxl_min_nits = info.min_nits;
                frame->jxl_linear_below = info.linear_below;
                frame->jxl_relative_to_max_display = info.relative_to_max_display != 0;
            }
            frame->width = info.xsize;
            frame->height = info.ysize;
            frame->depth = info.bits_per_sample;
            frame->loops = info.animation.num_loops;
            size = canvas_size(frame->width, frame->height, frame->depth);
            if ((uint64_t)status.st_size > JXL_SEQUENCE_MAX_BYTES || !size ||
                frame->loops > 65535 || info.exponent_bits_per_sample ||
                info.num_color_channels != 3 || info.alpha_premultiplied ||
                info.num_extra_channels != (info.alpha_bits ? 1u : 0u) ||
                (info.alpha_bits && (info.alpha_bits != frame->depth ||
                                     info.alpha_exponent_bits))) {
                break;
            }
            format.data_type = frame->depth == 16 ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8;
        } else if (event == JXL_DEC_COLOR_ENCODING) {
            color = decode_profile(decoder, &info, frame);
            if (color && frame->transfer == 18) {
                double gamma;
                frame->hlg_peak_nits = info.intensity_target == 0 ? 1000 : info.intensity_target;
                color = image_codec_hlg_resolve_gamma(frame->hlg_peak_nits, 0, &gamma);
            }
            if (!color) {
                break;
            }
        } else if (event == JXL_DEC_FRAME) {
            uint64_t end;
            if (!color || have_frame || count >= JXL_SEQUENCE_MAX_FRAMES ||
                (uint64_t)frame->width * frame->height * (count + 1) > JXL_SEQUENCE_MAX_WORK ||
                JxlDecoderGetFrameHeader(decoder, &header) != JXL_DEC_SUCCESS ||
                !header.duration || !tick_time(ticks, &info.animation, &timestamp) ||
                !tick_time(ticks + header.duration, &info.animation, &end) || end <= timestamp) {
                break;
            }
            duration = end - timestamp;
            if (duration > 2147483647000ULL) {
                break;
            }
            if (expected_count && (count >= expected_count ||
                duration != (uint64_t)delays[count] * 1000)) {
                break;
            }
            if (timing) {
                if (count >= timing_capacity) {
                    break;
                }
                timing[count++] = duration;
                ticks += header.duration;
            } else {
                have_frame = true;
            }
        } else if (event == JXL_DEC_NEED_IMAGE_OUT_BUFFER && timing) {
            if (JxlDecoderSkipCurrentFrame(decoder) != JXL_DEC_SUCCESS) {
                break;
            }
        } else if (event == JXL_DEC_NEED_IMAGE_OUT_BUFFER && have_frame) {
            size_t required;
            if (JxlDecoderImageOutBufferSize(decoder, &format, &required) != JXL_DEC_SUCCESS ||
                required != size) {
                break;
            }
            if (!pixels) {
                pixels = g_try_malloc(size);
            }
            if (!pixels || JxlDecoderSetImageOutBuffer(decoder, &format, pixels, size) !=
                JXL_DEC_SUCCESS) {
                break;
            }
        } else if (event == JXL_DEC_FULL_IMAGE && have_frame && pixels) {
            if (count == index) {
                frame->pixels = pixels;
                pixels = NULL;
                frame->timestamp_us = timestamp;
                frame->duration_us = duration;
            }
            ticks += header.duration;
            count++;
            have_frame = false;
            if (known_count && frame->pixels) {
                // The document has already decoded and validated the complete source.
                // A source-stamped indexed read need not materialize later frames again.
                if (count <= known_count && (!header.is_last || count == known_count)) {
                    frame->count = known_count;
                    result = 1;
                }
                break;
            }
        } else if (event == JXL_DEC_SUCCESS) {
            if (!have_frame && count >= 2 && (timing ? true : frame->pixels != NULL) &&
                (!expected_count || count == expected_count)) {
                frame->count = count;
                result = 1;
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
    if (input != MAP_FAILED) {
        munmap(input, length);
    }
    fclose(file);
    g_free(pixels);
    if (result != 1) {
        g_free(frame->pixels);
        frame->pixels = NULL;
    }
    if (result != 1 || timing) {
        g_free(frame->icc);
        frame->icc = NULL;
        frame->icc_size = 0;
    }
    return result;
}

/** Exposes one fully coalesced frame without treating an unsupported animation as a still. */
int image_sequence_read_jxl(const char *path, unsigned index, ImageSequenceFrame *frame)
{
    return decode_animation(path, index, frame, 0, NULL, 0, NULL, 0);
}

/** Reopens an indexed frame from a previously validated, unchanged animation. */
int image_sequence_read_jxl_known(const char *path, unsigned index, unsigned count,
                                  ImageSequenceFrame *frame)
{
    if (count < 2 || count > JXL_SEQUENCE_MAX_FRAMES || index >= count) {
        return -1;
    }
    return decode_animation(path, index, frame, 0, NULL, count, NULL, 0);
}

/** Collects the displayed frame header durations without a full-canvas output buffer. */
unsigned image_sequence_jxl_timing(const char *path, uint64_t *durations, unsigned capacity)
{
    ImageSequenceFrame frame;
    if (!durations || capacity < 2) {
        return 0;
    }
    return decode_animation(path, 0, &frame, 0, NULL, 0, durations, capacity) == 1 ?
        frame.count : 0;
}

/** Initializes one image-native animation with the normalized staging color contract. */
JxlSequenceWriter *image_jxl_sequence_create_tone(unsigned width, unsigned height, unsigned depth,
    unsigned transfer, unsigned loops, int quality, bool lossless, double minimum,
    double threshold, bool relative)
{
    double target = transfer == 16 ? IMAGE_PQ_PEAK_NITS : transfer == 18 ? IMAGE_HLG_PEAK_NITS :
        IMAGE_WORKING_WHITE_NITS;
    if (!image_codec_jxl_tone_valid(target, minimum, threshold, relative) ||
        (minimum > 0 && !lossless) ||
        ((transfer == 13 || transfer == 14) && (minimum != 0 || threshold != 0 || relative)) ||
        !canvas_size(width, height, depth) || loops > 65535 || quality < 1 || quality > 100 ||
        (transfer != 13 && transfer != 14 && transfer != 16 && transfer != 18) ||
        ((transfer == 16 || transfer == 18) && depth != 16)) {
        return NULL;
    }
    JxlSequenceWriter *writer = g_try_malloc0_n(1, sizeof(*writer));
    if (!writer) {
        return NULL;
    }
    writer->width = width;
    writer->height = height;
    writer->depth = depth;
    writer->transfer = transfer;
    writer->loops = loops;
    writer->minimum = minimum;
    writer->threshold = threshold;
    writer->relative = relative;
    writer->encoder = JxlEncoderCreate(NULL);
    if (!writer->encoder) {
        goto fail;
    }
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = width;
    info.ysize = height;
    info.bits_per_sample = depth;
    info.num_color_channels = 3;
    info.num_extra_channels = 1;
    info.alpha_bits = depth;
    info.uses_original_profile = JXL_TRUE;
    info.have_animation = JXL_TRUE;
    info.animation.tps_numerator = 1000;
    info.animation.tps_denominator = 1;
    info.animation.num_loops = loops;
    info.intensity_target = target;
    info.min_nits = minimum;
    info.linear_below = threshold;
    info.relative_to_max_display = relative;
    JxlColorEncoding color;
    JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
    if (transfer == 16 || transfer == 18) {
        color.primaries = JXL_PRIMARIES_2100;
        color.transfer_function = transfer == 16 ? JXL_TRANSFER_FUNCTION_PQ :
            JXL_TRANSFER_FUNCTION_HLG;
    }
    if (JxlEncoderSetBasicInfo(writer->encoder, &info) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    if (transfer == 14) {
        // JPEG XL has no distinct BT.2020 OETF enum; preserve the precise ICC curve.
        cmsHPROFILE profile = image_sequence_rec2020_profile();
        cmsUInt32Number size = 0;
        unsigned char *data = NULL;
        bool ok = profile && cmsSaveProfileToMem(profile, NULL, &size) && size > 0 &&
            size <= 4 * 1024 * 1024 && (data = g_try_malloc(size)) != NULL &&
            cmsSaveProfileToMem(profile, data, &size) &&
            JxlEncoderSetICCProfile(writer->encoder, data, size) == JXL_ENC_SUCCESS;
        g_free(data);
        if (profile) {
            cmsCloseProfile(profile);
        }
        if (!ok) {
            goto fail;
        }
    } else if (JxlEncoderSetColorEncoding(writer->encoder, &color) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    writer->settings = JxlEncoderFrameSettingsCreate(writer->encoder, NULL);
    if (!writer->settings || JxlEncoderSetFrameLossless(writer->settings, lossless) !=
        JXL_ENC_SUCCESS || JxlEncoderSetFrameDistance(writer->settings, lossless ? 0 :
        JxlEncoderDistanceFromQuality(quality)) != JXL_ENC_SUCCESS ||
        JxlEncoderSetExtraChannelDistance(writer->settings, 0, 0) != JXL_ENC_SUCCESS) {
        goto fail;
    }
    return writer;
fail:
    image_jxl_sequence_free(writer);
    return NULL;
}

/** Creates an animation with the original default tone-mapping metadata. */
JxlSequenceWriter *image_jxl_sequence_create(unsigned width, unsigned height, unsigned depth,
    unsigned transfer, unsigned loops, int quality, bool lossless)
{
    return image_jxl_sequence_create_tone(width, height, depth, transfer, loops, quality,
        lossless, 0, 0, false);
}

/** Encodes one full replacement frame, without changing its timing or alpha policy. */
bool image_jxl_sequence_add(JxlSequenceWriter *writer, const unsigned char *pixels,
                            uint32_t delay_ms)
{
    if (!writer || !pixels) {
        return false;
    }
    if (writer->minimum > 0) {
        size_t count = (size_t)writer->width * writer->height;
        for (size_t i = 0; i < count; i++) {
            double codes[3];
            for (unsigned c = 0; c < 3; c++) {
                const unsigned char *sample = pixels + i * 8 + c * 2;
                codes[c] = ((unsigned)sample[0] << 8 | sample[1]) / 65535.0;
            }
            if (image_codec_hdr_code_luminance(codes, writer->transfer) < writer->minimum) {
                return false;
            }
        }
    }
    JxlFrameHeader header;
    JxlEncoderInitFrameHeader(&header);
    header.duration = delay_ms;
    JxlPixelFormat format = {4, writer->depth == 16 ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8,
                             JXL_BIG_ENDIAN, 0};
    return delay_ms && JxlEncoderSetFrameHeader(writer->settings, &header) == JXL_ENC_SUCCESS &&
        JxlEncoderAddImageFrame(writer->settings, &format, pixels,
            canvas_size(writer->width, writer->height, writer->depth)) == JXL_ENC_SUCCESS;
}

/** Finishes output in bounded chunks and validates all presentation timing on read-back. */
bool image_jxl_sequence_finish(JxlSequenceWriter *writer, const char *path, unsigned count,
                               const uint32_t *delays)
{
    JxlEncoderCloseInput(writer->encoder);
    FILE *file = fopen(path, "wb");
    if (!file) {
        return false;
    }
    size_t written = 0;
    JxlEncoderStatus status;
    bool ok = true;
    do {
        unsigned char buffer[65536], *next = buffer;
        size_t available = sizeof(buffer);
        status = JxlEncoderProcessOutput(writer->encoder, &next, &available);
        size_t size = sizeof(buffer) - available;
        if (size > JXL_SEQUENCE_MAX_BYTES - written ||
            fwrite(buffer, 1, size, file) != size) {
            ok = false;
            break;
        }
        written += size;
    } while (status == JXL_ENC_NEED_MORE_OUTPUT);
    ok = fclose(file) == 0 && ok && status == JXL_ENC_SUCCESS;
    if (ok) {
        ImageSequenceFrame actual;
        ok = decode_animation(path, 0, &actual, count, delays, 0, NULL, 0) == 1 &&
            actual.width == writer->width && actual.height == writer->height &&
            actual.depth == writer->depth && actual.transfer == writer->transfer &&
            actual.primaries == (writer->transfer == 13 ? 1u : 9u) &&
            actual.count == count && actual.loops == writer->loops;
        if (ok && (writer->minimum != 0 || writer->threshold != 0 || writer->relative)) {
            ok = image_codec_jxl_tone_matches(writer->transfer == 16 ? 10000 : 1000,
                    actual.jxl_intensity_target) &&
                image_codec_jxl_tone_matches(writer->minimum, actual.jxl_min_nits) &&
                actual.jxl_min_nits <= (float)writer->minimum &&
                image_codec_jxl_tone_matches(writer->threshold, actual.jxl_linear_below) &&
                writer->relative == actual.jxl_relative_to_max_display;
        }
        g_free(actual.pixels);
        g_free(actual.icc);
    }
    return ok;
}

/** Releases owned encoder state after completion or failure. */
void image_jxl_sequence_free(JxlSequenceWriter *writer)
{
    if (writer) {
        if (writer->encoder) {
            JxlEncoderDestroy(writer->encoder);
        }
        g_free(writer);
    }
}
