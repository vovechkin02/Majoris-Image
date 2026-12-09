#include "advanced-texture.h"
#include "ktx-basis.h"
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

/** Resolves a canonical layout token to its geometry and exact payload codec. */
bool image_collection_texture_layout(const char *format, char payload[24], bool *cube, bool *mip)
{
    const char *family = !strncmp(format, "dds-", 4) ? "dds" :
        !strncmp(format, "ktx-", 4) ? "ktx" :
        !strncmp(format, "ktx2-", 5) ? "ktx2" : NULL;
    if (!family) {
        return false;
    }
    char base[64];
    unsigned scheme = image_texture_split_supercompression(format, base);
    if (!base[0] || (scheme && strcmp(family, "ktx2"))) {
        return false;
    }
    const char *mode = base + strlen(family) + 1;
    const char *suffix;
    if (!strncmp(mode, "cube-array-mip-chain", 20)) {
        *cube = true;
        *mip = true;
        suffix = mode + 20;
    } else if (!strncmp(mode, "mip-array", 9)) {
        *cube = false;
        *mip = true;
        suffix = mode + 9;
    } else if (!strncmp(mode, "cube-mip-chain", 14)) {
        *cube = true;
        *mip = true;
        suffix = mode + 14;
    } else if (!strncmp(mode, "cube-array", 10)) {
        *cube = true;
        *mip = false;
        suffix = mode + 10;
    } else if (!strncmp(mode, "cubemap", 7)) {
        *cube = true;
        *mip = false;
        suffix = mode + 7;
    } else if (!strncmp(mode, "mip-chain", 9)) {
        *cube = false;
        *mip = true;
        suffix = mode + 9;
    } else {
        return false;
    }
    if (!strcmp(suffix, "-none")) {
        suffix = "";
    }
    const char *profiles[] = {"", "-bc1", "-bc2", "-bc3", "-bc4", "-bc5",
        "-bc4-snorm", "-bc5-snorm"};
    for (size_t index = 0; index < sizeof(profiles) / sizeof(profiles[0]); index++) {
        if (!strcmp(suffix, profiles[index])) {
            snprintf(payload, 24, "%s%s", family, suffix);
            return true;
        }
    }
    return false;
}

