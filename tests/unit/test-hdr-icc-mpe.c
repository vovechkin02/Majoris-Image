#undef NDEBUG
#include <assert.h>
#include <string.h>
#include <stdlib.h>

#include <glib.h>

#include "hdr-icc-mpe.h"
#include "hdr-icc-pcs.h"

/** Writes a network-order field into an independent MPE fixture. */
static void put32(uint8_t *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        data[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

/** Stores one IEEE binary32 value in network order. */
static void put_float(uint8_t *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    put32(data, bits);
}

/** Sets the shared three-channel element header and one MPE position. */
static uint8_t *element(uint8_t *data, size_t size, const char *signature)
{
    memset(data, 0, size);
    memcpy(data, "mpet", 4);
    put32(data + 8, 0x00030003);
    put32(data + 12, 1);
    put32(data + 16, 24);
    put32(data + 20, (uint32_t)size - 24);
    memcpy(data + 24, signature, 4);
    put32(data + 32, 0x00030003);
    return data + 24;
}

/** Exercises shared segmented/sampled curves and malformed offsets or parameters. */
static void check_curves(void)
{
    uint8_t data[100];
    uint8_t *set = element(data, sizeof(data), "cvst");
    for (unsigned i = 0; i < 3; i++) {
        put32(set + 12 + i * 8, 36);
        put32(set + 16 + i * 8, 40);
    }
    uint8_t *curve = set + 36;
    memcpy(curve, "curf", 4);
    put32(curve + 8, 0x00010000);
    memcpy(curve + 12, "parf", 4);
    put_float(curve + 24, 1);
    put_float(curve + 28, 1);
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), false));
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    put32(curve + 24, 0x7f800000);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    put_float(curve + 24, 1);
    put32(set + 20, 40);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));

    uint8_t sampled[92];
    set = element(sampled, sizeof(sampled), "cvst");
    for (unsigned i = 0; i < 3; i++) {
        put32(set + 12 + 8 * i, 36);
        put32(set + 16 + 8 * i, 32);
    }
    curve = set + 36;
    memcpy(curve, "sngf", 4);
    put32(curve + 8, 2);
    put_float(curve + 16, 1);
    put_float(curve + 28, 1);
    assert(image_hdr_icc_mpe_supported(sampled, sizeof(sampled), true));
    assert(!image_hdr_icc_mpe_supported(sampled, sizeof(sampled), false));
    put32(curve + 8, UINT32_MAX);
    assert(!image_hdr_icc_mpe_supported(sampled, sizeof(sampled), true));
}

/** Validates a vector arithmetic calculator and rejects invalid stack or channels. */
static void check_calculator(void)
{
    uint8_t data[92];
    uint8_t *calc = element(data, sizeof(data), "calc");
    put32(calc + 16, 24);
    put32(calc + 20, 44);
    memcpy(calc + 24, "func", 4);
    put32(calc + 32, 4);
    memcpy(calc + 36, "in  ", 4);
    put32(calc + 40, 2);
    memcpy(calc + 44, "data", 4);
    put_float(calc + 48, .5f);
    memcpy(calc + 52, "smul", 4);
    put32(calc + 56, 0x00020000);
    memcpy(calc + 60, "out ", 4);
    put32(calc + 64, 2);
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), false));
    memcpy(calc + 44, "env ", 4);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    memcpy(calc + 44, "data", 4);
    memcpy(calc + 52, "mul ", 4);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    memcpy(calc + 52, "smul", 4);
    put32(calc + 64, 3);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
}

/** Writes one calculator instruction and its two packed arguments. */
static void instruction(uint8_t *ops, unsigned i, const char *name, uint32_t value)
{
    memcpy(ops + 8 * i, name, 4);
    put32(ops + 8 * i + 4, value);
}

