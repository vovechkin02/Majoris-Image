#include "metadata-carrier.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define MAX_DONOR_BYTES (4u * 1024u * 1024u)
#define MAX_CHUNKS 4096u

/** Reads a big-endian unsigned 32-bit value. */
static uint32_t read_u32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
        ((uint32_t)bytes[2] << 8) | bytes[3];
}

/** Stores a big-endian unsigned 32-bit value. */
static void put_u32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = value >> 24;
    bytes[1] = value >> 16;
    bytes[2] = value >> 8;
    bytes[3] = value;
}

/** Writes an exact bounded span. */
static bool write_bytes(FILE *file, const void *bytes, size_t size)
{
    return fwrite(bytes, 1, size, file) == size;
}

/** Copies a file stream in bounded blocks; the original encoded raster is not decoded. */
static bool copy_rest(FILE *input, FILE *output)
{
    uint8_t buffer[65536];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0) {
        if (!write_bytes(output, buffer, count)) {
            return false;
        }
    }
    return !ferror(input);
}

/** Reads a bounded, independently generated donor file. */
static uint8_t *read_donor(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    uint8_t *bytes = NULL;
    *size = 0;
    if (file && !fseek(file, 0, SEEK_END)) {
        long length = ftell(file);
        if (length > 0 && length <= MAX_DONOR_BYTES && !fseek(file, 0, SEEK_SET)) {
            bytes = malloc((size_t)length);
            if (bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length) {
                *size = (size_t)length;
            } else {
                free(bytes);
                bytes = NULL;
            }
        }
    }
    if (file) {
        fclose(file);
    }
    return bytes;
}

/** Releases donor-owned data. */
void image_metadata_payload_clear(ImageMetadataPayload *payload)
{
    free(payload->exif);
    free(payload->xmp);
    memset(payload, 0, sizeof(*payload));
}

/** Copies a single recognized metadata segment, rejecting duplicates. */
static bool store_payload(uint8_t **output, size_t *length, const uint8_t *bytes, size_t size)
{
    if (*output || !size) {
        return false;
    }
    *output = malloc(size);
    if (!*output) {
        return false;
    }
    memcpy(*output, bytes, size);
    *length = size;
    return true;
}

/** Extracts standard JPEG APP1 metadata, not opaque markers or compressed samples. */
bool image_metadata_payload_read(const char *path, ImageMetadataPayload *payload)
{
    const char exif_id[] = "Exif\0";
    const char xmp_id[] = "http://ns.adobe.com/xap/1.0/";
    size_t size;
    uint8_t *bytes = read_donor(path, &size);
    memset(payload, 0, sizeof(*payload));
    bool ok = bytes && size >= 4 && bytes[0] == 255 && bytes[1] == 216;
    bool scan = false;
    for (size_t at = 2; ok && at < size;) {
        if (size - at < 2 || bytes[at++] != 255) {
            ok = false;
            break;
        }
        while (at < size && bytes[at] == 255) {
            at++;
        }
        if (at >= size) {
            ok = false;
            break;
        }
        unsigned marker = bytes[at++];
        if (marker == 218) {
            scan = true;
            break;
        }
        if (size - at < 2) {
            ok = false;
            break;
        }
        size_t length = ((size_t)bytes[at] << 8) | bytes[at + 1];
        if (length < 2 || length > size - at) {
            ok = false;
            break;
        }
        const uint8_t *data = bytes + at + 2;
        size_t body = length - 2;
        if (marker == 225 && body > sizeof(exif_id) && !memcmp(data, exif_id, sizeof(exif_id))) {
            ok = store_payload(&payload->exif, &payload->exif_size, data, body);
        } else if (marker == 225 && body > sizeof(xmp_id) && !memcmp(data, xmp_id, sizeof(xmp_id))) {
            ok = store_payload(&payload->xmp, &payload->xmp_size,
                data + sizeof(xmp_id), body - sizeof(xmp_id));
        }
        at += length;
    }
    free(bytes);
    if (!ok || !scan) {
        image_metadata_payload_clear(payload);
        return false;
    }
    return true;
}

