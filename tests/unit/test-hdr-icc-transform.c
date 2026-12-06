#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include <png.h>
#include <stdlib.h>
#include <string.h>

#include "gain-map.h"
#include "hdr-icc-transform.h"
#include "png-gain-map.h"
#include "hdr-transfer.h"

#define CURVE_ENTRIES 4096u
#define LUT_BYTES (52u + 6u * CURVE_ENTRIES + 48u + 12u)
#define PROFILE_BYTES (236u + LUT_BYTES)

/** Writes an ICC big-endian scalar. */
static void put32(uint8_t *target, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        target[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

/** Writes an ICC big-endian 16-bit table entry. */
static void put16(uint8_t *target, uint16_t value)
{
    target[0] = value >> 8;
    target[1] = value & 255;
}

/** Writes a positive s15Fixed16 XYZ tag. */
static void xyz(uint8_t *tag, double x, double y, double z)
{
    memcpy(tag, "XYZ ", 4);
    put32(tag + 8, (uint32_t)llround(x * 65536));
    put32(tag + 12, (uint32_t)llround(y * 65536));
    put32(tag + 16, (uint32_t)llround(z * 65536));
}

/** Writes a single profile-directory entry with validated fixture offsets. */
static void entry(uint8_t *profile, unsigned i, const char *name, unsigned offset,
    unsigned size)
{
    uint8_t *tag = profile + 132 + i * 12;
    memcpy(tag, name, 4);
    put32(tag + 4, offset);
    put32(tag + 8, size);
}

/** Initializes a minimal display-class RGB/XYZ header for isolated CMM fixtures. */
static void header(uint8_t *profile, unsigned size, unsigned version)
{
    put32(profile, size);
    profile[8] = version;
    memcpy(profile + 12, "mntrRGB XYZ ", 12);
    memcpy(profile + 36, "acsp", 4);
    put32(profile + 64, 1);
    put32(profile + 68, 0xf6d6);
    put32(profile + 72, 0x10000);
    put32(profile + 76, 0xd32d);
    put32(profile + 128, 4);
    entry(profile, 0, "cicp", 180, 12);
    entry(profile, 1, "wtpt", 192, 20);
    entry(profile, 2, "lumi", 212, 20);
    memcpy(profile + 180, "cicp", 4);
    profile[188] = 2;
    profile[189] = 16;
    profile[191] = 1;
    xyz(profile + 192, .9642, 1, .8249);
    xyz(profile + 212, 0, 10000, 0);
}

/** Constructs an independent PQ table and D50 RGB colorimetric CLUT. */
static uint8_t *pq_profile(void)
{
    uint8_t *profile = calloc(1, PROFILE_BYTES);
    assert(profile);
    header(profile, PROFILE_BYTES, 4);
    entry(profile, 3, "A2B1", 236, LUT_BYTES);
    uint8_t *lut = profile + 236;
    memcpy(lut, "mft2", 4);
    lut[8] = 3;
    lut[9] = 3;
    lut[10] = 2;
    for (unsigned i = 0; i < 3; i++) {
        put32(lut + 12 + 16 * i, 65536);
    }
    put16(lut + 48, CURVE_ENTRIES);
    put16(lut + 50, 2);
    size_t offset = 52;
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned i = 0; i < CURVE_ENTRIES; i++, offset += 2) {
            double code = (double)i / (CURVE_ENTRIES - 1);
            put16(lut + offset, (uint16_t)llround(
                image_codec_pq_to_linear(code) / 10000 * 65535));
        }
    }
    const double matrix[3][3] = {{.43607, .38506, .14307},
        {.22249, .71689, .06062}, {.01392, .09708, .71390}};
    for (unsigned i = 0; i < 8; i++) {
        for (unsigned c = 0; c < 3; c++, offset += 2) {
            double value = 0;
            for (unsigned j = 0; j < 3; j++) {
                if (i & (4 >> j)) {
                    value += matrix[c][j];
                }
            }
            put16(lut + offset, (uint16_t)llround(value * 32768));
        }
    }
    for (unsigned c = 0; c < 3; c++, offset += 4) {
        put16(lut + offset + 2, 65535);
    }
    assert(offset == LUT_BYTES);
    return profile;
}