/** Verifies branching and selection, requiring every path to initialize all outputs. */
static void check_branches(void)
{
    uint8_t data[116];
    uint8_t *calc = element(data, sizeof(data), "calc");
    put32(calc + 16, 24);
    put32(calc + 20, 68);
    memcpy(calc + 24, "func", 4);
    put32(calc + 32, 7);
    uint8_t *ops = calc + 36;
    instruction(ops, 0, "in  ", 0);
    instruction(ops, 1, "if  ", 2);
    instruction(ops, 2, "else", 2);
    instruction(ops, 3, "in  ", 2);
    instruction(ops, 4, "out ", 2);
    instruction(ops, 5, "in  ", 2);
    instruction(ops, 6, "out ", 2);
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(ops, 6, "out ", 1);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(ops, 6, "out ", 2);
    instruction(ops, 2, "else", 3);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(ops, 2, "else", 2);
    instruction(ops, 5, "tget", 2);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));

    uint8_t selected[148];
    calc = element(selected, sizeof(selected), "calc");
    put32(calc + 16, 24);
    put32(calc + 20, 100);
    memcpy(calc + 24, "func", 4);
    put32(calc + 32, 11);
    ops = calc + 36;
    instruction(ops, 0, "in  ", 0);
    instruction(ops, 1, "sel ", 0);
    instruction(ops, 2, "case", 2);
    instruction(ops, 3, "case", 2);
    instruction(ops, 4, "dflt", 2);
    for (unsigned i = 5; i < 11; i += 2) {
        instruction(ops, i, "in  ", 2);
        instruction(ops, i + 1, "out ", 2);
    }
    assert(image_hdr_icc_mpe_supported(selected, sizeof(selected), true));
    instruction(ops, 10, "out ", 0);
    assert(!image_hdr_icc_mpe_supported(selected, sizeof(selected), true));
}

/** Checks nested invocation, type matching and non-overlapping sub-element positions. */
static void check_nested_calculator(void)
{
    uint8_t data[144];
    uint8_t *calc = element(data, sizeof(data), "calc");
    put32(calc + 12, 1);
    put32(calc + 16, 32);
    put32(calc + 20, 36);
    put32(calc + 24, 68);
    put32(calc + 28, 52);
    memcpy(calc + 32, "func", 4);
    put32(calc + 40, 3);
    instruction(calc + 44, 0, "in  ", 2);
    instruction(calc + 44, 1, "calc", 0);
    instruction(calc + 44, 2, "out ", 2);
    uint8_t *child = calc + 68;
    memcpy(child, "calc", 4);
    put32(child + 8, 0x00030003);
    put32(child + 16, 24);
    put32(child + 20, 28);
    memcpy(child + 24, "func", 4);
    put32(child + 32, 2);
    instruction(child + 36, 0, "in  ", 2);
    instruction(child + 36, 1, "out ", 2);
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(calc + 44, 1, "calc", 0x00010000);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(calc + 44, 1, "clut", 0);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(calc + 44, 1, "calc", 0);
    put32(calc + 24, 64);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
}

/** Checks a rectangular nested calculator and the actual sub-element stack effects. */
static void check_rectangular_calculator(void)
{
    uint8_t data[168];
    uint8_t *calc = element(data, sizeof(data), "calc");
    put32(calc + 12, 1);
    put32(calc + 16, 32);
    put32(calc + 20, 44);
    put32(calc + 24, 76);
    put32(calc + 28, 68);
    memcpy(calc + 32, "func", 4);
    put32(calc + 40, 4);
    instruction(calc + 44, 0, "in  ", 2);
    instruction(calc + 44, 1, "calc", 0);
    instruction(calc + 44, 2, "pop ", 0);
    instruction(calc + 44, 3, "out ", 2);
    uint8_t *child = calc + 76;
    memcpy(child, "calc", 4);
    put32(child + 8, 0x00030004);
    put32(child + 16, 24);
    put32(child + 20, 44);
    memcpy(child + 24, "func", 4);
    put32(child + 32, 4);
    instruction(child + 36, 0, "in  ", 2);
    instruction(child + 36, 1, "out ", 2);
    instruction(child + 36, 2, "in  ", 0);
    instruction(child + 36, 3, "out ", 0x00030000);
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(child + 36, 3, "out ", 0x00040000);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(child + 36, 3, "out ", 0x00020000);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    instruction(child + 36, 3, "out ", 0x00030000);
    instruction(calc + 44, 2, "pop ", 1);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
}

/** Creates an ICC directory record independently of the projection implementation. */
static void tag(uint8_t *profile, unsigned i, const char *name, unsigned offset,
    unsigned size)
{
    memcpy(profile + 132 + 12 * i, name, 4);
    put32(profile + 136 + 12 * i, offset);
    put32(profile + 140 + 12 * i, size);
}

/** Builds a one-element diagonal transform for a declared custom XYZ white. */
static void diagonal(uint8_t *data, const float values[3])
{
    uint8_t *matrix = element(data, 84, "matf");
    for (unsigned c = 0; c < 3; c++) {
        put_float(matrix + 12 + 16 * c, values[c]);
    }
}