/** Identifies only approved descriptive text keywords in the clean PNG donor. */
static bool descriptive_png(const uint8_t *type, const uint8_t *data, size_t size)
{
    if (!memcmp(type, "eXIf", 4)) {
        return size >= 8;
    }
    if (memcmp(type, "iTXt", 4) && memcmp(type, "zTXt", 4) && memcmp(type, "tEXt", 4)) {
        return false;
    }
    const char *keys[] = {"XML:com.adobe.xmp", "Raw profile type exif",
        "Raw profile type iptc", "Raw profile type xmp"};
    for (size_t index = 0; index < sizeof(keys) / sizeof(keys[0]); index++) {
        size_t length = strlen(keys[index]) + 1;
        if (size >= length && !memcmp(data, keys[index], length)) {
            return true;
        }
    }
    return false;
}

/** Validates the donor's chunk framing and copies only approved descriptive chunks. */
static bool copy_png_tags(const uint8_t *bytes, size_t size, FILE *output)
{
    const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (size < 33 || memcmp(bytes, signature, 8)) {
        return false;
    }
    size_t at = 8;
    unsigned copied = 0;
    for (unsigned chunks = 0; chunks < MAX_CHUNKS && size - at >= 12; chunks++) {
        uint32_t length = read_u32(bytes + at);
        if (length > size - at - 12 || (!chunks &&
            (length != 13 || memcmp(bytes + at + 4, "IHDR", 4)))) {
            return false;
        }
        const uint8_t *type = bytes + at + 4;
        const uint8_t *data = type + 4;
        if (crc32(0, type, length + 4) != read_u32(data + length)) {
            return false;
        }
        if (descriptive_png(type, data, length)) {
            if (!write_bytes(output, bytes + at, (size_t)length + 12)) {
                return false;
            }
            copied++;
        }
        at += (size_t)length + 12;
        if (!memcmp(type, "IEND", 4)) {
            return !length && at == size && copied != 0;
        }
    }
    return false;
}

/** Publishes the private replacement only after the whole stream was written and closed. */
static bool finish_copy(FILE *input, FILE *output, bool ok, const char *target,
                        const char *temporary)
{
    if (input) {
        fclose(input);
    }
    if (output && fclose(output)) {
        ok = false;
    }
    if (ok && !rename(temporary, target)) {
        return true;
    }
    if (output) {
        remove(temporary);
    }
    return false;
}

/** Inserts donor chunks immediately after IHDR, retaining all original bytes verbatim. */
bool image_metadata_png_copy(const char *donor, const char *target, const char *temporary)
{
    if (!strcmp(donor, target) || !strcmp(donor, temporary) || !strcmp(target, temporary)) {
        return false;
    }
    size_t size;
    uint8_t *bytes = read_donor(donor, &size);
    FILE *input = bytes ? fopen(target, "rb") : NULL;
    FILE *output = input ? fopen(temporary, "wbx") : NULL;
    const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    uint8_t header[33];
    bool ok = output && fread(header, 1, sizeof(header), input) == sizeof(header) &&
        !memcmp(header, signature, 8) && read_u32(header + 8) == 13 &&
        !memcmp(header + 12, "IHDR", 4) &&
        crc32(0, header + 12, 17) == read_u32(header + 29) &&
        write_bytes(output, header, sizeof(header)) && copy_png_tags(bytes, size, output) &&
        copy_rest(input, output);
    free(bytes);
    return finish_copy(input, output, ok, target, temporary);
}

/** Writes a regular-sized JPEG XL metadata box with an optional EXIF offset. */
static bool write_box(FILE *output, const char *type, const uint8_t *data, size_t size,
                       bool exif)
{
    uint8_t header[12] = {0};
    if (!size || size > MAX_DONOR_BYTES) {
        return false;
    }
    put_u32(header, (uint32_t)size + (exif ? 12 : 8));
    memcpy(header + 4, type, 4);
    return write_bytes(output, header, exif ? 12 : 8) && write_bytes(output, data, size);
}

