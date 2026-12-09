#ifndef IMAGE_BINARY_FIELDS_H
#define IMAGE_BINARY_FIELDS_H

#include <stdint.h>

// Callers must validate the entire field's extent before using these helpers.
// Byte-wise access avoids alignment and host byte-order assumptions.

/** Reads a validated two-byte big-endian field. */
static inline unsigned image_read_be16(const uint8_t *data)
{
    unsigned value = ((unsigned)data[0] << 8) | data[1];
    return value;
}

/** Reads a validated four-byte big-endian field. */
static inline uint32_t image_read_be32(const uint8_t *data)
{
    uint32_t value = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
    return value;
}

/** Reads a validated eight-byte big-endian field. */
static inline uint64_t image_read_be64(const uint8_t *data)
{
    uint64_t value = ((uint64_t)data[0] << 56) | ((uint64_t)data[1] << 48) |
           ((uint64_t)data[2] << 40) | ((uint64_t)data[3] << 32) |
           ((uint64_t)data[4] << 24) | ((uint64_t)data[5] << 16) |
           ((uint64_t)data[6] << 8) | data[7];
    return value;
}

/** Reads a validated four-byte little-endian field. */
static inline uint32_t image_read_le32(const uint8_t *data)
{
    uint32_t value = (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
    return value;
}

/** Reads a validated eight-byte little-endian field. */
static inline uint64_t image_read_le64(const uint8_t *data)
{
    uint64_t value = (uint64_t)data[0] | ((uint64_t)data[1] << 8) |
           ((uint64_t)data[2] << 16) | ((uint64_t)data[3] << 24) |
           ((uint64_t)data[4] << 32) | ((uint64_t)data[5] << 40) |
           ((uint64_t)data[6] << 48) | ((uint64_t)data[7] << 56);
    return value;
}

/** Writes a validated two-byte big-endian field. */
static inline void image_write_be16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)(value >> 8);
    data[1] = (uint8_t)value;
}

/** Writes a validated four-byte big-endian field. */
static inline void image_write_be32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value >> 24);
    data[1] = (uint8_t)(value >> 16);
    data[2] = (uint8_t)(value >> 8);
    data[3] = (uint8_t)value;
}

/** Writes a validated four-byte little-endian field. */
static inline void image_write_le32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

#endif