/** Checks HLG reference-display re-targeting without applying its transfer twice. */
static void check_hlg_lut(void)
{
    uint8_t *profile = pq_profile();
    profile[189] = 18;
    xyz(profile + 212, 0, 1000, 0);
    size_t offset = 236 + 52;
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned i = 0; i < CURVE_ENTRIES; i++, offset += 2) {
            double scene = image_codec_hlg_to_linear(i / (double)(CURVE_ENTRIES - 1));
            put16(profile + offset, (uint16_t)llround(pow(scene, 1.2) * 65535));
        }
    }
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(profile, PROFILE_BYTES, 18);
    assert(transform);
    const float codes[] = {0, 0, 0, .5f, .5f, .5f, 1, 1, 1};
    float output[9];
    assert(image_hdr_icc_transform_configure_hlg(transform, 2000, 1.4));
    assert(image_hdr_icc_transform_apply(transform, codes, output, 3, 3, 1, 1));
    for (unsigned i = 0; i < 3; i++) {
        double expected = pow(image_codec_hlg_to_linear(codes[3 * i]), 1.4) * 2000 / 203;
        for (unsigned c = 0; c < 3; c++) {
            assert(fabs(output[3 * i + c] - expected) < .015);
        }
    }
    assert(!image_hdr_icc_transform_configure_hlg(transform, 20000, 1.4));
    image_hdr_icc_transform_free(transform);
    free(profile);
}

/** Exercises a real LUT and ensures the transfer is not applied a second time. */
static void check_pq_lut(void)
{
    uint8_t *profile = pq_profile();
    int primaries, transfer;
    assert(image_hdr_icc_signaling(profile, PROFILE_BYTES, &primaries, &transfer) == 1);
    assert(primaries == 2 && transfer == 16);
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(profile, PROFILE_BYTES, 16);
    assert(transform);
    const float input[] = {0, 0, 0, 0, 2048, 2048, 2048, 32768,
        4095, 4095, 4095, 65535};
    float output[12];
    assert(image_hdr_icc_transform_apply(transform, input, output, 3, 4, 4095, 65535));
    for (unsigned pixel = 0; pixel < 3; pixel++) {
        double expected = image_codec_pq_to_linear(input[4 * pixel] / 4095.0) / 203;
        for (unsigned c = 0; c < 3; c++) {
            assert(fabs(output[4 * pixel + c] - expected) < .015);
        }
        assert(fabs(output[4 * pixel + 3] - input[4 * pixel + 3] / 65535.0) < 1e-6);
    }
    float invalid[] = {NAN, 0, 0, 1};
    assert(!image_hdr_icc_transform_apply(transform, invalid, output, 1, 4, 1, 1));
    invalid[0] = .5;
    invalid[3] = 2;
    assert(!image_hdr_icc_transform_apply(transform, invalid, output, 1, 4, 1, 1));
    image_hdr_icc_transform_free(transform);
    memcpy(profile + 168, "cicp", 4);
    assert(image_hdr_icc_signaling(profile, PROFILE_BYTES, &primaries, &transfer) == -1);
    memcpy(profile + 168, "A2B0", 4);
    assert(!image_hdr_icc_transform_new(profile, PROFILE_BYTES, 16));
    free(profile);
}

