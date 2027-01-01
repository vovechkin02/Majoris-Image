#ifndef IMAGE_WORKER_ENCODED_INPUT_H
#define IMAGE_WORKER_ENCODED_INPUT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/** Reads bounded encoded bytes from a stream; transfers the allocation only on success. */
int read_encoded_input(FILE *stream, uint8_t **data, size_t *size);

#endif
