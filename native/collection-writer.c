#include "collection-writer.h"
#include "texture-codecs.h"

#include <stdlib.h>
#include <string.h>

#define MAX_COLLECTION_BYTES 134217728u
#define MAX_COLLECTION_PAYLOAD 33554432u
#define MAX_COLLECTION_IMAGES 128u
#define MAX_ICON_BYTES 67108864u

/** Reads one unsigned big-endian IAS1 field. */
static bool read_number(FILE *file, uint32_t *value)
{
    unsigned char bytes[4];
    if (fread(bytes, 1, 4, file) != 4) {
        return false;
    }
    *value = (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 |
             (uint32_t)bytes[2] << 8 | bytes[3];
    return true;
}

/** Opens only a zero-loop IAS1 stream containing at least two images. */
bool image_collection_open(CollectionInput *input, const char *path)
{
    memset(input, 0, sizeof(*input));
    input->file = fopen(path, "rb");
    uint32_t magic, loops;
    input->bytes = 12;
    if (!input->file || !read_number(input->file, &magic) || magic != 0x49415331 ||
        !read_number(input->file, &input->count) || input->count < 2 ||
        input->count > MAX_COLLECTION_IMAGES || !read_number(input->file, &loops) || loops) {
        image_collection_close(input);
        return false;
    }
    return true;
}

/** Returns an owned payload only after checking its zero delay and byte budget. */
unsigned char *image_collection_next(CollectionInput *input, uint32_t *length)
{
    uint32_t delay;
    if (!input->file || input->index >= input->count ||
        !read_number(input->file, &delay) || delay || !read_number(input->file, length) ||
        !*length || *length > MAX_COLLECTION_PAYLOAD ||
        input->bytes + 8 + *length > MAX_COLLECTION_BYTES) {
        return NULL;
    }
    unsigned char *data = malloc(*length);
    if (!data || fread(data, 1, *length, input->file) != *length) {
        free(data);
        return NULL;
    }
    input->bytes += 8 + *length;
    input->index++;
    return data;
}

/** Rejects trailing bytes and incomplete record counts. */
bool image_collection_complete(CollectionInput *input)
{
    return input->file && input->index == input->count &&
           fgetc(input->file) == EOF && !ferror(input->file);
}

/** Releases the staged input stream. */
void image_collection_close(CollectionInput *input)
{
    if (input->file) {
        fclose(input->file);
        input->file = NULL;
    }
}

/** Writes an unsigned field in the chosen container byte order. */
static void put_number(unsigned char *bytes, uint32_t value, unsigned length, bool big)
{
    for (unsigned i = 0; i < length; i++) {
        bytes[big ? length - i - 1 : i] = (unsigned char)(value >> (i * 8));
    }
}

/** Identifies a valid standard-size PNG-backed ICNS element. */
static const char *icon_type(uint32_t width, uint32_t height)
{
    if (width != height) {
        return NULL;
    }
    switch (width) {
        case 16: return "icp4";
        case 32: return "icp5";
        case 64: return "icp6";
        case 128: return "ic07";
        case 256: return "ic08";
        case 512: return "ic09";
        case 1024: return "ic10";
        default: return NULL;
    }
}

/** Writes a directory and streams validated independent icon payloads in source order. */
static bool write_icons(CollectionInput *input, const char *target, bool icns)
{
    if (icns && input->count > 7) {
        return false;
    }
    FILE *file = fopen(target, "w+b");
    if (!file) {
        return false;
    }
    unsigned char header[8] = {0}, entries[MAX_COLLECTION_IMAGES][16] = {{0}};
    uint32_t widths[MAX_COLLECTION_IMAGES], heights[MAX_COLLECTION_IMAGES];
    uint64_t pixels = 0;
    uint32_t offset = icns ? 8 : 6 + 16 * input->count;
    bool ok = fseek(file, offset, SEEK_SET) == 0;
    for (uint32_t index = 0; ok && index < input->count; index++) {
        uint32_t length;
        unsigned char *data = image_collection_next(input, &length);
        CollectionRaster raster = {0};
        ok = data && image_collection_decode_png(data, length, 8, 13, &raster, &pixels);
        const char *type = ok ? icon_type(raster.width, raster.height) : NULL;
        ok = ok && (icns ? type != NULL : raster.width <= 256 && raster.height <= 256) &&
            (uint64_t)offset + length + (icns ? 8 : 0) <= MAX_ICON_BYTES;
        for (uint32_t old = 0; ok && old < index; old++) {
            // Duplicate icon sizes have ambiguous selection semantics in consumers.
            ok = widths[old] != raster.width || heights[old] != raster.height;
        }
        if (ok) {
            widths[index] = raster.width;
            heights[index] = raster.height;
            unsigned char *entry = entries[index];
            if (icns) {
                memcpy(entry, type, 4);
                put_number(entry + 4, length + 8, 4, true);
                ok = fwrite(entry, 1, 8, file) == 8;
                offset += 8;
            } else {
                entry[0] = (unsigned char)raster.width;
                entry[1] = (unsigned char)raster.height;
                put_number(entry + 4, 1, 2, false);
                put_number(entry + 6, 32, 2, false);
                put_number(entry + 8, length, 4, false);
                put_number(entry + 12, offset, 4, false);
            }
            ok = ok && fwrite(data, 1, length, file) == length;
            offset += length;
        }
        free(data);
        free(raster.pixels);
    }
    ok = ok && image_collection_complete(input) && !fseek(file, 0, SEEK_SET);
    if (ok && icns) {
        memcpy(header, "icns", 4);
        put_number(header + 4, offset, 4, true);
        ok = fwrite(header, 1, 8, file) == 8;
    } else if (ok) {
        header[2] = 1;
        put_number(header + 4, input->count, 2, false);
        ok = fwrite(header, 1, 6, file) == 6 &&
            fwrite(entries, 16, input->count, file) == input->count;
    }
    ok = ok && !fflush(file) && !fseek(file, 0, SEEK_END) && ftell(file) == (long)offset;
    // Reopen the directory in the completed file and verify every entry's framing.
    if (ok) {
        unsigned char actual[8];
        ok = !fseek(file, 0, SEEK_SET) && fread(actual, 1, icns ? 8 : 6, file) ==
            (size_t)(icns ? 8 : 6) && !memcmp(actual, header, icns ? 8 : 6);
    }
    if (ok && !icns) {
        for (uint32_t i = 0; ok && i < input->count; i++) {
            unsigned char actual[16];
            ok = fread(actual, 1, 16, file) == 16 && !memcmp(actual, entries[i], 16);
        }
    } else if (ok) {
        for (uint32_t i = 0; ok && i < input->count; i++) {
            unsigned char actual[8];
            uint32_t size = (uint32_t)entries[i][4] << 24 | (uint32_t)entries[i][5] << 16 |
                            (uint32_t)entries[i][6] << 8 | entries[i][7];
            ok = fread(actual, 1, 8, file) == 8 && !memcmp(actual, entries[i], 8) &&
                !fseek(file, size - 8, SEEK_CUR);
        }
    }
    return fclose(file) == 0 && ok;
}

/** Streams equal-size uncompressed texture layers and checks each layer on read-back. */
static bool write_textures(CollectionInput *input, const char *target, const char *format)
{
    FILE *file = fopen(target, "wb");
    if (!file) {
        return false;
    }
    uint32_t width = 0, height = 0;
    uint64_t total = 0;
    bool ok = true;
    for (uint32_t i = 0; i < input->count && ok; i++) {
        uint32_t length;
        unsigned char *data = image_collection_next(input, &length);
        CollectionRaster raster = {0};
        ok = data && image_collection_decode_png(data, length, 8, 13, &raster, &total);
        if (ok && !i) {
            width = raster.width;
            height = raster.height;
            ok = image_texture_write_array_header(file, format, width, height, input->count);
        }
        ok = ok && width == raster.width && height == raster.height &&
            fwrite(raster.pixels, 4, (size_t)width * height, file) == (size_t)width * height;
        free(data);
        free(raster.pixels);
    }
    ok = ok && image_collection_complete(input);
    ok = fclose(file) == 0 && ok;
    for (uint32_t i = 0; ok && i < input->count; i++) {
        uint32_t w, h, count;
        unsigned char *samples = image_texture_read_page(target, format, i, &w, &h, &count);
        ok = samples && w == width && h == height && count == input->count;
        free(samples);
    }
    return ok;
}

/** Reports collection support independently of animation and still-image modes. */
bool image_collection_available(const char *format)
{
    if (!strcmp(format, "avif") || !strcmp(format, "heif")) {
        return image_heif_collection_available(!strcmp(format, "avif"));
    }
    return !strcmp(format, "ico") || !strcmp(format, "icns") || !strcmp(format, "dds") ||
        !strcmp(format, "ktx") || !strcmp(format, "ktx2") || !strcmp(format, "exr");
}

/** Dispatches validated collection modes, deleting incomplete worker outputs. */
bool image_collection_write(const char *source, const char *target, const char *format,
                            int depth, int transfer, int quality, bool lossless)
{
    bool heif = !strcmp(format, "heif") || !strcmp(format, "avif");
    bool exr = !strcmp(format, "exr");
    if (!image_collection_available(format) || quality < 1 || quality > 100 ||
        (heif ? (lossless || (depth != 8 && depth != 10 && depth != 12) ||
            (transfer != 13 && transfer != 16 && transfer != 18) ||
            (transfer != 13 && depth == 8)) : exr ?
            (transfer != 13 || (depth != 16 && depth != 32)) : (depth != 8 || transfer != 13))) {
        return false;
    }
    if (exr) {
        bool ok = image_exr_collection_write(source, target, depth);
        if (!ok) {
            remove(target);
        }
        return ok;
    }
    CollectionInput input;
    if (!image_collection_open(&input, source)) {
        return false;
    }
    bool ok = heif ? image_heif_collection_write(&input, target, !strcmp(format, "avif"),
        depth, transfer, quality, NULL, false) : (!strcmp(format, "ico") || !strcmp(format, "icns")) ?
        write_icons(&input, target, !strcmp(format, "icns")) :
        write_textures(&input, target, format);
    image_collection_close(&input);
    if (!ok) {
        remove(target);
    }
    return ok;
}

/** Validates and dispatches the explicit HDR image-item metadata transaction. */
bool image_collection_write_hdr(const char *source, const char *target, const char *format,
                                int depth, int transfer, int quality,
                                const ImageHdrPngMetadata *expected, bool retain_mastering)
{
    if (!format || (strcmp(format, "heif") && strcmp(format, "avif")) ||
        !image_collection_available(format) || (depth != 10 && depth != 12) ||
        (transfer != 16 && transfer != 18) || quality < 1 || quality > 100 || !expected ||
        (retain_mastering && expected->has_mdcv) ||
        (!retain_mastering && !expected->has_mdcv && !expected->has_clli)) {
        return false;
    }
    CollectionInput input;
    if (!image_collection_open(&input, source)) {
        return false;
    }
    bool ok = image_heif_collection_write(&input, target, !strcmp(format, "avif"),
        depth, transfer, quality, expected, retain_mastering);
    image_collection_close(&input);
    if (!ok) {
        remove(target);
    }
    return ok;
}