/** Streams equal-size texture layers and verifies the completed level on read-back. */
static bool write_textures(CollectionInput *input, const char *target, const char *format)
{
    FILE *file = fopen(target, "wb");
    if (!file) {
        return false;
    }
    uint32_t width = 0, height = 0;
    uint64_t total = 0;
    bool ok = true;
    bool cube = false, mip = false;
    char payload[24];
    bool layout = image_collection_texture_layout(format, payload, &cube, &mip);
    bool zstd = false;
    bool supercompressed = !layout && image_texture_supercompressed_bc(format, payload, &zstd);
    const char *codec = layout || supercompressed ? payload : format;
    const char *family = !strncmp(format, "dds", 3) ? "dds" :
        !strncmp(format, "ktx2", 4) ? "ktx2" : "ktx";
    uint32_t faces = cube ? 6 : 1;
    bool cube_array = cube && strstr(format, "-cube-array") != NULL;
    bool mip_array = mip && (cube_array || strstr(format, "-mip-array") != NULL);
    uint32_t layers = cube_array && !mip_array ? input->count / faces : 1;
    uint32_t surfaces = layers * faces;
    uint32_t levels = mip ? input->count / faces : 1;
    long offsets[128];
    bool blocks = !strncmp(codec, "dds-bc", 6) || !strncmp(codec, "ktx-bc", 6) ||
        !strncmp(codec, "ktx2-bc", 7);
    if (layout && !mip_array && (input->count != surfaces * levels || (mip && levels < 2) ||
                   (cube_array && layers < 2))) {
        fclose(file);
        return false;
    }
    zstd = zstd || !strcmp(format, "ktx2-zstd");
    bool compressed = supercompressed || zstd || !strcmp(format, "ktx2-zlib");
    ImageTextureZlibWriter writer = {0};
    ImageTextureZstdWriter zstd_writer = {0};
    for (uint32_t i = 0; i < input->count && ok; i++) {
        uint32_t length;
        unsigned char *data = image_collection_next(input, &length);
        CollectionRaster raster = {0};
        ok = data && image_collection_decode_png(data, length, 8, 13, &raster, &total);
        if (ok && !i) {
            width = raster.width;
            height = raster.height;
            if (mip_array) {
                levels = 1;
                uint32_t edge = width > height ? width : height;
                while (edge > 1) {
                    edge >>= 1;
                    levels++;
                }
                layers = input->count / (faces * levels);
                surfaces = layers * faces;
                ok = levels >= 2 && layers >= 2 && input->count == surfaces * levels;
            }
            ok = ok && (layout ? image_texture_write_layered_header(file, codec, width, height,
                layers, faces, levels, offsets) : zstd ? image_texture_zstd_begin_format(
                &zstd_writer, file, width, height, input->count, supercompressed ? codec : NULL) :
                compressed ? image_texture_zlib_begin_format(&writer, file, width, height,
                input->count, supercompressed ? codec : NULL) : image_texture_write_array_header(file, format, width, height,
                input->count));
        }
        if (!ok) {
            free(data);
            free(raster.pixels);
            break;
        }
        // A valid mip header limits the count before these shifts.
        uint32_t expected_width = mip ? width >> (i / surfaces) : width;
        uint32_t expected_height = mip ? height >> (i / surfaces) : height;
        expected_width = expected_width ? expected_width : 1;
        expected_height = expected_height ? expected_height : 1;
        size_t packed_size = (size_t)width * height * 4;
        bool geometry = expected_width == raster.width && expected_height == raster.height;
        uint8_t *packed = geometry && supercompressed ? image_texture_pack_bc_layer(
            width, height, raster.pixels, codec, &packed_size) : NULL;
        const uint8_t *samples = supercompressed ? packed : raster.pixels;
        ok = geometry && samples && (!layout || !fseek(file, offsets[i], SEEK_SET)) &&
            (zstd ? image_texture_zstd_append(&zstd_writer, file, samples, packed_size) :
                compressed ? image_texture_zlib_append(&writer, file, samples, packed_size) :
                blocks ? image_texture_write_bc_layer(file, expected_width, expected_height,
                    raster.pixels, codec) :
                fwrite(raster.pixels, 4, (size_t)expected_width * expected_height, file) ==
                    (size_t)expected_width * expected_height);
        free(packed);
        free(data);
        free(raster.pixels);
    }
    ok = ok && image_collection_complete(input);
    if (zstd && zstd_writer.context) {
        ok = image_texture_zstd_finish(&zstd_writer, file, ok);
    } else if (compressed && writer.active) {
        ok = image_texture_zlib_finish(&writer, file, ok);
    }
    ok = fclose(file) == 0 && ok;
    char base[64];
    unsigned scheme = layout ? image_texture_split_supercompression(format, base) : 0;
    if (ok && scheme) {
        ok = image_texture_supercompress_file(target, scheme);
    }
    // A compressed level is fully inflated and checksum-verified even when only
    // one layer is selected. Avoid repeating that work for every layer.
    for (uint32_t i = compressed ? input->count - 1 : 0; ok && i < input->count; i++) {
        uint32_t w, h, count;
        unsigned char *samples = image_texture_read_page(target, family, i, &w, &h, &count);
        uint32_t expected_width = mip ? width >> (i / surfaces) : width;
        uint32_t expected_height = mip ? height >> (i / surfaces) : height;
        ok = samples && w == (expected_width ? expected_width : 1) &&
            h == (expected_height ? expected_height : 1) && count == input->count;
        free(samples);
    }
    return ok;
}

/** Reports collection support independently of animation and still-image modes. */
bool image_collection_available(const char *format)
{
    if (image_advanced_collection_available(format) || image_basis_available(format) ||
        image_icon_collection_available(format) || image_exr_channels_available(format)) {
        return true;
    }
    if (!strcmp(format, "avif") || !strcmp(format, "heif")) {
        return image_heif_collection_available(!strcmp(format, "avif"));
    }
    char payload[24];
    bool cube, mip;
    bool zstd;
    if (image_collection_texture_layout(format, payload, &cube, &mip) ||
        image_texture_supercompressed_bc(format, payload, &zstd)) {
        return true;
    }
    return !strcmp(format, "ico") || !strcmp(format, "icns") || !strcmp(format, "dds") ||
        !strcmp(format, "ktx") || !strcmp(format, "ktx2") ||
        !strcmp(format, "dds-bc1") || !strcmp(format, "dds-bc2") || !strcmp(format, "dds-bc3") ||
        !strcmp(format, "ktx2-zlib") || !strcmp(format, "ktx2-zstd") ||
        !strcmp(format, "ktx-bc1") || !strcmp(format, "ktx-bc2") || !strcmp(format, "ktx-bc3") ||
        !strcmp(format, "ktx2-bc1") || !strcmp(format, "ktx2-bc2") ||
        !strcmp(format, "ktx2-bc3") ||
        !strcmp(format, "dds-bc4") || !strcmp(format, "dds-bc5") ||
        !strcmp(format, "ktx-bc4") || !strcmp(format, "ktx-bc5") ||
        !strcmp(format, "ktx2-bc4") || !strcmp(format, "ktx2-bc5") ||
        !strcmp(format, "dds-bc4-snorm") || !strcmp(format, "dds-bc5-snorm") ||
        !strcmp(format, "ktx-bc4-snorm") || !strcmp(format, "ktx-bc5-snorm") ||
        !strcmp(format, "ktx2-bc4-snorm") || !strcmp(format, "ktx2-bc5-snorm") ||
        !strcmp(format, "exr");
}

