#ifndef IMAGE_SEQUENCE_CODECS_H
#define IMAGE_SEQUENCE_CODECS_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <lcms2.h>

/** Creates the common Rec.2020 SDR matrix-shaper profile used by sequence staging. */
cmsHPROFILE image_sequence_rec2020_profile(void);

/** Verifies the decoded ICC matrix and transfer against the common staging profile. */
bool image_sequence_rec2020_profile_matches(const void *data, size_t size);

#include "sequence-writer.h"
#include "hdr-metadata.h"

/** Owns a JPEG XL encoder and its shared animation settings. */
typedef struct JxlSequenceWriter JxlSequenceWriter;

/** Creates a timed JPEG XL encoder with a millisecond clock. */
JxlSequenceWriter *image_jxl_sequence_create(unsigned width, unsigned height, unsigned depth,
                                             unsigned transfer, unsigned loops, int quality,
                                             bool lossless);

/** Creates a timed JPEG XL encoder with explicit global HDR tone metadata. */
JxlSequenceWriter *image_jxl_sequence_create_tone(unsigned width, unsigned height, unsigned depth,
    unsigned transfer, unsigned loops, int quality, bool lossless, double minimum,
    double threshold, bool relative);

/** Appends a full-canvas big-endian RGBA raster and its duration. */
bool image_jxl_sequence_add(JxlSequenceWriter *writer, const unsigned char *pixels,
                            uint32_t delay_ms);

/** Writes and independently decodes the resulting animation to verify its timeline. */
bool image_jxl_sequence_finish(JxlSequenceWriter *writer, const char *path, unsigned count,
                               const uint32_t *delays);

/** Releases the encoder and associated settings. */
void image_jxl_sequence_free(JxlSequenceWriter *writer);

/** Returns 1 for a decoded animation, 0 for a still, and -1 for an unsupported/invalid sequence. */
int image_sequence_read_jxl(const char *path, unsigned index, ImageSequenceFrame *frame);

/** Reopens a selected frame using a previously validated total frame count. */
int image_sequence_read_jxl_known(const char *path, unsigned index, unsigned count,
                                  ImageSequenceFrame *frame);

/** Reads coalesced displayed-frame headers without allocating raster output. */
unsigned image_sequence_jxl_timing(const char *path, uint64_t *durations, unsigned capacity);

#ifdef IMAGE_CODEC_HEIF_SEQUENCE
/** Owns a HEIF image-sequence writer and its color profile. */
typedef struct HeifSequenceWriter HeifSequenceWriter;

/** Reports whether HEVC image-sequence encoding and verification can be attempted. */
bool image_heif_sequence_available(void);

/** Creates an image-only HEIF track with explicit color signaling and loop count. */
HeifSequenceWriter *image_heif_sequence_create(unsigned width, unsigned height, unsigned depth,
                                               unsigned transfer, unsigned loops, int quality);

/** Adds one normalized RGBA frame and exact millisecond duration. */
bool image_heif_sequence_add(HeifSequenceWriter *writer, const unsigned char *pixels,
                             uint32_t delay_ms);

/** Writes and reopens the image track to validate timing, geometry, color and depth. */
bool image_heif_sequence_finish(HeifSequenceWriter *writer, const char *path, unsigned count,
                                const uint32_t *delays, const ImageHdrPngMetadata *frames);

/** Releases the sequence track, codec and context. */
void image_heif_sequence_free(HeifSequenceWriter *writer);
#endif

#endif
