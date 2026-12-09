#pragma once

#include <MagickWand/MagickWand.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Recognizes boxed JPEG 2000 and raw JPEG 2000 codestream signatures. */
bool image_icon_jp2_signature(const uint8_t *data, size_t length);
/** Checks the header of a bounded JPEG 2000 icon without decoding its pixels. */
bool image_icon_jp2_probe(const uint8_t *data, size_t length, unsigned edge);
/** Decodes a bounded RGB or grayscale JPEG 2000 icon with optional straight alpha. */
bool image_icon_jp2_decode(MagickWand *wand, const uint8_t *data, size_t length, unsigned edge);
/** Encodes a lossless sRGB RGBA8 JP2 icon; the caller releases the returned buffer with g_free(). */
uint8_t *image_icon_jp2_encode(MagickWand *wand, unsigned edge, size_t *length);
