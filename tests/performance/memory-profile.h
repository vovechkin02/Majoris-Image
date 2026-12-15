#ifndef MAJORIS_IMAGE_MEMORY_PROFILE_H
#define MAJORIS_IMAGE_MEMORY_PROFILE_H

#include <stdint.h>

/** Emits one serialized Linux consumer-memory observation for a test-only stage. */
void image_memory_profile_stage(const char *stage, uint64_t payload_bytes);

#endif
