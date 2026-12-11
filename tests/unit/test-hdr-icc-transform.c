#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

#include <glib.h>

#include <png.h>
#include <stdlib.h>
#include <string.h>

#include "bridge.h"

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
#include <jxl/encode.h>
#include <jxl/gain_map.h>
#endif

#include "gain-map.h"
#include "hdr-icc-transform.h"
#include "hdr-icc-pair.h"
#include "hdr-icc-mpe.h"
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
    uint8_t *profile = g_try_malloc0_n(1, PROFILE_BYTES);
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
    g_free(profile);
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
    g_free(profile);
}

/** Ensures conventional primaries do not bypass an explicitly authored relative HDR LUT. */
static void check_conventional_lut(void)
{
    assert(!VIPS_INIT("test-hdr-icc-conventional-lut"));
    uint8_t *profile = pq_profile();
    profile[188] = 1;
    // An explicitly authored LUT attenuates the PQ light by half.
    size_t cursor = 236 + 52;
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned i = 0; i < CURVE_ENTRIES; i++, cursor += 2) {
            double code = i / (double)(CURVE_ENTRIES - 1);
            put16(profile + cursor, (uint16_t)llround(
                .5 * image_codec_pq_to_linear(code) / 10000 * 65535));
        }
    }
    const uint16_t samples[] = {32768, 32768, 32768, 16384};
    VipsImage *image = vips_image_new_from_memory(samples, sizeof(samples), 1, 1, 4,
        VIPS_FORMAT_USHORT);
    assert(image);
    image->Type = VIPS_INTERPRETATION_RGB16;
    vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, profile, PROFILE_BYTES);
    GError *error = NULL;
    assert(image_codec_annotate_tiff_hdr(image, &error) && !error);
    assert(vips_image_get_typeof(image, "majoris-image-icc-lut"));
    VipsImage *linear = image_codec_to_linear(image, &error);
    assert(linear && !error);
    size_t bytes;
    float *pixels = vips_image_write_to_memory(linear, &bytes);
    assert(pixels && bytes == sizeof(float) * 4);
    double expected = .5 * image_codec_pq_to_linear(32768.0 / 65535) / 203;
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(pixels[c] - expected) < .015);
    }
    assert(fabs(pixels[3] - 16384.0 / 65535) < 1e-6);
    g_free(pixels);
    g_object_unref(linear);
    g_object_unref(image);
    memcpy(profile + 168, "A2B0", 4);
    int primaries, transfer;
    assert(image_hdr_icc_signaling(profile, PROFILE_BYTES, &primaries, &transfer) == -1);
    g_free(profile);
    vips_shutdown();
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
    free(map); /* POSIX open_memstream buffer. */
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
    g_free(profile);
    assert(!unlink(path));
}

