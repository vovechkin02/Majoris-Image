#include <avif/avif.h>
#include <stdio.h>
#include <string.h>

/** Generates a long lossless identity-matrix AVIF animation for profiling. */
int
main(int argc, char **argv)
{
    int keyframes = argc == 2 && !strcmp(argv[1], "--keyframes");
    int large = argc == 2 && !strcmp(argv[1], "--large");
    if (argc != 1 && !keyframes && !large) {
        return 1;
    }
    avifImage *image = avifImageCreate(large ? 640 : 320, large ? 480 : 240,
                                     8, AVIF_PIXEL_FORMAT_YUV444);
    avifEncoder *encoder = avifEncoderCreate();
    avifRWData encoded = AVIF_DATA_EMPTY;
    int status = 1;
    if (!image || !encoder) {
        goto done;
    }
    image->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
    image->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB;
    image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
    image->yuvRange = AVIF_RANGE_FULL;
    if (avifImageAllocatePlanes(image, AVIF_PLANES_YUV) != AVIF_RESULT_OK) {
        goto done;
    }
    encoder->maxThreads = 1;
    encoder->quality = AVIF_QUALITY_LOSSLESS;
    encoder->speed = 8;
    encoder->timescale = 1000;
    encoder->repetitionCount = AVIF_REPETITION_COUNT_INFINITE;
    if (keyframes) {
        encoder->keyframeInterval = 16;
    }
    for (unsigned int frame = 0; frame < (large ? 4U : 128U); frame++) {
        // Identity YUV stores G, B, R in full-range planes.
        const uint8_t components[] = {(uint8_t)(frame * 3 + 19),
                                      (uint8_t)(frame * 7 + 31), (uint8_t)frame};
        for (unsigned int c = 0; c < 3; c++) {
            for (unsigned int y = 0; y < image->height; y++) {
                memset(image->yuvPlanes[c] + y * image->yuvRowBytes[c],
                       components[c], image->width);
            }
        }
        if (avifEncoderAddImage(encoder, image, 40, AVIF_ADD_IMAGE_FLAG_NONE) != AVIF_RESULT_OK) {
            goto done;
        }
    }
    if (avifEncoderFinish(encoder, &encoded) == AVIF_RESULT_OK &&
        fwrite(encoded.data, 1, encoded.size, stdout) == encoded.size && fflush(stdout) == 0) {
        status = 0;
    }
done:
    avifRWDataFree(&encoded);
    if (encoder) {
        avifEncoderDestroy(encoder);
    }
    if (image) {
        avifImageDestroy(image);
    }
    return status;
}