/** Creates an independent ISO carrier with an ICC-coded base and explicit alternate space. */
static void write_lut_carrier(const char *path, const uint8_t *profile, bool base_space,
    bool hdr_base)
{
    char *map = NULL;
    size_t map_size = 0;
    FILE *stream = open_memstream(&map, &map_size);
    assert(stream);
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    assert(png);
    png_infop info = png_create_info_struct(png);
    assert(info && !setjmp(png_jmpbuf(png)));
    png_init_io(png, stream);
    png_set_IHDR(png, info, 1, 1, 8, PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    png_set_sRGB(png, info, PNG_sRGB_INTENT_RELATIVE);
    png_write_info(png, info);
    uint8_t metadata[37];
    assert(image_codec_gain_map_pack_rendition(4, 2, hdr_base, 1, metadata, sizeof(metadata)));
    if (!base_space) {
        metadata[4] &= (uint8_t)~0x40;
    }
    png_write_chunk(png, (const png_byte *)"gmAP", metadata, sizeof(metadata));
    uint8_t gain[] = {255, 255, 255};
    png_write_row(png, gain);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    assert(!fclose(stream));

    FILE *file = fopen(path, "wb");
    assert(file);
    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    assert(png);
    info = png_create_info_struct(png);
    assert(info && !setjmp(png_jmpbuf(png)));
    png_init_io(png, file);
    png_set_IHDR(png, info, 1, 1, 16, PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    png_set_iCCP(png, info, "Colorimetric LUT", PNG_COMPRESSION_TYPE_BASE,
        profile, PROFILE_BYTES);
    png_write_info(png, info);
    uint8_t version[4] = {0};
    png_write_chunk(png, (const png_byte *)"gmAP", version, sizeof(version));
    png_write_chunk(png, (const png_byte *)"gdAT", (const png_byte *)map, map_size);
    uint8_t base[] = {0x80, 0, 0x80, 0, 0x80, 0, 0x40, 0};
    png_write_row(png, base);
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    assert(!fclose(file));
    free(map);
}

/** Verifies nonlinear base conversion, explicit math-space selection and alpha preservation. */
static void check_png_lut(void)
{
    char path[] = "/tmp/image-png-icc-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    uint8_t *profile = pq_profile();
    ImagePngGainMap result = {0};
    write_lut_carrier(path, profile, false, true);
    assert(image_png_gain_map_read(path, &result) == 1);
    double expected = image_codec_pq_to_linear(32768.0 / 65535) / 203;
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(result.pixels[c] - expected) < .015);
    }
    assert(fabs(result.pixels[3] - 16384.0 / 65535) < 1e-6);
    image_png_gain_map_clear(&result);
    write_lut_carrier(path, profile, true, true);
    assert(image_png_gain_map_read(path, &result) == -1 && !result.pixels);
    // SDR LUT uses an intentionally nonlinear square curve, not an sRGB TRC.
    profile[189] = 13;
    xyz(profile + 212, 0, 203, 0);
    size_t offset = 236 + 52;
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned i = 0; i < CURVE_ENTRIES; i++, offset += 2) {
            double code = i / (double)(CURVE_ENTRIES - 1);
            put16(profile + offset, (uint16_t)llround(code * code * 65535));
        }
    }
    for (unsigned mode = 0; mode < 2; mode++) {
        profile[188] = mode == 0 ? 2 : 1;
        write_lut_carrier(path, profile, mode != 0, false);
        assert(image_png_gain_map_read(path, &result) == 1);
        for (unsigned c = 0; c < 3; c++) {
            assert(fabs(result.pixels[c] - 4 * pow(32768.0 / 65535, 2)) < .002);
        }
        assert(fabs(result.pixels[3] - 16384.0 / 65535) < 1e-6);
        image_png_gain_map_clear(&result);
    }
    // Removing the relative-colorimetric declaration must not trigger CICP fallback.
    memcpy(profile + 168, "A2B0", 4);
    write_lut_carrier(path, profile, true, false);
    assert(image_png_gain_map_read(path, &result) == -1 && !result.pixels);
    free(profile);
    assert(!unlink(path));
}

/** Stores one float in the network byte order required by ICC.2 matrix elements. */
static void put_float(uint8_t *target, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    put32(target, bits);
}

