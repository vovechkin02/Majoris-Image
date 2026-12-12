#include "binary-fields.h"
#include "sequence-writer.h"
#include "staged-input.h"
#include "tiff-metadata.h"
#include "tiff-compression.h"
#include "sequence-codecs.h"
#include "collection-writer.h"
#include "hdr-metadata.h"
#include "hdr-icc-metadata.h"
#include "hdr-transfer.h"
#include "heif-sequence-metadata.h"

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <glib.h>

#include <png.h>
#include <tiffio.h>
#include <zlib.h>

#ifdef IMAGE_CODEC_AVIF_SEQUENCE
#include <avif/avif.h>
#endif

#define MAX_FRAMES 128u
#define MAX_INCREMENTAL_FRAMES 1024u
#define MAX_INCREMENTAL_PIXELS 536870912u
#define MAX_INCREMENTAL_BYTES 536870912u
#define MAX_PIXELS 33554432u
#define MAX_EDGE 16383u
#define MAX_FRAME_BYTES 33554432u
#define MAX_STREAM_BYTES 134217728u
#define MAX_OUTPUT_BYTES 268435456u

/** Shares the normalized PNG raster contract with collection encoding. */
typedef CollectionRaster Raster;

/** Tracks exact record boundaries for libpng memory or file input. */
typedef struct {
    const unsigned char *data;
    size_t size;
    size_t position;
    FILE *file;
} PngInput;

/** Rejects zero, oversized, or aggregate-over-budget raster dimensions. */
static bool check_geometry(uint32_t width, uint32_t height, uint64_t *total, uint64_t limit)
{
    if (!width || !height || width > MAX_EDGE || height > MAX_EDGE ||
        (uint64_t)width * height > MAX_PIXELS || *total > limit ||
        (uint64_t)width * height > limit - *total) {
        return false;
    }
    *total += (uint64_t)width * height;
    return true;
}

/** Supplies bounded input to libpng, including short-read failure handling. */
static void read_png(png_structp png, png_bytep bytes, png_size_t length)
{
    PngInput *input = png_get_io_ptr(png);
    if (length > input->size - input->position) {
        png_error(png, "Truncated staged PNG");
    }
    if (input->file) {
        if (fread(bytes, 1, length, input->file) != length) {
            png_error(png, "Truncated staged PNG record");
        }
    } else {
        memcpy(bytes, input->data + input->position, length);
    }
    input->position += length;
}

/** Validates a unique staged Rec.2020 CICP declaration against the requested transfer. */
static bool staged_color_matches(const unsigned char *color, int transfer)
{
    return transfer != 13 && color[0] == 9 && color[1] == transfer &&
           color[2] == 0 && color[3] == 1;
}

/** Checks the explicit HDR declaration before decoding integer samples. */
static bool check_transfer(const unsigned char *data, size_t size, int transfer)
{
    bool found = false;
    for (size_t offset = 8; offset + 12 <= size;) {
        uint32_t length = image_read_be32(data + offset);
        if (length > size - offset - 12) {
            return false;
        }
        const unsigned char *type = data + offset + 4;
        if (!memcmp(type, "IDAT", 4)) {
            return transfer == 13 ? !found : transfer == 14 || found;
        }
        if (!memcmp(type, "cICP", 4)) {
            const unsigned char *color = type + 4;
            if (found || length != 4 || !staged_color_matches(color, transfer)) {
                return false;
            }
            found = true;
        }
        offset += (size_t)length + 12;
    }
    return false;
}

/** Checks the color declaration in a bounded file record, then rewinds to its start. */
static bool check_record_transfer(FILE *file, size_t size, int transfer)
{
    off_t start = ftello(file);
    unsigned char signature[8], type[4], color[4];
    bool found = false, ok = false;
    size_t offset = 8;
    if (start < 0 || size < 33 || fread(signature, 1, 8, file) != 8 ||
        png_sig_cmp(signature, 0, 8)) {
        return false;
    }
    while (offset + 12 <= size) {
        uint32_t length;
        if (!image_read_stream_be32(file, &length) || length > size - offset - 12 ||
            fread(type, 1, 4, file) != 4) {
            break;
        }
        if (!memcmp(type, "IDAT", 4)) {
            ok = transfer == 13 ? !found : transfer == 14 || found;
            break;
        }
        if (!memcmp(type, "cICP", 4)) {
            if (found || length != 4 || fread(color, 1, 4, file) != 4 ||
                !staged_color_matches(color, transfer) ||
                fseeko(file, 4, SEEK_CUR)) {
                break;
            }
            found = true;
        } else if (fseeko(file, (off_t)length + 4, SEEK_CUR)) {
            break;
        }
        offset += (size_t)length + 12;
    }
    return fseeko(file, start, SEEK_SET) == 0 && ok;
}

/** Validates normalized PNG geometry and configures unmodified RGBA scanlines. */
static size_t read_png_geometry(png_structp png, png_infop info, PngInput *input,
                                unsigned depth, int transfer, Raster *raster, uint64_t *total,
                                uint64_t limit)
{
    png_set_read_fn(png, input, read_png);
    png_set_user_limits(png, MAX_EDGE, MAX_EDGE);
    png_set_chunk_malloc_max(png, 4 * 1024 * 1024);
    png_set_chunk_cache_max(png, 128);
    png_set_crc_action(png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
    png_read_info(png, info);
    if (transfer == 14) {
        png_charp name;
        int compression;
        png_bytep profile;
        png_uint_32 size;
        if (!png_get_iCCP(png, info, &name, &compression, &profile, &size) ||
            !image_sequence_rec2020_profile_matches(profile, size)) {
            png_error(png, "Staged SDR pixels require the verified Rec.2020 ICC profile");
        }
    }
    raster->width = png_get_image_width(png, info);
    raster->height = png_get_image_height(png, info);
    raster->depth = png_get_bit_depth(png, info);
    int color = png_get_color_type(png, info);
    if (raster->depth != depth || (color != PNG_COLOR_TYPE_RGB &&
        color != PNG_COLOR_TYPE_RGB_ALPHA) || png_get_interlace_type(png, info) ||
        !check_geometry(raster->width, raster->height, total, limit)) {
        png_error(png, "Unexpected staged PNG geometry or sample type");
    }
    if (color == PNG_COLOR_TYPE_RGB) {
        png_set_filler(png, depth == 16 ? 65535 : 255, PNG_FILLER_AFTER);
    }
    png_read_update_info(png, info);
    size_t row_size = (size_t)raster->width * 4 * (depth / 8);
    if (png_get_rowbytes(png, info) != row_size) {
        png_error(png, "Unexpected staged PNG row layout");
    }
    return row_size;
}

/** Decodes a normalized RGB/RGBA PNG without applying gamma or reducing precision. */
static bool decode_png(const unsigned char *data, size_t size, unsigned depth,
                       int transfer, Raster *raster, uint64_t *total, uint64_t limit)
{
    if (size < 33 || png_sig_cmp(data, 0, 8) ||
        !check_transfer(data, size, transfer)) {
        return false;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!png) {
        return false;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, NULL, NULL);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        g_free(raster->pixels);
        raster->pixels = NULL;
        return false;
    }
    PngInput input = {.data = data, .size = size};
    size_t row_size = read_png_geometry(png, info, &input, depth, transfer, raster, total, limit);
    raster->pixels = g_try_malloc(row_size * raster->height);
    if (!raster->pixels) {
        png_error(png, "Sequence raster allocation failed");
    }
    for (uint32_t row = 0; row < raster->height; row++) {
        png_read_row(png, raster->pixels + row * row_size, NULL);
    }
    png_read_end(png, info);
    png_destroy_read_struct(&png, &info, NULL);
    if (input.position != input.size) {
        g_free(raster->pixels);
        raster->pixels = NULL;
        return false;
    }
    return true;
}

/** Decodes collection staging through the same normalized raster adapter. */
bool image_collection_decode_png(const unsigned char *data, size_t size, unsigned depth,
                                 int transfer, CollectionRaster *raster, uint64_t *total)
{
    // Normalized records are still PNGs; do not embed an animation as an independent image.
    for (size_t offset = 8; offset + 12 <= size;) {
        uint32_t length = image_read_be32(data + offset);
        if (length > size - offset - 12 || !memcmp(data + offset + 4, "acTL", 4) ||
            !memcmp(data + offset + 4, "fcTL", 4) || !memcmp(data + offset + 4, "fdAT", 4)) {
            return false;
        }
        offset += 12 + (size_t)length;
    }
    return decode_png(data, size, depth, transfer, raster, total, MAX_PIXELS);
}

