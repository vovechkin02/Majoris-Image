#ifndef IMAGE_METADATA_CARRIER_H
#define IMAGE_METADATA_CARRIER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Bounded EXIF and XMP payloads from a freshly generated metadata-only JPEG donor. */
typedef struct {
    uint8_t *exif;
    size_t exif_size;
    uint8_t *xmp;
    size_t xmp_size;
} ImageMetadataPayload;

/** Releases both GLib-owned payloads and resets their lengths. */
void image_metadata_payload_clear(ImageMetadataPayload *payload);
/** Extracts standard APP1 segments; EXIF includes its six-byte identifier. */
bool image_metadata_payload_read(const char *path, ImageMetadataPayload *payload);
/** Reads standard uncompressed JPEG XL EXIF and XML boxes. */
bool image_metadata_jxl_read(const char *source, ImageMetadataPayload *payload);
/** Extracts normalized EXIF/XMP from a private staged item PNG without decoding pixels. */
bool image_metadata_png_item_read(const uint8_t *data, size_t size, ImageMetadataPayload *payload);
/** Writes a metadata-only PNG surrogate for an independent tag reader. */
bool image_metadata_png_surrogate(const ImageMetadataPayload *payload, const char *path);
/** Copies approved descriptive PNG chunks without rewriting any original target chunk. */
bool image_metadata_png_copy(const char *donor, const char *target, const char *temporary);
/** Replaces descriptive chunks in a private item staging PNG while preserving its raster. */
bool image_metadata_png_item_copy(const char *donor, const char *target, const char *temporary);
/** Adds EXIF/XML boxes to a raw or boxed JPEG XL stream without changing its codestream. */
bool image_metadata_jxl_copy(const ImageMetadataPayload *payload, const char *target,
                             const char *temporary);
/** Extracts container-wide EXIF/XMP from an extended WebP animation. */
bool image_metadata_webp_animation_read(const char *source, ImageMetadataPayload *payload);
/** Adds filtered EXIF/XMP to a clean extended WebP animation without rewriting frames. */
bool image_metadata_webp_animation_copy(const ImageMetadataPayload *payload, const char *target,
                                        const char *temporary);
#endif
