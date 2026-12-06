#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <avif/avif.h>

/** Encodes and decodes actual timed HDR content-light properties before enabling the feature. */
int main(void)
{
    avifEncoder *encoder = avifEncoderCreate();
    avifDecoder *decoder = avifDecoderCreate();
    avifImage *image = avifImageCreate(4, 4, 10, AVIF_PIXEL_FORMAT_YUV444);
    avifRWData data = AVIF_DATA_EMPTY;
    avifRGBImage rgb = {0};
    bool ok = encoder && decoder && image;
    if (ok) {
        encoder->maxThreads = 1;
        encoder->speed = 8;
        encoder->timescale = 1000;
        image->colorPrimaries = AVIF_COLOR_PRIMARIES_BT2020;
        image->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SMPTE2084;
        image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
        image->yuvRange = AVIF_RANGE_FULL;
        image->clli.maxCLL = 800;
        image->clli.maxPALL = 250;
        avifRGBImageSetDefaults(&rgb, image);
        rgb.format = AVIF_RGB_FORMAT_RGB;
        rgb.depth = 10;
        ok = avifRGBImageAllocatePixels(&rgb) == AVIF_RESULT_OK;
    }
    for (unsigned frame = 0; ok && frame < 2; frame++) {
        for (unsigned row = 0; row < 4; row++) {
            uint16_t *samples = (uint16_t *)(rgb.pixels + row * rgb.rowBytes);
            for (unsigned sample = 0; sample < 12; sample++) {
                samples[sample] = 300 + 50 * frame;
            }
        }
        ok = avifImageRGBToYUV(image, &rgb) == AVIF_RESULT_OK &&
            avifEncoderAddImage(encoder, image, 100, AVIF_ADD_IMAGE_FLAG_NONE) == AVIF_RESULT_OK;
    }
    if (ok) {
        ok = avifEncoderFinish(encoder, &data) == AVIF_RESULT_OK &&
            avifDecoderSetSource(decoder, AVIF_DECODER_SOURCE_TRACKS) == AVIF_RESULT_OK &&
            avifDecoderSetIOMemory(decoder, data.data, data.size) == AVIF_RESULT_OK &&
            avifDecoderParse(decoder) == AVIF_RESULT_OK && decoder->imageCount == 2;
    }
    for (unsigned frame = 0; ok && frame < 2; frame++) {
        ok = avifDecoderNextImage(decoder) == AVIF_RESULT_OK &&
            decoder->image->clli.maxCLL == 800 && decoder->image->clli.maxPALL == 250;
    }
    avifRGBImageFreePixels(&rgb);
    if (image) {
        avifImageDestroy(image);
    }
    if (encoder) {
        avifEncoderDestroy(encoder);
    }
    if (decoder) {
        avifDecoderDestroy(decoder);
    }
    avifRWDataFree(&data);
    return ok ? 0 : 1;
}
