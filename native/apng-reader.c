#include "binary-fields.h"
#include "sequence-writer.h"
#include "bridge.h"
#include "hdr-transfer.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include <png.h>
#include <zlib.h>


#define APNG_MAX_EDGE 16383u
#define APNG_MAX_PIXELS 33554432u
#define APNG_MAX_MANAGED_PIXELS 8388608u
#define APNG_MAX_WORK 536870912u
#define APNG_MAX_FRAMES 1024u
#define APNG_MAX_BYTES 268435456u
#define APNG_MAX_CHUNK 33554432u

/** Describes one animation rectangle and its presentation operations. */
typedef struct {
    uint32_t width, height, x, y;
    uint64_t duration_us;
    /** Exact source delay numerator. */
    uint32_t delay_numerator;
    /** Effective source delay denominator. */
    uint32_t delay_denominator;
    unsigned dispose, blend;
} FrameControl;

/** Owns the canvas, frame spool and inherited PNG palette/transparency declarations. */
typedef struct {
    unsigned char ihdr[13], palette[768], transparency[256];
    uint32_t palette_size, transparency_size;
    unsigned char *canvas, *rectangle;
    FILE *spool;
    VipsImage *color_source;
    FrameControl control;
    bool palette_seen, transparency_seen;
} ApngReader;

/** Reads one bounded chunk, checking its complete payload and CRC. */
static bool read_chunk(FILE *file, unsigned char type[4], unsigned char **data,
                       uint32_t *size, uint64_t *scanned)
{
    unsigned char number[4];
    if (fread(number, 1, 4, file) != 4) {
        return false;
    }
    *size = image_read_be32(number);
    *scanned += 12 + (uint64_t)*size;
    if (*size > APNG_MAX_CHUNK || *scanned > APNG_MAX_BYTES ||
        fread(type, 1, 4, file) != 4) {
        return false;
    }
    *data = g_try_malloc(*size ? *size : 1);
    if (!*data || fread(*data, 1, *size, file) != *size ||
        fread(number, 1, 4, file) != 4) {
        return false;
    }
    uLong crc = crc32(0, type, 4);
    return crc32(crc, *data, *size) == image_read_be32(number);
}

/** Writes a synthetic standalone PNG chunk for libpng rectangle decoding. */
static bool write_chunk(FILE *file, const char *type, const unsigned char *data, uint32_t size)
{
    unsigned char number[4], checksum[4];
    image_write_be32(number, size);
    uLong crc = crc32(0, (const Bytef *)type, 4);
    if (size) {
        crc = crc32(crc, data, size);
    }
    image_write_be32(checksum, (uint32_t)crc);
    return fwrite(number, 1, 4, file) == 4 && fwrite(type, 1, 4, file) == 4 &&
           (!size || fwrite(data, 1, size, file) == size) &&
           fwrite(checksum, 1, 4, file) == 4;
}

/** Validates a frame rectangle against the canvas, before any allocation. */
static bool parse_control(const unsigned char *data, ImageSequenceFrame *frame,
                          FrameControl *control)
{
    control->width = image_read_be32(data + 4);
    control->height = image_read_be32(data + 8);
    control->x = image_read_be32(data + 12);
    control->y = image_read_be32(data + 16);
    uint32_t numerator = ((uint32_t)data[20] << 8) | data[21];
    uint32_t denominator = ((uint32_t)data[22] << 8) | data[23];
    denominator = denominator ? denominator : 100;
    control->delay_numerator = numerator;
    control->delay_denominator = denominator;
    control->duration_us = ((uint64_t)numerator * 1000000 + denominator / 2) / denominator;
    control->dispose = data[24];
    control->blend = data[25];
    return control->width && control->height && control->x < frame->width &&
           control->y < frame->height && control->width <= frame->width - control->x &&
           control->height <= frame->height - control->y && control->dispose <= 2 &&
           control->blend <= 1;
}

/** Starts a private PNG spool inheriting the original sample format and palette. */
static bool start_rectangle(ApngReader *reader)
{
    static const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    unsigned char header[13];
    memcpy(header, reader->ihdr, sizeof(header));
    image_write_be32(header, reader->control.width);
    image_write_be32(header + 4, reader->control.height);
    reader->spool = tmpfile();
    return reader->spool && fwrite(signature, 1, 8, reader->spool) == 8 &&
           write_chunk(reader->spool, "IHDR", header, sizeof(header)) &&
           (!reader->palette_seen || write_chunk(reader->spool, "PLTE", reader->palette,
                                               reader->palette_size)) &&
           (!reader->transparency_seen || write_chunk(reader->spool, "tRNS",
               reader->transparency, reader->transparency_size));
}

