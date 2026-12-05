#pragma once
#include <stdbool.h>

/** Extracts a single bounded JPEG 2000 codestream from a generated JP2 file. */
bool image_jp2_extract_codestream(const char *source, const char *target);
/** Reports maximum source component precision, or zero for malformed or unrecognized input. */
unsigned image_jp2_sample_depth(const char *path);