/** Constructs paired relative LUTs independently from the production inverse adapter. */
static uint8_t *reversible_profile(int transfer, size_t *size)
{
    enum { INVERSE_ENTRIES = 16384 };
    const unsigned inverse_bytes = 52 + 12 + 48 + 6 * INVERSE_ENTRIES;
    const unsigned inverse_offset = 248 + LUT_BYTES;
    *size = inverse_offset + inverse_bytes;
    uint8_t *profile = g_try_malloc0_n(1, *size);
    assert(profile);
    uint8_t *forward = pq_profile();
    memcpy(profile, forward, 180);
    memcpy(profile + 192, forward + 180, PROFILE_BYTES - 180);
    g_free(forward);
    put32(profile, (uint32_t)*size);
    put32(profile + 128, 5);
    entry(profile, 0, "cicp", 192, 12);
    entry(profile, 1, "wtpt", 204, 20);
    entry(profile, 2, "lumi", 224, 20);
    entry(profile, 3, "A2B1", 248, LUT_BYTES);
    entry(profile, 4, "B2A1", inverse_offset, inverse_bytes);
    profile[200] = 1;
    profile[201] = (uint8_t)transfer;
    xyz(profile + 224, 0, transfer == 13 ? 203 : transfer == 16 ? 10000 : 1000, 0);
    size_t offset = 248 + 52;
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned i = 0; i < CURVE_ENTRIES; i++, offset += 2) {
            double code = i / (double)(CURVE_ENTRIES - 1);
            double light = transfer == 13 ? code * code : transfer == 16 ?
                image_codec_pq_to_linear(code) / 10000 :
                pow(image_codec_hlg_to_linear(code), 1.2);
            put16(profile + offset, (uint16_t)llround(light * 65535));
        }
    }
    uint8_t *inverse = profile + inverse_offset;
    memcpy(inverse, "mft2", 4);
    inverse[8] = inverse[9] = 3;
    inverse[10] = 2;
    // The ICC 16-bit XYZ PCS encodes 1.0 as 32768. Its matrix operates on
    // the encoded PCS coordinates, so include the factor 65535/32768.
    const double matrix[3][3] = {{.43607, .38506, .14307},
        {.22249, .71689, .06062}, {.01392, .09708, .71390}};
    double coefficients[3][3];
    assert(image_codec_hdr_invert_matrix(matrix, coefficients));
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned c = 0; c < 3; c++) {
            put32(inverse + 12 + 4 * (3 * row + c), (uint32_t)(int32_t)llround(
                coefficients[row][c] * 65535.0 / 32768 * 65536));
        }
    }
    put16(inverse + 48, 2);
    put16(inverse + 50, INVERSE_ENTRIES);
    offset = 52;
    for (unsigned c = 0; c < 3; c++, offset += 4) {
        put16(inverse + offset + 2, 65535);
    }
    for (unsigned i = 0; i < 8; i++) {
        for (unsigned c = 0; c < 3; c++, offset += 2) {
            put16(inverse + offset, i & (4 >> c) ? 65535 : 0);
        }
    }
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned i = 0; i < INVERSE_ENTRIES; i++, offset += 2) {
            double light = i / (double)(INVERSE_ENTRIES - 1);
            double scene = pow(light, 1 / 1.2);
            double code = transfer == 13 ? sqrt(light) : transfer == 16 ?
                image_codec_hdr_pq_encode(light * 10000) :
                scene <= 1.0 / 12 ? sqrt(3 * scene) :
                    .17883277 * log(12 * scene - .28466892) + .55991073;
            put16(inverse + offset, (uint16_t)llround(fmin(1, fmax(0, code)) * 65535));
        }
    }
    assert(offset == inverse_bytes);
    return profile;
}

/** Constructs a wide-gamut SDR LUT fixture by replacing both independent PCS mappings. */
static void set_wide_lut_colorants(uint8_t *profile)
{
    const double matrix[3][3] = {{.6097559, .2052401, .1492240},
        {.3111242, .6256560, .0632197}, {.0194811, .0608902, .7448387}};
    double inverse[3][3];
    assert(image_codec_hdr_invert_matrix(matrix, inverse));
    size_t offset = 248 + 52 + 6 * CURVE_ENTRIES;
    for (unsigned point = 0; point < 8; point++) {
        for (unsigned row = 0; row < 3; row++, offset += 2) {
            double value = 0;
            for (unsigned channel = 0; channel < 3; channel++) {
                if (point & (4 >> channel)) {
                    value += matrix[row][channel];
                }
            }
            put16(profile + offset, (uint16_t)llround(value * 32768));
        }
    }
    uint8_t *lut = profile + 248 + LUT_BYTES;
    for (unsigned row = 0; row < 3; row++) {
        for (unsigned channel = 0; channel < 3; channel++) {
            put32(lut + 12 + 4 * (3 * row + channel), (uint32_t)(int32_t)llround(
                inverse[row][channel] * 65535.0 / 32768 * 65536));
        }
    }
    // The colorants and LUT are authoritative, not the sRGB CICP primaries.
    profile[200] = 2;
}

