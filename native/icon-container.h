#pragma once
#include <MagickWand/MagickWand.h>
#include <stdbool.h>
#include <stddef.h>

/** Loads a modern PNG/JPEG 2000-backed, legacy RGB, or monochrome ICNS entry and reports the total image count. */
bool image_icon_read(MagickWand *wand, const char *path, int page, size_t *pages);
/** Writes a single modern PNG-backed or 48-pixel legacy ICNS icon using an appropriate standard element type. */
bool image_icon_write(MagickWand *wand, const char *path);
