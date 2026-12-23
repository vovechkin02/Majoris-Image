#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <jxl/encode.h>

/** Generates the tiny regression or long profiling lossless JPEG XL animation. */
int
main(int argc, char **argv)
{
    int long_sequence = argc == 2 && !strcmp(argv[1], "--long");
    if (argc != 1 && !long_sequence) {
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
    info.uses_original_profile = JXL_TRUE;
    info.have_animation = JXL_TRUE;
    info.animation.tps_numerator = 1000;
    info.animation.tps_denominator = 1;
    info.animation.num_loops = long_sequence ? 0 : 2;
    if (long_sequence) {
        info.intensity_target = 255;
    }
    JxlColorEncoding color;
    JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
    int success = JxlEncoderSetBasicInfo(encoder, &info) == JXL_ENC_SUCCESS &&
        JxlEncoderSetColorEncoding(encoder, &color) == JXL_ENC_SUCCESS;
    JxlPixelFormat format = {3, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    size_t length = (size_t)info.xsize * info.ysize * 3;
    uint8_t *pixels = malloc(length);
    success = success && pixels != NULL;
    unsigned int count = long_sequence ? 128 : 3;
    for (unsigned int frame = 0; success && frame < count; frame++) {
        JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
        JxlFrameHeader header;
        JxlEncoderInitFrameHeader(&header);
        header.duration = long_sequence ? 40 : 100 * (frame + 1);
        memset(pixels, 0, length);
        for (size_t i = 0; i < length; i += 3) {
            if (long_sequence) {
                pixels[i] = (uint8_t)frame;
                pixels[i + 1] = (uint8_t)(frame * 3 + 19);
                pixels[i + 2] = (uint8_t)(frame * 7 + 31);
            } else {
                pixels[i + frame] = 255;
            }
        }
        success = settings && JxlEncoderSetFrameLossless(settings, JXL_TRUE) == JXL_ENC_SUCCESS &&
            JxlEncoderSetFrameHeader(settings, &header) == JXL_ENC_SUCCESS &&
            JxlEncoderAddImageFrame(settings, &format, pixels, length) == JXL_ENC_SUCCESS;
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
