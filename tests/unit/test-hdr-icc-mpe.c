#undef NDEBUG
#include <assert.h>
#include <string.h>
#include <stdlib.h>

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
    free(projected);
    diagonal(profile + 424, identity);
    assert(!image_hdr_icc_pcs_project(profile, sizeof(profile), &size));
}

/** Projects an explicit sampled spectral PCS and checks independent numerical coefficients. */
static void check_spectral_pcs(const char *kind, bool matrix, bool resample, bool chain)
{
    uint8_t profile[1100] = {0};
    unsigned samples = resample ? 5 : 3;
    unsigned viewing_size = 60 + 16 * samples;
    unsigned mpe_size = chain ? 248 : matrix ? 84 : 148;
    unsigned view_offset = 280 + mpe_size;
    unsigned white_offset = view_offset + viewing_size;
    unsigned forward_offset = white_offset + 20;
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
    profile[103] = 3;
    put32(profile + 104, 0x5df06218);
    profile[109] = 3;
    put32(profile + 128, 8);
    tag(profile, 0, "cicp", 228, 12);
    tag(profile, 1, "wtpt", 240, 20);
    tag(profile, 2, "lumi", 260, 20);
    tag(profile, 3, "D2B1", 280, mpe_size);
    tag(profile, 4, "svcn", view_offset, viewing_size);
    tag(profile, 5, "swpt", white_offset, 20);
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
    if (chain) {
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
    assert(projected && projected_size == 236 + (chain ? 152 : mpe_size));
    assert(image_hdr_icc_mpe_supported(projected + 236, projected_size - 236, true));
    uint8_t expected[4];
    for (unsigned c = 0; c < 3; c++) {
        if (chain) {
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
    free(projected);
    if (chain) {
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
    uint8_t spectral[24 + 36 + 9 * 81 * 4];
    table = element(spectral, sizeof(spectral), "eclt");
    // 380 and 780 nm in binary16; 81 uniformly spaced samples.
    put32(table + 12, 0x5df06218);
    put32(table + 16, 81u << 16);
    table[20] = table[21] = table[22] = 2;
    for (unsigned i = 8 * 81; i < 9 * 81; i++) {
        put_float(table + 36 + i * 4, 1);
    }
    assert(image_hdr_icc_mpe_supported(spectral, sizeof(spectral), true));
    assert(!image_hdr_icc_mpe_supported(spectral, sizeof(spectral), false));
    memset(table + 36 + 8 * 81 * 4, 0, 81 * 4);
    assert(!image_hdr_icc_mpe_supported(spectral, sizeof(spectral), true));
}

/** Runs the bounded MPE checks without requiring a CMM installation. */
int main(void)
{
    check_curves();
    check_calculator();
    check_branches();
    check_nested_calculator();
    check_custom_pcs();
    check_spectral_pcs("rs", true, false, false);
    check_spectral_pcs("rs", true, true, false);
    check_spectral_pcs("ts", false, false, false);
    check_spectral_pcs("ts", false, true, false);
    check_spectral_pcs("es", false, false, false);
    check_spectral_pcs("es", false, true, false);
    check_spectral_pcs("rs", true, true, true);
    check_extended_cluts();
    return 0;
}
