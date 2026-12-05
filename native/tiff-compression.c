#include <string.h>
#include <tiffio.h>

#include "tiff-compression.h"

/** Identifies the compression modes shared by still and collection writers. */
static const struct {
    const char *name;
    int selector;
    uint16_t method;
} compression_modes[] = {
    {"none", 0, COMPRESSION_NONE},
    {"packbits", 3, COMPRESSION_PACKBITS},
    {"lzw", 5, COMPRESSION_LZW},
    {"deflate", 6, COMPRESSION_ADOBE_DEFLATE},
    {"zstd", 7, COMPRESSION_ZSTD},
};

/** Maps a named compression only when its exact native codec is configured. */
uint16_t image_tiff_compression_from_name(const char *name)
{
    if (!name) {
        return 0;
    }
    for (unsigned index = 0; index < sizeof(compression_modes) / sizeof(compression_modes[0]);
         index++) {
        if (!strcmp(name, compression_modes[index].name)) {
            uint16_t method = compression_modes[index].method;
            return TIFFIsCODECConfigured(method) ? method : 0;
        }
    }
    return 0;
}

/** Maps the HDR compression selector without silently choosing a different codec. */
uint16_t image_tiff_compression_from_wire(int selector)
{
    for (unsigned index = 0; index < sizeof(compression_modes) / sizeof(compression_modes[0]);
         index++) {
        if (selector == compression_modes[index].selector) {
            return image_tiff_compression_from_name(compression_modes[index].name);
        }
    }
    return 0;
}