/** Uses libpng filters, palette expansion and Adam7 passes without reducing 16-bit samples. */
static bool decode_rectangle(ApngReader *reader, unsigned depth)
{
    if (!write_chunk(reader->spool, "IEND", NULL, 0) || fflush(reader->spool) ||
        fseek(reader->spool, 0, SEEK_SET)) {
        return false;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    volatile bool ok = false;
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        goto done;
    }
    png_init_io(png, reader->spool);
    png_set_user_limits(png, APNG_MAX_EDGE, APNG_MAX_EDGE);
    png_set_chunk_malloc_max(png, 4 * 1024 * 1024);
    png_set_chunk_cache_max(png, 128);
    png_set_crc_action(png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
    png_read_info(png, info);
    int color = png_get_color_type(png, info);
    int sample_depth = png_get_bit_depth(png, info);
    if (color == PNG_COLOR_TYPE_PALETTE) {
        png_set_palette_to_rgb(png);
    }
    if (color == PNG_COLOR_TYPE_GRAY && sample_depth < 8) {
        png_set_expand_gray_1_2_4_to_8(png);
    }
    bool transparent = png_get_valid(png, info, PNG_INFO_tRNS) != 0;
    if (transparent) {
        png_set_tRNS_to_alpha(png);
    }
    if (color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    if (!(color & PNG_COLOR_MASK_ALPHA) && !transparent) {
        png_set_filler(png, depth == 16 ? 65535 : 255, PNG_FILLER_AFTER);
    }
    int passes = png_set_interlace_handling(png);
    png_read_update_info(png, info);
    size_t stride = (size_t)reader->control.width * 4 * (depth / 8);
    if (png_get_bit_depth(png, info) != depth || png_get_rowbytes(png, info) != stride) {
        goto done;
    }
    reader->rectangle = g_try_malloc0_n(reader->control.height, stride);
    if (!reader->rectangle) {
        goto done;
    }
    for (int pass = 0; pass < passes; pass++) {
        for (uint32_t y = 0; y < reader->control.height; y++) {
            png_read_row(png, reader->rectangle + y * stride, NULL);
        }
    }
    png_read_end(png, info);
    ok = true;
done:
    if (png) {
        png_destroy_read_struct(&png, &info, NULL);
    }
    return ok;
}

/** Loads a normalized sample from the big-endian canonical sequence raster. */
static double sample(const unsigned char *data, unsigned depth)
{
    return depth == 8 ? data[0] / 255.0 : ((unsigned)data[0] * 256 + data[1]) / 65535.0;
}

/** Stores one normalized straight-alpha or color sample at original precision. */
static void store_sample(unsigned char *data, unsigned depth, double value)
{
    unsigned code = (unsigned)lround(fmin(1, fmax(0, value)) * (depth == 8 ? 255 : 65535));
    data[0] = depth == 8 ? code : code >> 8;
    if (depth == 16) {
        data[1] = code;
    }
}

/** Converts one channel to linear light (PQ normalized to 10,000 nits, HLG scene light). */
static double decode_channel(double value, unsigned transfer)
{
    if (transfer == 16) {
        double p = pow(value, 32.0 / 2523);
        return pow(fmax(0, p - 3424.0 / 4096) / (2413.0 / 128 - 2392.0 / 128 * p),
                   16384.0 / 2610);
    }
    if (transfer == 18) {
        return value <= .5 ? value * value / 3 :
            (exp((value - .55991073) / .17883277) + .28466892) / 12;
    }
    return value <= .04045 ? value / 12.92 : pow((value + .055) / 1.055, 2.4);
}

/** Converts linear-light channels back to the original transfer without tone mapping. */
static double encode_channel(double value, unsigned transfer)
{
    if (transfer == 16) {
        double p = pow(value, 2610.0 / 16384);
        return pow((3424.0 / 4096 + 2413.0 / 128 * p) / (1 + 2392.0 / 128 * p),
                   2523.0 / 32);
    }
    if (transfer == 18) {
        return value <= 1.0 / 12 ? sqrt(3 * value) :
            .17883277 * log(12 * value - .28466892) + .55991073;
    }
    return value <= .0031308 ? value * 12.92 : 1.055 * pow(value, 1 / 2.4) - .055;
}

/** Blends straight-alpha samples in the declared linear-light color space. */
static void blend_over(unsigned char *dest, const unsigned char *src, unsigned depth,
                       unsigned transfer)
{
    unsigned bytes = depth / 8;
    double source_alpha = sample(src + 3 * bytes, depth);
    double dest_alpha = sample(dest + 3 * bytes, depth);
    if (source_alpha == 0) {
        return;
    }
    if (source_alpha == 1 || dest_alpha == 0) {
        memcpy(dest, src, 4 * bytes);
        return;
    }
    double background = dest_alpha * (1 - source_alpha);
    double alpha = source_alpha + background;
    double fg[3], bg[3];
    for (unsigned c = 0; c < 3; c++) {
        fg[c] = decode_channel(sample(src + c * bytes, depth), transfer);
        bg[c] = decode_channel(sample(dest + c * bytes, depth), transfer);
    }
    // HLG's reference-display OOTF is luminance-dependent, not a channel power.
    if (transfer == 18) {
        double fg_scale = pow(.2627 * fg[0] + .6780 * fg[1] + .0593 * fg[2], .2);
        double bg_scale = pow(.2627 * bg[0] + .6780 * bg[1] + .0593 * bg[2], .2);
        for (unsigned c = 0; c < 3; c++) {
            fg[c] *= fg_scale;
            bg[c] *= bg_scale;
        }
    }
    double mixed[3];
    for (unsigned c = 0; c < 3; c++) {
        mixed[c] = (source_alpha * fg[c] + background * bg[c]) / alpha;
    }
    if (transfer == 18) {
        double light = .2627 * mixed[0] + .6780 * mixed[1] + .0593 * mixed[2];
        double scale = light > 0 ? pow(light, -1.0 / 6) : 0;
        for (unsigned c = 0; c < 3; c++) {
            mixed[c] *= scale;
        }
    }
    for (unsigned c = 0; c < 3; c++) {
        store_sample(dest + c * bytes, depth, encode_channel(mixed[c], transfer));
    }
    store_sample(dest + 3 * bytes, depth, alpha);
}

/** Returns the composited storage size, independent of original PNG sample depth. */
static size_t canvas_pixel_size(const ImageSequenceFrame *frame)
{
    return frame->working_linear ? 4 * sizeof(float) : 4 * (frame->depth / 8);
}

/** Converts original rectangle samples to canonical linear RGB before any alpha blending. */
static bool convert_rectangle(ApngReader *reader, const ImageSequenceFrame *frame)
{
    unsigned component = frame->depth / 8;
    bool gray = reader->ihdr[9] == PNG_COLOR_TYPE_GRAY ||
        reader->ihdr[9] == PNG_COLOR_TYPE_GRAY_ALPHA;
    unsigned bands = gray ? 2 : 4;
    size_t pixels = (size_t)reader->control.width * reader->control.height;
    g_autofree unsigned char *samples = g_try_malloc_n(pixels, bands * component);
    if (!samples) {
        return false;
    }
    for (size_t i = 0; i < pixels; i++) {
        const unsigned char *source = reader->rectangle + i * 4 * component;
        unsigned char *target = samples + i * bands * component;
        for (unsigned c = 0; c < bands; c++) {
            unsigned channel = gray && c == 1 ? 3 : c;
            if (component == 1) {
                target[c] = source[channel];
            } else {
                guint16 value = ((guint16)source[2 * channel] << 8) | source[2 * channel + 1];
                memcpy(target + 2 * c, &value, sizeof(value));
            }
        }
    }
    g_autoptr(VipsImage) raw = vips_image_new_from_memory(samples, pixels * bands * component,
        reader->control.width, reader->control.height, bands,
        component == 2 ? VIPS_FORMAT_USHORT : VIPS_FORMAT_UCHAR);
    if (!raw) {
        return false;
    }
    raw->Type = gray ? (component == 2 ? VIPS_INTERPRETATION_GREY16 : VIPS_INTERPRETATION_B_W) :
        (component == 2 ? VIPS_INTERPRETATION_RGB16 : VIPS_INTERPRETATION_sRGB);
    const void *profile = NULL;
    size_t profile_size = 0;
    if (vips_image_get_typeof(reader->color_source, VIPS_META_ICC_NAME)) {
        if (vips_image_get_blob(reader->color_source, VIPS_META_ICC_NAME, &profile, &profile_size)) {
            return false;
        }
        vips_image_set_blob_copy(raw, VIPS_META_ICC_NAME, profile, profile_size);
    }
    const char *fields[] = {"majoris-image-transfer", "majoris-image-primaries",
        "majoris-image-icc-lut"};
    for (unsigned i = 0; i < G_N_ELEMENTS(fields); i++) {
        int value;
        if (vips_image_get_typeof(reader->color_source, fields[i])) {
            if (vips_image_get_int(reader->color_source, fields[i], &value)) {
                return false;
            }
            vips_image_set_int(raw, fields[i], value);
        }
    }
    g_autoptr(GError) error = NULL;
    g_autoptr(VipsImage) linear = image_codec_to_linear(raw, &error);
    size_t length = 0;
    g_autofree float *converted = linear ? vips_image_write_to_memory(linear, &length) : NULL;
    if (!converted || linear->Bands != 4 || linear->BandFmt != VIPS_FORMAT_FLOAT ||
        length != pixels * 4 * sizeof(float)) {
        return false;
    }
    // libvips returns GLib-owned memory, matching the rectangle ownership contract.
    g_free(reader->rectangle);
    reader->rectangle = (unsigned char *)g_steal_pointer(&converted);
    return true;
}

/** Blends one canonical straight-alpha pixel without clipping wide-gamut components. */
static void blend_linear(float *dest, const float *source)
{
    double foreground = source[3];
    if (foreground <= 0) {
        return;
    }
    double background = dest[3] * (1 - foreground);
    double alpha = foreground + background;
    for (unsigned c = 0; c < 3; c++) {
        dest[c] = (float)((foreground * source[c] + background * dest[c]) / alpha);
    }
    dest[3] = (float)alpha;
}

/** Opens the native source color declaration once for managed APNG composition. */
static bool prepare_color(ApngReader *reader, ImageSequenceFrame *frame, const char *path)
{
    if ((uint64_t)frame->width * frame->height > APNG_MAX_MANAGED_PIXELS) {
        return false;
    }
    reader->color_source = vips_image_new_from_file(path, NULL);
    g_autoptr(GError) error = NULL;
    if (!reader->color_source || !image_codec_annotate_png_hdr(reader->color_source, path, &error)) {
        return false;
    }
    int hdr = 0;
    if (vips_image_get_typeof(reader->color_source, "majoris-image-hdr") &&
        vips_image_get_int(reader->color_source, "majoris-image-hdr", &hdr)) {
        return false;
    }
    frame->source_hdr = hdr != 0;
    frame->working_linear = true;
    return true;
}

/** Copies a rectangle between the canvas and a contiguous backup buffer. */
static void transfer_rectangle(ApngReader *reader, const ImageSequenceFrame *frame,
                                unsigned char *backup, bool restore)
{
    const FrameControl *control = &reader->control;
    size_t pixel_size = canvas_pixel_size(frame);
    size_t stride = (size_t)frame->width * pixel_size;
    size_t row_size = (size_t)control->width * pixel_size;
    for (uint32_t y = 0; y < control->height; y++) {
        unsigned char *canvas = reader->canvas + (control->y + y) * stride +
                                (size_t)control->x * pixel_size;
        if (restore) {
            memcpy(canvas, backup + y * row_size, row_size);
        } else {
            memcpy(backup + y * row_size, canvas, row_size);
        }
    }
}

/** Composites a rectangle, visits the displayed frame, and advances disposal state. */
static bool finish_rectangle(ApngReader *reader, ImageSequenceFrame *frame, bool selected,
                             unsigned index, ImageSequenceVisitor visitor, void *context)
{
    bool ok = decode_rectangle(reader, frame->depth);
    fclose(reader->spool);
    reader->spool = NULL;
    if (!ok || (frame->working_linear && !convert_rectangle(reader, frame))) {
        return false;
    }
    FrameControl *control = &reader->control;
    size_t pixel_size = canvas_pixel_size(frame);
    size_t stride = (size_t)frame->width * pixel_size;
    size_t row_size = (size_t)control->width * pixel_size;
    unsigned char *backup = NULL;
    // Only a displayed PREVIOUS frame needs its original rectangle saved. A skipped
    // PREVIOUS frame has no effect on the next canvas and need not be composited.
    if (selected && visitor && control->dispose == 2) {
        backup = g_try_malloc(row_size * control->height);
        if (!backup) {
            return false;
        }
        transfer_rectangle(reader, frame, backup, false);
    }
    if (selected || control->dispose != 2) {
        for (uint32_t y = 0; y < control->height; y++) {
            unsigned char *dest = reader->canvas + (control->y + y) * stride +
                                  (size_t)control->x * pixel_size;
            const unsigned char *src = reader->rectangle + y * row_size;
            if (!selected && control->dispose == 1) {
                memset(dest, 0, row_size);
            } else if (!control->blend) {
                memcpy(dest, src, row_size);
            } else {
                for (uint32_t x = 0; x < control->width; x++) {
                    if (frame->working_linear) {
                        blend_linear((float *)(dest + x * pixel_size),
                            (const float *)(src + x * pixel_size));
                    } else {
                        blend_over(dest + x * pixel_size, src + x * pixel_size,
                                   frame->depth, frame->transfer);
                    }
                }
            }
        }
    }
    g_free(reader->rectangle);
    reader->rectangle = NULL;
    if (selected && visitor) {
        frame->pixels = reader->canvas;
        ok = visitor(frame, index, context);
        frame->pixels = NULL;
        if (backup) {
            transfer_rectangle(reader, frame, backup, true);
        } else if (control->dispose == 1) {
            for (uint32_t y = 0; y < control->height; y++) {
                memset(reader->canvas + (control->y + y) * stride +
                       (size_t)control->x * pixel_size, 0, row_size);
            }
        }
    }
    g_free(backup);
    return ok;
}

/** Reads the bounded pre-IDAT control area, even when it exceeds a MIME sniff prefix. */
int image_sequence_probe_apng(const char *path, ImageSequenceFrame *frame)
{
    memset(frame, 0, sizeof(*frame));
    FILE *file = fopen(path, "rb");
    if (!file) {
        return -1;
    }
    unsigned char signature[8], number[4], type[4], data[26];
    uint64_t scanned = 8;
    bool header = false, animated = false, first_control = false;
    int result = -1;
    frame->transfer = 13;
    if (fread(signature, 1, 8, file) != 8 || png_sig_cmp(signature, 0, 8)) {
        goto done;
    }
    while (fread(number, 1, 4, file) == 4 && fread(type, 1, 4, file) == 4) {
        uint32_t size = image_read_be32(number);
        if (!memcmp(type, "IDAT", 4)) {
            result = header ? (animated ? 1 : 0) : -1;
            break;
        }
        scanned += 12 + (uint64_t)size;
        if (scanned > APNG_MAX_BYTES || (!header && memcmp(type, "IHDR", 4))) {
            break;
        }
        if (!memcmp(type, "IHDR", 4) || !memcmp(type, "acTL", 4) ||
            !memcmp(type, "cICP", 4) || !memcmp(type, "fcTL", 4)) {
            if (size > sizeof(data) || fread(data, 1, size, file) != size ||
                fread(number, 1, 4, file) != 4 ||
                crc32(crc32(0, type, 4), data, size) != image_read_be32(number)) {
                break;
            }
            if (!memcmp(type, "IHDR", 4)) {
                if (header || size != 13) {
                    break;
                }
                header = true;
                frame->width = image_read_be32(data);
                frame->height = image_read_be32(data + 4);
            } else if (!memcmp(type, "acTL", 4)) {
                if (animated || size != 8) {
                    break;
                }
                frame->count = image_read_be32(data);
                frame->loops = image_read_be32(data + 4);
                if (!frame->count || frame->count > 100001 || frame->loops > 2147483647u) {
                    break;
                }
                animated = true;
            } else if (!memcmp(type, "cICP", 4)) {
                if (size != 4) {
                    break;
                }
                frame->transfer = data[1];
            } else {
                FrameControl control;
                if (!animated || first_control || size != 26 ||
                    !parse_control(data, frame, &control)) {
                    break;
                }
                frame->duration_us = control.duration_us;
                frame->delay_numerator = control.delay_numerator;
                frame->delay_denominator = control.delay_denominator;
                first_control = true;
            }
        } else if (!memcmp(type, "IEND", 4) || fseek(file, (long)size + 4, SEEK_CUR)) {
            break;
        }
    }
done:
    fclose(file);
    return result;
}

/** Traverses the validated source once, either retaining one frame or visiting a range. */
static bool read_range(const char *path, unsigned first, unsigned count,
                       ImageSequenceFrame *frame, ImageSequenceVisitor visitor, void *context)
{
    memset(frame, 0, sizeof(*frame));
    if (!count || first >= APNG_MAX_FRAMES || count > APNG_MAX_FRAMES - first) {
        return false;
    }
    unsigned end_index = first + count;
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    ApngReader reader = {0};
    unsigned char signature[8], type[4], *data = NULL;
    uint32_t size, current = 0, sequence = 0;
    uint64_t scanned = 8, timestamp = 0, work = 0;
    bool header = false, animation = false, idat = false, idat_closed = false;
    bool payload = false, default_frame = false, srgb = false, cicp = false;
    bool profile = false, icc = false, managed_cicp = false, descriptive_metadata = false, ok = false;
    frame->transfer = 13;
    if (fread(signature, 1, 8, file) != 8 || png_sig_cmp(signature, 0, 8)) {
        goto done;
    }
    while (read_chunk(file, type, &data, &size, &scanned)) {
        if (idat && memcmp(type, "IDAT", 4)) {
            idat_closed = true;
        }
        if (!memcmp(type, "IHDR", 4)) {
            if (header || size != 13 || scanned != 33 || data[10] || data[11] || data[12] > 1) {
                break;
            }
            memcpy(reader.ihdr, data, 13);
            frame->width = image_read_be32(data);
            frame->height = image_read_be32(data + 4);
            frame->depth = data[8] == 16 ? 16 : 8;
            if (!frame->width || !frame->height || frame->width > APNG_MAX_EDGE ||
                frame->height > APNG_MAX_EDGE ||
                (uint64_t)frame->width * frame->height > APNG_MAX_PIXELS) {
                break;
            }
            header = true;
        } else if (!header) {
            break;
        } else if (!memcmp(type, "acTL", 4)) {
            if (animation || idat || size != 8) {
                break;
            }
            frame->count = image_read_be32(data);
            frame->loops = image_read_be32(data + 4);
            if (!frame->count || frame->count > APNG_MAX_FRAMES || end_index > frame->count ||
                frame->loops > 65535) {
                break;
            }
            animation = true;
        } else if (!memcmp(type, "cICP", 4)) {
            if (idat || cicp || size != 4 || data[2] || data[3] != 1 ||
                (data[0] != 1 && data[0] != 9 && data[0] != 12) || data[1] == 0 ||
                (data[1] != 16 && data[1] != 18 &&
                 !isfinite(image_codec_sdr_transfer_decode(.5, data[1])))) {
                break;
            }
            cicp = true;
            frame->transfer = data[1];
            managed_cicp = !((data[0] == 1 && data[1] == 13) || (data[0] == 9 &&
                (data[1] == 16 || data[1] == 18) && frame->depth == 16));
        } else if (!memcmp(type, "sRGB", 4)) {
            if (idat || srgb || size != 1 || data[0] > 3) {
                break;
            }
            srgb = true;
        } else if (!memcmp(type, "iCCP", 4) || !memcmp(type, "gAMA", 4) ||
                   !memcmp(type, "cHRM", 4)) {
            profile = true;
            icc = icc || !memcmp(type, "iCCP", 4);
        } else if (!memcmp(type, "eXIf", 4) || !memcmp(type, "iTXt", 4) ||
                   !memcmp(type, "tEXt", 4) || !memcmp(type, "zTXt", 4)) {
            descriptive_metadata = true;
        } else if (!memcmp(type, "PLTE", 4)) {
            if (idat || reader.palette_seen || !size || size > 768 || size % 3) {
                break;
            }
            memcpy(reader.palette, data, size);
            reader.palette_seen = true;
            reader.palette_size = size;
        } else if (!memcmp(type, "tRNS", 4)) {
            if (idat || reader.transparency_seen || !size || size > 256) {
                break;
            }
            memcpy(reader.transparency, data, size);
            reader.transparency_seen = true;
            reader.transparency_size = size;
        } else if (!memcmp(type, "fcTL", 4) || !memcmp(type, "IEND", 4)) {
            bool end = !memcmp(type, "IEND", 4);
            if (!animation || (current && !payload) || (end && size)) {
                break;
            }
            if (reader.spool && !current) {
                bool poster_ok = decode_rectangle(&reader, frame->depth);
                fclose(reader.spool);
                reader.spool = NULL;
                g_free(reader.rectangle);
                reader.rectangle = NULL;
                if (!poster_ok) {
                    break;
                }
            } else if (reader.spool && !finish_rectangle(&reader, frame,
                current > first && current <= end_index, current - 1, visitor, context)) {
                break;
            }
            if (end) {
                ok = idat && current == frame->count && reader.canvas &&
                     fgetc(file) == EOF && !ferror(file);
                break;
            }
            if (size != 26 || current >= frame->count || image_read_be32(data) != sequence++ ||
                !parse_control(data, frame, &reader.control)) {
                break;
            }
            if (!current && !idat) {
                default_frame = true;
                if (reader.control.x || reader.control.y || reader.control.width != frame->width ||
                    reader.control.height != frame->height) {
                    break;
                }
            }
            work += (uint64_t)reader.control.width * reader.control.height;
            if (work > APNG_MAX_WORK) {
                break;
            }
            if (!current && reader.control.dispose == 2) {
                reader.control.dispose = 1;
            }
            if (current >= first && current < end_index) {
                frame->timestamp_us = timestamp;
                frame->duration_us = reader.control.duration_us;
                frame->delay_numerator = reader.control.delay_numerator;
                frame->delay_denominator = reader.control.delay_denominator;
            }
            timestamp += reader.control.duration_us;
            current++;
            payload = false;
        } else if (!memcmp(type, "IDAT", 4) || !memcmp(type, "fdAT", 4)) {
            bool first = !memcmp(type, "IDAT", 4);
            if (first) {
                if (idat_closed || !animation || current > 1 || (current && !default_frame)) {
                    break;
                }
                idat = true;
            } else if (!idat || !current || (default_frame && current == 1) ||
                       size < 4 || image_read_be32(data) != sequence++) {
                break;
            }
            if (!current && first) {
                // The default image is a poster, not animation frame zero.
                reader.control.width = frame->width;
                reader.control.height = frame->height;
                if ((!reader.spool && !start_rectangle(&reader)) ||
                    !write_chunk(reader.spool, "IDAT", data, size)) {
                    break;
                }
            } else if (current) {
                if (current <= end_index) {
                    // CICP takes precedence over fallback ICC/gamma declarations. Other
                    // profiled frames are converted to float before compositing.
                    bool managed = managed_cicp || (!cicp && (icc || (!srgb && profile)));
                    if (!reader.canvas) {
                        if ((managed && !prepare_color(&reader, frame, path)) ||
                            (!managed && frame->transfer == 13 && descriptive_metadata)) {
                            break;
                        }
                        reader.canvas = g_try_malloc0_n((size_t)frame->width * frame->height,
                                               canvas_pixel_size(frame));
                    }
                    if (!reader.canvas || (!reader.spool && !start_rectangle(&reader)) ||
                        !write_chunk(reader.spool, "IDAT", data + (first ? 0 : 4),
                                     size - (first ? 0 : 4))) {
                        break;
                    }
                }
                payload = true;
            }
        } else if (!(type[0] & 0x20)) {
            // An unknown critical chunk may change the interpretation of the samples.
            break;
        }
        g_free(data);
        data = NULL;
    }
done:
    if (reader.spool) {
        fclose(reader.spool);
    }
    fclose(file);
    g_free(data);
    g_free(reader.rectangle);
    g_clear_object(&reader.color_source);
    if (ok && !visitor) {
        frame->pixels = reader.canvas;
    } else {
        g_free(reader.canvas);
    }
    return ok;
}

/** Returns one owned composited frame using the existing random-access contract. */
bool image_sequence_read_apng_composited(const char *path, unsigned index,
                                        ImageSequenceFrame *frame)
{
    return read_range(path, index, 1, frame, NULL, NULL);
}

/** Visits an ascending range without rescanning or reconstructing earlier canvases. */
bool image_sequence_visit_apng(const char *path, unsigned first, unsigned count,
                               ImageSequenceVisitor visitor, void *context)
{
    ImageSequenceFrame frame;
    return visitor && read_range(path, first, count, &frame, visitor, context);
}