/** Checks explicit reversible adaptation and rejects an inconsistent reverse transform. */
static void check_custom_pcs(void)
{
    uint8_t profile[508] = {0};
    put32(profile, sizeof(profile));
    profile[8] = 5;
    memcpy(profile + 12, "mntrRGB XYZ ", 12);
    memcpy(profile + 36, "acsp", 4);
    put32(profile + 68, 65536);
    put32(profile + 72, 65536);
    put32(profile + 76, 65536);
    put32(profile + 128, 6);
    tag(profile, 0, "cicp", 204, 12);
    tag(profile, 1, "wtpt", 216, 20);
    tag(profile, 2, "lumi", 236, 20);
    tag(profile, 3, "A2B1", 256, 84);
    tag(profile, 4, "c2sp", 340, 84);
    tag(profile, 5, "s2cp", 424, 84);
    memcpy(profile + 204, "cicp", 4);
    profile[212] = 2;
    profile[213] = 16;
    profile[215] = 1;
    memcpy(profile + 216, "XYZ ", 4);
    memcpy(profile + 224, profile + 68, 12);
    memcpy(profile + 236, "XYZ ", 4);
    put32(profile + 248, 1000 * 65536);
    const float identity[] = {1, 1, 1};
    const float forward[] = {.9642f, 1, .8249f};
    const float reverse[] = {1 / .9642f, 1, 1 / .8249f};
    diagonal(profile + 256, identity);
    diagonal(profile + 340, forward);
    diagonal(profile + 424, reverse);
    size_t size;
    uint8_t *projected = image_hdr_icc_pcs_project(profile, sizeof(profile), &size);
    assert(projected && size == 388);
    assert(image_hdr_icc_mpe_supported(projected + 236, size - 236, true));
    assert(!image_hdr_icc_pcs_requires_projection(projected, size));
    g_free(projected);
    diagonal(profile + 424, identity);
    assert(!image_hdr_icc_pcs_project(profile, sizeof(profile), &size));
}

/** Exercises a spectral chain with original non-RGB device widths and no CICP tag. */
static void check_device_spectral(const uint8_t *profile, size_t size, unsigned inputs,
    bool sparse)
{
    uint8_t fixture[2400] = {0};
    assert(size < sizeof(fixture));
    memcpy(fixture, profile, size);
    memcpy(fixture + 12, "scnrGRAYXYZ ", 12);
    if (inputs == 4) {
        memcpy(fixture + 16, "CMYK", 4);
    } else if (inputs == 3) {
        memcpy(fixture + 16, "3CLR", 4);
    } else if (inputs != 1) {
        memcpy(fixture + 16, "nc\0\0", 4);
        fixture[19] = (uint8_t)inputs;
    }
    // Remove the RGB-only CICP record, preserving all original tag payloads.
    memmove(fixture + 132, fixture + 144, 7 * 12);
    put32(fixture + 128, 7);
    const uint8_t *original = profile + 280;
    unsigned count = ((unsigned)original[14] << 8) | original[15];
    unsigned outputs = ((unsigned)original[10] << 8) | original[11];
    assert(count && count <= 3);
    size_t prefix_size = 12 + 12 * (inputs + 1);
    size_t start = (size + 3) & ~(size_t)3;
    uint8_t *mpe = fixture + start;
    size_t cursor = 16 + 8 * (count + 1);
    memcpy(mpe, "mpet", 4);
    put32(mpe + 8, (inputs << 16) | outputs);
    put32(mpe + 12, count + 1);
    put32(mpe + 16, cursor);
    put32(mpe + 20, prefix_size);
    memcpy(mpe + cursor, "matf", 4);
    put32(mpe + cursor + 8, (inputs << 16) | 3);
    for (unsigned c = 0; c < 3; c++) {
        put_float(mpe + cursor + 12 + 4 * (inputs * c + (inputs == 1 ? 0 : c)), 1);
    }
    cursor += prefix_size;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = original + 16 + 8 * i;
        size_t offset = ((size_t)entry[2] << 8) | entry[3];
        size_t length = ((size_t)entry[6] << 8) | entry[7];
        assert(start + cursor + length <= sizeof(fixture));
        put32(mpe + 24 + 8 * i, cursor);
        put32(mpe + 28 + 8 * i, length);
        memcpy(mpe + cursor, original + offset, length);
        cursor += (length + 3) & ~(size_t)3;
    }
    tag(fixture, 2, "D2B1", start, cursor);
    put32(fixture, start + cursor);
    size_t projected_size;
    uint8_t *projected = image_hdr_icc_pcs_project(fixture, start + cursor, &projected_size);
    assert(projected && !image_hdr_icc_pcs_requires_projection(projected, projected_size));
    assert(projected[131] == 3 && !memcmp(projected + 132, "wtpt", 4));
    const uint8_t *projected_mpe = projected + 212;
    assert(image_hdr_icc_mpe_supported_device(projected_mpe, projected_size - 212, inputs));
    assert(image_hdr_icc_mpe_supported(projected_mpe, projected_size - 212, true) ==
        (inputs == 3));
    assert(!memcmp(projected + 16, fixture + 16, 4));
    assert(projected_mpe[15] == count + (sparse || inputs == 3 ? 1 : 2));
    g_free(projected);
    // The declared input width must match the actual prefix.
    put32(mpe + 8, ((inputs == 1 ? 4u : 1u) << 16) | outputs);
    assert(!image_hdr_icc_pcs_project(fixture, start + cursor, &projected_size));
}

