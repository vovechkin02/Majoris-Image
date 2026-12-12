#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "binary-fields.h"
#include "staged-input.h"

/** Checks unsigned, unaligned byte-order primitives independently of host endianness. */
static void check_binary_fields(void)
{
    uint8_t bytes[] = {0, 0x89, 0xab, 0xcd, 0xef, 0x01, 0x23, 0x45, 0x67, 0};
    assert(image_read_be16(bytes + 1) == 0x89ab);
    assert(image_read_be32(bytes + 1) == UINT32_C(0x89abcdef));
    assert(image_read_le32(bytes + 1) == UINT32_C(0xefcdab89));
    assert(image_read_be64(bytes + 1) == UINT64_C(0x89abcdef01234567));
    assert(image_read_le64(bytes + 1) == UINT64_C(0x67452301efcdab89));
    uint8_t output[6] = {0};
    image_write_be32(output + 1, UINT32_C(0x89abcdef));
    assert(!memcmp(output + 1, bytes + 1, 4) && !output[0] && !output[5]);
    image_write_be16(output + 1, 0xffff);
    assert(image_read_be16(output + 1) == 65535 && output[3] == 0xcd);
}

/** Opens a private fixture with an independently encoded IAS1 header and record. */
static FILE *stage(uint32_t magic, uint32_t count, uint32_t loops, uint32_t delay,
                   uint32_t length, size_t fields)
{
    uint32_t values[] = {magic, count, loops, delay, length};
    FILE *file = tmpfile();
    assert(file && fields <= sizeof(values) / sizeof(values[0]));
    for (size_t index = 0; index < fields; index++) {
        uint32_t value = values[index];
        uint8_t bytes[] = {value >> 24, value >> 16, value >> 8, value};
        assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
    }
    rewind(file);
    return file;
}

/** Checks timed and untimed headers and format-specific record size and byte budgets. */
static void check_stage(void)
{
    for (unsigned timed = 0; timed < 2; timed++) {
        uint32_t count, loops, delay, length;
        FILE *file = stage(0x49415331, 2, timed ? 65535 : 0, timed ? 50 : 0, 8, 5);
        assert(image_stage_read_header(file, 128, timed, &count, &loops));
        assert(count == 2 && loops == (timed ? 65535u : 0u));
        uint64_t bytes = 12;
        assert(image_stage_read_record(file, timed, 8, 32, 28, &bytes, &delay, &length));
        assert(bytes == 28 && delay == (timed ? 50u : 0u) && length == 8);
        assert(!image_stage_read_record(file, timed, 8, 32, 28, &bytes, &delay, &length));
        assert(bytes == 28);
        fclose(file);
        const uint32_t bad_headers[][3] = {{0, 2, 0}, {0x49415331, 1, 0},
            {0x49415331, 129, 0}, {0x49415331, 2, timed ? 65536 : 1}};
        for (size_t index = 0; index < sizeof(bad_headers) / sizeof(bad_headers[0]); index++) {
            file = stage(bad_headers[index][0], bad_headers[index][1], bad_headers[index][2], 0, 0, 3);
            assert(!image_stage_read_header(file, 128, timed, &count, &loops));
            fclose(file);
        }
        const uint32_t bad_records[][2] = {{timed ? 0 : 50, 8}, {timed ? 50 : 0, 7},
            {timed ? 50 : 0, 33}, {timed ? 50 : 0, 9}};
        for (size_t index = 0; index < sizeof(bad_records) / sizeof(bad_records[0]); index++) {
            file = stage(0x49415331, 2, 0, bad_records[index][0], bad_records[index][1], 5);
            assert(image_stage_read_header(file, 128, timed, &count, &loops));
            bytes = 12;
            assert(!image_stage_read_record(file, timed, 8, 32, 28, &bytes, &delay, &length));
            assert(bytes == 12);
            fclose(file);
        }
        file = stage(0x49415331, 2, 0, timed ? 50 : 0, 8, 4);
        assert(image_stage_read_header(file, 128, timed, &count, &loops));
        bytes = 12;
        assert(!image_stage_read_record(file, timed, 8, 32, 28, &bytes, &delay, &length));
        fclose(file);
        file = stage(0x49415331, 2, 0, timed ? 50 : 0, 8, 5);
        assert(image_stage_read_header(file, 128, timed, &count, &loops));
        bytes = UINT64_MAX - 4;
        assert(!image_stage_read_record(file, timed, 8, 32, UINT64_MAX, &bytes, &delay, &length));
        assert(bytes == UINT64_MAX - 4);
        fclose(file);
    }
}

/** Writes two independently specified fraction records and optional trailing data. */
static FILE *fraction_stage(uint32_t n1, uint32_t d1, uint32_t n2, uint32_t d2,
                            size_t final_payload, bool trailing)
{
    FILE *file = tmpfile();
    assert(file);
    uint32_t records[][3] = {{n1, d1, 8}, {n2, d2, 8}};
    uint8_t payload[8] = {0};
    for (unsigned index = 0; index < 2; index++) {
        for (unsigned field = 0; field < 3; field++) {
            uint8_t bytes[4];
            image_write_be32(bytes, records[index][field]);
            assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
        }
        size_t length = index == 0 ? sizeof(payload) : final_payload;
        assert(fwrite(payload, 1, length, file) == length);
    }
    if (trailing) {
        assert(fputc(1, file) != EOF);
    }
    rewind(file);
    return file;
}

/** Checks exact clocks and rejects malformed, oversized or incomplete staged inputs. */
static void check_fraction_timing(void)
{
    uint32_t clock, delays[2], numerator, denominator;
    assert(image_timing_fraction(200, 12000, &numerator, &denominator));
    assert(numerator == 1 && denominator == 60);
    assert(!image_timing_fraction(0, 60, &numerator, &denominator));
    assert(!image_timing_fraction(1, UINT64_MAX, &numerator, &denominator));
    FILE *file = fraction_stage(1, 60, 1, 2000, 8, false);
    assert(image_stage_read_timebase(file, 2, 8, 52, &clock, delays));
    assert(clock == 6000 && delays[0] == 100 && delays[1] == 3 && ftell(file) == 0);
    assert(!image_stage_read_timebase(file, 2, 8, 51, &clock, delays));
    fclose(file);
    file = fraction_stage(50, 1000, 75, 1000, 8, false);
    assert(image_stage_read_timebase(file, 2, 8, 52, &clock, delays));
    assert(clock == 1000 && delays[0] == 50 && delays[1] == 75);
    fclose(file);
    const uint32_t invalid[][4] = {{0, 60, 1, 2000}, {1, 0, 1, 2000},
        {1, 65537, 1, 65539}, {16000, 1, 1, 1000000}};
    for (unsigned index = 0; index < sizeof(invalid) / sizeof(invalid[0]); index++) {
        file = fraction_stage(invalid[index][0], invalid[index][1],
                              invalid[index][2], invalid[index][3], 8, false);
        assert(!image_stage_read_timebase(file, 2, 8, 52, &clock, delays));
        fclose(file);
    }
    file = fraction_stage(1, 60, 1, 2000, 7, false);
    assert(!image_stage_read_timebase(file, 2, 8, 52, &clock, delays));
    fclose(file);
    file = fraction_stage(1, 60, 1, 2000, 8, true);
    assert(!image_stage_read_timebase(file, 2, 8, 53, &clock, delays));
    fclose(file);
}

/** Executes the shared bounded parsing regressions. */
int main(void)
{
    check_binary_fields();
    check_stage();
    check_fraction_timing();
    puts("Shared binary fields, IAS1 and IAS3 staging: passed");
    return 0;
}
