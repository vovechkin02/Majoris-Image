#pragma once

/**
 * image_validate_canonical_pixels:
 * @path: Private MIF1 pixel transport for in-memory canonical pixels.
 *
 * Checks geometry, finite linear RGBA samples, and normalized straight alpha.
 * Returns: 1 on success, 0 on invalid input.
 */
int image_validate_canonical_pixels(const char *path);

/**
 * image_validate_staged_pixels:
 * @path: Private MIF2 row transport for file-backed canonical pixels.
 *
 * Checks the 1 GiB geometry limit and all finite samples and normalized alpha.
 * Returns: 1 on success, 0 on invalid input.
 */
int image_validate_staged_pixels(const char *path);