/** Projects an explicit sampled spectral PCS and checks independent numerical coefficients. */
static void check_spectral_pcs(const char *kind, bool matrix, bool resample, unsigned chain)
{
    uint8_t profile[1600] = {0};
    unsigned samples = resample ? 5 : 3;
    unsigned viewing_size = 60 + 16 * samples;
    bool sparse = !strcmp(kind, "sm");
    bool fluorescence = sparse || !strcmp(kind, "bs");
    unsigned columns = resample ? 5 : 3;
    unsigned channels = sparse ? 16 : fluorescence ? 3 * columns : 3;
    unsigned white_size = 8 + 4 * channels;
    const unsigned widths[] = {0, 1, 2, 2, 4};
    unsigned sparse_stride = sparse ? 20 + 4 * widths[chain] : 0;
    unsigned mpe_size = sparse ? 56 + 8 * sparse_stride : fluorescence ? 36 + 16 * channels :
        chain == 2 ? 168 : chain ? 248 : matrix ? 84 : 148;
    unsigned view_offset = 280 + mpe_size;
    unsigned white_offset = view_offset + viewing_size;
    unsigned forward_offset = white_offset + white_size;
    unsigned reverse_offset = forward_offset + 84;
    unsigned size = reverse_offset + 84;
    put32(profile, size);
    profile[8] = 5;
    memcpy(profile + 12, "mntrRGB XYZ ", 12);
    memcpy(profile + 36, "acsp", 4);
    put32(profile + 68, 0xf6d6);
    put32(profile + 72, 65536);
    put32(profile + 76, 0xd32d);
    memcpy(profile + 100, kind, 2);
    profile[103] = channels;
    put32(profile + 104, 0x5df06218);
    profile[109] = 3;
    if (fluorescence) {
        memcpy(profile + 110, profile + 104, 6);
        profile[115] = columns;
    }
    put32(profile + 128, 8);
    tag(profile, 0, "cicp", 228, 12);
    tag(profile, 1, "wtpt", 240, 20);
    tag(profile, 2, "lumi", 260, 20);
    tag(profile, 3, "D2B1", 280, mpe_size);
    tag(profile, 4, "svcn", view_offset, viewing_size);
    tag(profile, 5, "swpt", white_offset, white_size);
    tag(profile, 6, "c2sp", forward_offset, 84);
    tag(profile, 7, "s2cp", reverse_offset, 84);
    memcpy(profile + 228, "cicp", 4);
    profile[236] = 2;
    profile[237] = 16;
    profile[239] = 1;
    memcpy(profile + 240, "XYZ ", 4);
    memcpy(profile + 248, profile + 68, 12);
    memcpy(profile + 260, "XYZ ", 4);
    put32(profile + 272, 1000 * 65536);
    uint8_t *viewing = profile + view_offset;
    memcpy(viewing, "svcn", 4);
    memcpy(viewing + 12, profile + 104, 6);
    unsigned illuminant_offset = 28 + 12 * samples;
    memcpy(viewing + illuminant_offset, profile + 104, 6);
    viewing[17] = viewing[illuminant_offset + 5] = samples;
    const float observer[] = {.9642f, 1, .8249f};
    const float identity[] = {1, 1, 1};
    memcpy(profile + white_offset, "fl32", 4);
    for (unsigned c = 0; c < 3; c++) {
        put_float(viewing + 20 + 4 * (c * samples + c * (samples - 1) / 2), observer[c]);
        put_float(profile + white_offset + 8 + 4 * c, 1);
    }
    for (unsigned j = 0; j < samples; j++) {
        put_float(viewing + illuminant_offset + 8 + 4 * j, 1);
    }
    diagonal(profile + forward_offset, identity);
    diagonal(profile + reverse_offset, identity);
    if (sparse) {
        uint8_t *mpe = profile + 280;
        memcpy(mpe, "mpet", 4);
        put32(mpe + 8, 0x00030010);
        put32(mpe + 12, 1);
        put32(mpe + 16, 24);
        put32(mpe + 20, mpe_size - 24);
        uint8_t *element = mpe + 24;
        memcpy(element, "smet", 4);
        put32(element + 8, 0x00030010);
        put32(element + 12, chain << 16);
        element[16] = element[17] = element[18] = 2;
        for (unsigned point = 0; point < 8; point++) {
            uint8_t *record = element + 32 + point * sparse_stride;
            put32(record, (3u << 16) | columns);
            put32(record + 4, 1);
            put32(record + 8, (2u << 16) | 4);
            put32(record + 12, (columns - 1) / 2);
            put32(record + 16, columns - 1);
            // Rows: X from R, Y from G, Z from R and B. Use full-scale
            // values for exact agreement across all four storage encodings.
            const unsigned values[] = {point & 4, point & 2, point & 4, point & 1};
            for (unsigned j = 0; j < 4; j++) {
                uint8_t *sample = record + 20 + j * widths[chain];
                if (chain == 1) {
                    *sample = values[j] ? 255 : 0;
                } else if (chain == 2) {
                    sample[0] = sample[1] = values[j] ? 255 : 0;
                } else if (chain == 3) {
                    sample[0] = values[j] ? 0x3c : 0;
                } else {
                    put_float(sample, values[j] ? 1 : 0);
                }
            }
        }
    } else if (fluorescence) {
        uint8_t *mpe = profile + 280;
        memcpy(mpe, "mpet", 4);
        put32(mpe + 8, 0x00030000 | channels);
        put32(mpe + 12, 1);
        put32(mpe + 16, 24);
        put32(mpe + 20, mpe_size - 24);
        uint8_t *element = mpe + 24;
        memcpy(element, "matf", 4);
        put32(element + 8, 0x00030000 | channels);
        for (unsigned c = 0; c < 3; c++) {
            put_float(element + 12 + 4 * ((columns * c + (columns - 1) * c / 2) * 3 + c), 1);
        }
        // Incident red-channel sample also contributes to the last outgoing wavelength.
        put_float(element + 12 + 4 * (2 * columns * 3), .25f);
    } else if (chain == 2) {
        // Retain a nonlinear curve after spectral expansion instead of
        // folding it incorrectly into the observer's linear matrix.
        uint8_t *mpe = profile + 280;
        memcpy(mpe, "mpet", 4);
        put32(mpe + 8, 0x00030003);
        put32(mpe + 12, 2);
        put32(mpe + 16, 32);
        put32(mpe + 20, 60);
        put32(mpe + 24, 92);
        put32(mpe + 28, 76);
        uint8_t *matrix_element = mpe + 32;
        memcpy(matrix_element, "matf", 4);
        put32(matrix_element + 8, 0x00030003);
        for (unsigned c = 0; c < 3; c++) {
            put_float(matrix_element + 12 + 16 * c, 1);
        }
        uint8_t *curves = mpe + 92;
        memcpy(curves, "cvst", 4);
        put32(curves + 8, 0x00030003);
        for (unsigned c = 0; c < 3; c++) {
            put32(curves + 12 + 8 * c, 36);
            put32(curves + 16 + 8 * c, 40);
        }
        // Segmented formula type zero: (a * x + b)^g + c.
        uint8_t *curve = curves + 36;
        memcpy(curve, "curf", 4);
        put32(curve + 8, 0x00010000);
        memcpy(curve + 12, "parf", 4);
        put_float(curve + 24, 2);
        put_float(curve + 28, 1);
    } else if (chain) {
        uint8_t *mpe = profile + 280;
        memcpy(mpe, "mpet", 4);
        put32(mpe + 8, 0x00030003);
        put32(mpe + 12, 3);
        put32(mpe + 16, 40);
        put32(mpe + 20, 60);
        put32(mpe + 24, 100);
        put32(mpe + 28, 76);
        put32(mpe + 32, 176);
        put32(mpe + 36, 72);
        memcpy(mpe + 40, "matf", 4);
        put32(mpe + 48, 0x00030003);
        memcpy(mpe + 100, "matf", 4);
        put32(mpe + 108, 0x00030004);
        memcpy(mpe + 176, "matf", 4);
        put32(mpe + 184, 0x00040003);
        for (unsigned c = 0; c < 3; c++) {
            put_float(mpe + 52 + 16 * c, .5f);
            put_float(mpe + 112 + 16 * c, 1);
            put_float(mpe + 188 + 20 * c, 2);
            put_float(mpe + 188 + 16 * c + 12, 1);
        }
        // Fourth spectral sample is an offset of .125, shared into XYZ.
        put_float(mpe + 172, .125f);
    } else if (matrix) {
        diagonal(profile + 280, identity);
    } else {
        uint8_t *table = element(profile + 280, mpe_size, "clut");
        table[12] = table[13] = table[14] = 2;
        for (unsigned point = 0; point < 8; point++) {
            for (unsigned c = 0; c < 3; c++) {
                put_float(table + 28 + 12 * point + 4 * c,
                    (point & (4 >> c)) ? 1 : 0);
            }
        }
    }
    size_t projected_size;
    uint8_t *projected = image_hdr_icc_pcs_project(profile, size, &projected_size);
    assert(projected && projected_size == 236 + (sparse ? 148 : fluorescence ? 84 : chain == 2 ? 236 :
        chain ? 152 : mpe_size));
    assert(image_hdr_icc_mpe_supported(projected + 236, projected_size - 236, true));
    if ((sparse && chain == 4) || (!fluorescence && matrix && !chain) ||
        (fluorescence && !sparse)) {
        check_device_spectral(profile, size, 1, sparse);
        check_device_spectral(profile, size, 3, sparse);
        check_device_spectral(profile, size, 4, sparse);
        check_device_spectral(profile, size, 6, sparse);
        check_device_spectral(profile, size, 32, sparse);
    }
    if (sparse) {
        assert(!memcmp(projected + 260, "clut", 4));
        uint8_t expected[4];
        for (unsigned point = 0; point < 8; point++) {
            const float values[] = {point & 4 ? observer[0] : 0,
                point & 2 ? observer[1] : 0,
                ((point & 4 ? 1 : 0) + (point & 1 ? 1 : 0)) * observer[2]};
            for (unsigned c = 0; c < 3; c++) {
                put_float(expected, values[c]);
                assert(!memcmp(projected + 288 + 12 * point + 4 * c, expected, 4));
            }
        }
        g_free(projected);
        uint8_t *record = profile + 280 + 56;
        record[19] = columns;
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        record[19] = columns - 1;
        record[7] = 5;
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        record[7] = 1;
        profile[115] = 2;
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        return;
    }
    uint8_t expected[4];
    for (unsigned c = 0; c < 3; c++) {
        if (!fluorescence && chain == 2) {
            // Three elements remain: matrix, nonlinear curves, observer.
            assert(!memcmp(projected + 236 + 100, "cvst", 4));
            assert(!memcmp(projected + 236 + 176, "matf", 4));
            put_float(expected, observer[c]);
            assert(!memcmp(projected + 236 + 176 + 12 + 16 * c, expected, 4));
        } else if (!fluorescence && chain) {
            put_float(expected, 2 * observer[c]);
            assert(!memcmp(projected + 236 + 92 + 12 + 16 * c, expected, 4));
            put_float(expected, .125f * observer[c]);
            assert(!memcmp(projected + 236 + 92 + 48 + 4 * c, expected, 4));
        } else {
            put_float(expected, observer[c]);
            unsigned offset = matrix ? 12 + 16 * c : 28 + 12 * (4 >> c) + 4 * c;
            assert(!memcmp(projected + 260 + offset, expected, 4));
        }
    }
    if (fluorescence) {
        put_float(expected, .25f * observer[2]);
        assert(!memcmp(projected + 260 + 12 + 4 * 6, expected, 4));
        g_free(projected);
        profile[115] = 4;
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        profile[115] = columns;
        put_float(profile + white_offset + 8, -1);
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        return;
    }
    g_free(projected);
    if (chain == 2) {
        put32(profile + 280 + 100, 0x00040003);
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        put32(profile + 280 + 100, 0x00030003);
    } else if (chain) {
        put32(profile + 280 + 184, 0x00050003);
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        put32(profile + 280 + 184, 0x00040003);
        put_float(profile + 280 + 188, 129);
        assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
        put_float(profile + 280 + 188, 2);
    }
    put_float(profile + white_offset + 8, 0);
    assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
    put_float(profile + white_offset + 8, 1);
    viewing[illuminant_offset + 5] = 2;
    assert(!image_hdr_icc_pcs_project(profile, size, &projected_size));
}

