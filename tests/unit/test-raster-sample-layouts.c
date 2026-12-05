#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "raster-variants.h"

/** Verifies 16-bit RGB555 quantization and exact top-down BGRA alpha samples. */
static void verify_bitmap(const char *path)
{
    const uint8_t samples[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255,
                               128, 128, 128, 255, 10, 20, 30, 255, 255, 255, 255, 255};
    uint8_t output[sizeof(samples)], alpha_samples[sizeof(samples)];
    MagickWand *wand = NewMagickWand();
    assert(MagickConstituteImage(wand, 3, 2, "RGBA", CharPixel, samples));
    assert(image_raster_write_bmp_rgb555(wand, path));
    FILE *file = fopen(path, "rb");
    uint8_t header[122];
    assert(file && fread(header, 1, 66, file) == 66);
    assert(header[28] == 16 && header[30] == 3 && header[55] == 0x7c);
    assert(header[58] == 0xe0 && header[59] == 3 && header[62] == 31);
    assert(!fseek(file, 0, SEEK_END) && ftell(file) == 82 && !fclose(file));
    char input[256];
    assert(snprintf(input, sizeof(input), "BMP:%s", path) > 0);
    ClearMagickWand(wand);
    assert(MagickReadImage(wand, input));
    assert(MagickExportImagePixels(wand, 0, 0, 3, 2, "RGBA", CharPixel, output));
    for (size_t index = 0; index < sizeof(samples); index++) {
        assert(abs((int)samples[index] - output[index]) <= 5);
    }
    memcpy(alpha_samples, samples, sizeof(samples));
    alpha_samples[3] = 127;
    alpha_samples[7] = 0;
    ClearMagickWand(wand);
    assert(MagickConstituteImage(wand, 3, 2, "RGBA", CharPixel, alpha_samples));
    assert(!image_raster_write_bmp_rgb555(wand, path));
    assert(access(path, F_OK) != 0);
    assert(image_raster_write_bmp_bgra(wand, path));
    file = fopen(path, "rb");
    assert(file && fread(header, 1, sizeof(header), file) == sizeof(header));
    assert(header[14] == 108 && header[22] == 254 && header[25] == 255);
    assert(header[28] == 32 && header[69] == 255 && !fclose(file));
    ClearMagickWand(wand);
    assert(MagickReadImage(wand, input));
    assert(MagickGetImageAlphaChannel(wand));
    assert(MagickExportImagePixels(wand, 0, 0, 3, 2, "RGBA", CharPixel, output));
    assert(!memcmp(alpha_samples, output, sizeof(output)));
    DestroyMagickWand(wand);
    assert(!unlink(path));
}

/** Verifies exact grayscale and gray-alpha PAM tuples at both precisions. */
static void verify_pam(const char *path, unsigned depth, bool alpha)
{
    const uint16_t values[] = {0, 257, 32768, 65432, 65535, 16232};
    uint16_t pixels[24], output[24];
    for (unsigned index = 0; index < 6; index++) {
        uint16_t value = values[index];
        uint16_t opacity = alpha ? values[5 - index] : 65535;
        if (depth == 8) {
            value = (uint16_t)(((value + 128U) / 257U) * 257U);
            opacity = (uint16_t)(((opacity + 128U) / 257U) * 257U);
        }
        pixels[4 * index] = pixels[4 * index + 1] = pixels[4 * index + 2] = value;
        pixels[4 * index + 3] = opacity;
    }
    MagickWand *wand = NewMagickWand();
    assert(MagickConstituteImage(wand, 3, 2, "RGBA", ShortPixel, pixels));
    assert(image_raster_write_pam_gray(wand, path, depth, alpha));
    FILE *file = fopen(path, "rb");
    char line[128];
    assert(file && fgets(line, sizeof(line), file) && !strcmp(line, "P7\n"));
    assert(fgets(line, sizeof(line), file) && !strcmp(line, "WIDTH 3\n"));
    assert(fgets(line, sizeof(line), file) && !strcmp(line, "HEIGHT 2\n"));
    assert(fgets(line, sizeof(line), file) && !strcmp(line, alpha ? "DEPTH 2\n" : "DEPTH 1\n"));
    assert(fgets(line, sizeof(line), file) && !strcmp(line, depth == 8 ?
        "MAXVAL 255\n" : "MAXVAL 65535\n"));
    assert(fgets(line, sizeof(line), file) && !strcmp(line, alpha ?
        "TUPLTYPE GRAYSCALE_ALPHA\n" : "TUPLTYPE GRAYSCALE\n"));
    assert(fgets(line, sizeof(line), file) && !strcmp(line, "ENDHDR\n"));
    for (unsigned index = 0; index < 6; index++) {
        for (unsigned channel = 0; channel < (alpha ? 2U : 1U); channel++) {
            uint16_t expected = pixels[4 * index + (channel ? 3 : 0)];
            int first = fgetc(file);
            assert(first != EOF);
            if (depth == 16) {
                int second = fgetc(file);
                assert(second != EOF && expected == (first << 8 | second));
            } else {
                assert(expected == first * 257);
            }
        }
    }
    assert(fgetc(file) == EOF && !fclose(file));
    char input[256];
    assert(snprintf(input, sizeof(input), "PAM:%s", path) > 0);
    ClearMagickWand(wand);
    assert(MagickReadImage(wand, input));
    assert(MagickTransformImageColorspace(wand, sRGBColorspace));
    assert(MagickExportImagePixels(wand, 0, 0, 3, 2, "RGBA", ShortPixel, output));
    assert(!memcmp(pixels, output, sizeof(pixels)));
    pixels[0] = 10000;
    ClearMagickWand(wand);
    assert(MagickConstituteImage(wand, 3, 2, "RGBA", ShortPixel, pixels));
    assert(!image_raster_write_pam_gray(wand, path, depth, alpha));
    assert(access(path, F_OK) != 0);
    DestroyMagickWand(wand);
}

/** Runs native BMP and PAM regression cases with the actual Magick backend. */
int main(void)
{
    char path[] = "/tmp/imagekit-raster-layouts-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    MagickWandGenesis();
    verify_bitmap(path);
    verify_pam(path, 8, false);
    verify_pam(path, 8, true);
    verify_pam(path, 16, false);
    verify_pam(path, 16, true);
    MagickWandTerminus();
    return 0;
}
