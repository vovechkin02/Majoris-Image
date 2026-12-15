#include <stdint.h>
#include <stdio.h>

#include <jxl/encode.h>

/** Generates a tiny independent lossless animation for the native regression suite. */
int
main(void)
{
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    if (!encoder) {
        return 1;
    }
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = 3;
    info.ysize = 2;
    info.bits_per_sample = 8;
    info.num_color_channels = 3;
    info.uses_original_profile = JXL_TRUE;
    info.have_animation = JXL_TRUE;
    info.animation.tps_numerator = 1000;
    info.animation.tps_denominator = 1;
    info.animation.num_loops = 2;
    JxlColorEncoding color;
    JxlColorEncodingSetToSRGB(&color, JXL_FALSE);
    int success = JxlEncoderSetBasicInfo(encoder, &info) == JXL_ENC_SUCCESS &&
        JxlEncoderSetColorEncoding(encoder, &color) == JXL_ENC_SUCCESS;
    JxlPixelFormat format = {3, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    for (unsigned int frame = 0; success && frame < 3; frame++) {
        JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
        JxlFrameHeader header;
        JxlEncoderInitFrameHeader(&header);
        header.duration = 100 * (frame + 1);
        uint8_t pixels[18] = {0};
        for (unsigned int i = 0; i < 6; i++) {
            pixels[i * 3 + frame] = 255;
        }
        success = settings && JxlEncoderSetFrameLossless(settings, JXL_TRUE) == JXL_ENC_SUCCESS &&
            JxlEncoderSetFrameHeader(settings, &header) == JXL_ENC_SUCCESS &&
            JxlEncoderAddImageFrame(settings, &format, pixels, sizeof pixels) == JXL_ENC_SUCCESS;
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
    JxlEncoderDestroy(encoder);
    return success && fflush(stdout) == 0 ? 0 : 1;
}
