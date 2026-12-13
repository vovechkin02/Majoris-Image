#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <unistd.h>

#include "hdr-metadata-fixture.h"
#include "sequence-codecs.h"

/** Requires the real HEIF encoder and decoder to preserve independent frame metadata. */
int main(void)
{
    char path[] = "/tmp/imagekit-heif-hdr-probe-XXXXXX";
    int fd = mkstemp(path);
    if (fd < 0) {
        return 1;
    }
    close(fd);
    unsigned char pixels[64 * 64 * 8];
    for (size_t i = 0; i < sizeof(pixels); i += 8) {
        pixels[i] = 128;
        pixels[i + 1] = 0;
        pixels[i + 2] = 96;
        pixels[i + 3] = 0;
        pixels[i + 4] = 64;
        pixels[i + 5] = 0;
        pixels[i + 6] = 255;
        pixels[i + 7] = 255;
    }
    ImageHdrPngMetadata frames[2] = {0};
    const uint32_t delays[] = {50, 75};
    frames[0].has_mdcv = frames[0].has_clli = true;
    frames[1].has_mdcv = frames[1].has_clli = true;
    HeifSequenceWriter *writer = image_heif_sequence_create(64, 64, 10, 16, 2, 90, 1000);
    bool ok = writer && fixture_hdr_metadata_pack("display-p3", .005, 1000,
        800, 200, frames[0].mdcv, frames[0].clli) &&
        fixture_hdr_metadata_pack("rec2020", .001, 2000, 1200, 400,
            frames[1].mdcv, frames[1].clli) &&
        image_heif_sequence_add(writer, pixels, delays[0]) &&
        image_heif_sequence_add(writer, pixels, delays[1]) &&
        image_heif_sequence_finish(writer, path, 2, delays, frames);
    image_heif_sequence_free(writer);
    unlink(path);
    return ok ? 0 : 1;
}
