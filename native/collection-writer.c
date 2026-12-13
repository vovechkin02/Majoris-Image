#include "collection-writer.h"
#include "staged-input.h"

#include <stdlib.h>
#include <string.h>

#include <glib.h>

#define MAX_COLLECTION_BYTES 134217728u
#define MAX_COLLECTION_PAYLOAD 33554432u
#define MAX_COLLECTION_IMAGES 128u

/** Opens only a zero-loop IAS1 stream containing at least two images. */
bool image_collection_open(CollectionInput *input, const char *path)
{
    memset(input, 0, sizeof(*input));
    input->file = fopen(path, "rb");
    uint32_t loops;
    input->bytes = 12;
    if (!image_stage_read_header(input->file, MAX_COLLECTION_IMAGES, false,
                                 &input->count, &loops)) {
        image_collection_close(input);
        return false;
    }
    return true;
}

/** Returns an owned payload only after checking its zero delay and byte budget. */
unsigned char *image_collection_next(CollectionInput *input, uint32_t *length)
{
    uint32_t delay;
    uint64_t bytes = input->bytes;
    if (input->index >= input->count ||
        !image_stage_read_record(input->file, false, 1, MAX_COLLECTION_PAYLOAD,
                                 MAX_COLLECTION_BYTES, &bytes, &delay, length)) {
        return NULL;
    }
    unsigned char *data = g_try_malloc(*length);
    if (!data || fread(data, 1, *length, input->file) != *length) {
        g_free(data);
        return NULL;
    }
    input->bytes = bytes;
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

/** Reports support for ordinary independent HEIF and AVIF image items. */
bool image_collection_available(const char *format)
{
    return format && (!strcmp(format, "heif") || !strcmp(format, "avif")) &&
        image_heif_collection_available(!strcmp(format, "avif"));
}

/** Encodes an ordinary independent image collection. */
bool image_collection_write(const char *source, const char *target, const char *format,
                            int depth, int transfer, int quality, bool lossless)
{
    if (!image_collection_available(format) || lossless || quality < 1 || quality > 100 ||
        (depth != 8 && depth != 10 && depth != 12) ||
        (transfer != 13 && transfer != 14 && transfer != 16 && transfer != 18) ||
        ((transfer == 16 || transfer == 18) && depth == 8)) {
        return false;
    }
    CollectionInput input;
    if (!image_collection_open(&input, source)) {
        return false;
    }
    bool ok = image_heif_collection_write(&input, target, !strcmp(format, "avif"),
        depth, transfer, quality, false, false);
    image_collection_close(&input);
    if (!ok) {
        remove(target);
    }
    return ok;
}

/** Validates and dispatches the source-derived HDR image-item metadata transaction. */
bool image_collection_write_hdr(const char *source, const char *target, const char *format,
                                int depth, int transfer, int quality,
                                bool retain_mastering, bool measure_light)
{
    return (retain_mastering || measure_light) && image_collection_write_items(source, target,
        format, depth, transfer, quality, retain_mastering, measure_light, false);
}

/** Validates item metadata independently of the chosen SDR or HDR color encoding. */
bool image_collection_write_items(const char *source, const char *target, const char *format,
                                  int depth, int transfer, int quality,
                                  bool retain_mastering, bool measure_light, bool retain_descriptive)
{
    bool hdr = transfer == 16 || transfer == 18;
    if (!format || (strcmp(format, "heif") && strcmp(format, "avif")) ||
        !image_collection_available(format) || (depth != 8 && depth != 10 && depth != 12) ||
        (hdr && depth == 8) || (!hdr && transfer != 13 && transfer != 14) ||
        quality < 1 || quality > 100 || (!hdr && (retain_mastering || measure_light))) {
        return false;
    }
    CollectionInput input;
    if (!image_collection_open(&input, source)) {
        return false;
    }
    bool ok = image_heif_collection_write_descriptive(&input, target, !strcmp(format, "avif"),
        depth, transfer, quality, retain_mastering, measure_light, retain_descriptive);
    image_collection_close(&input);
    if (!ok) {
        remove(target);
    }
    return ok;
}
