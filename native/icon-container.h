#pragma once
#include <MagickWand/MagickWand.h>
#include <stdbool.h>
#include <stddef.h>

/** Loads a modern PNG/JPEG 2000-backed, legacy RGB, or monochrome ICNS entry and reports the total image count. */
bool image_icon_read(MagickWand *wand, const char *path, int page, size_t *pages);
/** Writes a single modern PNG-backed or 48-pixel legacy ICNS icon using an appropriate standard element type. */
bool image_icon_write(MagickWand *wand, const char *path);
/** Writes a lossless one-bit legacy icon and mask from an already binary RGBA image. */
bool image_icon_write_monochrome(MagickWand *wand, const char *path);
/** Writes a modern, lossless JPEG 2000-backed sRGB RGBA8 icon. */
bool image_icon_write_jp2(MagickWand *wand, const char *path);
/** Writes an exact 4- or 8-bit classic fixed-palette icon with its matching mask. */
bool image_icon_write_indexed(MagickWand *wand, const char *path, unsigned depth);
