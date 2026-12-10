#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "hdr-metadata.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Owns a bounded IAS1 collection stream with no timing or repetition fields. */
typedef struct {
    FILE *file;
    uint32_t count, index;
    uint64_t bytes;
} CollectionInput;

/** Holds a normalized, big-endian RGBA raster; release pixels with g_free(). */
typedef struct {
    uint32_t width, height;
    unsigned depth;
    unsigned char *pixels;
} CollectionRaster;

/** Opens a bounded, untimed staged collection. */
bool image_collection_open(CollectionInput *input, const char *path);
/** Reads the next encoded image payload, checking framing; release with g_free(). */
unsigned char *image_collection_next(CollectionInput *input, uint32_t *length);
/** Checks that the declared payloads consume the complete staged stream. */
bool image_collection_complete(CollectionInput *input);
/** Closes a collection input, including on failure. */
void image_collection_close(CollectionInput *input);
/** Decodes the existing normalized sequence PNG contract. */
bool image_collection_decode_png(const unsigned char *data, size_t size, unsigned depth,
                                 int transfer, CollectionRaster *raster, uint64_t *total);
/** Resolves a supported texture layout to its payload codec and geometry. */
bool image_collection_texture_layout(const char *format, char payload[24], bool *cube,
                                      bool *mip);
/** Recognizes staged legacy icon collection profiles. */
bool image_icon_collection_available(const char *format);
/** Combines validated normalized single-icon records. */
bool image_icon_collection_write(CollectionInput *input, const char *target, const char *format);
/** Checks availability of the exact collection codec. */
bool image_collection_available(const char *format);
/** Writes and verifies an untimed collection using the private staging transaction. */
bool image_collection_write(const char *source, const char *target, const char *format,
                            int depth, int transfer, int quality, bool lossless);
/** Writes HEIF/AVIF collections with verified static metadata on every selected item.
 * An explicit policy is checked against every staged PNG; retained mastering may
 * vary between items, while content-light data must always match the policy.
 */
bool image_collection_write_hdr(const char *source, const char *target, const char *format,
                                int depth, int transfer, int quality,
                                const ImageHdrPngMetadata *expected, bool retain_mastering,
                                bool measure_light);
/** Writes independent items with bounded descriptive tags and optional static HDR metadata. */
bool image_collection_write_items(const char *source, const char *target, const char *format,
                                  int depth, int transfer, int quality,
                                  const ImageHdrPngMetadata *expected, bool retain_mastering,
                                  bool measure_light, bool retain_descriptive);
/** Checks availability of the image-item encoder and decoder for the selected codec. */
bool image_heif_collection_available(bool avif);
/** Encodes independent HEIF/AVIF items from the shared input stream. */
bool image_heif_collection_write(CollectionInput *input, const char *target, bool avif,
                                 int depth, int transfer, int quality,
                                 const ImageHdrPngMetadata *expected, bool retain_mastering,
                                bool measure_light);
/** Encodes independent items and optionally verifies their descriptive payloads. */
bool image_heif_collection_write_descriptive(CollectionInput *input, const char *target, bool avif,
    int depth, int transfer, int quality, const ImageHdrPngMetadata *expected,
    bool retain_mastering, bool measure_light, bool retain_descriptive);
/** Recognizes a bounded named-plane OpenEXR collection selector. */
bool image_exr_channels_available(const char *selector);
/** Assembles independent grayscale FLOAT records into new named OpenEXR channels. */
bool image_exr_channels_write(const char *source, const char *target, const char *selector);
/** Assembles normalized scanline OpenEXR parts. */
bool image_exr_collection_write(const char *source, const char *target, int depth);
#ifdef __cplusplus
}
#endif
