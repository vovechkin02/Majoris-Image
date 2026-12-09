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