/** Verifies rectangular nonlinear CLUT geometry and rejects malformed channel links. */
static void check_rectangular_clut(void)
{
    enum { MATRIX = 40, TABLE = MATRIX + 76, LAST = TABLE + 284, TOTAL = LAST + 72 };
    uint8_t data[TOTAL] = {0};
    memcpy(data, "mpet", 4);
    put32(data + 8, 0x00030003);
    put32(data + 12, 3);
    put32(data + 16, MATRIX);
    put32(data + 20, 76);
    put32(data + 24, TABLE);
    put32(data + 28, 284);
    put32(data + 32, LAST);
    put32(data + 36, 72);
    memcpy(data + MATRIX, "matf", 4);
    put32(data + MATRIX + 8, 0x00030004);
    memcpy(data + TABLE, "clut", 4);
    put32(data + TABLE + 8, 0x00040004);
    memset(data + TABLE + 12, 2, 4);
    for (unsigned point = 0; point < 16; point++) {
        for (unsigned c = 0; c < 4; c++) {
            put_float(data + TABLE + 28 + 4 * (point * 4 + c),
                (point & (8 >> c)) ? 1 : 0);
        }
    }
    memcpy(data + LAST, "matf", 4);
    put32(data + LAST + 8, 0x00040003);
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), false));
    data[TABLE + 15] = 255;
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    data[TABLE + 15] = 2;
    put32(data + LAST + 8, 0x00030003);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    put32(data + LAST + 8, 0x00040003);
    put32(data + TABLE + 28, 0x7fc00000);
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
}

