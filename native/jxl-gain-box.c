#include "binary-fields.h"
#include "jxl-gain-box.h"

#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include <brotli/decode.h>

#define MAX_BOX_BYTES (32u * 1024u * 1024u)
#define MAX_UNCOMPRESSED_BYTES (256u * 1024u * 1024u)
#define MAX_BOX_COUNT 65536u
#define INITIAL_BUFFER_BYTES 4096u

/** Decompresses exactly one Brotli stream with a fixed output budget. */
static uint8_t *decompress_box(const uint8_t *input, size_t length, size_t *size)
{
    BrotliDecoderState *decoder = BrotliDecoderCreateInstance(NULL, NULL, NULL);
    size_t capacity = INITIAL_BUFFER_BYTES;
    uint8_t *buffer = g_try_malloc(capacity);
    size_t used = 0;
    if (!decoder || !buffer) {
        goto fail;
    }
    for (;;) {
        uint8_t *next = buffer + used;
        size_t available = capacity - used;
        BrotliDecoderResult status = BrotliDecoderDecompressStream(decoder, &length,
            &input, &available, &next, NULL);
        used = capacity - available;
        if (status == BROTLI_DECODER_RESULT_SUCCESS && !length && used) {
            *size = used;
            BrotliDecoderDestroyInstance(decoder);
            return buffer;
        }
        if (status != BROTLI_DECODER_RESULT_NEEDS_MORE_OUTPUT || used != capacity ||
            capacity >= MAX_BOX_BYTES) {
            break;
        }
        capacity *= 2;
        uint8_t *larger = g_try_realloc(buffer, capacity);
        if (!larger) {
            break;
        }
        buffer = larger;
    }
fail:
    if (decoder) {
        BrotliDecoderDestroyInstance(decoder);
    }
    g_free(buffer);
    return NULL;
}

/** Rejects ambiguous framing and expands only the standardized compressed jhgm box. */
int image_codec_jxl_gain_box(const uint8_t *data, size_t length,
                            const uint8_t **payload, size_t *payload_size, uint8_t **owned)
{
    const uint8_t signature[] = {0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 135, 10};
    *payload = NULL;
    *payload_size = 0;
    *owned = NULL;
    if (!data || length < sizeof(signature) || memcmp(data, signature, sizeof(signature))) {
        return 0;
    }
    size_t offset = sizeof(signature);
    unsigned boxes = 0;
    while (offset < length) {
        size_t remaining = length - offset;
        if (++boxes > MAX_BOX_COUNT || remaining < 8) {
            goto fail;
        }
        const uint8_t *box = data + offset;
        uint64_t size = image_read_be32(box);
        size_t header = 8;
        if (size == 1) {
            if (remaining < 16) {
                goto fail;
            }
            size = ((uint64_t)image_read_be32(box + 8) << 32) | image_read_be32(box + 12);
            header = 16;
        } else if (size == 0) {
            size = remaining;
        }
        if (size < header || size > remaining) {
            goto fail;
        }
        size_t body = (size_t)size - header;
        if (!memcmp(box + 4, "jhgm", 4)) {
            if (*payload || !body || body > MAX_UNCOMPRESSED_BYTES) {
                goto fail;
            }
            *payload = box + header;
            *payload_size = body;
        } else if (!memcmp(box + 4, "brob", 4)) {
            if (body < 4) {
                goto fail;
            }
            if (!memcmp(box + header, "jhgm", 4)) {
                if (*payload || body <= 4 || body - 4 > MAX_BOX_BYTES) {
                    goto fail;
                }
                *owned = decompress_box(box + header + 4, body - 4, payload_size);
                if (!*owned) {
                    goto fail;
                }
                *payload = *owned;
            }
        }
        offset += (size_t)size;
    }
    return *payload ? 1 : 0;
fail:
    g_free(*owned);
    *owned = NULL;
    *payload = NULL;
    *payload_size = 0;
    return -1;
}