/** Writes a PNG chunk with its CRC, checking each output operation. */
static bool write_chunk(FILE *file, const char *type, const unsigned char *data, uint32_t size)
{
    unsigned char length[4], checksum[4];
    image_write_be32(length, size);
    uLong crc = crc32(0, (const Bytef *)type, 4);
    if (size) {
        crc = crc32(crc, data, size);
    }
    image_write_be32(checksum, (uint32_t)crc);
    return fwrite(length, 1, 4, file) == 4 && fwrite(type, 1, 4, file) == 4 &&
           (!size || fwrite(data, 1, size, file) == size) &&
           fwrite(checksum, 1, 4, file) == 4;
}

/** Writes the APNG canvas, color declaration and animation control before frame data. */
static bool apng_begin(FILE *file, const Raster *raster, uint32_t count, uint32_t loops,
                       int transfer, const ImageHdrPngMetadata *metadata)
{
    const unsigned char signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    unsigned char header[13] = {0}, control[8];
    image_write_be32(header, raster->width);
    image_write_be32(header + 4, raster->height);
    header[8] = raster->depth;
    header[9] = PNG_COLOR_TYPE_RGB_ALPHA;
    image_write_be32(control, count);
    image_write_be32(control + 4, loops);
    const unsigned char srgb[] = {0};
    const unsigned char cicp[] = {9, (unsigned char)transfer, 0, 1};
    return fwrite(signature, 1, sizeof(signature), file) == sizeof(signature) &&
           write_chunk(file, "IHDR", header, sizeof(header)) &&
           (transfer == 13 ? write_chunk(file, "sRGB", srgb, sizeof(srgb)) :
            write_chunk(file, "cICP", cicp, sizeof(cicp))) &&
           (!metadata || !metadata->has_mdcv ||
            write_chunk(file, "mDCV", metadata->mdcv, sizeof(metadata->mdcv))) &&
           (!metadata || !metadata->has_clli ||
            write_chunk(file, "cLLI", metadata->clli, sizeof(metadata->clli))) &&
           write_chunk(file, "acTL", control, sizeof(control));
}

/** Reduces the millisecond duration to the exact APNG rational timebase. */
static bool apng_delay(uint32_t delay, uint16_t *numerator, uint16_t *denominator)
{
    uint32_t divisor = delay, remainder = 1000;
    while (remainder) {
        uint32_t next = divisor % remainder;
        divisor = remainder;
        remainder = next;
    }
    if (!delay || delay / divisor > UINT16_MAX) {
        return false;
    }
    *numerator = delay / divisor;
    *denominator = 1000 / divisor;
    return true;
}

/** Reads a bounded APNG staging header, distinguishing rational and millisecond records. */
static bool read_apng_stage_header(FILE *file, uint32_t maximum, uint32_t *count,
                                  uint32_t *loops, bool *rational)
{
    uint32_t magic;
    if (!file || !image_read_stream_be32(file, &magic)) {
        return false;
    }
    if (magic == 0x49415331) {
        *rational = false;
        return fseeko(file, 0, SEEK_SET) == 0 &&
               image_stage_read_header(file, maximum, true, count, loops);
    }
    *rational = true;
    return magic == 0x49415332 && image_read_stream_be32(file, count) &&
           *count >= 2 && *count <= maximum && image_read_stream_be32(file, loops) &&
           *loops <= 65535;
}

/** Converts a validated millisecond record or checks a packed APNG fraction. */
static bool normalize_apng_delay(uint32_t *delay, bool rational)
{
    if (rational) {
        return (*delay >> 16) != 0 && (*delay & UINT16_MAX) != 0;
    }
    uint16_t numerator, denominator;
    if (!apng_delay(*delay, &numerator, &denominator)) {
        return false;
    }
    *delay = ((uint32_t)numerator << 16) | denominator;
    return true;
}

/** Emits one complete frame using independent deflate data and SOURCE blending. */
static bool apng_frame(FILE *file, const Raster *raster, png_structp png,
                       unsigned char *scanline, z_stream *stream, uint32_t index,
                       uint32_t delay, uint32_t *sequence)
{
    uint16_t numerator = delay >> 16;
    uint16_t denominator = delay & UINT16_MAX;
    if (!numerator || !denominator) {
        return false;
    }
    unsigned char control[26] = {0};
    image_write_be32(control, (*sequence)++);
    image_write_be32(control + 4, raster->width);
    image_write_be32(control + 8, raster->height);
    control[20] = numerator >> 8;
    control[21] = numerator;
    control[22] = denominator >> 8;
    control[23] = denominator;
    if (!write_chunk(file, "fcTL", control, sizeof(control))) {
        return false;
    }
    unsigned char buffer[65536], filter = 0;
    size_t row_size = (size_t)raster->width * 4 * (raster->depth / 8);
    bool ok = true;
    for (uint32_t row = 0; row <= raster->height && ok; row++) {
        if (row < raster->height) {
            png_read_row(png, scanline, NULL);
        }
        int parts = row == raster->height ? 1 : 2;
        for (int part = 0; part < parts && ok; part++) {
            int flush = row == raster->height ? Z_FINISH : Z_NO_FLUSH;
            stream->next_in = part == 0 ? &filter : scanline;
            stream->avail_in = flush == Z_FINISH ? 0 : part == 0 ? 1 : (uInt)row_size;
            int status;
            do {
                stream->next_out = buffer + 4;
                stream->avail_out = sizeof(buffer) - 4;
                status = deflate(stream, flush);
                uint32_t length = (uint32_t)(sizeof(buffer) - 4 - stream->avail_out);
                if (status != Z_OK && status != Z_STREAM_END) {
                    ok = false;
                    break;
                }
                if (length) {
                    if (index) {
                        image_write_be32(buffer, (*sequence)++);
                        ok = write_chunk(file, "fdAT", buffer, length + 4);
                    } else {
                        ok = write_chunk(file, "IDAT", buffer + 4, length);
                    }
                }
            } while (ok && (stream->avail_in ||
                     (flush == Z_FINISH && status != Z_STREAM_END)));
        }
    }
    return ok;
}

/** Owns row and compressor storage across libpng's error recovery boundary. */
typedef struct {
    Raster raster;
    unsigned char *row;
    z_stream compressor;
    bool deflating;
} ApngRowState;

/** Reads one PNG scanline at a time and writes independent APNG frame data. */
static bool write_apng_png(FILE *output, FILE *record, size_t length,
                           unsigned depth, int transfer, uint32_t count, uint32_t loops,
                           uint32_t index, uint32_t delay, uint32_t *sequence, int level,
                           uint64_t *total, uint32_t *width, uint32_t *height,
                           const ImageHdrPngMetadata *metadata)
{
    if (!check_record_transfer(record, length, transfer)) {
        return false;
    }
    ApngRowState *state = g_try_malloc0_n(1, sizeof(*state));
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    volatile bool ok = false;
    if (!state || !png || !info || setjmp(png_jmpbuf(png))) {
        goto done;
    }
    PngInput input = {.size = length, .file = record};
    size_t row_size = read_png_geometry(png, info, &input, depth, transfer, &state->raster,
                                       total, MAX_INCREMENTAL_PIXELS);
    if (index == 0) {
        *width = state->raster.width;
        *height = state->raster.height;
        if (!apng_begin(output, &state->raster, count, loops, transfer, metadata)) {
            goto done;
        }
    }
    if (*width != state->raster.width || *height != state->raster.height) {
        goto done;
    }
    state->row = g_try_malloc(row_size);
    if (!state->row || deflateInit(&state->compressor, level) != Z_OK) {
        goto done;
    }
    state->deflating = true;
    if (!apng_frame(output, &state->raster, png, state->row, &state->compressor,
                    index, delay, sequence)) {
        goto done;
    }
    png_read_end(png, info);
    ok = input.position == input.size;
done:
    if (state) {
        if (state->deflating) {
            deflateEnd(&state->compressor);
        }
        g_free(state->row);
        g_free(state);
    }
    if (png) {
        png_destroy_read_struct(&png, &info, NULL);
    }
    return ok;
}

