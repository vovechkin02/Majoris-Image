#pragma once
#include <MagickWand/MagickWand.h>
#include <stdbool.h>
#include <stddef.h>

/** Loads a modern PNG-backed ICNS entry and reports the total image count. */
bool image_icon_read(MagickWand *wand, const char *path, int page, size_t *pages);
/** Writes a single PNG-backed ICNS icon using an appropriate standard element type. */
bool image_icon_write(MagickWand *wand, const char *path);
