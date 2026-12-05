#pragma once
#include <stddef.h>

#define IMAGE_LIVE_IDENTIFIER_SIZE 513

/** Reads the Apple ContentIdentifier from a bounded classic TIFF EXIF payload. */
int image_live_identifier_exif(const unsigned char *data, size_t size,
                               char identifier[IMAGE_LIVE_IDENTIFIER_SIZE]);