/** Reopens APNG and verifies CRCs, frame controls, sequence order, and color signaling. */
static bool verify_apng(const char *path, uint32_t width, uint32_t height, unsigned depth,
                        uint32_t count, uint32_t loops, const uint32_t *delays, int transfer,
                        const ImageHdrPngMetadata *metadata)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    unsigned char signature[8], type[4], data[65536];
    uint32_t length, checksum, frame = 0, sequence = 0;
    bool canvas = false, color = false, animation = false, payload = false, ok = false;
    bool mastering = false, content_light = false;
    if (fread(signature, 1, 8, file) != 8 || png_sig_cmp(signature, 0, 8)) {
        goto done;
    }
    while (image_read_stream_be32(file, &length) && length <= sizeof(data) &&
           fread(type, 1, 4, file) == 4 && fread(data, 1, length, file) == length &&
           image_read_stream_be32(file, &checksum)) {
        uLong crc = crc32(0, type, 4);
        if (crc32(crc, data, length) != checksum) {
            break;
        }
        if (!memcmp(type, "IHDR", 4)) {
            canvas = !canvas && length == 13 && image_read_be32(data) == width &&
                     image_read_be32(data + 4) == height && data[8] == depth && data[9] == 6;
        } else if (!memcmp(type, "sRGB", 4)) {
            color = transfer == 13 && length == 1;
        } else if (!memcmp(type, "cICP", 4)) {
            color = transfer != 13 && length == 4 && data[0] == 9 &&
                    data[1] == transfer && data[2] == 0 && data[3] == 1;
        } else if (!memcmp(type, "mDCV", 4)) {
            if (!metadata || !metadata->has_mdcv || mastering || !color || animation ||
                length != sizeof(metadata->mdcv) || memcmp(data, metadata->mdcv, length)) {
                break;
            }
            mastering = true;
        } else if (!memcmp(type, "cLLI", 4)) {
            if (!metadata || !metadata->has_clli || content_light || !color || animation ||
                length != sizeof(metadata->clli) || memcmp(data, metadata->clli, length)) {
                break;
            }
            content_light = true;
        } else if (!memcmp(type, "acTL", 4)) {
            animation = length == 8 && image_read_be32(data) == count &&
                        image_read_be32(data + 4) == loops;
        } else if (!memcmp(type, "fcTL", 4)) {
            if (length != 26 || frame >= count || (frame && !payload) ||
                image_read_be32(data) != sequence++ || image_read_be32(data + 4) != width ||
                image_read_be32(data + 8) != height || image_read_be32(data + 12) ||
                image_read_be32(data + 16) || data[24] || data[25]) {
                break;
            }
            uint32_t numerator = ((uint32_t)data[20] << 8) | data[21];
            uint32_t denominator = ((uint32_t)data[22] << 8) | data[23];
            if (numerator != delays[frame] >> 16 ||
                denominator != (delays[frame] & UINT16_MAX)) {
                break;
            }
            frame++;
            payload = false;
        } else if (!memcmp(type, "IDAT", 4)) {
            if (frame != 1 || !length) {
                break;
            }
            payload = true;
        } else if (!memcmp(type, "fdAT", 4)) {
            if (frame < 2 || length < 5 || image_read_be32(data) != sequence++) {
                break;
            }
            payload = true;
        } else if (!memcmp(type, "IEND", 4)) {
            ok = !length && canvas && color && animation && frame == count && payload &&
                 mastering == (metadata && metadata->has_mdcv) &&
                 content_light == (metadata && metadata->has_clli) &&
                 fgetc(file) == EOF && !ferror(file);
            break;
        } else {
            break;
        }
    }
done:
    fclose(file);
    return ok;
}

/** Checks the bounded ICC tag table for exactly one matching full-range RGB CICP tag. */
static bool tiff_hdr_profile(const unsigned char *profile, uint32_t size, int transfer)
{
    ImageHdrPngMetadata metadata;
    if (!image_hdr_icc_metadata_read(profile, size, &metadata)) {
        return false;
    }
    if (image_codec_hdr_gray_profile(profile, size) == transfer) {
        return true;
    }
    const uint32_t table_offset = 132;
    const uint32_t entry_size = 12;
    if (!profile || size < table_offset || image_read_be32(profile) != size ||
        memcmp(profile + 16, "RGB ", 4) || memcmp(profile + 36, "acsp", 4)) {
        return false;
    }
    uint32_t count = image_read_be32(profile + 128);
    if (count > (size - table_offset) / entry_size) {
        return false;
    }
    uint32_t table_end = table_offset + count * entry_size;
    bool found = false;
    for (uint32_t index = 0; index < count; index++) {
        const unsigned char *entry = profile + table_offset + index * entry_size;
        if (memcmp(entry, "cicp", 4)) {
            continue;
        }
        uint32_t offset = image_read_be32(entry + 4);
        uint32_t length = image_read_be32(entry + 8);
        if (found || length != 12 || offset < table_end || offset > size - length ||
            offset % 4 != 0) {
            return false;
        }
        const unsigned char expected[] = {'c', 'i', 'c', 'p', 0, 0, 0, 0,
                                          9, (unsigned char)transfer, 0, 1};
        if (memcmp(profile + offset, expected, sizeof(expected))) {
            return false;
        }
        found = true;
    }
    return found;
}

/** Identifies explicit sample layouts separately from ordinary compression names. */
static bool tiff_explicit_layout(const char *layout)
{
    return layout && (!strcmp(layout, "grayscale") || !strcmp(layout, "grayscale-alpha") ||
        !strcmp(layout, "planar") || !strcmp(layout, "tiled"));
}

/** Validates the staged or published TIFF directory's declared sample arrangement. */
static bool tiff_matches_layout(TIFF *file, const char *layout)
{
    uint16_t samples = 0, planar = 0, photo = 0;
    if (!TIFFGetFieldDefaulted(file, TIFFTAG_SAMPLESPERPIXEL, &samples) ||
        !TIFFGetFieldDefaulted(file, TIFFTAG_PLANARCONFIG, &planar) ||
        !TIFFGetField(file, TIFFTAG_PHOTOMETRIC, &photo)) {
        return false;
    }
    bool gray = layout && (!strcmp(layout, "grayscale") || !strcmp(layout, "grayscale-alpha"));
    bool separate = layout && !strcmp(layout, "planar");
    bool tiled = layout && !strcmp(layout, "tiled");
    if (gray) {
        if (photo != PHOTOMETRIC_MINISBLACK ||
            samples != (!strcmp(layout, "grayscale-alpha") ? 2 : 1)) {
            return false;
        }
    } else if (photo != PHOTOMETRIC_RGB || (samples != 3 && samples != 4)) {
        return false;
    }
    if (planar != (separate ? PLANARCONFIG_SEPARATE : PLANARCONFIG_CONTIG) ||
        !!TIFFIsTiled(file) != tiled) {
        return false;
    }
    if (layout) {
        uint16_t extra_count = 0, *extras = NULL;
        bool alpha = samples == 4 || (gray && samples == 2);
        bool have_extras = TIFFGetField(file, TIFFTAG_EXTRASAMPLES, &extra_count, &extras);
        if (alpha ? (!have_extras || extra_count != 1 || !extras ||
                     extras[0] != EXTRASAMPLE_UNASSALPHA) : (have_extras && extra_count != 0)) {
            return false;
        }
    }
    if (tiled) {
        uint32_t width = 0, height = 0;
        if (!TIFFGetField(file, TIFFTAG_TILEWIDTH, &width) ||
            !TIFFGetField(file, TIFFTAG_TILELENGTH, &height) || width != 64 || height != 64) {
            return false;
        }
    }
    return true;
}