/** Verifies HDR placement before a real destination LUT, including straight alpha and profile bytes. */
static void check_lut_sdr_export(const uint8_t *profile, size_t size)
{
    const float samples[][4] = {{2, 2, 2, .5f}, {-.2f, 2, .1f, .25f}};
    g_autoptr(VipsImage) source = vips_image_new_from_memory_copy(samples, sizeof(samples),
        2, 1, 4, VIPS_FORMAT_FLOAT);
    assert(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-working-linear", 1);
    vips_image_set_int(source, "majoris-image-hdr", 1);
    vips_image_set_blob_copy(source, "majoris-image-source-icc", profile, size);
    g_autoptr(GError) error = NULL;
    g_autoptr(VipsImage) mapped = image_codec_tone_map_for_profile(source, 0, "source", &error);
    assert(mapped && !error);
    int count = 0;
    g_autofree double *neutral = NULL;
    g_autofree double *saturated = NULL;
    assert(!vips_getpoint(mapped, &neutral, &count, 0, 0, NULL) && count == 4);
    assert(!vips_getpoint(mapped, &saturated, &count, 1, 0, NULL) && count == 4);
    for (unsigned channel = 0; channel < 3; channel++) {
        assert(fabs(neutral[channel] - 3.2 / 4.2) < 1e-6);
    }
    assert(neutral[3] == .5 && saturated[3] == .25 && saturated[0] < -.01);
    g_autoptr(VipsImage) encoded = image_codec_convert_profile(mapped, "source", 16, &error);
    assert(encoded && !error);
    const void *actual = NULL;
    size_t actual_size = 0;
    assert(!vips_image_get_blob(encoded, VIPS_META_ICC_NAME, &actual, &actual_size));
    assert(actual_size == size && !memcmp(actual, profile, size));
    g_autofree double *codes = NULL;
    assert(!vips_getpoint(encoded, &codes, &count, 0, 0, NULL) && count == 4);
    for (unsigned channel = 0; channel < 3; channel++) {
        assert(fabs(codes[channel] / 65535.0 - sqrt(3.2 / 4.2)) < .02);
    }
    assert(fabs(codes[3] - 32768) <= 1);

    // Independent Adobe RGB green expressed in extended working linear RGB.
    g_autofree uint8_t *wide = g_memdup2(profile, size);
    set_wide_lut_colorants(wide);
    const float green[] = {-.398335f, .99999f, -.04294f, .5f};
    g_autoptr(VipsImage) wide_source = vips_image_new_from_memory_copy(green, sizeof(green),
        1, 1, 4, VIPS_FORMAT_FLOAT);
    assert(wide_source);
    wide_source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(wide_source, "majoris-image-working-linear", 1);
    vips_image_set_int(wide_source, "majoris-image-hdr", 1);
    vips_image_set_blob_copy(wide_source, "majoris-image-source-icc", wide, size);
    g_autoptr(VipsImage) wide_mapped = image_codec_tone_map_for_profile(wide_source, 0,
        "source", &error);
    assert(wide_mapped && !error);
    g_autoptr(VipsImage) wide_encoded = image_codec_convert_profile(wide_mapped, "source",
        16, &error);
    assert(wide_encoded && !error);
    g_autofree double *wide_codes = NULL;
    assert(!vips_getpoint(wide_encoded, &wide_codes, &count, 0, 0, NULL) && count == 4);
    assert(wide_codes[0] < .04 * 65535 && wide_codes[2] < .04 * 65535);
    assert(wide_codes[1] > .85 * 65535 && wide_codes[1] < .94 * 65535);
    assert(fabs(wide_codes[3] - 32768) <= 1);
}

/** Verifies paired LUT authoring, inverse failure rejection and actual carrier reconstruction. */
static void check_reversible_lut(void)
{
    char path[] = "/tmp/image-reversible-lut-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    assert(VIPS_INIT("test-reversible-lut") == 0);
    for (int transfer = 13; transfer <= 18; transfer += transfer == 13 ? 3 : 2) {
        size_t size;
        uint8_t *bytes = reversible_profile(transfer, &size);
        if (transfer == 13) {
            check_lut_sdr_export(bytes, size);
        }
        ImageIccPairProfile profile = {0};
        assert(image_icc_pair_init_colorimetric(&profile, bytes, size, transfer));
        const double low[] = {.25, .36, .49}, high[] = {1.5, 2, 2.5};
        uint16_t codes[3], gain[3];
        double peak, actual[3];
        assert(image_icc_pair_author(&profile, low, high, codes, gain, &peak));
        assert(image_icc_pair_decode(&profile, codes, actual));
        for (unsigned c = 0; c < 3; c++) {
            assert(fabs(actual[c] - (transfer == 13 ? low[c] : high[c])) < .003);
        }
        image_icc_pair_clear(&profile);
        const float sdr[] = {.25f, .36f, .49f, .5f};
        const float hdr[] = {1.5f, 2, 2.5f, .5f};
        assert(image_png_gain_map_write_pair_icc_transfer(path, 1, 1, 4, sdr, hdr,
            transfer, bytes, size));
        ImagePngGainMap image = {0};
        assert(image_png_gain_map_read(path, &image) == 1);
        assert(image.base_icc_size == size && image.base_icc &&
            !memcmp(image.base_icc, bytes, size));
        for (unsigned c = 0; c < 4; c++) {
            assert(fabs(image.pixels[c] - hdr[c]) < .015);
        }
        image_png_gain_map_clear(&image);
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
        VipsImage *a = vips_image_new_from_memory(sdr, sizeof(sdr), 1, 1, 4, VIPS_FORMAT_FLOAT);
        VipsImage *b = vips_image_new_from_memory(hdr, sizeof(hdr), 1, 1, 4, VIPS_FORMAT_FLOAT);
        assert(a && b);
        a->Type = b->Type = VIPS_INTERPRETATION_scRGB;
        vips_image_set_int(a, "majoris-image-working-linear", 1);
        vips_image_set_int(b, "majoris-image-working-linear", 1);
        GError *error = NULL;
        assert(image_codec_jxl_gain_map_write_pair_icc(a, b, path, transfer, bytes, size, &error));
        VipsImage *decoded = image_codec_jxl_gain_map_read(path, &error);
        assert(decoded && !error);
        size_t length;
        float *pixels = vips_image_write_to_memory(decoded, &length);
        assert(pixels && length == sizeof(hdr));
        for (unsigned c = 0; c < 4; c++) {
            assert(fabs(pixels[c] - hdr[c]) < .015);
        }
        g_free(pixels);
        g_object_unref(decoded);
        g_object_unref(a);
        g_object_unref(b);
#endif
        // An explicit relative inverse is mandatory; perceptual fallback is not allowed.
        memcpy(bytes + 180, "B2A0", 4);
        assert(!image_icc_pair_init_colorimetric(&profile, bytes, size, transfer));
        memcpy(bytes + 180, "B2A1", 4);
        bytes[200] = 2;
        assert(!image_icc_pair_init_colorimetric(&profile, bytes, size, transfer));
        g_free(bytes);
    }
    assert(!unlink(path));
    vips_shutdown();
}

#ifdef IMAGE_CODEC_JXL_GAIN_MAP
/** Encodes an independent one-pixel base or map with a caller-specified ICC profile. */
static JxlEncoder *fixture_encoder(const uint16_t *pixels, unsigned channels,
    const uint8_t *icc, size_t icc_size)
{
    JxlEncoder *encoder = JxlEncoderCreate(NULL);
    assert(encoder);
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = info.ysize = 1;
    info.bits_per_sample = 16;
    info.num_color_channels = channels;
    info.uses_original_profile = JXL_TRUE;
    assert(JxlEncoderSetBasicInfo(encoder, &info) == JXL_ENC_SUCCESS);
    if (icc) {
        assert(JxlEncoderSetICCProfile(encoder, icc, icc_size) == JXL_ENC_SUCCESS);
        assert(JxlEncoderUseBoxes(encoder) == JXL_ENC_SUCCESS);
    } else {
        JxlColorEncoding color;
        JxlColorEncodingSetToLinearSRGB(&color, JXL_TRUE);
        assert(JxlEncoderSetColorEncoding(encoder, &color) == JXL_ENC_SUCCESS);
    }
    JxlEncoderFrameSettings *settings = JxlEncoderFrameSettingsCreate(encoder, NULL);
    assert(settings && JxlEncoderSetFrameLossless(settings, JXL_TRUE) == JXL_ENC_SUCCESS);
    JxlPixelFormat format = {channels, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    assert(JxlEncoderAddImageFrame(settings, &format, pixels, channels * sizeof(uint16_t)) ==
        JXL_ENC_SUCCESS);
    return encoder;
}

/** Collects and releases a small independent JPEG XL test encoder. */
static GByteArray *fixture_bytes(JxlEncoder *encoder)
{
    GByteArray *bytes = g_byte_array_new();
    JxlEncoderCloseInput(encoder);
    JxlEncoderStatus status;
    do {
        uint8_t chunk[4096];
        uint8_t *next = chunk;
        size_t available = sizeof(chunk);
        status = JxlEncoderProcessOutput(encoder, &next, &available);
        assert(status == JXL_ENC_SUCCESS || status == JXL_ENC_NEED_MORE_OUTPUT);
        g_byte_array_append(bytes, chunk, sizeof(chunk) - available);
        assert(bytes->len < 1024 * 1024);
    } while (status == JXL_ENC_NEED_MORE_OUTPUT);
    JxlEncoderDestroy(encoder);
    return bytes;
}

/** Extracts an independent map codestream from either encoder framing. */
static GByteArray *fixture_codestream(GByteArray *bytes)
{
    if (bytes->len > 2 && bytes->data[0] == 255 && bytes->data[1] == 10) {
        return bytes;
    }
    const uint8_t signature[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10};
    assert(bytes->len >= sizeof(signature) && !memcmp(bytes->data, signature, sizeof(signature)));
    GByteArray *raw = g_byte_array_new();
    unsigned part = 0;
    bool last = false;
    for (size_t offset = sizeof(signature); offset < bytes->len;) {
        assert(bytes->len - offset >= 8);
        const uint8_t *box = bytes->data + offset;
        uint32_t size = ((uint32_t)box[0] << 24) | ((uint32_t)box[1] << 16) |
            ((uint32_t)box[2] << 8) | box[3];
        assert(size >= 8 && size <= bytes->len - offset);
        if (!memcmp(box + 4, "jxlc", 4)) {
            assert(!raw->len && !last);
            g_byte_array_append(raw, box + 8, size - 8);
            last = true;
        } else if (!memcmp(box + 4, "jxlp", 4)) {
            assert(size >= 12 && !last);
            uint32_t index = ((uint32_t)box[8] << 24) | ((uint32_t)box[9] << 16) |
                ((uint32_t)box[10] << 8) | box[11];
            assert((index & 0x7fffffff) == part++);
            g_byte_array_append(raw, box + 12, size - 12);
            last = (index & 0x80000000) != 0;
        }
        offset += size;
        assert(offset <= bytes->len);
    }
    assert(last && raw->len > 2 && raw->data[0] == 255 && raw->data[1] == 10);
    g_byte_array_unref(bytes);
    return raw;
}

/** Exercises a LUT-coded JPEG XL base using an independently assembled ISO bundle. */
static void check_jxl_lut(void)
{
    assert(VIPS_INIT("test-hdr-icc-transform") == 0);
    char path[] = "/tmp/image-jxl-icc-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    uint8_t *profile = pq_profile();
    const uint16_t gain[] = {65535};
    const uint16_t samples[] = {32768, 32768, 32768};
    GByteArray *map = fixture_codestream(fixture_bytes(fixture_encoder(gain, 1, NULL, 0)));
    assert(map->len > 2 && map->data[0] == 255 && map->data[1] == 10);
    for (unsigned mode = 0; mode < 3; mode++) {
        bool hdr_base = mode == 0;
        if (mode == 1) {
            profile[189] = 13;
            xyz(profile + 212, 0, 203, 0);
            size_t offset = 236 + 52;
            for (unsigned c = 0; c < 3; c++) {
                for (unsigned i = 0; i < CURVE_ENTRIES; i++, offset += 2) {
                    double code = i / (double)(CURVE_ENTRIES - 1);
                    put16(profile + offset, (uint16_t)llround(code * code * 65535));
                }
            }
        }
        uint8_t metadata[37];
        assert(image_codec_gain_map_pack_rendition(4, 2, hdr_base, 1,
            metadata, sizeof(metadata)));
        if (mode != 2) {
            metadata[4] &= (uint8_t)~0x40;
        }
        JxlGainMapBundle bundle = {0};
        bundle.gain_map_metadata = metadata;
        bundle.gain_map_metadata_size = sizeof(metadata);
        bundle.gain_map = map->data;
        bundle.gain_map_size = map->len;
        bundle.has_color_encoding = JXL_TRUE;
        JxlColorEncodingSetToSRGB(&bundle.color_encoding, JXL_FALSE);
        size_t size, written;
        assert(JxlGainMapGetBundleSize(&bundle, &size));
        uint8_t *payload = g_try_malloc(size);
        assert(payload && JxlGainMapWriteBundle(&bundle, payload, size, &written) &&
            written == size);
        JxlEncoder *encoder = fixture_encoder(samples, 3, profile, PROFILE_BYTES);
        assert(JxlEncoderAddBox(encoder, "jhgm", payload, size, JXL_FALSE) == JXL_ENC_SUCCESS);
        GByteArray *base = fixture_bytes(encoder);
        assert(g_file_set_contents(path, (const char *)base->data, base->len, NULL));
        GError *error = NULL;
        VipsImage *image = image_codec_jxl_gain_map_read(path, &error);
        if (mode == 2) {
            assert(!image && error);
            g_clear_error(&error);
        } else {
            assert(image && !error);
            size_t length;
            float *result = vips_image_write_to_memory(image, &length);
            assert(result && length >= 3 * sizeof(float));
            double expected = hdr_base ? image_codec_pq_to_linear(32768.0 / 65535) / 203 :
                4 * pow(32768.0 / 65535, 2);
            for (unsigned c = 0; c < 3; c++) {
                assert(fabs(result[c] - expected) < .015);
            }
            g_free(result);
            g_object_unref(image);
        }
        g_byte_array_unref(base);
        g_free(payload);
    }
    g_byte_array_unref(map);
    g_free(profile);
    assert(!unlink(path));
    vips_shutdown();
}
#endif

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
    // ICC.2 supports explicit colorimetric A2B1 as well as D2B1. Both must
    // produce the same numeric result, not a guessed matrix/TRC transform.
    memcpy(profile + 168, "A2B1", 4);
    transform = image_hdr_icc_transform_new(profile, sizeof(profile), 16);
    assert(transform);
    assert(image_hdr_icc_transform_apply(transform, input, output, 1, 4, 1, 1));
    for (unsigned c = 0; c < 3; c++) {
        assert(fabs(output[c] - 10000.0 / 203) < .015);
    }
    image_hdr_icc_transform_free(transform);
    memcpy(profile + 168, "D2B1", 4);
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
    unsigned first_size = mode == 0 ? 76 : mode == 1 ? 52 : mode == 2 ? 92 : mode == 3 ? 120 : 76;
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
    } else if (mode == 4) {
        assert(image_hdr_icc_environment_configure("6c65766c=0.5"));
        put32(element + 16, 24);
        put32(element + 20, 52);
        memcpy(element + 24, "func", 4);
        put32(element + 32, 5);
        const char *operations[] = {"in  ", "env ", "pop ", "smul", "out "};
        const uint32_t arguments[] = {2, 0x6c65766c, 0, 0x00020000, 2};
        for (unsigned i = 0; i < 5; i++) {
            memcpy(element + 36 + 8 * i, operations[i], 4);
            put32(element + 40 + 8 * i, arguments[i]);
        }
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
        double gain = mode == 4 ? .5 : 1;
        assert(fabs(output[c] - .25 * gain * 10000 / 203) < .015);
        assert(fabs(output[c + 4] - .75 * gain * 10000 / 203) < .015);
    }
    assert(output[3] == .5f && output[7] == 1);
    image_hdr_icc_transform_free(transform);
}