/** Checks packed CLUT encodings and the standard-condition spectral table envelope. */
static void check_extended_cluts(void)
{
    uint8_t packed[80];
    uint8_t *table = element(packed, sizeof(packed), "xclt");
    put32(table + 12, 3);
    table[16] = table[17] = table[18] = 2;
    assert(image_hdr_icc_mpe_supported(packed, sizeof(packed), true));
    assert(!image_hdr_icc_mpe_supported(packed, sizeof(packed), false));
    put32(table + 12, 0);
    assert(!image_hdr_icc_mpe_supported(packed, sizeof(packed), true));
    uint8_t spectral[24 + 40 + 9 * 81 * 4];
    table = element(spectral, sizeof(spectral), "eclt");
    // 380 and 780 nm in binary16; 81 uniformly spaced samples.
    put32(table + 16, 0x5df06218);
    put32(table + 20, 81u << 16);
    table[24] = table[25] = table[26] = 2;
    for (unsigned i = 8 * 81; i < 9 * 81; i++) {
        put_float(table + 40 + i * 4, 1);
    }
    assert(image_hdr_icc_mpe_supported(spectral, sizeof(spectral), true));
    assert(!image_hdr_icc_mpe_supported(spectral, sizeof(spectral), false));
    put32(table + 12, 2); // Lab output is incompatible with the XYZ contract.
    assert(!image_hdr_icc_mpe_supported(spectral, sizeof(spectral), true));
    put32(table + 12, 0);
    memset(table + 40 + 8 * 81 * 4, 0, 81 * 4);
    assert(!image_hdr_icc_mpe_supported(spectral, sizeof(spectral), true));
}