/** Copies one normalized TIFF directory through bounded scanlines or tiles. */
static bool tiff_page(TIFF *output, FILE *source, size_t length,
                      int depth, int transfer, uint16_t compression, uint32_t index, uint32_t count,
                      uint64_t *total, uint32_t *page_width, uint32_t *page_height,
                      bool retain_metadata, uint32_t *metadata_crc, uint32_t *profile_crc,
                      const char *layout, const char *target)
{
    // The output is private worker-owned storage. Keep the unlinked page on the
    // same filesystem without requiring a globally named scratch directory.
    char temporary[PATH_MAX];
    int name_size = snprintf(temporary, sizeof(temporary), "%s.page-XXXXXX", target);
    if (name_size < 0 || (size_t)name_size >= sizeof(temporary)) {
        return false;
    }
    int fd = mkstemp(temporary);
    if (fd < 0) {
        return false;
    }
    if (unlink(temporary) != 0) {
        close(fd);
        return false;
    }
    unsigned char chunk[256 * 1024];
    while (length) {
        size_t count_bytes = length < sizeof(chunk) ? length : sizeof(chunk);
        if (fread(chunk, 1, count_bytes, source) != count_bytes) {
            close(fd);
            return false;
        }
        size_t written = 0;
        while (written < count_bytes) {
            ssize_t size = write(fd, chunk + written, count_bytes - written);
            if (size < 0 && errno == EINTR) {
                continue;
            }
            if (size <= 0) {
                close(fd);
                return false;
            }
            written += (size_t)size;
        }
        length -= count_bytes;
    }
    if (lseek(fd, 0, SEEK_SET) < 0) {
        close(fd);
        return false;
    }
    TIFF *input = TIFFFdOpen(fd, "staged-page", "r");
    if (!input) {
        close(fd);
        return false;
    }
    uint32_t width = 0, height = 0, profile_size = 0;
    uint16_t samples = 0, bits = 0, sample_format = 0, planar = 0, photo = 0;
    uint16_t orientation = 0, extra_count = 0, *extras = NULL;
    void *profile = NULL;
    unsigned char *row = NULL;
    bool ok = TIFFGetField(input, TIFFTAG_IMAGEWIDTH, &width) &&
              TIFFGetField(input, TIFFTAG_IMAGELENGTH, &height) &&
              TIFFGetFieldDefaulted(input, TIFFTAG_SAMPLESPERPIXEL, &samples) &&
              TIFFGetFieldDefaulted(input, TIFFTAG_BITSPERSAMPLE, &bits) &&
              TIFFGetFieldDefaulted(input, TIFFTAG_SAMPLEFORMAT, &sample_format) &&
              TIFFGetFieldDefaulted(input, TIFFTAG_PLANARCONFIG, &planar) &&
              TIFFGetField(input, TIFFTAG_PHOTOMETRIC, &photo) &&
              TIFFGetFieldDefaulted(input, TIFFTAG_ORIENTATION, &orientation) &&
              TIFFLastDirectory(input) && tiff_matches_layout(input, layout) && bits == depth &&
              (!layout || depth != 32 || (uint64_t)width * height <= 16ULL * 1024 * 1024) &&
              sample_format == (depth == 32 ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT) &&
              orientation == ORIENTATION_TOPLEFT &&
              check_geometry(width, height, total, MAX_INCREMENTAL_PIXELS);
    if (!ok) {
        goto done;
    }
    ok = TIFFGetField(input, TIFFTAG_ICCPROFILE, &profile_size, &profile) &&
         profile_size > 0 && profile_size <= 4 * 1024 * 1024 &&
         (transfer == 13 || tiff_hdr_profile(profile, profile_size, transfer));
    if (ok) {
        *profile_crc = (uint32_t)crc32(0, profile, profile_size);
    }
    bool alpha = samples == 4 || (photo == PHOTOMETRIC_MINISBLACK && samples == 2);
    if (alpha) {
        ok = ok && TIFFGetField(input, TIFFTAG_EXTRASAMPLES, &extra_count, &extras) &&
             extra_count == 1 && (extras[0] == EXTRASAMPLE_UNASSALPHA ||
                                 extras[0] == EXTRASAMPLE_ASSOCALPHA);
    }
    ok = ok && TIFFSetField(output, TIFFTAG_IMAGEWIDTH, width) &&
         TIFFSetField(output, TIFFTAG_IMAGELENGTH, height) &&
         TIFFSetField(output, TIFFTAG_SAMPLESPERPIXEL, samples) &&
         TIFFSetField(output, TIFFTAG_BITSPERSAMPLE, bits) &&
         TIFFSetField(output, TIFFTAG_SAMPLEFORMAT, sample_format) &&
         TIFFSetField(output, TIFFTAG_PLANARCONFIG, planar) &&
         TIFFSetField(output, TIFFTAG_PHOTOMETRIC, photo) &&
         TIFFSetField(output, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) &&
         TIFFSetField(output, TIFFTAG_COMPRESSION, compression) &&
         TIFFSetField(output, TIFFTAG_SUBFILETYPE, FILETYPE_PAGE) &&
         TIFFSetField(output, TIFFTAG_PAGENUMBER, (uint16_t)index, (uint16_t)count) &&
         TIFFSetField(output, TIFFTAG_ICCPROFILE, profile_size, profile);
    if (alpha) {
        ok = ok && TIFFSetField(output, TIFFTAG_EXTRASAMPLES, extra_count, extras);
    }
    ok = ok && image_tiff_copy_descriptive(input, output, retain_metadata) &&
         image_tiff_metadata_crc(output, metadata_crc);
    if (!ok) {
        goto done;
    }
    if (TIFFIsTiled(input)) {
        const uint32_t tile_edge = 64;
        size_t tile_size = (size_t)tile_edge * tile_edge * samples * (depth / 8);
        ok = TIFFSetField(output, TIFFTAG_TILEWIDTH, tile_edge) &&
            TIFFSetField(output, TIFFTAG_TILELENGTH, tile_edge) &&
            TIFFTileSize64(input) == tile_size && TIFFTileSize64(output) == tile_size;
        row = ok ? g_try_malloc(tile_size) : NULL;
        ok = row != NULL;
        for (uint32_t y = 0; y < height && ok; y += tile_edge) {
            for (uint32_t x = 0; x < width && ok; x += tile_edge) {
                ok = TIFFReadTile(input, row, x, y, 0, 0) == (tmsize_t)tile_size &&
                    TIFFWriteTile(output, row, x, y, 0, 0) >= 0;
            }
        }
    } else {
        unsigned planes = planar == PLANARCONFIG_SEPARATE ? samples : 1;
        size_t row_size = (size_t)width * (samples / planes) * (depth / 8);
        ok = TIFFSetField(output, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize(output, 0)) &&
            TIFFScanlineSize64(input) == row_size && TIFFScanlineSize64(output) == row_size;
        row = ok ? g_try_malloc(row_size) : NULL;
        ok = row != NULL;
        for (unsigned plane = 0; plane < planes && ok; plane++) {
            for (uint32_t y = 0; y < height && ok; y++) {
                ok = TIFFReadScanline(input, row, y, (uint16_t)plane) == 1 &&
                    TIFFWriteScanline(output, row, y, (uint16_t)plane) == 1;
            }
        }
    }
    ok = ok && TIFFWriteDirectory(output) == 1;
    if (ok) {
        *page_width = width;
        *page_height = height;
    }
done:
    g_free(row);
    TIFFClose(input);
    return ok;
}

/** Verifies the number, order and sample types of completed TIFF directories. */
static bool verify_tiff(const char *path, uint32_t count, int depth, int transfer,
                        const uint32_t *widths, const uint32_t *heights,
                        const uint32_t *metadata_crc, const uint32_t *profile_crc,
                        uint16_t compression, const char *layout)
{
    TIFF *file = TIFFOpen(path, "r");
    if (!file) {
        return false;
    }
    bool ok = true;
    uint32_t index = 0;
    do {
        uint16_t number = 0, total = 0, bits = 0, sample = 0, method = 0;
        uint32_t width = 0, height = 0, profile_size = 0;
        void *profile = NULL;
        ok = index < count && TIFFGetField(file, TIFFTAG_IMAGEWIDTH, &width) &&
             TIFFGetField(file, TIFFTAG_IMAGELENGTH, &height) &&
             width == widths[index] && height == heights[index] &&
             TIFFGetField(file, TIFFTAG_ICCPROFILE, &profile_size, &profile) &&
             profile_size > 0 && profile_size <= 4 * 1024 * 1024 &&
             (uint32_t)crc32(0, profile, profile_size) == profile_crc[index] &&
             (transfer == 13 || tiff_hdr_profile(profile, profile_size, transfer)) &&
             TIFFGetField(file, TIFFTAG_PAGENUMBER, &number, &total) &&
             number == index && total == count &&
             TIFFGetFieldDefaulted(file, TIFFTAG_COMPRESSION, &method) &&
             method == compression && tiff_matches_layout(file, layout) &&
             TIFFGetFieldDefaulted(file, TIFFTAG_BITSPERSAMPLE, &bits) && bits == depth &&
             TIFFGetFieldDefaulted(file, TIFFTAG_SAMPLEFORMAT, &sample) &&
             sample == (depth == 32 ? SAMPLEFORMAT_IEEEFP : SAMPLEFORMAT_UINT);
        uint32_t actual_crc = 0;
        ok = ok && image_tiff_metadata_crc(file, &actual_crc) &&
             actual_crc == metadata_crc[index];
        index++;
    } while (ok && TIFFReadDirectory(file));
    TIFFClose(file);
    return ok && index == count;
}

#ifdef IMAGE_CODEC_AVIF_SEQUENCE
/** Adds a quantized full-range RGB(A) frame with explicit color and alpha signaling. */
static bool avif_frame(avifEncoder *encoder, const Raster *raster, int depth,
                       int transfer, uint32_t delay, const ImageHdrPngMetadata *metadata)
{
    avifImage *image = avifImageCreate(raster->width, raster->height, depth,
                                      AVIF_PIXEL_FORMAT_YUV444);
    if (!image) {
        return false;
    }
    image->colorPrimaries = transfer == 13 ? AVIF_COLOR_PRIMARIES_BT709 :
                                          AVIF_COLOR_PRIMARIES_BT2020;
    image->transferCharacteristics = (avifTransferCharacteristics)transfer;
    image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_IDENTITY;
    image->yuvRange = AVIF_RANGE_FULL;
    if (metadata && metadata->has_clli) {
        image->clli.maxCLL = (uint16_t)(image_read_be32(metadata->clli) / 10000);
        image->clli.maxPALL = (uint16_t)(image_read_be32(metadata->clli + 4) / 10000);
    }
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, image);
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.depth = depth;
    bool ok = avifRGBImageAllocatePixels(&rgb) == AVIF_RESULT_OK;
    if (ok) {
        unsigned max = (1u << depth) - 1;
        for (uint32_t y = 0; y < raster->height; y++) {
            unsigned char *dest = rgb.pixels + (size_t)y * rgb.rowBytes;
            const unsigned char *source = raster->pixels +
                (size_t)y * raster->width * 4 * (raster->depth / 8);
            for (uint32_t x = 0; x < raster->width * 4; x++) {
                if (depth == 8) {
                    dest[x] = source[x];
                } else {
                    unsigned sample = ((unsigned)source[x * 2] << 8) | source[x * 2 + 1];
                    ((uint16_t *)dest)[x] = (uint16_t)((sample * max + 32767) / 65535);
                }
            }
        }
        ok = avifImageRGBToYUV(image, &rgb) == AVIF_RESULT_OK &&
             avifEncoderAddImage(encoder, image, delay, AVIF_ADD_IMAGE_FLAG_NONE) == AVIF_RESULT_OK;
        avifRGBImageFreePixels(&rgb);
    }
    avifImageDestroy(image);
    return ok;
}

