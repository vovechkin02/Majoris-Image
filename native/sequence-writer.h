#pragma once

#include <stdbool.h>
#include <stddef.h>

/** Checks whether the compiled sequence writer has the requested codec. */
bool image_sequence_writer_available(const char *format);

/** Encodes a bounded IAS1, IAS2 or IAS3 stream and validates the completed container. */
bool image_sequence_write(const char *source, const char *target, const char *format,
                          int depth, int transfer, int quality, bool lossless,
                          const char *compression);

/** Automatically retains compatible static metadata from verified staged HDR records. */
bool image_sequence_write_automatic_hdr(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, bool lossless,
    const char *compression);

/** Assembles normalized images with optional TIFF page-local descriptive metadata. */
bool image_sequence_write_metadata(const char *source, const char *target, const char *format,
                                   int depth, int transfer, int quality, bool lossless,
                                   const char *compression, bool retain_metadata);


/** Assembles direct HDR APNG with verified global static metadata. */
bool image_sequence_write_apng_hdr(const char *source, const char *target, int transfer,
                                   const char *compression, const char *display,
                                   double minimum, double maximum, int cll, int fall);

/** Checks whether AVIF sequence content-light authoring was explicitly enabled. */
bool image_sequence_avif_hdr_available(void);

/** Assembles HDR AVIF with explicit sequence-wide content-light information. */
bool image_sequence_write_avif_hdr(const char *source, const char *target, int depth,
                                   int transfer, int quality, int cll, int fall);

/** Writes independently retained or measured AVIF visual sample metadata. */
bool image_sequence_write_avif_frames_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, bool retain_mastering);

/** Writes standard per-sample HEIF HDR mastering and content-light properties. */
bool image_sequence_write_heif_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, bool retain_mastering);

/** Assembles HDR APNG from records sharing the same verified mastering-display payload.
 * Content-light values are explicit output values; staged source values are not copied.
 */
bool image_sequence_write_apng_retaining_mastering(const char *source, const char *target,
                                                    int transfer, const char *compression,
                                                    int cll, int fall);

/** Holds a decoded full-canvas sequence frame; release owned pixels and ICC with g_free(). Visitor frames are borrowed. */
typedef struct {
    unsigned width;
    unsigned height;
    unsigned depth;
    unsigned count;
    unsigned loops;
    unsigned transfer;
    unsigned primaries;
    bool working_linear;
    bool source_hdr;
    double hlg_peak_nits;
    double jxl_intensity_target;
    double jxl_min_nits;
    double jxl_linear_below;
    bool jxl_relative_to_max_display;
    unsigned long long timestamp_us;
    unsigned long long duration_us;
    /** Exact APNG delay numerator; zero when unavailable. */
    unsigned delay_numerator;
    /** Exact APNG delay denominator; zero when unavailable. */
    unsigned delay_denominator;
    unsigned char *pixels;
    unsigned char *icc;
    size_t icc_size;
} ImageSequenceFrame;

/** Reads the independent-frame APNG profile without reducing its sample depth. */
bool image_sequence_read_apng(const char *path, unsigned index, ImageSequenceFrame *frame);

/** Reads a bounded composited APNG frame, preserving its transfer and sample precision. */
bool image_sequence_read_apng_composited(const char *path, unsigned index,
                                        ImageSequenceFrame *frame);

/** Inspects pre-IDAT animation controls without loading the raster. */
int image_sequence_probe_apng(const char *path, ImageSequenceFrame *frame);

/** Visits one borrowed, big-endian composited canvas; return false to stop the range. */
typedef bool (*ImageSequenceVisitor)(const ImageSequenceFrame *frame, unsigned index,
                                     void *context);

/** Decodes a forward APNG range in one traversal, with bounded canvas and rectangle storage. */
bool image_sequence_visit_apng(const char *path, unsigned first, unsigned count,
                               ImageSequenceVisitor visitor, void *context);
