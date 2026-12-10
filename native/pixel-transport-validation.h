#pragma once

/**
 * image_media_validate_pixels:
 * @path: Private MIF1 pixel transport for a media frame.
 *
 * Checks geometry, finite linear RGBA samples, and normalized straight alpha.
 * Returns: 1 on success, 0 on invalid input.
 */
int image_media_validate_pixels(const char *path);

/**
 * image_media_validate_staged_pixels:
 * @path: Private MIF2 row transport for a file-backed media frame.
 *
 * Checks the 1 GiB geometry limit and all finite samples and normalized alpha.
 * Returns: 1 on success, 0 on invalid input.
 */
int image_media_validate_staged_pixels(const char *path);