/** Independently decodes the AVIF output and checks every frame's timing and signal. */
static bool verify_avif(const char *path, uint32_t width, uint32_t height, int depth,
                        int transfer, uint32_t count, uint32_t loops, const uint32_t *delays,
                        uint32_t timescale,
                        const ImageHdrPngMetadata *metadata)
{
    avifDecoder *decoder = avifDecoderCreate();
    if (!decoder) {
        return false;
    }
    decoder->maxThreads = 2;
    decoder->imageCountLimit = MAX_FRAMES;
    decoder->imageSizeLimit = MAX_PIXELS;
    decoder->imageDimensionLimit = MAX_EDGE;
    int repeats = loops ? (int)loops - 1 : AVIF_REPETITION_COUNT_INFINITE;
    bool ok = avifDecoderSetSource(decoder, AVIF_DECODER_SOURCE_TRACKS) == AVIF_RESULT_OK &&
              avifDecoderSetIOFile(decoder, path) == AVIF_RESULT_OK &&
              avifDecoderParse(decoder) == AVIF_RESULT_OK &&
              decoder->imageCount == (int)count && decoder->repetitionCount == repeats;
    for (uint32_t index = 0; index < count && ok; index++) {
        ok = avifDecoderNextImage(decoder) == AVIF_RESULT_OK &&
             decoder->image->width == width && decoder->image->height == height &&
             decoder->image->depth == (uint32_t)depth &&
             decoder->image->colorPrimaries == (transfer == 13 ? AVIF_COLOR_PRIMARIES_BT709 :
                 AVIF_COLOR_PRIMARIES_BT2020) &&
             decoder->image->transferCharacteristics == transfer &&
             decoder->image->yuvRange == AVIF_RANGE_FULL &&
             (!metadata || (decoder->image->clli.maxCLL == image_read_be32(metadata->clli) / 10000 &&
                            decoder->image->clli.maxPALL == image_read_be32(metadata->clli + 4) / 10000)) &&
             decoder->imageTiming.timescale > 0 &&
             decoder->imageTiming.durationInTimescales <= UINT64_MAX / timescale &&
             decoder->imageTiming.timescale <= UINT64_MAX / delays[index] &&
             decoder->imageTiming.durationInTimescales * timescale ==
                 decoder->imageTiming.timescale * delays[index];
    }
    avifDecoderDestroy(decoder);
    return ok;
}
#endif

/** Checks actual codec availability without pretending a reduced build supports AVIF. */
bool image_sequence_writer_available(const char *format)
{
    if (!strcmp(format, "png") || !strcmp(format, "tiff")) {
        return true;
    }
#ifdef IMAGE_CODEC_JXL_SEQUENCE
    if (!strcmp(format, "jxl")) {
        return true;
    }
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    if (!strcmp(format, "heif")) {
        return image_heif_sequence_available();
    }
#endif
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    return !strcmp(format, "avif") &&
           avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_ENCODE) &&
           avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_DECODE);
#else
    return false;
#endif
}

/** Retains only identical, valid mastering metadata from normalized HDR records. */
static bool retain_record_mastering(FILE *input, size_t length, int transfer,
                                    ImageHdrPngMetadata *metadata)
{
    ImageHdrPngMetadata frame;
    if (!image_codec_hdr_png_metadata_record(input, length, &frame) || !frame.has_cicp ||
        frame.cicp[0] != 9 || frame.cicp[1] != transfer || frame.cicp[2] ||
        frame.cicp[3] != 1 || !frame.has_mdcv ||
        !image_codec_hdr_valid_mastering(frame.mdcv)) {
        return false;
    }
    if (metadata->has_mdcv) {
        return !memcmp(metadata->mdcv, frame.mdcv, sizeof(frame.mdcv));
    }
    memcpy(metadata->mdcv, frame.mdcv, sizeof(frame.mdcv));
    metadata->has_mdcv = true;
    return true;
}

/** Measures the quantized RGB samples that are delivered to the sequence codec. */
static bool measure_frame(const Raster *raster, int depth, int transfer,
    ImageHdrPngMetadata *metadata)
{
    int cll, fall;
    uint8_t unused[24];
    if (raster->depth != 16 || !image_hdr_light_measure_rgba16(raster->pixels,
        (size_t)raster->width * raster->height, depth, transfer, &cll, &fall) ||
        !image_codec_hdr_metadata_pack("none", 0, 0, cll, fall, unused, metadata->clli)) {
        return false;
    }
    metadata->has_clli = cll != 0;
    return true;
}

/** Validates optional static metadata on an ordinary normalized HDR staging record. */
static bool read_automatic_metadata(FILE *input, uint32_t length, int transfer,
                                    ImageHdrPngMetadata *frame)
{
    const uint8_t color[] = {9, (uint8_t)transfer, 0, 1};
    return image_codec_hdr_png_metadata_record(input, length, frame) && frame->has_cicp &&
        !memcmp(frame->cicp, color, sizeof(color)) &&
        (!frame->has_mdcv || image_codec_hdr_valid_mastering(frame->mdcv)) &&
        (!frame->has_clli || image_codec_hdr_valid_content_light(frame->clli));
}

/** Finds mastering common to every APNG frame and whether light measurement is warranted. */
static bool inspect_apng_metadata(FILE *input, uint32_t count, int transfer,
                                 ImageHdrPngMetadata *metadata, bool *measure)
{
    off_t start = ftello(input);
    uint64_t bytes = 12;
    bool ok = start >= 0, common = true;
    *measure = false;
    for (uint32_t index = 0; ok && index < count; index++) {
        uint32_t delay, length;
        ImageHdrPngMetadata frame = {0};
        ok = image_stage_read_record(input, true, 8, MAX_FRAME_BYTES, MAX_INCREMENTAL_BYTES,
                                     &bytes, &delay, &length) &&
             read_automatic_metadata(input, length, transfer, &frame);
        if (ok) {
            *measure |= frame.has_clli;
            if (index == 0 && frame.has_mdcv) {
                memcpy(metadata->mdcv, frame.mdcv, sizeof(frame.mdcv));
            }
            common = common && frame.has_mdcv &&
                !memcmp(metadata->mdcv, frame.mdcv, sizeof(frame.mdcv));
            ok = fseeko(input, (off_t)length, SEEK_CUR) == 0;
        }
    }
    metadata->has_mdcv = common;
    // The ordinary encoding pass still checks each complete payload and the final EOF.
    return start >= 0 && fseeko(input, start, SEEK_SET) == 0 && ok;
}

/** Measures every staged APNG frame before its sequence-wide header is committed. */
static bool measure_apng(FILE *input, unsigned count, int transfer,
    ImageHdrPngMetadata *metadata)
{
    off_t start = ftello(input);
    if (start < 0) {
        return false;
    }
    uint64_t bytes = 12, total_pixels = 0;
    int maximum = 0, average = 0;
    for (unsigned i = 0; i < count; i++) {
        uint32_t delay, length;
        if (!image_stage_read_record(input, true, 8, MAX_FRAME_BYTES,
                                     MAX_INCREMENTAL_BYTES, &bytes, &delay, &length)) {
            return false;
        }
        unsigned char *record = g_try_malloc(length);
        Raster raster = {0};
        uint64_t pixels = 0;
        ImageHdrPngMetadata frame = {0};
        bool ok = record && fread(record, 1, length, input) == length &&
            decode_png(record, length, 16, transfer, &raster, &pixels, MAX_PIXELS) &&
            (total_pixels += pixels) <= MAX_INCREMENTAL_PIXELS &&
            measure_frame(&raster, 16, transfer, &frame);
        g_free(record);
        g_free(raster.pixels);
        if (!ok) {
            return false;
        }
        int cll = image_read_be32(frame.clli) / 10000;
        int fall = image_read_be32(frame.clli + 4) / 10000;
        if (cll > maximum) {
            maximum = cll;
        }
        if (fall > average) {
            average = fall;
        }
    }
    uint8_t unused[24];
    metadata->has_clli = maximum != 0;
    return fgetc(input) == EOF && !ferror(input) && !fseeko(input, start, SEEK_SET) &&
        image_codec_hdr_metadata_pack("none", 0, 0, maximum, average, unused, metadata->clli);
}