/** Dispatches validated collection modes, deleting incomplete worker outputs. */
bool image_collection_write(const char *source, const char *target, const char *format,
                            int depth, int transfer, int quality, bool lossless)
{
    if (image_basis_available(format)) {
        return !lossless && depth == 8 && transfer == 13 && quality >= 1 && quality <= 100 &&
            image_basis_collection_write(source, target, format);
    }
    if (image_advanced_collection_available(format)) {
        return quality >= 1 && quality <= 100 &&
            image_advanced_collection_write(source, target, format, depth, transfer, lossless);
    }
    if (image_exr_channels_available(format)) {
        return depth == 32 && transfer == 13 && lossless && quality >= 1 && quality <= 100 &&
            image_exr_channels_write(source, target, format);
    }
    bool heif = !strcmp(format, "heif") || !strcmp(format, "avif");
    bool exr = !strcmp(format, "exr");
    char payload[24];
    bool cube, mip;
    bool zstd;
    const char *codec = image_collection_texture_layout(format, payload, &cube, &mip) ||
        image_texture_supercompressed_bc(format, payload, &zstd) ? payload : format;
    if (!image_collection_available(format) || quality < 1 || quality > 100 ||
        (lossless && (!strncmp(codec, "dds-bc", 6) || !strncmp(codec, "ktx-bc", 6) ||
                      !strncmp(codec, "ktx2-bc", 7))) ||
        (heif ? (lossless || (depth != 8 && depth != 10 && depth != 12) ||
            (transfer != 13 && transfer != 14 && transfer != 16 && transfer != 18) ||
            ((transfer == 16 || transfer == 18) && depth == 8)) : exr ?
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
    bool ok = image_icon_collection_available(format) ?
        image_icon_collection_write(&input, target, format) :
        heif ? image_heif_collection_write(&input, target, !strcmp(format, "avif"),
        depth, transfer, quality, NULL, false, false) : (!strcmp(format, "ico") || !strcmp(format, "icns")) ?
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
                                const ImageHdrPngMetadata *expected, bool retain_mastering,
                                bool measure_light)
{
    return expected && image_collection_write_items(source, target, format, depth, transfer,
        quality, expected, retain_mastering, measure_light, false);
}

/** Validates item metadata independently of the chosen SDR or HDR color encoding. */
bool image_collection_write_items(const char *source, const char *target, const char *format,
                                  int depth, int transfer, int quality,
                                  const ImageHdrPngMetadata *expected, bool retain_mastering,
                                  bool measure_light, bool retain_descriptive)
{
    bool hdr = transfer == 16 || transfer == 18;
    if (!format || (strcmp(format, "heif") && strcmp(format, "avif")) ||
        !image_collection_available(format) || (depth != 8 && depth != 10 && depth != 12) ||
        (hdr && depth == 8) || (!hdr && transfer != 13 && transfer != 14) ||
        quality < 1 || quality > 100 || (!expected && (retain_mastering || measure_light)) ||
        (expected && (!hdr || (retain_mastering && expected->has_mdcv) ||
            (measure_light && expected->has_clli) || (!measure_light && !retain_mastering &&
            !expected->has_mdcv && !expected->has_clli)))) {
        return false;
    }
    CollectionInput input;
    if (!image_collection_open(&input, source)) {
        return false;
    }
    bool ok = image_heif_collection_write_descriptive(&input, target, !strcmp(format, "avif"),
        depth, transfer, quality, expected, retain_mastering, measure_light, retain_descriptive);
    image_collection_close(&input);
    if (!ok) {
        remove(target);
    }
    return ok;
}