/** Exercises the bounded ICC.2 matrix MPE contract and rejects calculator tags. */
static void check_iccmax(void)
{
    uint8_t profile[320] = {0};
    header(profile, sizeof(profile), 5);
    entry(profile, 3, "D2B1", 236, 84);
    uint8_t *mpe = profile + 236;
    memcpy(mpe, "mpet", 4);
    put16(mpe + 8, 3);
    put16(mpe + 10, 3);
    put32(mpe + 12, 1);
    put32(mpe + 16, 24);
    put32(mpe + 20, 60);
    uint8_t *matrix = mpe + 24;
    memcpy(matrix, "matf", 4);
    put16(matrix + 8, 3);
    put16(matrix + 10, 3);
    const float values[] = {.43607f, .38506f, .14307f, .22249f, .71689f,
        .06062f, .01392f, .09708f, .71390f, 0, 0, 0};
    for (unsigned i = 0; i < 12; i++) {
        put_float(matrix + 12 + 4 * i, values[i]);
    }
    int primaries, transfer;
    assert(image_hdr_icc_signaling(profile, sizeof(profile), &primaries, &transfer) == 1);
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(profile, sizeof(profile), 16);
    assert(transform);
    const float input[] = {1, 1, 1, .5};
    float output[4];
    assert(image_hdr_icc_transform_apply(transform, input, output, 1, 4, 1, 1));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(output[c] - 10000.0 / 203) < .015);
    }
    assert(output[3] == .5f);
    image_hdr_icc_transform_free(transform);
    memcpy(matrix, "calc", 4);
    assert(image_hdr_icc_signaling(profile, sizeof(profile), &primaries, &transfer) == -1);
    assert(!image_hdr_icc_transform_new(profile, sizeof(profile), 16));

    uint8_t clut_profile[384] = {0};
    header(clut_profile, sizeof(clut_profile), 5);
    entry(clut_profile, 3, "D2B1", 236, 148);
    mpe = clut_profile + 236;
    memcpy(mpe, "mpet", 4);
    put16(mpe + 8, 3);
    put16(mpe + 10, 3);
    put32(mpe + 12, 1);
    put32(mpe + 16, 24);
    put32(mpe + 20, 124);
    uint8_t *clut = mpe + 24;
    memcpy(clut, "clut", 4);
    put16(clut + 8, 3);
    put16(clut + 10, 3);
    clut[12] = clut[13] = clut[14] = 2;
    for (unsigned point = 0; point < 8; point++) {
        for (unsigned c = 0; c < 3; c++) {
            float value = 0;
            for (unsigned j = 0; j < 3; j++) {
                if (point & (4 >> j)) {
                    value += values[c * 3 + j];
                }
            }
            put_float(clut + 28 + 12 * point + 4 * c, value);
        }
    }
    transform = image_hdr_icc_transform_new(clut_profile, sizeof(clut_profile), 16);
    assert(transform);
    assert(image_hdr_icc_transform_apply(transform, input, output, 1, 4, 1, 1));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(output[c] - 10000.0 / 203) < .015);
    }
    image_hdr_icc_transform_free(transform);
    clut[12] = 255;
    assert(!image_hdr_icc_transform_new(clut_profile, sizeof(clut_profile), 16));
}

/** Executes an ICC.2 curve or calculator followed by the same independent D50 matrix. */
static void check_extended_mpe(unsigned mode)
{
    uint8_t profile[512] = {0};
    bool calc = mode != 0;
    unsigned first_size = mode == 0 ? 76 : mode == 1 ? 52 : mode == 2 ? 92 : 120;
    unsigned mpe_size = 32 + first_size + 60;
    unsigned profile_size = 236 + mpe_size;
    header(profile, profile_size, 5);
    entry(profile, 3, "D2B1", 236, mpe_size);
    uint8_t *mpe = profile + 236;
    memcpy(mpe, "mpet", 4);
    put16(mpe + 8, 3);
    put16(mpe + 10, 3);
    put32(mpe + 12, 2);
    put32(mpe + 16, 32);
    put32(mpe + 20, first_size);
    put32(mpe + 24, 32 + first_size);
    put32(mpe + 28, 60);
    uint8_t *element = mpe + 32;
    memcpy(element, calc ? "calc" : "cvst", 4);
    put16(element + 8, 3);
    put16(element + 10, 3);
    if (mode == 2) {
        put32(element + 16, 24);
        put32(element + 20, 68);
        memcpy(element + 24, "func", 4);
        put32(element + 32, 7);
        const char *operations[] = {"in  ", "if  ", "else", "in  ", "out ", "in  ", "out "};
        for (unsigned i = 0; i < 7; i++) {
            memcpy(element + 36 + 8 * i, operations[i], 4);
            put32(element + 40 + 8 * i, i == 0 ? 0 : 2);
        }
    } else if (mode == 3) {
        put32(element + 12, 1);
        put32(element + 16, 32);
        put32(element + 20, 36);
        put32(element + 24, 68);
        put32(element + 28, 52);
        memcpy(element + 32, "func", 4);
        put32(element + 40, 3);
        memcpy(element + 44, "in  ", 4);
        put32(element + 48, 2);
        memcpy(element + 52, "calc", 4);
        memcpy(element + 60, "out ", 4);
        put32(element + 64, 2);
        uint8_t *child = element + 68;
        memcpy(child, "calc", 4);
        put32(child + 8, 0x00030003);
        put32(child + 16, 24);
        put32(child + 20, 28);
        memcpy(child + 24, "func", 4);
        put32(child + 32, 2);
        memcpy(child + 36, "in  ", 4);
        put32(child + 40, 2);
        memcpy(child + 44, "out ", 4);
        put32(child + 48, 2);
    } else if (calc) {
        put32(element + 16, 24);
        put32(element + 20, 28);
        memcpy(element + 24, "func", 4);
        put32(element + 32, 2);
        memcpy(element + 36, "in  ", 4);
        put16(element + 42, 2);
        memcpy(element + 44, "out ", 4);
        put16(element + 50, 2);
    } else {
        for (unsigned c = 0; c < 3; c++) {
            put32(element + 12 + 8 * c, 36);
            put32(element + 16 + 8 * c, 40);
        }
        uint8_t *curve = element + 36;
        memcpy(curve, "curf", 4);
        put16(curve + 8, 1);
        memcpy(curve + 12, "parf", 4);
        put_float(curve + 24, 1);
        put_float(curve + 28, 1);
    }
    uint8_t *matrix = element + first_size;
    memcpy(matrix, "matf", 4);
    put16(matrix + 8, 3);
    put16(matrix + 10, 3);
    const float coefficients[] = {.43607f, .38506f, .14307f, .22249f, .71689f,
        .06062f, .01392f, .09708f, .71390f, 0, 0, 0};
    for (unsigned i = 0; i < 12; i++) {
        put_float(matrix + 12 + 4 * i, coefficients[i]);
    }
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(profile, profile_size, 16);
    assert(transform);
    const float input[] = {.25f, .25f, .25f, .5f, .75f, .75f, .75f, 1};
    float output[8];
    assert(image_hdr_icc_transform_apply(transform, input, output, 2, 4, 1, 1));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(output[c] - .25 * 10000 / 203) < .015);
        assert(fabs(output[c + 4] - .75 * 10000 / 203) < .015);
    }
    assert(output[3] == .5f && output[7] == 1);
    image_hdr_icc_transform_free(transform);
}

