#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/** Reads one complete big-endian field from a stream. */
bool image_read_stream_be32(FILE *file, uint32_t *value);

/** Reads an IAS1 header with the caller's image and timing limits. */
bool image_stage_read_header(FILE *file, uint32_t maximum, bool timed,
                             uint32_t *count, uint32_t *loops);

/** Validates one IAS1 record header and updates its aggregate byte budget. */
bool image_stage_read_record(FILE *file, bool timed, uint32_t minimum, uint32_t maximum,
                             uint64_t limit, uint64_t *bytes, uint32_t *delay, uint32_t *length);
