#include "hdr-metadata.h"

#include <math.h>
#include <stdio.h>
#include <sys/types.h>
#include <zlib.h>
#include <string.h>

/** Stores a two-byte unsigned integer in network byte order. */
static void put_u16(uint8_t *target, uint16_t value)
{
    target[0] = value >> 8;
    target[1] = value & 255;
}

/** Stores a four-byte unsigned integer in network byte order. */
static void put_u32(uint8_t *target, uint32_t value)
{
    put_u16(target, value >> 16);
    put_u16(target + 2, value & 65535);
}

/** Packs explicit static mastering-display and content-light metadata. */
bool image_codec_hdr_metadata_pack(const char *display, double minimum, double maximum,
                                    int cll, int fall, uint8_t mdcv[24], uint8_t clli[8])
{
    if (!display || !mdcv || !clli || !isfinite(minimum) || !isfinite(maximum) ||
        minimum < 0 || maximum < 0 || maximum > 10000 || cll < 0 || cll > 10000 ||
        fall < 0 || fall > cll || ((cll == 0) != (fall == 0))) {
        return false;
    }
    const uint16_t rec2020[] = {35400, 14600, 8500, 39850, 6550, 2300};
    const uint16_t p3[] = {34000, 16000, 13250, 34500, 7500, 3000};
    const uint16_t srgb[] = {32000, 16500, 15000, 30000, 7500, 3000};
    const uint16_t *primaries = !strcmp(display, "rec2020") ? rec2020 :
        !strcmp(display, "display-p3") ? p3 : !strcmp(display, "srgb") ? srgb : NULL;
    if ((!primaries && (strcmp(display, "none") || minimum != 0 || maximum != 0)) ||
        (primaries && (maximum < 1 || minimum >= maximum ||
                       (minimum > 0 && minimum < .0001)))) {
        return false;
    }
    memset(mdcv, 0, 24);
    memset(clli, 0, 8);
    if (primaries) {
        for (int index = 0; index < 6; index++) {
            put_u16(mdcv + 2 * index, primaries[index]);
        }
        put_u16(mdcv + 12, 15635);
        put_u16(mdcv + 14, 16450);
        put_u32(mdcv + 16, (uint32_t)lround(maximum * 10000));
        put_u32(mdcv + 20, (uint32_t)lround(minimum * 10000));
    }
    put_u32(clli, (uint32_t)cll * 10000);
    put_u32(clli + 4, (uint32_t)fall * 10000);
    return true;
}

/** Reads a four-byte unsigned network-order value. */
static uint32_t read_u32(const uint8_t *value)
{
    return ((uint32_t)value[0] << 24) | ((uint32_t)value[1] << 16) |
        ((uint32_t)value[2] << 8) | value[3];
}