/** Resolves the ordinary PNG Deflate setting without accepting arbitrary numeric tokens. */
static int png_compression_level(const char *compression)
{
    if (!compression) {
        return -1;
    }
    if (!strcmp(compression, "none")) {
        return 0;
    }
    if (!strcmp(compression, "deflate")) {
        return 6;
    }
    if (strlen(compression) == 9 && !strncmp(compression, "deflate-", 8) &&
        compression[8] >= '1' && compression[8] <= '9') {
        return compression[8] - '0';
    }
    return -1;
}

/** Encodes one bounded sequence, rejecting incomplete or inconsistent staged frames. */
static bool write_sequence(const char *source, const char *target, const char *format,
                           int depth, int transfer, int quality, bool lossless,
                           const char *compression, bool retain_metadata,
                           const ImageHdrPngMetadata *metadata, bool retain_mastering, bool measure,
                           bool automatic_hdr)
{
    bool apng = !strcmp(format, "png"), tiff = !strcmp(format, "tiff");
    bool jxl = !strcmp(format, "jxl"), heif = !strcmp(format, "heif");
    bool avif = !strcmp(format, "avif");
    bool independent = (automatic_hdr && (heif || avif)) ||
        (metadata && (heif || (avif && (metadata->has_mdcv || retain_mastering || measure))));
#if defined(IMAGE_CODEC_HEIF_SEQUENCE) || defined(IMAGE_CODEC_AVIF_SEQUENCE)
    bool any_optional = false;
#endif
    const char *tiff_layout = tiff && tiff_explicit_layout(compression) ? compression : NULL;
    uint16_t tiff_method = tiff ?
        image_tiff_compression_from_name(tiff_layout ? "deflate" : compression) : 0;
    if ((automatic_hdr && ((transfer != 16 && transfer != 18) ||
        (!apng && !heif && !avif) || retain_metadata || metadata || retain_mastering || measure)) ||
        (tiff_layout && retain_metadata) || (tiff && !tiff_method) ||
        (apng && png_compression_level(compression) < 0) || !image_sequence_writer_available(format) ||
        (retain_metadata && !tiff) ||
        (metadata && ((transfer == 13 || transfer == 14) || (!apng && !avif && !heif))) ||
        (measure && ((!independent && !apng) || transfer == 13 || transfer == 14)) ||
        (retain_mastering && ((!apng && !heif && !avif) || transfer == 13 || transfer == 14)) ||
        (retain_mastering && metadata && metadata->has_mdcv) ||
        quality < 1 || quality > 100 ||
        !(transfer == 13 || transfer == 14 || transfer == 16 || transfer == 18) ||
        (tiff && transfer == 14) ||
        ((apng || jxl) && !(depth == 8 || depth == 16)) || ((transfer == 16 || transfer == 18) && depth == 8) ||
        (tiff && (!(depth == 8 || depth == 16 || depth == 32) ||
            (transfer != 13 && (depth != 16 || retain_metadata)))) ||
        (!apng && !tiff && !jxl && !(depth == 8 || depth == 10 || depth == 12)) ||
        (heif && lossless)) {
        return false;
    }
    ImageHdrPngMetadata retained = {0};
    if ((retain_mastering || measure || automatic_hdr) && apng) {
        if (metadata) {
            retained = *metadata;
        }
        metadata = &retained;
    }
    FILE *input = fopen(source, "rb"), *output = NULL;
    TIFF *pages = NULL;
#ifdef IMAGE_CODEC_JXL_SEQUENCE
    JxlSequenceWriter *jxl_writer = NULL;
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    HeifSequenceWriter *heif_writer = NULL;

#endif
#if defined(IMAGE_CODEC_HEIF_SEQUENCE) || defined(IMAGE_CODEC_AVIF_SEQUENCE)
    ImageHdrPngMetadata sample_frames[MAX_FRAMES] = {0};
#endif
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    avifEncoder *encoder = NULL;
    avifRWData encoded = AVIF_DATA_EMPTY;
#else
    (void)lossless;
#endif
    uint32_t count = 0, loops, width = 0, height = 0, sequence = 0;
    uint32_t delays[MAX_INCREMENTAL_FRAMES] = {0};
    uint32_t widths[MAX_INCREMENTAL_FRAMES] = {0}, heights[MAX_INCREMENTAL_FRAMES] = {0};
    uint32_t metadata_crc[MAX_INCREMENTAL_FRAMES] = {0};
    uint32_t profile_crc[MAX_INCREMENTAL_FRAMES] = {0};
    uint64_t total_pixels = 0, total_bytes = 12;
    // Only APNG and TIFF release each completed raster and write directly to disk.
    // AVIF, JPEG XL and HEIF may retain codec state until final assembly.
    uint32_t frame_limit = apng || tiff ? MAX_INCREMENTAL_FRAMES : MAX_FRAMES;
    uint64_t byte_limit = apng || tiff ? MAX_INCREMENTAL_BYTES : MAX_STREAM_BYTES;
    bool rational = false, fraction = false;
    uint32_t timescale = 1000;
    bool ok;
    if (jxl || heif || avif) {
        uint32_t magic;
        ok = input && image_read_stream_be32(input, &magic);
        if (ok && magic == 0x49415333) {
            fraction = true;
            ok = image_read_stream_be32(input, &count) && count >= 2 && count <= frame_limit &&
                image_read_stream_be32(input, &loops) && loops <= 65535 &&
                image_stage_read_timebase(input, count, MAX_FRAME_BYTES, byte_limit,
                                          &timescale, delays);
        } else if (ok) {
            ok = fseek(input, 0, SEEK_SET) == 0 &&
                image_stage_read_header(input, frame_limit, true, &count, &loops);
        }
    } else {
        ok = apng ? read_apng_stage_header(input, frame_limit, &count, &loops, &rational) :
            image_stage_read_header(input, frame_limit, !tiff, &count, &loops);
    }
    if (!ok) {
        goto done;
    }
    if (apng) {
        if (automatic_hdr && !inspect_apng_metadata(input, count, transfer, &retained, &measure)) {
            ok = false;
            goto done;
        }
        if (measure && !measure_apng(input, count, transfer, &retained)) {
            ok = false;
            goto done;
        }
        output = fopen(target, "wb");
        ok = output != NULL;
    } else if (tiff) {
        pages = TIFFOpen(target, "w");
        ok = pages != NULL;
    } else if (!jxl && !heif) {
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
        encoder = avifEncoderCreate();
        ok = encoder != NULL;
        if (ok) {
            encoder->maxThreads = 2;
            encoder->speed = 6;
            encoder->timescale = timescale;
            encoder->repetitionCount = loops ? (int)loops - 1 : AVIF_REPETITION_COUNT_INFINITE;
            encoder->quality = lossless ? 100 : quality;
            encoder->qualityAlpha = 100;
            if (independent) {
                encoder->keyframeInterval = 1;
            }
        }
#else
        ok = false;
#endif
    }
    for (uint32_t index = 0; index < count && ok; index++) {
        uint32_t length;
        if (fraction) {
            uint32_t numerator, denominator;
            ok = image_stage_read_fraction(input, MAX_FRAME_BYTES, byte_limit, &total_bytes,
                                          &numerator, &denominator, &length) &&
                (uint64_t)numerator * timescale == (uint64_t)delays[index] * denominator;
        } else {
            ok = image_stage_read_record(input, !tiff, 8, MAX_FRAME_BYTES, byte_limit,
                                         &total_bytes, &delays[index], &length);
        }
        if (!ok) {
            ok = false;
            break;
        }
        if (tiff) {
            ok = tiff_page(pages, input, length, depth, transfer, tiff_method, index, count,
                           &total_pixels, &widths[index], &heights[index], retain_metadata,
                           &metadata_crc[index], &profile_crc[index], tiff_layout, target);
        } else if (apng) {
            ok = normalize_apng_delay(&delays[index], rational) &&
                (!retain_mastering || retain_record_mastering(input, length, transfer,
                                                                 &retained)) &&
                write_apng_png(output, input, length, depth, transfer, count, loops,
                                index, delays[index], &sequence,
                                png_compression_level(compression),
                                &total_pixels, &width, &height, metadata);
        } else {
#if defined(IMAGE_CODEC_HEIF_SEQUENCE) || defined(IMAGE_CODEC_AVIF_SEQUENCE)
            if (independent) {
                if (automatic_hdr) {
                    ok = read_automatic_metadata(input, length, transfer, &sample_frames[index]);
                } else {
                    ok = image_codec_hdr_png_metadata_record(input, length, &sample_frames[index]) &&
                        image_codec_hdr_match_item_metadata(&sample_frames[index], metadata,
                            transfer, retain_mastering);
                }
            }
#endif
            unsigned char *bytes = g_try_malloc(length);
            ok = ok && bytes && fread(bytes, 1, length, input) == length;
            if (ok) {
#if defined(IMAGE_CODEC_AVIF_SEQUENCE) || defined(IMAGE_CODEC_JXL_SEQUENCE) || \
    defined(IMAGE_CODEC_HEIF_SEQUENCE)
                Raster raster = {0};
                ok = decode_png(bytes, length, depth == 8 ? 8 : 16, transfer,
                                &raster, &total_pixels, MAX_PIXELS);
                if (ok && index == 0) {
                    width = raster.width;
                    height = raster.height;
                }
                ok = ok && raster.width == width && raster.height == height;
#if defined(IMAGE_CODEC_HEIF_SEQUENCE) || defined(IMAGE_CODEC_AVIF_SEQUENCE)
                if (ok && independent && (measure ||
                    (automatic_hdr && sample_frames[index].has_clli))) {
                    ok = measure_frame(&raster, depth, transfer, &sample_frames[index]);
                }
                if (ok && independent && automatic_hdr) {
                    any_optional |= sample_frames[index].has_mdcv || sample_frames[index].has_clli;
                }
#endif
                if (ok && jxl) {
#ifdef IMAGE_CODEC_JXL_SEQUENCE
                    if (!jxl_writer) {
                        jxl_writer = image_jxl_sequence_create(width, height, depth, transfer,
                            loops, quality, lossless, timescale);
                    }
                    ok = jxl_writer && image_jxl_sequence_add(jxl_writer, raster.pixels,
                                                              delays[index]);
#else
                    ok = false;
#endif
                } else if (ok && heif) {
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
                    if (!heif_writer) {
                        heif_writer = image_heif_sequence_create(width, height, depth, transfer,
                                                                 loops, quality, timescale);
                    }
                    ok = heif_writer && image_heif_sequence_add(heif_writer, raster.pixels,
                                                                delays[index]);
#else
                    ok = false;
#endif
                } else if (ok) {
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
                    ok = avif_frame(encoder, &raster, depth, transfer, delays[index],
                        independent ? NULL : metadata);
#else
                    ok = false;
#endif
                }
                g_free(raster.pixels);
#else
                ok = false;
#endif
            }
            g_free(bytes);
        }
        if (ok && (apng || tiff)) {
            // Flush and check the actual output length between frames/pages.
            if (apng) {
                off_t position = ftello(output);
                ok = position >= 0 && (uint64_t)position <= MAX_OUTPUT_BYTES;
            } else {
                struct stat status;
                ok = TIFFFlush(pages) && fstat(TIFFFileno(pages), &status) == 0 &&
                     status.st_size >= 0 && (uint64_t)status.st_size <= MAX_OUTPUT_BYTES;
            }
        }
    }
    ok = ok && fgetc(input) == EOF && !ferror(input);
    if (ok && apng) {
        ok = write_chunk(output, "IEND", NULL, 0);
    }
    if (output) {
        ok = fclose(output) == 0 && ok;
        output = NULL;
    }
    if (pages) {
        ok = TIFFFlush(pages) && ok;
        TIFFClose(pages);
        pages = NULL;
    }
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    if (ok && encoder) {
        ok = avifEncoderFinish(encoder, &encoded) == AVIF_RESULT_OK &&
             encoded.size <= MAX_OUTPUT_BYTES;
        if (ok) {
            output = fopen(target, "wb");
            ok = output && fwrite(encoded.data, 1, encoded.size, output) == encoded.size;
            if (output) {
                ok = fclose(output) == 0 && ok;
                output = NULL;
            }
        }
    }
    if (ok && avif && independent && (!automatic_hdr || any_optional)) {
        ok = image_sequence_avif_hdr_available() &&
            image_heif_sequence_metadata_write(target, count, sample_frames, NULL);
        for (unsigned i = 0; ok && i < count; i++) {
            ImageHdrPngMetadata actual = {0};
            const ImageHdrPngMetadata *expected = &sample_frames[i];
            ok = image_heif_sequence_metadata_read(target, count, i, &actual) &&
                actual.has_mdcv == expected->has_mdcv && actual.has_clli == expected->has_clli &&
                (!actual.has_mdcv || !memcmp(actual.mdcv, expected->mdcv, sizeof(actual.mdcv))) &&
                (!actual.has_clli || !memcmp(actual.clli, expected->clli, sizeof(actual.clli)));
        }
    }
#endif
#ifdef IMAGE_CODEC_JXL_SEQUENCE
    if (ok && jxl) {
        ok = jxl_writer && image_jxl_sequence_finish(jxl_writer, target, count, delays);
    }
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    if (ok && heif) {
        ok = heif_writer && image_heif_sequence_finish(heif_writer, target, count, delays,
            (metadata || (automatic_hdr && any_optional)) ? sample_frames : NULL);
    }
#endif
    if (ok) {
        struct stat status;
        ok = stat(target, &status) == 0 && status.st_size > 0 &&
             (uint64_t)status.st_size <= MAX_OUTPUT_BYTES;
    }
    if (ok) {
        if (apng) {
            ok = verify_apng(target, width, height, depth, count, loops, delays, transfer,
                             metadata);
        } else if (tiff) {
            ok = verify_tiff(target, count, depth, transfer, widths, heights, metadata_crc,
                             profile_crc, tiff_method, tiff_layout);
        } else if (!jxl && !heif) {
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
            ok = verify_avif(target, width, height, depth, transfer, count, loops, delays,
                timescale, independent ? NULL : metadata);
#endif
        }
    }
done:
    if (input) {
        fclose(input);
    }
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    if (encoder) {
        avifEncoderDestroy(encoder);
    }
    avifRWDataFree(&encoded);
#endif
#ifdef IMAGE_CODEC_JXL_SEQUENCE
    image_jxl_sequence_free(jxl_writer);
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    image_heif_sequence_free(heif_writer);
#endif
    if (!ok) {
        unlink(target);
    }
    return ok;
}

