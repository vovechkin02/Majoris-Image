#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "binary-fields.h"

/** Constructs synthetic source or expected metadata for native regression fixtures. */
static inline bool fixture_hdr_metadata_pack(const char *display, double minimum,
    double maximum, int cll, int fall, uint8_t mdcv[24], uint8_t clli[8])
{
    const uint16_t rec2020[] = {35400, 14600, 8500, 39850, 6550, 2300};
    const uint16_t p3[] = {34000, 16000, 13250, 34500, 7500, 3000};
    const uint16_t srgb[] = {32000, 16500, 15000, 30000, 7500, 3000};
    const uint16_t *primaries = !strcmp(display, "rec2020") ? rec2020 :
        !strcmp(display, "display-p3") ? p3 : !strcmp(display, "srgb") ? srgb : NULL;
    if ((!primaries && (strcmp(display, "none") || minimum != 0 || maximum != 0)) ||
        (primaries && (!isfinite(minimum) || !isfinite(maximum) || minimum < 0 ||
            maximum < 1 || maximum > 10000 || minimum >= maximum)) ||
        cll < 0 || cll > 10000 || fall < 0 || fall > cll || ((cll == 0) != (fall == 0))) {
        return false;
    }
    memset(mdcv, 0, 24);
    if (primaries) {
        for (unsigned index = 0; index < 6; index++) {
            image_write_be16(mdcv + 2 * index, primaries[index]);
        }
        image_write_be16(mdcv + 12, 15635);
        image_write_be16(mdcv + 14, 16450);
        image_write_be32(mdcv + 16, (uint32_t)lround(maximum * 10000));
        image_write_be32(mdcv + 20, (uint32_t)lround(minimum * 10000));
    }
    image_write_be32(clli, (uint32_t)cll * 10000);
    image_write_be32(clli + 4, (uint32_t)fall * 10000);
    return true;
}