/** Emits standardized EXIF and XML boxes, never touching gain-map or codestream boxes. */
static bool write_jxl_tags(FILE *output, const ImageMetadataPayload *payload)
{
    return (!payload->exif || (payload->exif_size > 6 &&
        write_box(output, "Exif", payload->exif + 6, payload->exif_size - 6, true))) &&
        (!payload->xmp || write_box(output, "xml ", payload->xmp, payload->xmp_size, false));
}

/** Wraps raw JPEG XL or inserts after its file-type box; existing boxes stay byte-identical. */
bool image_metadata_jxl_copy(const ImageMetadataPayload *payload, const char *target,
                             const char *temporary)
{
    if (!strcmp(target, temporary) || (!payload->exif && !payload->xmp)) {
        return false;
    }
    const uint8_t prefix[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10,
        0, 0, 0, 20, 'f', 't', 'y', 'p', 'j', 'x', 'l', ' ', 0, 0, 0, 0, 'j', 'x', 'l', ' '};
    FILE *input = fopen(target, "rb");
    FILE *output = input ? fopen(temporary, "wbx") : NULL;
    uint8_t header[32];
    bool ok = output && fread(header, 1, 2, input) == 2;
    if (ok && header[0] == 255 && header[1] == 10) {
        // A size-zero final jxlc box extends to EOF; metadata precedes it.
        const uint8_t codestream[] = {0, 0, 0, 0, 'j', 'x', 'l', 'c'};
        ok = write_bytes(output, prefix, sizeof(prefix)) && write_jxl_tags(output, payload) &&
            write_bytes(output, codestream, 8) && write_bytes(output, header, 2);
    } else if (ok) {
        // All ImageKit-generated boxed streams use this standard signature and ftyp.
        ok = fread(header + 2, 1, sizeof(header) - 2, input) == sizeof(header) - 2 &&
            !memcmp(header, prefix, sizeof(prefix)) && write_bytes(output, header, sizeof(header)) &&
            write_jxl_tags(output, payload);
    }
    ok = ok && copy_rest(input, output);
    return finish_copy(input, output, ok, target, temporary);
}

/** Writes a complete CRC-protected PNG chunk from up to two bounded spans. */
static bool png_chunk(FILE *file, const char *type, const uint8_t *first, size_t first_size,
                      const uint8_t *second, size_t second_size)
{
    uint8_t number[4];
    put_u32(number, (uint32_t)(first_size + second_size));
    uLong crc = crc32(0, (const Bytef *)type, 4);
    bool ok = write_bytes(file, number, 4) && write_bytes(file, type, 4);
    if (first_size) {
        crc = crc32(crc, first, first_size);
        ok = ok && write_bytes(file, first, first_size);
    }
    if (second_size) {
        crc = crc32(crc, second, second_size);
        ok = ok && write_bytes(file, second, second_size);
    }
    put_u32(number, (uint32_t)crc);
    return ok && write_bytes(file, number, 4);
}

/** Generates a one-pixel PNG for reading EXIF/XMP without decoding source image pixels. */
bool image_metadata_png_surrogate(const ImageMetadataPayload *payload, const char *path)
{
    const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    const uint8_t ihdr[] = {0, 0, 0, 1, 0, 0, 0, 1, 8, 0, 0, 0, 0};
    const uint8_t xmp_header[] = "XML:com.adobe.xmp\0\0\0\0\0";
    const uint8_t pixel[] = {0, 0};
    uint8_t compressed[32];
    uLongf length = sizeof(compressed);
    if ((payload->exif && (payload->exif_size <= 6 || payload->exif_size > MAX_DONOR_BYTES)) ||
        (payload->xmp && (!payload->xmp_size || payload->xmp_size > MAX_DONOR_BYTES)) ||
        compress2(compressed, &length, pixel, sizeof(pixel), Z_BEST_SPEED) != Z_OK) {
        return false;
    }
    FILE *file = fopen(path, "wbx");
    if (!file) {
        return false;
    }
    bool ok = write_bytes(file, signature, sizeof(signature)) &&
        png_chunk(file, "IHDR", ihdr, sizeof(ihdr), NULL, 0) &&
        (!payload->exif || png_chunk(file, "eXIf", payload->exif + 6,
            payload->exif_size - 6, NULL, 0)) &&
        (!payload->xmp || png_chunk(file, "iTXt", xmp_header, sizeof(xmp_header) - 1,
            payload->xmp, payload->xmp_size)) &&
        png_chunk(file, "IDAT", compressed, length, NULL, 0) &&
        png_chunk(file, "IEND", NULL, 0, NULL, 0);
    if (fclose(file)) {
        ok = false;
    }
    if (!ok) {
        remove(path);
    }
    return ok;
}