/** Automatically preserves only verified source-derived optional sequence metadata. */
bool image_sequence_write_automatic_hdr(const char *source, const char *target,
    const char *format, int depth, int transfer, int quality, bool lossless,
    const char *compression)
{
    return write_sequence(source, target, format, depth, transfer, quality, lossless,
                          compression, false, NULL, false, false, true);
}

/** Preserves the existing sequence writer with optional TIFF descriptive metadata. */
bool image_sequence_write_metadata(const char *source, const char *target, const char *format,
                                   int depth, int transfer, int quality, bool lossless,
                                   const char *compression, bool retain_metadata)
{
    return write_sequence(source, target, format, depth, transfer, quality, lossless,
                          compression, retain_metadata, NULL, false, false, false);
}

/** Writes caller-supplied sequence-wide mastering and content-light metadata. */
bool image_sequence_write_apng_hdr(const char *source, const char *target, int transfer,
                                   const char *compression, const char *display,
                                   double minimum, double maximum, int cll, int fall)
{
    ImageHdrPngMetadata metadata = {0};
    bool measure = cll == -1 && fall == -1;
    if (measure) {
        cll = fall = 0;
    }
    if ((transfer != 16 && transfer != 18) || !compression ||
        png_compression_level(compression) < 0) {
        return false;
    }
    if (!image_codec_hdr_metadata_pack(display, minimum, maximum, cll, fall,
                                       metadata.mdcv, metadata.clli)) {
        return false;
    }
    metadata.has_mdcv = strcmp(display, "none") != 0;
    metadata.has_clli = cll != 0;
    return write_sequence(source, target, "png", 16, transfer, 100, false,
                          compression, false, &metadata, false, measure, false);
}

/** Checks the opt-in qualification gate and actual AVIF codec availability. */
bool image_sequence_avif_hdr_available(void)
{
#if defined(IMAGE_CODEC_AVIF_SEQUENCE) && defined(IMAGE_CODEC_AVIF_SEQUENCE_STATIC_HDR)
    return image_sequence_writer_available("avif");
#else
    return false;
#endif
}

/** Writes verified sequence-wide AVIF content-light values, never source measurements. */
bool image_sequence_write_avif_hdr(const char *source, const char *target, int depth,
                                   int transfer, int quality, int cll, int fall)
{
    ImageHdrPngMetadata metadata = {0};
    if (!image_sequence_avif_hdr_available() ||
        (transfer != 16 && transfer != 18) || (depth != 10 && depth != 12) ||
        !image_codec_hdr_metadata_pack("none", 0, 0, cll, fall, metadata.mdcv, metadata.clli)) {
        return false;
    }
    metadata.has_clli = cll != 0;
    return write_sequence(source, target, "avif", depth, transfer, quality, false,
                          "deflate", false, &metadata, false, false, false);
}

/** Writes explicit or independently retained mastering metadata for each AVIF sample. */
bool image_sequence_write_avif_frames_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, bool retain_mastering)
{
    ImageHdrPngMetadata metadata = {0};
    bool measure = cll == -1 && fall == -1;
    if (measure) {
        cll = fall = 0;
    }
    if (!image_sequence_avif_hdr_available() || (transfer != 16 && transfer != 18) || (depth != 10 && depth != 12) ||
        !image_codec_hdr_metadata_pack(display, minimum, maximum, cll, fall,
            metadata.mdcv, metadata.clli)) {
        return false;
    }
    metadata.has_mdcv = strcmp(display, "none") != 0;
    metadata.has_clli = cll != 0;
    return write_sequence(source, target, "avif", depth, transfer, quality, false,
        "deflate", false, &metadata, retain_mastering, measure, false);
}

