#include "staged-input.h"

#include "binary-fields.h"

/** Reads one complete integer without exposing partially read fields. */
bool image_read_stream_be32(FILE *file, uint32_t *value)
{
    uint8_t bytes[4];
    if (fread(bytes, 1, sizeof(bytes), file) != sizeof(bytes)) {
        return false;
    }
    *value = image_read_be32(bytes);
    return true;
}

/** Checks the common stream header before any codec-specific work begins. */
bool image_stage_read_header(FILE *file, uint32_t maximum, bool timed,
                             uint32_t *count, uint32_t *loops)
{
    uint32_t magic;
    return file && image_read_stream_be32(file, &magic) && magic == 0x49415331 &&
           image_read_stream_be32(file, count) && *count >= 2 && *count <= maximum &&
           image_read_stream_be32(file, loops) && (timed ? *loops <= 65535 : *loops == 0);
}

/** Checks delay, payload extent and aggregate budget before allocation or decoding. */
bool image_stage_read_record(FILE *file, bool timed, uint32_t minimum, uint32_t maximum,
                             uint64_t limit, uint64_t *bytes, uint32_t *delay, uint32_t *length)
{
    if (!file || !image_read_stream_be32(file, delay) || (timed ? !*delay : *delay != 0) ||
        !image_read_stream_be32(file, length) || *length < minimum || *length > maximum ||
        *bytes > limit || (uint64_t)*length + 8 > limit - *bytes) {
        return false;
    }
    *bytes += (uint64_t)*length + 8;
    return true;
}

/** Computes a greatest common divisor for bounded timing arithmetic. */
static uint64_t timing_gcd(uint64_t left, uint64_t right)
{
    while (right) {
        uint64_t remainder = left % right;
        left = right;
        right = remainder;
    }
    return left;
}

/** Reduces a positive source fraction without rounding or narrowing an oversized result. */
bool image_timing_fraction(uint64_t numerator, uint64_t denominator,
                           uint32_t *reduced_numerator, uint32_t *reduced_denominator)
{
    if (!numerator || !denominator || !reduced_numerator || !reduced_denominator) {
        return false;
    }
    uint64_t divisor = timing_gcd(numerator, denominator);
    numerator /= divisor;
    denominator /= divisor;
    if (numerator > INT32_MAX || denominator > INT32_MAX) {
        return false;
    }
    *reduced_numerator = (uint32_t)numerator;
    *reduced_denominator = (uint32_t)denominator;
    return true;
}

/** Validates exact timing and counts the extra four bytes before accepting the payload. */
bool image_stage_read_fraction(FILE *file, uint32_t maximum_payload, uint64_t byte_limit,
                              uint64_t *bytes, uint32_t *numerator, uint32_t *denominator,
                              uint32_t *length)
{
    uint64_t next = *bytes;
    if (next > byte_limit || byte_limit - next < 4 ||
        !image_read_stream_be32(file, numerator) || !*numerator || *numerator > INT32_MAX) {
        return false;
    }
    next += 4;
    if (!image_stage_read_record(file, true, 8, maximum_payload, byte_limit,
                                 &next, denominator, length) || *denominator > INT32_MAX ||
        (uint64_t)*numerator * 1000 > (uint64_t)*denominator * 16777215) {
        return false;
    }
    *bytes = next;
    return true;
}

/** Indexes bounded records twice without decoding or retaining their raster payloads. */
bool image_stage_read_timebase(FILE *file, uint32_t count, uint32_t maximum_payload,
                              uint64_t byte_limit, uint32_t *timescale, uint32_t *delays)
{
    if (!file || !timescale || !delays || count < 2 || count > 128) {
        return false;
    }
    long start = ftell(file);
    if (start < 0) {
        return false;
    }
    uint32_t numerators[128], denominators[128];
    uint64_t clock = 1, bytes = 12;
    bool ok = true;
    for (uint32_t index = 0; index < count; index++) {
        uint32_t numerator, denominator, length;
        if (!image_stage_read_fraction(file, maximum_payload, byte_limit, &bytes,
                                       &numerator, &denominator, &length) ||
            !image_timing_fraction(numerator, denominator, &numerators[index],
                                   &denominators[index])) {
            ok = false;
            break;
        }
        clock = clock / timing_gcd(clock, denominators[index]) * denominators[index];
        if (clock > INT32_MAX || fseek(file, (long)length, SEEK_CUR)) {
            ok = false;
            break;
        }
    }
    // A seek beyond EOF is not evidence of a complete last payload.
    long end = ftell(file);
    if (ok) {
        ok = end >= start && !fseek(file, 0, SEEK_END) && ftell(file) == end;
    }
    if (ok && 1000 % clock == 0) {
        clock = 1000;
    }
    if (ok) {
        for (uint32_t index = 0; index < count; index++) {
            uint64_t ticks = (clock / denominators[index]) * numerators[index];
            if (!ticks || ticks > UINT32_MAX) {
                ok = false;
                break;
            }
            delays[index] = (uint32_t)ticks;
        }
    }
    if (fseek(file, start, SEEK_SET)) {
        ok = false;
    }
    if (ok) {
        *timescale = (uint32_t)clock;
    }
    return ok;
}