/** Checks spectral-to-colorimetric emission integration at proportional intensities. */
static void check_spectral_mpe(void)
{
    enum { STEPS = 81, ELEMENT = 40 + 9 * STEPS * 4, MPE = 24 + ELEMENT,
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
    put16(table + 16, 0x5df0);
    put16(table + 18, 0x6218);
    put16(table + 20, STEPS);
    table[24] = table[25] = table[26] = 2;
    for (unsigned point = 0; point < 9; point++) {
        unsigned bits = (point & 1) + ((point >> 1) & 1) + ((point >> 2) & 1);
        float value = point == 8 ? 1.0f : bits / 3.0f;
        for (unsigned wavelength = 0; wavelength < STEPS; wavelength++) {
            put_float(table + 40 + 4 * (point * STEPS + wavelength), value);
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

/** Executes a rectangular nonlinear MPE without approximating its intermediate channels. */
static void check_rectangular_mpe(void)
{
    enum { FIRST = 40, CURVES = FIRST + 76, LAST = CURVES + 84,
        MPE = LAST + 72, PROFILE = 236 + MPE };
    uint8_t profile[PROFILE] = {0};
    header(profile, PROFILE, 5);
    entry(profile, 3, "D2B1", 236, MPE);
    uint8_t *mpe = profile + 236;
    memcpy(mpe, "mpet", 4);
    put32(mpe + 8, 0x00030003);
    put32(mpe + 12, 3);
    put32(mpe + 16, FIRST);
    put32(mpe + 20, 76);
    put32(mpe + 24, CURVES);
    put32(mpe + 28, 84);
    put32(mpe + 32, LAST);
    put32(mpe + 36, 72);
    uint8_t *first = mpe + FIRST;
    memcpy(first, "matf", 4);
    put32(first + 8, 0x00030004);
    for (unsigned c = 0; c < 3; c++) {
        put_float(first + 12 + 16 * c, 1);
    }
    // Fourth channel carries a second copy of red.
    put_float(first + 48, 1);
    uint8_t *curves = mpe + CURVES;
    memcpy(curves, "cvst", 4);
    put32(curves + 8, 0x00040004);
    for (unsigned c = 0; c < 4; c++) {
        put32(curves + 12 + 8 * c, 44);
        put32(curves + 16 + 8 * c, 40);
    }
    uint8_t *curve = curves + 44;
    memcpy(curve, "curf", 4);
    put32(curve + 8, 0x00010000);
    memcpy(curve + 12, "parf", 4);
    put_float(curve + 24, 2);
    put_float(curve + 28, 1);
    uint8_t *last = mpe + LAST;
    memcpy(last, "matf", 4);
    put32(last + 8, 0x00040003);
    const float matrix[3][4] = {{0, .38506f, .14307f, .43607f},
        {0, .71689f, .06062f, .22249f}, {0, .09708f, .71390f, .01392f}};
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned j = 0; j < 4; j++) {
            put_float(last + 12 + 4 * (4 * c + j), matrix[c][j]);
        }
    }
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(profile, PROFILE, 16);
    assert(transform);
    const float input[] = {.25f, .5f, .75f, .5f};
    float output[4];
    assert(image_hdr_icc_transform_apply(transform, input, output, 1, 4, 1, 1));
    for (unsigned c = 0; c < 3; c++) {
        double expected = input[c] * input[c] * 10000.0 / 203;
        assert(fabs(output[c] - expected) < .015);
    }
    assert(output[3] == .5f);
    image_hdr_icc_transform_free(transform);
    put32(curves + 8, 0x00030003);
    assert(!image_hdr_icc_transform_new(profile, PROFILE, 16));
}

/** Runs the supported CMM and malformed-profile contracts. */
int main(int argc, char **argv)
{
    assert(argc == 2);
    if (!strcmp(argv[1], "icc1")) {
        check_pq_lut();
        check_hlg_lut();
        check_png_lut();
#ifdef IMAGE_CODEC_JXL_GAIN_MAP
        check_jxl_lut();
#endif
        return 0;
    }
    if (!strcmp(argv[1], "icc1-conventional")) {
        check_conventional_lut();
    } else if (!strcmp(argv[1], "icc1-inverse")) {
        check_reversible_lut();
    } else if (!strcmp(argv[1], "icc2")) {
        check_iccmax();
    } else if (!strcmp(argv[1], "icc2-curves")) {
        check_extended_mpe(0);
    } else if (!strcmp(argv[1], "icc2-calculator")) {
        for (unsigned mode = 1; mode < 4; mode++) {
            check_extended_mpe(mode);
        }
    } else if (!strcmp(argv[1], "icc2-environment")) {
        check_extended_mpe(4);
    } else if (!strcmp(argv[1], "icc2-spectral")) {
        check_spectral_mpe();
    } else if (!strcmp(argv[1], "icc2-rectangular")) {
        check_rectangular_mpe();
    } else {
        assert(0 && "Unknown ICC regression group");
    }
    return 0;
}
