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

/** Reduces a positive source fraction to the supported signed 32-bit transport domain. */
bool image_timing_fraction(uint64_t numerator, uint64_t denominator,
                           uint32_t *reduced_numerator, uint32_t *reduced_denominator);

/** Reads and validates a full IAS3 timing index, restoring the input to its first record. */
bool image_stage_read_timebase(FILE *file, uint32_t count, uint32_t maximum_payload,
                              uint64_t byte_limit, uint32_t *timescale, uint32_t *delays);

/** Reads one IAS3 record within the same aggregate byte budget as IAS1. */
bool image_stage_read_fraction(FILE *file, uint32_t maximum_payload, uint64_t byte_limit,
                              uint64_t *bytes, uint32_t *numerator, uint32_t *denominator,
                              uint32_t *length);