/** Reads a bounded PNG prefix without crossing the caller's record boundary. */
bool image_codec_hdr_png_metadata_record(FILE *file, size_t size,
                                         ImageHdrPngMetadata *metadata)
{
    if (!file || !metadata || size < 33) {
        return false;
    }
    off_t start = ftello(file);
    if (start < 0) {
        return false;
    }
    memset(metadata, 0, sizeof(*metadata));
    const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    uint8_t header[8];
    bool ok = false;
    uint64_t scanned = 8;
    if (fread(header, 1, 8, file) != 8 || memcmp(header, signature, 8)) {
        goto done;
    }
    while (scanned <= size && size - scanned >= 12 &&
           fread(header, 1, 8, file) == 8) {
        uint32_t length = read_u32(header);
        if (length > size - scanned - 12 ||
            (scanned == 8 && (length != 13 || memcmp(header + 4, "IHDR", 4)))) {
            break;
        }
        if (!memcmp(header + 4, "IDAT", 4)) {
            ok = true;
            break;
        }
        scanned += 12 + (uint64_t)length;
        if (scanned > 67108864) {
            break;
        }
        uint8_t *target = NULL;
        bool *present = NULL;
        uint32_t expected = 0;
        if (!memcmp(header + 4, "cICP", 4)) {
            target = metadata->cicp;
            present = &metadata->has_cicp;
            expected = 4;
        } else if (!memcmp(header + 4, "mDCV", 4)) {
            target = metadata->mdcv;
            present = &metadata->has_mdcv;
            expected = 24;
        } else if (!memcmp(header + 4, "cLLI", 4)) {
            target = metadata->clli;
            present = &metadata->has_clli;
            expected = 8;
        } else if (!memcmp(header + 4, "sRGB", 4)) {
            target = metadata->srgb;
            present = &metadata->has_srgb;
            expected = 1;
        } else if (!memcmp(header + 4, "gAMA", 4)) {
            target = metadata->gamma;
            present = &metadata->has_gamma;
            expected = 4;
        } else if (!memcmp(header + 4, "cHRM", 4)) {
            target = metadata->chromaticities;
            present = &metadata->has_chromaticities;
            expected = 32;
        } else if (!memcmp(header + 4, "iCCP", 4)) {
            // The PNG decoder validates and decompresses the profile. Track its
            // presence so a dropped/invalid profile cannot become assumed sRGB.
            if (metadata->has_icc || length < 4) {
                break;
            }
            metadata->has_icc = true;
        }
        if (target) {
            uint8_t crc[4];
            if (*present || length != expected || fread(target, 1, length, file) != length ||
                fread(crc, 1, 4, file) != 4 ||
                crc32(crc32(0, header + 4, 4), target, length) != read_u32(crc)) {
                break;
            }
            *present = true;
        } else if (fseeko(file, (off_t)length + 4, SEEK_CUR)) {
            break;
        }
    }
    // Static HDR chunks without their required color signal are not valid.
    if (((metadata->has_mdcv || metadata->has_clli) && !metadata->has_cicp) ||
        (metadata->has_srgb && metadata->srgb[0] > 3) ||
        (metadata->has_gamma && !read_u32(metadata->gamma))) {
        ok = false;
    }
done:
    return fseeko(file, start, SEEK_SET) == 0 && ok;
}

