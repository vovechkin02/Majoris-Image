#include "hdr-icc-device.h"

#include <string.h>

/** Identifies RGB by signature, not by its channel count. */
bool image_hdr_icc_device_is_rgb(const uint8_t *signature)
{
    return !memcmp(signature, "RGB ", 4);
}

/** Recognizes bounded standardized multi-ink signatures, including ICC.2 extended nc. */
unsigned image_hdr_icc_multiink_channels(const uint8_t *signature)
{
    unsigned channels = 0;
    if (!memcmp(signature, "CMY ", 4)) {
        return 3;
    }
    if (!memcmp(signature, "nc", 2)) {
        channels = ((unsigned)signature[2] << 8) | signature[3];
    } else if (!memcmp(signature + 1, "CLR", 3)) {
        unsigned digit = signature[0];
        if (digit >= '1' && digit <= '9') {
            channels = digit - '0';
        } else if (digit >= 'A' && digit <= 'F') {
            channels = digit - 'A' + 10;
        }
    }
    return channels <= IMAGE_HDR_MAX_DEVICE_CHANNELS ? channels : 0;
}

/** Returns the exact original device width supported by the material pipeline. */
unsigned image_hdr_icc_device_channels(const uint8_t *signature)
{
    if (image_hdr_icc_device_is_rgb(signature)) {
        return 3;
    }
    if (!memcmp(signature, "GRAY", 4)) {
        return 1;
    }
    if (!memcmp(signature, "CMYK", 4)) {
        return 4;
    }
    return image_hdr_icc_multiink_channels(signature);
}
