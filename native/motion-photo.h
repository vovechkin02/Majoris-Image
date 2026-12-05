#pragma once
#include <stdint.h>

/**
 * image_motion_probe:
 * @path: Image container to inspect.
 * @offset: Receives the embedded media offset in bytes.
 * @length: Receives the exact embedded media length in bytes.
 * @timestamp_us: Receives the primary still timestamp, or -1 if unknown.
 * @kind: Receives the layout identifier (1 XMP, 2 SEF, 3 mpvd).
 *
 * Locates a bounded embedded media container without decoding any media tracks.
 * Returns: 1 for a structural candidate, 0 for no recognized layout, -1 for invalid input.
 */
int image_motion_probe(const char *path, int64_t *offset, int64_t *length,
                       int64_t *timestamp_us, int *kind);

/**
 * image_motion_companion_size:
 * @path: Explicitly paired media file supplied by the application.
 *
 * Checks bounded ISO BMFF container framing, not track identity or playability.
 * Returns: Positive file length on success, -1 on failure.
 */
int64_t image_motion_companion_size(const char *path);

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

/**
 * image_motion_identifier:
 * @path: Still image container.
 * @status: Receives 1 for an identifier, 0 for absence, or -1 for malformed input.
 *
 * Reads the Apple ContentIdentifier from the primary still's EXIF MakerNote.
 * Returns: (transfer full) (nullable): Owned identifier, or NULL.
 */
char *image_motion_identifier(const char *path, int *status);