/** Writes explicit or independently retained mastering metadata for each HEIF sample. */
bool image_sequence_write_heif_hdr(const char *source, const char *target, int depth,
    int transfer, int quality, const char *display, double minimum, double maximum,
    int cll, int fall, bool retain_mastering)
{
    ImageHdrPngMetadata metadata = {0};
    bool measure = cll == -1 && fall == -1;
    if (measure) {
        cll = fall = 0;
    }
    if ((transfer != 16 && transfer != 18) || (depth != 10 && depth != 12) ||
        !image_codec_hdr_metadata_pack(display, minimum, maximum, cll, fall,
            metadata.mdcv, metadata.clli)) {
        return false;
    }
    metadata.has_mdcv = strcmp(display, "none") != 0;
    metadata.has_clli = cll != 0;
    return write_sequence(source, target, "heif", depth, transfer, quality, false,
        "deflate", false, &metadata, retain_mastering, measure, false);
}

/** Assembles HDR APNG retaining exact mastering bytes, never source content-light values. */
bool image_sequence_write_apng_retaining_mastering(const char *source, const char *target,
                                                    int transfer, const char *compression,
                                                    int cll, int fall)
{
    ImageHdrPngMetadata metadata = {0};
    bool measure = cll == -1 && fall == -1;
    if (measure) {
        cll = fall = 0;
    }
    if ((transfer != 16 && transfer != 18) || !compression ||
        png_compression_level(compression) < 0 ||
        !image_codec_hdr_metadata_pack("none", 0, 0, cll, fall, metadata.mdcv, metadata.clli)) {
        return false;
    }
    metadata.has_clli = cll != 0;
    return write_sequence(source, target, "png", 16, transfer, 100, false,
                          compression, false, &metadata, true, measure, false);
}

/** Preserves the original sequence writer contract with descriptive metadata removed. */
bool image_sequence_write(const char *source, const char *target, const char *format,
                          int depth, int transfer, int quality, bool lossless,
                          const char *compression)
{
    return image_sequence_write_metadata(source, target, format, depth, transfer, quality,
                                         lossless, compression, false);
}

/** Reads the bounded full-canvas RGBA APNG profile produced by this writer.
 * Other layouts use the bounded native rectangle reader or the managed fallback.
 */
bool image_sequence_read_apng(const char *path, unsigned index, ImageSequenceFrame *frame)
{
    memset(frame, 0, sizeof(*frame));
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    unsigned char signature[8], type[4], data[65536];
    uint32_t length, checksum, current = 0, sequence = 0;
    uint64_t total = 0, scanned = 8, timestamp = 0;
    bool canvas = false, color = false, animation = false, payload = false, ok = false;
    bool inflating = false, complete = false;
    bool mastering = false, content_light = false;
    z_stream stream = {0};
    size_t row_size = 0, raw_size = 0;
    if (fread(signature, 1, 8, file) != 8 || png_sig_cmp(signature, 0, 8)) {
        goto done;
    }
    while (image_read_stream_be32(file, &length) && length <= sizeof(data) &&
           (scanned += 12 + (uint64_t)length) <= MAX_OUTPUT_BYTES &&
           fread(type, 1, 4, file) == 4 && fread(data, 1, length, file) == length &&
           image_read_stream_be32(file, &checksum)) {
        uLong crc = crc32(0, type, 4);
        if (crc32(crc, data, length) != checksum) {
            break;
        }
        if (!memcmp(type, "IHDR", 4)) {
            if (canvas || length != 13 || data[9] != 6 || data[10] || data[11] || data[12] ||
                !(data[8] == 8 || data[8] == 16)) {
                break;
            }
            frame->width = image_read_be32(data);
            frame->height = image_read_be32(data + 4);
            frame->depth = data[8];
            canvas = check_geometry(frame->width, frame->height, &total, MAX_PIXELS);
            if (!canvas) {
                break;
            }
            row_size = (size_t)frame->width * 4 * (frame->depth / 8);
            raw_size = (row_size + 1) * frame->height;
        } else if (!memcmp(type, "sRGB", 4)) {
            if (!canvas || color || animation || length != 1 || data[0] > 3) {
                break;
            }
            color = true;
            frame->transfer = 13;
        } else if (!memcmp(type, "cICP", 4)) {
            if (!canvas || color || animation || length != 4 || data[0] != 9 ||
                !(data[1] == 14 || data[1] == 16 || data[1] == 18) || data[2] || data[3] != 1 ||
                (data[1] != 14 && frame->depth != 16)) {
                break;
            }
            color = true;
            frame->transfer = data[1];
        } else if (!memcmp(type, "mDCV", 4)) {
            if (!color || (frame->transfer == 13 || frame->transfer == 14) || animation || mastering || length != 24 ||
                !image_codec_hdr_valid_mastering(data)) {
                break;
            }
            mastering = true;
        } else if (!memcmp(type, "cLLI", 4)) {
            if (!color || (frame->transfer == 13 || frame->transfer == 14) || animation || content_light || length != 8 ||
                !image_codec_hdr_valid_content_light(data)) {
                break;
            }
            content_light = true;
        } else if (!memcmp(type, "acTL", 4)) {
            if (!canvas || !color || animation || length != 8) {
                break;
            }
            frame->count = image_read_be32(data);
            frame->loops = image_read_be32(data + 4);
            if (frame->count < 2 || frame->count > MAX_INCREMENTAL_FRAMES || index >= frame->count ||
                frame->loops > 65535 || total * frame->count > MAX_INCREMENTAL_PIXELS) {
                break;
            }
            animation = true;
        } else if (!memcmp(type, "fcTL", 4)) {
            if (!animation || length != 26 || current >= frame->count ||
                (current && !payload) || (inflating && !complete) ||
                image_read_be32(data) != sequence++ || image_read_be32(data + 4) != frame->width ||
                image_read_be32(data + 8) != frame->height || image_read_be32(data + 12) ||
                image_read_be32(data + 16) || data[24] || data[25]) {
                break;
            }
            uint32_t numerator = ((uint32_t)data[20] << 8) | data[21];
            uint32_t denominator = ((uint32_t)data[22] << 8) | data[23];
            denominator = denominator ? denominator : 100;
            uint64_t duration = ((uint64_t)numerator * 1000000 + denominator / 2) / denominator;
            if (!duration) {
                break;
            }
            if (current == index) {
                frame->timestamp_us = timestamp;
                frame->duration_us = duration;
                frame->delay_numerator = numerator;
                frame->delay_denominator = denominator;
                frame->pixels = g_try_malloc(raw_size + 1);
                if (!frame->pixels || inflateInit(&stream) != Z_OK) {
                    break;
                }
                inflating = true;
                stream.next_out = frame->pixels;
                stream.avail_out = (uInt)(raw_size + 1);
            }
            timestamp += duration;
            current++;
            payload = false;
        } else if (!memcmp(type, "IDAT", 4) || !memcmp(type, "fdAT", 4)) {
            bool first = !memcmp(type, "IDAT", 4);
            if ((first && (current != 1 || !length)) || (!first &&
                (current < 2 || length < 5 || image_read_be32(data) != sequence++))) {
                break;
            }
            payload = true;
            if (current == index + 1) {
                if (!inflating || complete) {
                    break;
                }
                stream.next_in = data + (first ? 0 : 4);
                stream.avail_in = length - (first ? 0 : 4);
                int status = inflate(&stream, Z_NO_FLUSH);
                if ((status != Z_OK && status != Z_STREAM_END) || stream.avail_in ||
                    stream.total_out > raw_size) {
                    break;
                }
                if (status == Z_STREAM_END) {
                    complete = stream.total_out == raw_size;
                    if (!complete) {
                        break;
                    }
                }
            }
        } else if (!memcmp(type, "IEND", 4)) {
            ok = !length && canvas && color && animation && current == frame->count &&
                 payload && complete && fgetc(file) == EOF && !ferror(file);
            break;
        } else {
            // Do not reinterpret arbitrary metadata, filters, or delta-frame APNGs.
            break;
        }
    }
    if (ok) {
        for (unsigned y = 0; y < frame->height; y++) {
            unsigned char *row = frame->pixels + (size_t)y * (row_size + 1);
            if (row[0]) {
                ok = false;
                break;
            }
            memmove(frame->pixels + y * row_size, row + 1, row_size);
        }
    }
done:
    if (inflating) {
        inflateEnd(&stream);
    }
    fclose(file);
    if (!ok) {
        g_free(frame->pixels);
        frame->pixels = NULL;
    }
    return ok;
}