/** Checks spectral-to-colorimetric emission integration at proportional intensities. */
static void check_spectral_mpe(void)
{
    enum { STEPS = 81, ELEMENT = 36 + 9 * STEPS * 4, MPE = 24 + ELEMENT,
        PROFILE = 236 + MPE };
    uint8_t profile[PROFILE];
    memset(profile, 0, sizeof(profile));
    header(profile, PROFILE, 5);
    entry(profile, 3, "D2B1", 236, MPE);
    uint8_t *mpe = profile + 236;
    memcpy(mpe, "mpet", 4);
    put16(mpe + 8, 3);
    put16(mpe + 10, 3);
    put32(mpe + 12, 1);
    put32(mpe + 16, 24);
    put32(mpe + 20, ELEMENT);
    uint8_t *table = mpe + 24;
    memcpy(table, "eclt", 4);
    put16(table + 8, 3);
    put16(table + 10, 3);
    put16(table + 12, 0x5df0);
    put16(table + 14, 0x6218);
    put16(table + 16, STEPS);
    table[20] = table[21] = table[22] = 2;
    for (unsigned point = 0; point < 9; point++) {
        unsigned bits = (point & 1) + ((point >> 1) & 1) + ((point >> 2) & 1);
        float value = point == 8 ? 1.0f : bits / 3.0f;
        for (unsigned wavelength = 0; wavelength < STEPS; wavelength++) {
            put_float(table + 36 + 4 * (point * STEPS + wavelength), value);
        }
    }
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(profile, PROFILE, 16);
    assert(transform);
    const float input[] = {.25f, .25f, .25f, .5f, .5f, .5f, .5f, 1};
    float output[8];
    assert(image_hdr_icc_transform_apply(transform, input, output, 2, 4, 1, 1));
    assert(output[1] > 0);
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(output[c + 4] - 2 * output[c]) < .02);
    }
    assert(output[3] == .5f && output[7] == 1);
    image_hdr_icc_transform_free(transform);
}

/** Runs the supported CMM and malformed-profile contracts. */
int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strcmp(argv[1], "icc1")) {
        check_pq_lut();
        check_hlg_lut();
        check_png_lut();
        return 0;
    }
    assert(!strcmp(argv[1], "icc2"));
    check_iccmax();
    for (unsigned mode = 0; mode < 4; mode++) {
        check_extended_mpe(mode);
    }
    check_spectral_mpe();
    return 0;
}
