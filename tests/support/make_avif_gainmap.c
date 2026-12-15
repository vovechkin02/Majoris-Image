#include <avif/avif.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Generates a tiny lossless constant 4x gain-map AVIF for numerical regression tests. */
int
main(int argc, char **argv)
{
    int deep_profile = argc == 2 && !strcmp(argv[1], "--deep-icc-alpha");
    int deep = argc == 2 && (!strcmp(argv[1], "--deep") || deep_profile);
    int associated = argc == 2 && !strcmp(argv[1], "--associated");
    int varying = argc == 2 && !strcmp(argv[1], "--varying");
    avifImage *base = avifImageCreate(4, 2, deep ? 12 : 8, AVIF_PIXEL_FORMAT_YUV444);
    avifEncoder *encoder = avifEncoderCreate();
    avifRWData encoded = AVIF_DATA_EMPTY;
    int status = 1;
    if (!base || !encoder) {
        goto done;
    }
    int apple = argc == 2 && (!strcmp(argv[1], "--apple") || !strcmp(argv[1], "--apple-oriented"));
    int pq_base = argc == 2 && !strcmp(argv[1], "--icc-base-pq");
    int hlg_base = argc == 2 && !strcmp(argv[1], "--icc-base-hlg");
    int profile_only = argc == 2 && (!strcmp(argv[1], "--icc-base") || pq_base || hlg_base);
    int high_gain = argc == 2 && !strcmp(argv[1], "--high-gain");
    int curve_gain = argc == 2 && !strcmp(argv[1], "--curve-gain");
    int hdr_base = argc == 2 && !strcmp(argv[1], "--hdr-base");
    int combined = argc == 2 && (!strcmp(argv[1], "--alpha-oriented") ||
        !strcmp(argv[1], "--icc-alpha-oriented") || !strcmp(argv[1], "--alpha") || associated || varying || deep_profile);
    int color = argc == 2 && !strcmp(argv[1], "--icc-color");
    int alternate_profile = argc == 2 && !strcmp(argv[1], "--icc-alt");
    unsigned char profile[65536];
    size_t profile_length = 0;
    if (apple) {
        unsigned char exif[1024];
        size_t length = fread(exif, 1, sizeof exif, stdin);
        const char xmp[] = "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF "
            "xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description "
            "xmlns:hdrgm=\"http://ns.apple.com/HDRGainMap/1.0/\" "
            "hdrgm:HDRGainMapVersion=\"65536\"/></rdf:RDF></x:xmpmeta>";
        if (length < 8 || length == sizeof exif || ferror(stdin) ||
            avifImageSetMetadataExif(base, exif, length) != AVIF_RESULT_OK ||
            avifImageSetMetadataXMP(base, (const uint8_t *)xmp, sizeof xmp - 1) != AVIF_RESULT_OK) {
            goto done;
        }
    } else if (profile_only || color || alternate_profile || deep_profile || (argc == 2 &&
        (!strcmp(argv[1], "--icc") || !strcmp(argv[1], "--icc-alpha-oriented")))) {
        profile_length = fread(profile, 1, sizeof profile, stdin);
        if (profile_length < 128 || profile_length == sizeof profile || ferror(stdin) ||
            (!alternate_profile && avifImageSetProfileICC(base, profile, profile_length) != AVIF_RESULT_OK)) {
            goto done;
        }
    } else if (high_gain || curve_gain || hdr_base) {
        // The same synthetic contract can be encoded with or without an ICC profile.
        profile_length = fread(profile, 1, sizeof profile, stdin);
        if (ferror(stdin) || profile_length == sizeof profile || (profile_length &&
            (profile_length < 128 || avifImageSetProfileICC(base, profile, profile_length) != AVIF_RESULT_OK))) {
            goto done;
        }
    } else if (argc != 1 && !combined && !deep) {
        goto done;
    }
    base->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
    base->transferCharacteristics = pq_base || hdr_base ? AVIF_TRANSFER_CHARACTERISTICS_SMPTE2084 :
        hlg_base ? AVIF_TRANSFER_CHARACTERISTICS_HLG : AVIF_TRANSFER_CHARACTERISTICS_SRGB;
    base->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
    base->yuvRange = AVIF_RANGE_FULL;
    if (avifImageAllocatePlanes(base, AVIF_PLANES_YUV) != AVIF_RESULT_OK) {
        goto done;
    }
    for (unsigned int c = 0; c < 3; c++) {
        for (unsigned int y = 0; y < base->height; y++) {
            if (deep) {
                uint16_t *row = (uint16_t *)(base->yuvPlanes[c] + y * base->yuvRowBytes[c]);
                for (unsigned int x = 0; x < base->width; x++) {
                    row[x] = 2048 + x + y * 4;
                }
            } else {
                memset(base->yuvPlanes[c] + y * base->yuvRowBytes[c], 200, base->width);
            }
        }
    }
    if (profile_only || color || alternate_profile) {
        const unsigned char components[] = {128, 64, 192}; // Identity YUV stores G, B, R.
        for (unsigned int c = 0; c < 3; c++) {
            for (unsigned int y = 0; y < base->height; y++) {
                memset(base->yuvPlanes[c] + y * base->yuvRowBytes[c], components[c], base->width);
            }
        }
        if (profile_only) {
            encoder->maxThreads = 1;
            encoder->quality = AVIF_QUALITY_LOSSLESS;
            if (avifEncoderWrite(encoder, base, &encoded) == AVIF_RESULT_OK &&
                fwrite(encoded.data, 1, encoded.size, stdout) == encoded.size) {
                status = 0;
            }
            goto done;
        }
    }
    if (combined) {
        if (!associated && !varying && strcmp(argv[1], "--alpha")) {
            base->transformFlags |= AVIF_TRANSFORM_IROT;
            base->irot.angle = 1;
        }
        if (avifImageAllocatePlanes(base, AVIF_PLANES_A) != AVIF_RESULT_OK) {
            goto done;
        }
        base->alphaPremultiplied = associated;
        for (unsigned int y = 0; y < base->height; y++) {
            for (unsigned int x = 0; x < base->width; x++) {
                if (deep_profile) {
                    for (unsigned int c = 0; c < 3; c++) {
                        uint16_t *row = (uint16_t *)(base->yuvPlanes[c] + y * base->yuvRowBytes[c]);
                        row[x] = 2048 + x + y * 4;
                    }
                    uint16_t *alpha_row = (uint16_t *)(base->alphaPlane + y * base->alphaRowBytes);
                    alpha_row[x] = 500 + 257 * x + 11 * y;
                    continue;
                }
                unsigned int alpha = 32 + 48 * x + 16 * y;
                unsigned int value = 120 + 24 * x + 8 * y;
                if (associated) {
                    value = (value * alpha + 127) / 255;
                }
                for (unsigned int c = 0; c < 3; c++) {
                    base->yuvPlanes[c][y * base->yuvRowBytes[c] + x] = value;
                }
                base->alphaPlane[y * base->alphaRowBytes + x] = alpha;
            }
        }
    }
    if (apple) {
        if (!strcmp(argv[1], "--apple-oriented")) {
            base->transformFlags |= AVIF_TRANSFORM_IROT;
            base->irot.angle = 1;
        }
        if (avifImageAllocatePlanes(base, AVIF_PLANES_A) != AVIF_RESULT_OK) {
            goto done;
        }
        for (unsigned int y = 0; y < base->height; y++) {
            unsigned char *row = base->alphaPlane + y * base->alphaRowBytes;
            row[0] = 0;
            row[1] = 64;
            row[2] = 128;
            row[3] = 255;
        }
        encoder->maxThreads = 1;
        encoder->quality = AVIF_QUALITY_LOSSLESS;
        encoder->qualityAlpha = AVIF_QUALITY_LOSSLESS;
        if (avifEncoderWrite(encoder, base, &encoded) == AVIF_RESULT_OK &&
            fwrite(encoded.data, 1, encoded.size, stdout) == encoded.size) {
            status = 0;
        }
        goto done;
    }
    base->gainMap = avifGainMapCreate();
    if (!base->gainMap) {
        goto done;
    }
    avifGainMap *gain = base->gainMap;
    gain->image = avifImageCreate(2, 1, 8, AVIF_PIXEL_FORMAT_YUV400);
    if (!gain->image || avifImageAllocatePlanes(gain->image, AVIF_PLANES_YUV) != AVIF_RESULT_OK) {
        goto done;
    }
    gain->image->yuvRange = AVIF_RANGE_FULL;
    gain->image->yuvPlanes[0][0] = 0;
    gain->image->yuvPlanes[0][1] = 255;
    gain->baseHdrHeadroom = (avifUnsignedFraction){hdr_base ? 3U : 0U, 1};
    gain->alternateHdrHeadroom = (avifUnsignedFraction){hdr_base ? 0U : high_gain ? 8U : 2U, 1};
    gain->useBaseColorSpace = AVIF_TRUE;
    gain->altColorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
    gain->altTransferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_LINEAR;
    gain->altMatrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
    gain->altDepth = 16;
    gain->altPlaneCount = 3;
    if (alternate_profile) {
        gain->useBaseColorSpace = AVIF_FALSE;
        if (avifRWDataSet(&gain->altICC, profile, profile_length) != AVIF_RESULT_OK) {
            goto done;
        }
    }
    for (unsigned int c = 0; c < 3; c++) {
        int boost = hdr_base ? -2 : high_gain ? 8 : alternate_profile ? 2 - (int)c : 2;
        gain->gainMapMin[c] = (avifSignedFraction){varying || curve_gain ? 0 : boost, 1};
        gain->gainMapMax[c] = (avifSignedFraction){boost, 1};
        gain->gainMapGamma[c] = (avifUnsignedFraction){curve_gain ? 2U : 1U, 1};
        gain->baseOffset[c] = (avifSignedFraction){curve_gain ? 1 : 0, curve_gain ? 16U : 1U};
        gain->alternateOffset[c] = (avifSignedFraction){curve_gain ? 1 : 0, curve_gain ? 32U : 1U};
    }
    encoder->maxThreads = 1;
    encoder->quality = AVIF_QUALITY_LOSSLESS;
    encoder->qualityGainMap = AVIF_QUALITY_LOSSLESS;
    encoder->qualityAlpha = AVIF_QUALITY_LOSSLESS;
    if (avifEncoderWrite(encoder, base, &encoded) == AVIF_RESULT_OK &&
        fwrite(encoded.data, 1, encoded.size, stdout) == encoded.size) {
        status = 0;
    }
done:
    avifRWDataFree(&encoded);
    if (base) {
        avifImageDestroy(base);
    }
    if (encoder) {
        avifEncoderDestroy(encoder);
    }
    return status;
}