/** Reads one bounded EXIF/XML box and normalizes the EXIF TIFF offset. */
static bool read_jxl_tag(FILE *file, const uint8_t type[4], size_t size,
                         ImageMetadataPayload *payload)
{
    if (!size || size > MAX_DONOR_BYTES) {
        return false;
    }
    uint8_t *bytes = malloc(size);
    bool ok = bytes && fread(bytes, 1, size, file) == size;
    if (ok && !memcmp(type, "Exif", 4)) {
        uint32_t offset = size >= 4 ? read_u32(bytes) : 0;
        ok = size >= 12 && offset <= size - 12 && !payload->exif;
        if (ok) {
            payload->exif_size = size - 4 - offset + 6;
            payload->exif = malloc(payload->exif_size);
            ok = payload->exif != NULL;
            if (ok) {
                memcpy(payload->exif, "Exif\0", 6);
                memcpy(payload->exif + 6, bytes + 4 + offset, payload->exif_size - 6);
            }
        }
    } else if (ok) {
        ok = store_payload(&payload->xmp, &payload->xmp_size, bytes, size);
    }
    free(bytes);
    return ok;
}

/** Walks standard ISO boxes without decoding or allocating the compressed raster. */
bool image_metadata_jxl_read(const char *source, ImageMetadataPayload *payload)
{
    const uint8_t signature[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10};
    memset(payload, 0, sizeof(*payload));
    FILE *file = fopen(source, "rb");
    uint8_t header[12];
    if (!file) {
        return false;
    }
    bool ok = !fseek(file, 0, SEEK_END);
    long end = ok ? ftell(file) : -1;
    ok = end >= 2 && !fseek(file, 0, SEEK_SET) && fread(header, 1, 2, file) == 2;
    if (ok && header[0] == 255 && header[1] == 10) {
        fclose(file);
        return true;
    }
    ok = ok && end >= 12 && fread(header + 2, 1, 10, file) == 10 &&
        !memcmp(header, signature, sizeof(signature));
    long at = 12;
    unsigned count = 0;
    while (ok && at < end && count++ < MAX_CHUNKS) {
        uint8_t box[8];
        if (end - at < 8 || fread(box, 1, 8, file) != 8) {
            ok = false;
            break;
        }
        uint64_t length = read_u32(box);
        unsigned prefix = 8;
        if (length == 1) {
            uint8_t extended[8];
            if (end - at < 16 || fread(extended, 1, 8, file) != 8) {
                ok = false;
                break;
            }
            length = ((uint64_t)read_u32(extended) << 32) | read_u32(extended + 4);
            prefix = 16;
        } else if (!length) {
            length = (uint64_t)(end - at);
        }
        if (length < prefix || length > (uint64_t)(end - at)) {
            ok = false;
            break;
        }
        if (!memcmp(box + 4, "Exif", 4) || !memcmp(box + 4, "xml ", 4)) {
            ok = length - prefix <= MAX_DONOR_BYTES &&
                read_jxl_tag(file, box + 4, (size_t)(length - prefix), payload);
        } else if (!memcmp(box + 4, "brob", 4)) {
            // Let an external metadata reader handle compressed descriptive boxes.
            uint8_t type[4];
            ok = length - prefix >= 4 && fread(type, 1, 4, file) == 4 &&
                memcmp(type, "Exif", 4) && memcmp(type, "xml ", 4);
        }
        at += (long)length;
        ok = ok && !fseek(file, at, SEEK_SET);
    }
    ok = ok && at == end;
    fclose(file);
    if (!ok) {
        image_metadata_payload_clear(payload);
    }
    return ok;
}
