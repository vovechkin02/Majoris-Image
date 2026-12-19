#include "encoded-input.h"
#include "decode-private.h"

#include <stdlib.h>

/** Reads bounded encoded bytes without reserving the maximum input size for every worker. */
int
read_encoded_input(FILE *stream, uint8_t **data, size_t *size)
{
    *data = NULL;
    *size = 0;
    size_t capacity = 64U * 1024U;
    uint8_t *buffer = malloc(capacity);
    if (!buffer) {
        return STATUS_LIMIT;
    }
    size_t used = 0;
    int status = 0;
    for (;;) {
        used += fread(buffer + used, 1, capacity - used, stream);
        if (ferror(stream)) {
            status = STATUS_INVALID;
            break;
        }
        if (used < capacity) {
            // fread returns a short count only on EOF or a read error.
            break;
        }

        // Probe before growing: exact capacity inputs need no larger buffer.
        int next = fgetc(stream);
        if (next == EOF) {
            if (ferror(stream)) {
                status = STATUS_INVALID;
            }
            break;
        }
        if (capacity == MAX_INPUT_BYTES) {
            status = STATUS_LIMIT;
            break;
        }
        size_t next_capacity = capacity * 2;
        if (next_capacity > MAX_INPUT_BYTES) {
            next_capacity = MAX_INPUT_BYTES;
        }
        uint8_t *grown = realloc(buffer, next_capacity);
        if (!grown) {
            status = STATUS_LIMIT;
            break;
        }
        buffer = grown;
        capacity = next_capacity;
        buffer[used++] = (uint8_t)next;
    }
    if (status) {
        free(buffer);
        return status;
    }
    *data = buffer;
    *size = used;
    return 0;
}