/** Checks every packed rectangular CLUT storage width and interpolation bound. */
static void check_rectangular_packed_clut(void)
{
    const unsigned widths[] = {4, 2, 2, 1};
    for (unsigned encoding = 0; encoding < 4; encoding++) {
        unsigned table_size = 32 + 64 * widths[encoding];
        unsigned last = 116 + table_size;
        uint8_t data[476] = {0};
        memcpy(data, "mpet", 4);
        put32(data + 8, 0x00030003);
        put32(data + 12, 3);
        put32(data + 16, 40);
        put32(data + 20, 76);
        put32(data + 24, 116);
        put32(data + 28, table_size);
        put32(data + 32, last);
        put32(data + 36, 72);
        memcpy(data + 40, "matf", 4);
        put32(data + 48, 0x00030004);
        memcpy(data + 116, "xclt", 4);
        put32(data + 124, 0x00040004);
        put32(data + 128, encoding);
        memset(data + 132, 2, 4);
        memcpy(data + last, "matf", 4);
        put32(data + last + 8, 0x00040003);
        assert(image_hdr_icc_mpe_supported(data, last + 72, true));
        data[136] = 2;
        assert(!image_hdr_icc_mpe_supported(data, last + 72, true));
        data[136] = 0;
        put32(data + 28, table_size - 1);
        assert(!image_hdr_icc_mpe_supported(data, last + 72, true));
    }
}