/** Reads static HDR chunks from a file, using its actual length as the record bound. */
bool image_codec_hdr_png_metadata(const char *path, ImageHdrPngMetadata *metadata)
{
    if (!path || !metadata) {
        return false;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    off_t size = fseeko(file, 0, SEEK_END) == 0 ? ftello(file) : -1;
    bool ok = size >= 0 && (uint64_t)size <= SIZE_MAX && fseeko(file, 0, SEEK_SET) == 0 &&
        image_codec_hdr_png_metadata_record(file, (size_t)size, metadata);
    fclose(file);
    return ok;
}

/** Validates mastering chromaticities and luminance without restricting to presets. */
bool image_codec_hdr_valid_mastering(const uint8_t data[24])
{
    if (!data) {
        return false;
    }
    for (unsigned i = 0; i < 8; i += 2) {
        unsigned x = ((unsigned)data[2 * i] << 8) | data[2 * i + 1];
        unsigned y = ((unsigned)data[2 * i + 2] << 8) | data[2 * i + 3];
        if (!y || x > 50000 || y > 50000 || x + y > 50000) {
            return false;
        }
    }
    uint32_t maximum = read_u32(data + 16), minimum = read_u32(data + 20);
    return maximum > minimum && maximum <= 100000000;
}

/** Checks content-light units, bounds, and ordering when both values are known. */
bool image_codec_hdr_valid_content_light(const uint8_t data[8])
{
    if (!data) {
        return false;
    }
    uint32_t cll = read_u32(data);
    uint32_t fall = read_u32(data + 4);
    return cll <= 100000000 && fall <= 100000000 && (!cll || fall <= cll);
}

/** Writes an exact mastering-display payload with its standard chunk CRC. */
static bool write_mastering(FILE *file, const uint8_t data[24])
{
    uint8_t header[8] = {0, 0, 0, 24, 'm', 'D', 'C', 'V'}, crc[4];
    put_u32(crc, crc32(crc32(0, header + 4, 4), data, 24));
    return fwrite(header, 1, 8, file) == 8 && fwrite(data, 1, 24, file) == 24 &&
           fwrite(crc, 1, 4, file) == 4;
}

/** Inserts mastering metadata without rewriting encoded samples or content-light metadata. */
bool image_codec_hdr_copy_mastering(const char *source, const char *target,
                                    const char *temporary)
{
    ImageHdrPngMetadata original, encoded, actual;
    if (!strcmp(source, target) || !strcmp(source, temporary) || !strcmp(target, temporary) ||
        !image_codec_hdr_png_metadata(source, &original) ||
        !image_codec_hdr_png_metadata(target, &encoded) || !original.has_mdcv ||
        !original.has_cicp || !encoded.has_cicp || encoded.has_mdcv ||
        (original.cicp[1] != 16 && original.cicp[1] != 18) ||
        (encoded.cicp[1] != 16 && encoded.cicp[1] != 18) ||
        original.cicp[2] || original.cicp[3] != 1 ||
        encoded.cicp[2] || encoded.cicp[3] != 1 || !image_codec_hdr_valid_mastering(original.mdcv)) {
        return false;
    }
    FILE *input = fopen(target, "rb"), *output = fopen(temporary, "wb");
    uint8_t buffer[65536], header[8];
    bool inserted = false, ended = false;
    uint64_t total = 8;
    bool ok = input && output && fread(header, 1, 8, input) == 8 &&
              fwrite(header, 1, 8, output) == 8;
    while (ok && !ended && fread(header, 1, 8, input) == 8) {
        uint32_t length = read_u32(header);
        total += 12 + (uint64_t)length;
        if (total > 268435456 || !memcmp(header + 4, "mDCV", 4) ||
            !memcmp(header + 4, "acTL", 4)) {
            ok = false;
            break;
        }
        if (!inserted && !memcmp(header + 4, "IDAT", 4)) {
            ok = write_mastering(output, original.mdcv);
            inserted = true;
        }
        ended = !memcmp(header + 4, "IEND", 4);
        ok = ok && (!ended || !length) && fwrite(header, 1, 8, output) == 8;
        uLong crc = crc32(0, header + 4, 4);
        while (ok && length) {
            size_t part = length < sizeof(buffer) ? length : sizeof(buffer);
            ok = fread(buffer, 1, part, input) == part &&
                 fwrite(buffer, 1, part, output) == part;
            if (ok) {
                crc = crc32(crc, buffer, part);
                length -= part;
            }
        }
        ok = ok && fread(buffer, 1, 4, input) == 4 && read_u32(buffer) == crc &&
             fwrite(buffer, 1, 4, output) == 4;
    }
    ok = ok && inserted && ended && fgetc(input) == EOF && !ferror(input);
    if (input) {
        fclose(input);
    }
    if (output) {
        ok = fclose(output) == 0 && ok;
    }
    ok = ok && image_codec_hdr_png_metadata(temporary, &actual) && actual.has_mdcv &&
         !memcmp(actual.mdcv, original.mdcv, 24) && actual.has_cicp &&
         !memcmp(actual.cicp, encoded.cicp, 4) && actual.has_clli == encoded.has_clli &&
         (!actual.has_clli || !memcmp(actual.clli, encoded.clli, 8)) &&
         rename(temporary, target) == 0;
    if (!ok) {
        remove(temporary);
    }
    return ok;
}

/** Rejects missing, stale, conflicting, or incorrectly signaled item metadata. */
bool image_codec_hdr_match_item_metadata(const ImageHdrPngMetadata *actual,
    const ImageHdrPngMetadata *expected, int transfer, bool retain_mastering)
{
    const uint8_t color[] = {9, (uint8_t)transfer, 0, 1};
    if (!actual || !expected || (transfer != 16 && transfer != 18) ||
        !actual->has_cicp || memcmp(actual->cicp, color, sizeof(color)) ||
        (retain_mastering && expected->has_mdcv) ||
        actual->has_mdcv != (retain_mastering || expected->has_mdcv) ||
        actual->has_clli != expected->has_clli) {
        return false;
    }
    return (!actual->has_mdcv || (image_codec_hdr_valid_mastering(actual->mdcv) &&
        (retain_mastering || !memcmp(actual->mdcv, expected->mdcv, sizeof(actual->mdcv))))) &&
        (!actual->has_clli || (image_codec_hdr_valid_content_light(actual->clli) &&
        !memcmp(actual->clli, expected->clli, sizeof(actual->clli))));
}
