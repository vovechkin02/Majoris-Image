#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <jxl/encode.h>
#include <lcms2.h>

/** Embeds a nonstandard RGB profile to require the decoder's ICC conversion path. */
static int
set_custom_profile(JxlEncoder *encoder)
{
    cmsCIExyY white = {0.3457, 0.3585, 1};
    cmsCIExyYTRIPLE primaries = {{0.64, 0.33, 1}, {0.30, 0.60, 1}, {0.15, 0.06, 1}};
    cmsToneCurve *curve = cmsBuildGamma(NULL, 1.8);
    if (!curve) {
        return 0;
    }
    cmsToneCurve *curves[] = {curve, curve, curve};
    cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    if (!profile) {
        return 0;
    }
    cmsUInt32Number length = 0;
    int success = cmsSaveProfileToMem(profile, NULL, &length);
    unsigned char *bytes = success && length ? malloc(length) : NULL;
    success = bytes && cmsSaveProfileToMem(profile, bytes, &length) &&
        JxlEncoderSetICCProfile(encoder, bytes, length) == JXL_ENC_SUCCESS;
    free(bytes);
    cmsCloseProfile(profile);
    return success;
}

/** Generates small lossless, lossy, reference, ICC, HDR or long JPEG XL animations. */
int
main(int argc, char **argv)
{
    int long_sequence = argc == 2 && !strcmp(argv[1], "--long");
    int reference = argc == 2 && !strcmp(argv[1], "--reference");
    int lossy = argc == 2 && (!strcmp(argv[1], "--lossy") ||
        !strcmp(argv[1], "--lossy-dependent"));
    int icc_alpha = argc == 2 && !strcmp(argv[1], "--icc-alpha");
    int icc = icc_alpha || (argc == 2 && !strcmp(argv[1], "--icc"));
    int dependent = reference || (argc == 2 && (!strcmp(argv[1], "--dependent") ||
        !strcmp(argv[1], "--lossy-dependent") || !strcmp(argv[1], "--icc")));
    int hdr_alpha = argc == 2 && !strcmp(argv[1], "--hdr-alpha");
    int alpha16 = hdr_alpha || icc_alpha;
    if (argc != 1 && !long_sequence && !dependent && !alpha16 && !lossy) {
        return 1;
    }
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    if (!encoder) {
        return 1;
    }
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = long_sequence ? 320 : 3;
    info.ysize = long_sequence ? 240 : 2;
    info.bits_per_sample = 8;
    info.num_color_channels = 3;
    info.uses_original_profile = lossy ? JXL_FALSE : JXL_TRUE;
    info.have_animation = JXL_TRUE;
    info.animation.tps_numerator = 1000;
    info.animation.tps_denominator = 1;
    info.animation.num_loops = long_sequence ? 0 : 2;
    if (long_sequence) {
        info.intensity_target = 255;
    }
    if (alpha16) {
        info.bits_per_sample = 16;
        info.alpha_bits = 16;
        info.num_extra_channels = 1;
        info.intensity_target = hdr_alpha ? 1000 : 255;
    }
    JxlColorEncoding color;
    JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
    if (hdr_alpha) {
        color.primaries = JXL_PRIMARIES_2100;
        color.transfer_function = JXL_TRANSFER_FUNCTION_PQ;
    }
    int success = JxlEncoderSetBasicInfo(encoder, &info) == JXL_ENC_SUCCESS &&
        (icc ? set_custom_profile(encoder) :
         JxlEncoderSetColorEncoding(encoder, &color) == JXL_ENC_SUCCESS);
    JxlPixelFormat format = {alpha16 ? 4U : 3U,
        alpha16 ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    size_t length = (size_t)info.xsize * info.ysize * (alpha16 ? 8 : 3);
    uint8_t *pixels = malloc(length);
    success = success && pixels != NULL;
    unsigned int count = long_sequence ? 128 : 3;
    for (unsigned int frame = 0; success && frame < count; frame++) {
        JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
        JxlFrameHeader header;
        JxlEncoderInitFrameHeader(&header);
        header.duration = reference && frame == 0 ? 0 :
            long_sequence ? 40 : 100 * (frame + 1);
        size_t frame_length = length;
        if (dependent) {
            // Each cropped frame updates one pixel of the previously saved canvas.
            if (frame > 0) {
                header.layer_info.have_crop = JXL_TRUE;
                header.layer_info.crop_x0 = frame - 1;
                header.layer_info.xsize = 1;
                header.layer_info.ysize = 1;
                header.layer_info.blend_info.source = frame;
                frame_length = 3;
            }
            header.layer_info.save_as_reference = frame < 2 ? frame + 1 : 0;
        }
        memset(pixels, 0, frame_length);
        for (size_t i = 0; i < frame_length; i += alpha16 ? 8 : 3) {
            if (alpha16) {
                uint16_t *samples = (uint16_t *)(pixels + i);
                samples[0] = (uint16_t)(12000 + frame * 8000 + i);
                samples[1] = 23456;
                samples[2] = 34567;
                samples[3] = (uint16_t)(10000 + frame * 15000);
            } else if (long_sequence) {
                pixels[i] = (uint8_t)frame;
                pixels[i + 1] = (uint8_t)(frame * 3 + 19);
                pixels[i + 2] = (uint8_t)(frame * 7 + 31);
            } else {
                pixels[i + frame] = 255;
            }
        }
        success = settings &&
            JxlEncoderSetFrameLossless(settings, lossy ? JXL_FALSE : JXL_TRUE) == JXL_ENC_SUCCESS &&
            JxlEncoderSetFrameHeader(settings, &header) == JXL_ENC_SUCCESS &&
            JxlEncoderAddImageFrame(settings, &format, pixels, frame_length) == JXL_ENC_SUCCESS;
    }
    if (success) {
        JxlEncoderCloseInput(encoder);
        JxlEncoderStatus status;
        do {
            uint8_t buffer[4096];
            uint8_t *next = buffer;
            size_t available = sizeof buffer;
            status = JxlEncoderProcessOutput(encoder, &next, &available);
            size_t length = sizeof buffer - available;
            success = fwrite(buffer, 1, length, stdout) == length;
        } while (success && status == JXL_ENC_NEED_MORE_OUTPUT);
        success = success && status == JXL_ENC_SUCCESS;
    }
    free(pixels);
    JxlEncoderDestroy(encoder);
    return success && fflush(stdout) == 0 ? 0 : 1;
}