/** Verifies request-local values, undefined flags, rewritten branch sizes and immutability. */
static void check_environment(void)
{
    const char *invalid[] = {"", "6c65766c=nan", "6c65766c=129", "6c65766c=0;",
        "6c65766c=0;6c65766c=1", "74727565=0", "6e646566=1", "00000000=1",
        "6c65766c=1e0", "6c65766c=1.0000000001", "6c65766=1"};
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        assert(!image_hdr_icc_environment_configure(invalid[i]));
    }
    uint8_t data[180];
    uint8_t *calc = element(data, sizeof(data), "calc");
    put32(calc + 16, 24);
    put32(calc + 20, 132);
    memcpy(calc + 24, "func", 4);
    put32(calc + 32, 15);
    const char *operations[] = {"env ", "if  ", "else", "pop ", "in  ", "env ",
        "pop ", "smul", "out ", "pop ", "in  ", "env ", "pop ", "smul", "out "};
    const uint32_t arguments[] = {0x74727565, 6, 6, 0, 2, 0x6c65766c, 0, 0x00020000,
        2, 0, 2, 0x61626364, 0, 0x00020000, 2};
    for (unsigned i = 0; i < 15; i++) {
        memcpy(calc + 36 + 8 * i, operations[i], 4);
        put32(calc + 40 + 8 * i, arguments[i]);
    }
    assert(!image_hdr_icc_mpe_supported(data, sizeof(data), true));
    assert(image_hdr_icc_environment_configure("6c65766c=0.5;61626365=-2"));
    assert(!image_hdr_icc_environment_configure("6c65766c=1"));
    assert(image_hdr_icc_mpe_supported(data, sizeof(data), true));
    size_t length = 0;
    uint8_t *bound = image_hdr_icc_mpe_bind_environment(data, sizeof(data), &length);
    assert(bound && length == sizeof(data) + 24);
    assert(image_hdr_icc_mpe_supported(bound, length, true));
    assert(!memcmp(data + 60, "env ", 4));
    const uint8_t *ops = bound + 60;
    const uint8_t seven[] = {0, 0, 0, 7};
    const uint8_t half[] = {0x3f, 0, 0, 0};
    const uint8_t one[] = {0x3f, 0x80, 0, 0};
    const uint8_t zero[] = {0, 0, 0, 0};
    assert(!memcmp(ops, "data", 4) && !memcmp(ops + 4, one, 4));
    assert(!memcmp(ops + 12, one, 4));
    assert(!memcmp(ops + 20, seven, 4) && !memcmp(ops + 28, seven, 4));
    assert(!memcmp(ops + 52, half, 4) && !memcmp(ops + 60, one, 4));
    assert(!memcmp(ops + 108, zero, 4) && !memcmp(ops + 116, zero, 4));
    for (unsigned i = 0; i < 18; i++) {
        assert(memcmp(ops + 8 * i, "env ", 4));
    }
    g_free(bound);
}

/** Runs the bounded MPE checks without requiring a CMM installation. */
int main(void)
{
    check_curves();
    check_calculator();
    check_branches();
    check_nested_calculator();
    check_rectangular_calculator();
    check_custom_pcs();
    check_spectral_pcs("rs", true, false, false);
    check_spectral_pcs("rs", true, true, false);
    check_spectral_pcs("ts", false, false, false);
    check_spectral_pcs("ts", false, true, false);
    check_spectral_pcs("es", false, false, false);
    check_spectral_pcs("es", false, true, false);
    check_spectral_pcs("rs", true, true, 1);
    check_spectral_pcs("rs", true, true, 2);
    check_spectral_pcs("bs", true, false, 0);
    check_spectral_pcs("bs", true, true, 0);
    for (unsigned encoding = 1; encoding <= 4; encoding++) {
        check_spectral_pcs("sm", false, false, encoding);
        check_spectral_pcs("sm", false, true, encoding);
    }
    check_rectangular_clut();
    check_extended_cluts();
    check_rectangular_packed_clut();
    check_environment();
    return 0;
}
