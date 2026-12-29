#include <math.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gif_lib.h>
#include <jpeglib.h>
#include <png.h>
#include <tiffio.h>
#include <webp/decode.h>
#include <webp/demux.h>
#include <zlib.h>

#include "decode-private.h"
#include "encoded-input.h"

/** Cursor over immutable, bounded encoded input. */
typedef struct Input {
    /** Borrowed encoded content. */
    const unsigned char *data;
    /** Total accessible byte count. */
    size_t size;
    /** Current bounded read position. */
    size_t offset;
} Input;

/** Reads a four-byte big-endian unsigned field. */
static uint32_t
read_be32(const unsigned char *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
           ((uint32_t)data[2] << 8) | data[3];
}

/** Reads a four-byte little-endian unsigned field. */
static uint32_t
read_le32(const unsigned char *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

/** Reads a two-byte field in the specified byte order. */
static uint16_t
read_u16(const unsigned char *data, int little)
{
    return little ? (uint16_t)(data[0] | (data[1] << 8)) :
                    (uint16_t)((data[0] << 8) | data[1]);
}

/** Stores a protocol field in little-endian byte order. */
static void
write_le32(unsigned char *data, uint32_t value)
{
    for (unsigned int index = 0; index < 4; index++) {
        data[index] = (unsigned char)(value >> (8U * index));
    }
}

/** Returns the next bounded span, or null without advancing on truncation. */
static const unsigned char *
take(Input *input, size_t count)
{
    if (input->offset > input->size || count > input->size - input->offset) {
        return NULL;
    }
    const unsigned char *result = input->data + input->offset;
    input->offset += count;
    return result;
}

/** Resolves the requested presentation without exposing unbounded collections. */
int
select_image(Image *image, uint32_t count, uint32_t default_index)
{
    if (count > MAX_IMAGES) {
        return STATUS_LIMIT;
    }
    image->count = count;
    image->selected = image->requested == DEFAULT_IMAGE ? default_index : image->requested;
    return count && image->selected < count ? 0 : STATUS_INVALID;
}

/** Validates nonzero dimensions against the common side limit and a selected pixel budget. */
static int
check_pixel_limit(uint32_t width, uint32_t height, uint64_t limit)
{
    if (!width || !height) {
        return STATUS_INVALID;
    }
    return width > MAX_DIMENSION || height > MAX_DIMENSION ||
        (uint64_t)width * height > limit ? STATUS_LIMIT : 0;
}

/** Checks geometry before allocating any decoded pixel storage. */
int
check_dimensions(uint32_t width, uint32_t height)
{
    return check_pixel_limit(width, height, MAX_PIXELS);
}

/** Allows larger integer still rasters without expanding the response byte budget. */
int
check_raster_dimensions(uint32_t width, uint32_t height, int allow_large)
{
    return check_pixel_limit(width, height, allow_large ? MAX_LARGE_RASTER_PIXELS : MAX_PIXELS);
}

/** Allows a complete RGBA8 SDR raster to use the existing response byte budget. */
static int
check_sdr8_dimensions(uint32_t width, uint32_t height)
{
    return check_pixel_limit(width, height, MAX_SDR8_PIXELS);
}

/** Checks the final pixel representation against the shared host and worker limits. */
static int
check_image_layout(const Image *image, uint32_t width, uint32_t height, uint32_t storage_depth)
{
    if (storage_depth != 8 && storage_depth != 16 && storage_depth != 32) {
        return STATUS_INVALID;
    }
    int large = image->count == 1 && storage_depth != 32 &&
        (image->format == FORMAT_JPEG || image->format == FORMAT_PNG ||
         image->format == FORMAT_WEBP || image->format == FORMAT_QOI ||
         image->format == FORMAT_GIF ||
         image->format == FORMAT_TIFF || image->format == FORMAT_AVIF ||
         image->format == FORMAT_HEIF || image->format == FORMAT_JXL ||
         image->format == FORMAT_BMP || image->format == FORMAT_TGA ||
         image->format == FORMAT_JP2 || image->format == FORMAT_J2K ||
         image->format == FORMAT_PSD || image->format == FORMAT_PSB ||
         image->format == FORMAT_PCX || image->format == FORMAT_XBM ||
         image->format == FORMAT_XPM || image->format == FORMAT_WBMP ||
         image->format == FORMAT_PBM || image->format == FORMAT_PGM ||
         image->format == FORMAT_PAM ||
         image->format == FORMAT_DDS || image->format == FORMAT_KTX ||
         image->format == FORMAT_KTX2 || image->format == FORMAT_ASTC);
    // Only simple byte-oriented readers may use the full RGBA8 payload ceiling.
    int full_sdr8 = large && storage_depth == 8 && !image->hdr &&
        (image->format == FORMAT_JPEG || image->format == FORMAT_PNG ||
         image->format == FORMAT_QOI);
    int status = image->format == FORMAT_RAW ? check_raw_dimensions(width, height) :
        full_sdr8 ? check_sdr8_dimensions(width, height) :
        check_raster_dimensions(width, height, large);
    if (status == 0 && (uint64_t)width * height * (storage_depth / 2) > MAX_PIXELS * 16ULL) {
        return STATUS_LIMIT;
    }
    return status;
}

/** Allocates precisely one validated image, retaining source sample depth. */
int
allocate_image(Image *image, uint32_t width, uint32_t height, uint32_t depth,
               uint32_t storage_depth, uint32_t alpha)
{
    int status = check_image_layout(image, width, height, storage_depth);
    if (status != 0) {
        return status;
    }
    image->width = width;
    image->height = height;
    image->depth = depth;
    image->storage_depth = storage_depth;
    image->alpha = alpha;
    image->pixels = calloc((size_t)width * height, storage_depth / 8 * 4);
    return image->pixels == NULL ? STATUS_LIMIT : 0;
}

/** Extracts orientation from the first bounded TIFF IFD in an EXIF block. */
unsigned int
exif_orientation(const unsigned char *data, size_t size)
{
    if (size < 8) {
        return 0;
    }
    int little = memcmp(data, "II", 2) == 0;
    if ((!little && memcmp(data, "MM", 2) != 0) || read_u16(data + 2, little) != 42) {
        return 0;
    }
    uint32_t offset = little ? read_le32(data + 4) : read_be32(data + 4);
    if (offset > size - 2) {
        return 0;
    }
    uint16_t count = read_u16(data + offset, little);
    if (count > (size - offset - 2) / 12) {
        return 0;
    }
    for (uint16_t index = 0; index < count; index++) {
        const unsigned char *entry = data + offset + 2 + index * 12;
        if (read_u16(entry, little) == 274) {
            uint32_t items = little ? read_le32(entry + 4) : read_be32(entry + 4);
            if (read_u16(entry + 2, little) != 3 || items != 1) {
                return 0;
            }
            return read_u16(entry + 8, little);
        }
    }
    return 1;
}

/** Reads PNG bytes without allowing libpng to read past the input span. */
static void
png_read_input(png_structp png, png_bytep buffer, png_size_t count)
{
    Input *input = png_get_io_ptr(png);
    const unsigned char *data = take(input, count);
    if (data == NULL) {
        png_error(png, "Truncated PNG");
        return;
    }
    memcpy(buffer, data, count);
}

/** Checks the entire PNG envelope and refuses deferred color and sequence features. */
static int
inspect_png(const unsigned char *data, size_t size, unsigned int *orientation, Image *image, int *icc, double xy[8])
{
    if (size < 33 || read_be32(data + 8) != 13 || memcmp(data + 12, "IHDR", 4)) {
        return STATUS_INVALID;
    }
    int seen_data = 0;
    int srgb = 0;
    int chromaticity_compatible = 1;
    uint32_t source_gamma = 0;
    for (size_t offset = 8; offset < size;) {
        if (size - offset < 12) {
            return STATUS_INVALID;
        }
        uint32_t length = read_be32(data + offset);
        const unsigned char *type = data + offset + 4;
        const unsigned char *value = type + 4;
        if (length > size - offset - 12) {
            return STATUS_INVALID;
        }
        size_t next = offset + 12 + length;
        if (crc32(0, type, length + 4) != read_be32(data + next - 4)) {
            return STATUS_INVALID;
        }
        if (memcmp(type, "IDAT", 4) == 0) {
            seen_data = 1;
        } else if (memcmp(type, "IEND", 4) == 0) {
            if (length != 0 || !seen_data || next != size) {
                return STATUS_INVALID;
            }
            if (image->transfer || *icc || srgb || chromaticity_compatible) {
                xy[0] = 0;
            }
            // Common PNG sRGB approximation; other declared powers are normalized.
            image->gamma = !image->transfer && !*icc && !srgb && source_gamma &&
                (source_gamma != 45455 || xy[0] != 0) ?
                source_gamma / 100000.0 : 0.0;
            return 0;
        } else if (memcmp(type, "iCCP", 4) == 0) {
            if (*icc || seen_data || length < 4) {
                return STATUS_INVALID;
            }
            *icc = 1;
        } else if (memcmp(type, "acTL", 4) == 0 || memcmp(type, "fcTL", 4) == 0 ||
                   memcmp(type, "fdAT", 4) == 0) {
            return STATUS_UNSUPPORTED;
        } else if (memcmp(type, "sRGB", 4) == 0) {
            if (length != 1 || value[0] > 3 || seen_data || srgb) {
                return STATUS_INVALID;
            }
            srgb = 1;
        } else if (memcmp(type, "gAMA", 4) == 0) {
            if (length != 4 || seen_data || source_gamma || !read_be32(value)) {
                return STATUS_INVALID;
            }
            source_gamma = read_be32(value);
        } else if (memcmp(type, "cHRM", 4) == 0) {
            const uint32_t primaries[] = {31270, 32900, 64000, 33000, 30000, 60000, 15000, 6000};
            if (length != 32 || seen_data) {
                return STATUS_INVALID;
            }
            for (size_t index = 0; index < 8; index++) {
                xy[index] = read_be32(value + index * 4) / 100000.0;
                if (read_be32(value + index * 4) != primaries[index]) {
                    chromaticity_compatible = 0;
                }
            }
        } else if (memcmp(type, "cICP", 4) == 0) {
            if (length != 4 || seen_data || image->transfer || value[2] != 0 || value[3] != 1) {
                return STATUS_INVALID;
            }
            int status = set_color(image, value[0], value[1]);
            if (status != 0) {
                return status;
            }
        } else if (memcmp(type, "mDCv", 4) == 0 || memcmp(type, "cLLi", 4) == 0) {
            int mastering = memcmp(type, "mDCv", 4) == 0;
            if (length != (mastering ? 24U : 8U) || seen_data) {
                return STATUS_INVALID;
            }
            if (mastering) {
                image->mastering_max = read_be32(value + 16);
                image->mastering_min = read_be32(value + 20);
            } else {
                image->max_cll = read_be32(value);
                image->max_fall = read_be32(value + 4);
            }
        } else if (memcmp(type, "eXIf", 4) == 0) {
            *orientation = exif_orientation(value, length);
            if (*orientation < 1 || *orientation > 8) {
                return STATUS_INVALID;
            }
        } else if (memcmp(type, "IHDR", 4) == 0 && offset != 8) {
            return STATUS_INVALID;
        }
        offset = next;
    }
    return STATUS_INVALID;
}

/** Expands standard PNG color types while preserving integer sample precision. */
int
decode_png(const unsigned char *data, size_t size, Image *image)
{
    unsigned int orientation = 1;
    int icc = 0;
    double xy[8] = {0};
    int status = inspect_png(data, size, &orientation, image, &icc, xy);
    if (status != 0) {
        return status;
    }
    volatile unsigned int applied_orientation = orientation;
    volatile int applied_icc = icc;
    // ICC and custom chromaticities can expand to float.
    int large = image->format == FORMAT_PNG && image->count == 1 && xy[0] == 0 &&
        (!icc || !image->transfer);
    status = large && !image->hdr && data[24] <= 8 ?
        check_sdr8_dimensions(read_be32(data + 16), read_be32(data + 20)) :
        check_raster_dimensions(read_be32(data + 16), read_be32(data + 20), large);
    if (status != 0) {
        return status;
    }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) {
        return STATUS_LIMIT;
    }
    png_infop info = png_create_info_struct(png);
    if (info == NULL) {
        png_destroy_read_struct(&png, NULL, NULL);
        return STATUS_LIMIT;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        return STATUS_INVALID;
    }
    Input input = {data, size, 0};
    png_set_read_fn(png, &input, png_read_input);
    png_set_user_limits(png, MAX_DIMENSION, MAX_DIMENSION);
    png_set_crc_action(png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
    png_set_chunk_malloc_max(png, MAX_ICC_BYTES);
    png_read_info(png, info);
    uint32_t width = png_get_image_width(png, info);
    uint32_t height = png_get_image_height(png, info);
    int depth = png_get_bit_depth(png, info);
    int color = png_get_color_type(png, info);
    int alpha = (color & PNG_COLOR_MASK_ALPHA) != 0 || png_get_valid(png, info, PNG_INFO_tRNS);
    if (applied_icc && (uint64_t)width * height > MAX_PIXELS) {
        png_charp name = NULL;
        int compression = 0;
        png_bytep profile = NULL;
        png_uint_32 length = 0;
        if (!png_get_iCCP(png, info, &name, &compression, &profile, &length)) {
            png_destroy_read_struct(&png, &info, NULL);
            return STATUS_INVALID;
        }
        if (!icc_is_srgb(profile, length)) {
            png_destroy_read_struct(&png, &info, NULL);
            return STATUS_LIMIT;
        }
        // The integer samples already have the exact destination encoding.
        applied_icc = 0;
    }
    status = allocate_image(image, width, height, depth, depth == 16 ? 16 : 8, alpha != 0);
    if (status == 0) {
        if (color == PNG_COLOR_TYPE_PALETTE) {
            png_set_palette_to_rgb(png);
        }
        if (color == PNG_COLOR_TYPE_GRAY && depth < 8) {
            png_set_expand_gray_1_2_4_to_8(png);
        }
        if (png_get_valid(png, info, PNG_INFO_tRNS)) {
            png_set_tRNS_to_alpha(png);
        }
        if (!(color & PNG_COLOR_MASK_COLOR)) {
            png_set_gray_to_rgb(png);
        }
        if (!alpha) {
            png_set_add_alpha(png, depth == 16 ? 65535 : 255, PNG_FILLER_AFTER);
        }
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        if (depth == 16) {
            png_set_swap(png);
        }
#endif
        int passes = png_set_interlace_handling(png);
        png_read_update_info(png, info);
        size_t stride = (size_t)width * (depth == 16 ? 8 : 4);
        if (png_get_rowbytes(png, info) != stride) {
            png_error(png, "Unexpected PNG layout");
        }
        for (int pass = 0; pass < passes; pass++) {
            for (uint32_t y = 0; y < height; y++) {
                png_read_row(png, image->pixels + y * stride, NULL);
            }
        }
        if (applied_icc && !image->transfer) {
            png_charp name = NULL;
            int compression = 0;
            png_bytep profile = NULL;
            png_uint_32 length = 0;
            if (!png_get_iCCP(png, info, &name, &compression, &profile, &length)) {
                status = STATUS_INVALID;
            } else {
                status = apply_icc(image, profile, length,
                    color == PNG_COLOR_TYPE_GRAY || color == PNG_COLOR_TYPE_GRAY_ALPHA ? 1 : 3);
            }
        } else if (xy[0] != 0) {
            status = apply_chromaticities(image, xy, image->gamma ? 1.0 / image->gamma : 2.2);
        }
        png_read_end(png, info);
    }
    png_destroy_read_struct(&png, &info, NULL);
    return status == 0 ? orient_image(image, applied_orientation) : status;
}

/** libjpeg error state, kept within the isolated native adapter. */
typedef struct JpegError {
    /** Standard codec error manager at offset zero. */
    struct jpeg_error_mgr base;
    /** Recovery target for fatal codec errors. */
    jmp_buf jump;
} JpegError;

/** Converts a fatal JPEG parser error to the worker's invalid-input path. */
static void
jpeg_fail(j_common_ptr context)
{
    JpegError *error = (JpegError *)context->err;
    longjmp(error->jump, 1);
}

/** Reads CMYK/YCCK into RGBA or the device samples required by the embedded ICC profile. */
static int
read_jpeg_cmyk(struct jpeg_decompress_struct *jpeg, Image *image, int has_icc)
{
    JSAMPARRAY rows = (*jpeg->mem->alloc_sarray)((j_common_ptr)jpeg, JPOOL_IMAGE,
        jpeg->output_width * 4, 1);
    size_t stride = (size_t)image->width * 4;
    while (jpeg->output_scanline < jpeg->output_height) {
        unsigned char *row = image->pixels + (size_t)jpeg->output_scanline * stride;
        if (jpeg_read_scanlines(jpeg, rows, 1) != 1) {
            return STATUS_INVALID;
        }
        int adobe = jpeg->saw_Adobe_marker;
        if (has_icc) {
            for (size_t index = 0; index < stride; index++) {
                row[index] = adobe ? 255 - rows[0][index] : rows[0][index];
            }
        } else {
            for (size_t index = 0; index < stride; index += 4) {
                const unsigned char *source = rows[0] + index;
                unsigned char *pixel = row + index;
                for (int channel = 0; channel < 3; channel++) {
                    pixel[channel] = adobe ? (source[channel] * source[3] + 127) / 255 :
                        ((255 - source[channel]) * (255 - source[3]) + 127) / 255;
                }
                pixel[3] = 255;
            }
        }
    }
    return 0;
}

/** Decodes sequential/progressive JPEG, grayscale, CMYK and EXIF orientation. */
static int
decode_jpeg(const unsigned char *data, size_t size, Image *image)
{
    struct jpeg_decompress_struct *jpeg = calloc(1, sizeof *jpeg);
    if (jpeg == NULL) {
        return STATUS_LIMIT;
    }
    JpegError error;
    jpeg->err = jpeg_std_error(&error.base);
    error.base.error_exit = jpeg_fail;
    if (setjmp(error.jump)) {
        jpeg_destroy_decompress(jpeg);
        free(jpeg);
        return STATUS_INVALID;
    }
    jpeg_create_decompress(jpeg);
    jpeg_mem_src(jpeg, data, size);
    jpeg_save_markers(jpeg, JPEG_APP0 + 1, 65535);
    jpeg_save_markers(jpeg, JPEG_APP0 + 2, 65535);
    jpeg_read_header(jpeg, TRUE);
    int status = check_sdr8_dimensions(jpeg->image_width, jpeg->image_height);
    unsigned int orientation = 1;
    int has_icc = 0;
    for (jpeg_saved_marker_ptr marker = jpeg->marker_list; marker; marker = marker->next) {
        if (marker->marker == JPEG_APP0 + 1 && marker->data_length >= 6 &&
            memcmp(marker->data, "Exif\0\0", 6) == 0) {
            orientation = exif_orientation(marker->data + 6, marker->data_length - 6);
        }
        if (marker->marker == JPEG_APP0 + 2 && marker->data_length >= 4) {
            if (!memcmp(marker->data, "MPF\0", 4)) {
                status = STATUS_UNSUPPORTED;
            } else if (marker->data_length >= 12 && !memcmp(marker->data, "ICC_PROFILE\0", 12)) {
                has_icc = 1;
            }
        }
    }
    if (status == 0 && has_icc && (uint64_t)jpeg->image_width * jpeg->image_height > MAX_PIXELS) {
        JOCTET *profile = NULL;
        unsigned int length = 0;
        if (!jpeg_read_icc_profile(jpeg, &profile, &length)) {
            status = STATUS_INVALID;
        } else if (jpeg->jpeg_color_space == JCS_CMYK || jpeg->jpeg_color_space == JCS_YCCK ||
                   !icc_is_srgb(profile, length)) {
            status = STATUS_LIMIT;
        } else {
            has_icc = 0;
        }
        free(profile);
    }
    if (jpeg->data_precision != 8) {
        status = STATUS_UNSUPPORTED;
    }
    if (status == 0) {
        int cmyk = jpeg->jpeg_color_space == JCS_CMYK || jpeg->jpeg_color_space == JCS_YCCK;
        int gray = jpeg->jpeg_color_space == JCS_GRAYSCALE;
        // The alpha extension guarantees opaque alpha, unlike RGBX.
        jpeg->out_color_space = cmyk ? JCS_CMYK : JCS_EXT_RGBA;
        jpeg_start_decompress(jpeg);
        if (jpeg->output_components != 4) {
            status = STATUS_INVALID;
        } else {
            status = allocate_image(image, jpeg->output_width, jpeg->output_height, 8, 8, 0);
        }
        if (status == 0) {
            if (cmyk) {
                status = read_jpeg_cmyk(jpeg, image, has_icc);
            } else {
                while (jpeg->output_scanline < jpeg->output_height) {
                    JSAMPROW row = image->pixels + (size_t)jpeg->output_scanline * image->width * 4;
                    if (jpeg_read_scanlines(jpeg, &row, 1) != 1) {
                        status = STATUS_INVALID;
                        break;
                    }
                }
            }
            if (status == 0 && has_icc) {
                JOCTET *profile = NULL;
                unsigned int length = 0;
                if (!jpeg_read_icc_profile(jpeg, &profile, &length)) {
                    status = STATUS_INVALID;
                } else {
                    status = apply_icc(image, profile, length, cmyk ? 4 : gray ? 1 : 3);
                    free(profile);
                }
            }
            if (status == 0 && (!jpeg_finish_decompress(jpeg) || error.base.num_warnings)) {
                status = STATUS_INVALID;
            }
            if (status == 0 && jpeg->src->bytes_in_buffer != 0) {
                // A second JPEG after EOI may contain a gain map or another image.
                const JOCTET *tail = jpeg->src->next_input_byte;
                for (size_t index = 0; index + 1 < jpeg->src->bytes_in_buffer; index++) {
                    if (tail[index] == 255 && tail[index + 1] == 216) {
                        status = STATUS_UNSUPPORTED;
                        break;
                    }
                }
            }
        }
    }
    jpeg_destroy_decompress(jpeg);
    free(jpeg);
    return status == 0 ? orient_image(image, orientation) : status;
}

/** Reads WebP static features, rejecting animation and unhandled ICC profiles. */
static int
decode_webp(const unsigned char *data, size_t size, Image *image)
{
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(data, size, &features) != VP8_STATUS_OK || size < 12 ||
        (uint64_t)read_le32(data + 4) + 8 != size) {
        return STATUS_INVALID;
    }
    WebPData encoded = {data, size};
    WebPDemuxer *demux = WebPDemux(&encoded);
    if (demux == NULL) {
        return STATUS_INVALID;
    }
    unsigned int orientation = 1;
    uint32_t flags = WebPDemuxGetI(demux, WEBP_FF_FORMAT_FLAGS);
    int profile_conversion = (flags & ICCP_FLAG) != 0;
    WebPChunkIterator chunk;
    if (WebPDemuxGetChunk(demux, "EXIF", 1, &chunk)) {
        const unsigned char *exif = chunk.chunk.bytes;
        size_t length = chunk.chunk.size;
        if (length >= 6 && memcmp(exif, "Exif\0\0", 6) == 0) {
            exif += 6;
            length -= 6;
        }
        orientation = exif_orientation(exif, length);
        WebPDemuxReleaseChunkIterator(&chunk);
    }
    int status = select_image(image, WebPDemuxGetI(demux, WEBP_FF_FRAME_COUNT), 0);
    if (!status && profile_conversion && !features.has_animation &&
        !(flags & ANIMATION_FLAG) && image->count == 1 &&
        (uint64_t)features.width * features.height > MAX_PIXELS) {
        if (!WebPDemuxGetChunk(demux, "ICCP", 1, &chunk)) {
            status = STATUS_INVALID;
        } else {
            if (icc_is_srgb(chunk.chunk.bytes, chunk.chunk.size)) {
                profile_conversion = 0;
            }
            WebPDemuxReleaseChunkIterator(&chunk);
        }
    }
    if (!status) {
        status = check_raster_dimensions(features.width, features.height,
            !features.has_animation && !(flags & ANIMATION_FLAG) && !profile_conversion &&
            image->count == 1);
    }
    if (!status) {
        status = allocate_image(image, features.width, features.height, 8, 8,
                                features.has_alpha);
    }
    if (!status && features.has_animation) {
        WebPAnimDecoderOptions options;
        WebPAnimDecoderOptionsInit(&options);
        options.color_mode = MODE_RGBA;
        options.use_threads = 0;
        WebPAnimDecoder *animation = WebPAnimDecoderNew(&encoded, &options);
        if (!animation) {
            status = STATUS_INVALID;
        } else {
            int timestamp = 0, previous = 0;
            uint8_t *frame = NULL;
            for (uint32_t i = 0; i <= image->selected; i++) {
                previous = timestamp;
                if (!WebPAnimDecoderGetNext(animation, &frame, &timestamp) ||
                    timestamp < previous) {
                    status = STATUS_INVALID;
                    break;
                }
            }
            if (!status) {
                memcpy(image->pixels, frame, (size_t)image->width * image->height * 4);
                image->duration = timestamp > previous ? (uint32_t)(timestamp - previous) : 1;
                image->plays = WebPDemuxGetI(demux, WEBP_FF_LOOP_COUNT);
                // The animation canvas can contain transparent uncovered regions.
                for (size_t i = 0; i < (size_t)image->width * image->height; i++) {
                    image->alpha |= image->pixels[i * 4 + 3] != 255;
                }
            }
            WebPAnimDecoderDelete(animation);
        }
    } else if (!status && WebPDecodeRGBAInto(data, size, image->pixels,
            (size_t)image->width * image->height * 4, image->width * 4) == NULL) {
        status = STATUS_INVALID;
    }
    if (status == 0 && profile_conversion) {
        if (!WebPDemuxGetChunk(demux, "ICCP", 1, &chunk)) {
            status = STATUS_INVALID;
        } else {
            status = apply_icc(image, chunk.chunk.bytes, chunk.chunk.size, 3);
            WebPDemuxReleaseChunkIterator(&chunk);
        }
    }
    WebPDemuxDelete(demux);
    return status == 0 ? orient_image(image, orientation) : status;
}

/** Reads an immutable TIFF span through libtiff's memory-backed client API. */
static tmsize_t
tiff_read(thandle_t handle, void *buffer, tmsize_t count)
{
    Input *input = (Input *)handle;
    if (count < 0) {
        return 0;
    }
    size_t length = (size_t)count;
    if (length > input->size - input->offset) {
        length = input->size - input->offset;
    }
    memcpy(buffer, take(input, length), length);
    return (tmsize_t)length;
}

/** Refuses writes to the immutable TIFF input. */
static tmsize_t
tiff_write(thandle_t handle, void *buffer, tmsize_t count)
{
    (void)handle;
    (void)buffer;
    (void)count;
    return 0;
}

/** Supports bounded TIFF seeks, including signed relative offsets. */
static toff_t
tiff_seek(thandle_t handle, toff_t offset, int origin)
{
    Input *input = (Input *)handle;
    uint64_t base;
    switch (origin) {
        case SEEK_SET:
            base = 0;
            break;
        case SEEK_CUR:
            base = input->offset;
            break;
        case SEEK_END:
            base = input->size;
            break;
        default:
            return (toff_t)-1;
    }
    if (origin != SEEK_SET && offset > INT64_MAX) {
        uint64_t backwards = UINT64_MAX - offset + 1;
        if (backwards > base) {
            return (toff_t)-1;
        }
        base -= backwards;
    } else {
        if (offset > input->size || base > input->size - offset) {
            return (toff_t)-1;
        }
        base += offset;
    }
    input->offset = (size_t)base;
    return base;
}

/** Closes the client view without taking ownership of the input bytes. */
static int
tiff_close(thandle_t handle)
{
    (void)handle;
    return 0;
}

/** Reports the exact TIFF input size. */
static toff_t
tiff_size(thandle_t handle)
{
    return ((Input *)handle)->size;
}

/** Reads one native-endian integer sample or packed most-significant-first sample. */
static uint32_t
tiff_sample(const unsigned char *row, size_t index, uint16_t depth)
{
    if (depth == 16) {
        uint16_t sample;
        memcpy(&sample, row + index * 2, 2);
        return sample;
    }
    if (depth == 8) {
        return row[index];
    }
    size_t bit = index * depth;
    return (row[bit / 8] >> (8 - depth - bit % 8)) & ((1U << depth) - 1);
}

/** Copies a decoded TIFF block into straight RGBA with exact 16-bit precision. */
static void
tiff_copy_block(Image *image, const unsigned char *block, size_t plane_bytes,
                size_t stride, uint32_t x0, uint32_t y0, uint32_t columns,
                uint32_t rows, uint16_t samples, uint16_t depth, uint16_t planar,
                uint16_t photometric, uint16_t extra, uint16_t **palette, int profiled_cmyk)
{
    uint32_t maximum = (1U << depth) - 1;
    uint32_t target_max = image->storage_depth == 16 ? 65535 : 255;
    for (uint32_t y = 0; y < rows; y++) {
        for (uint32_t x = 0; x < columns; x++) {
            uint32_t values[5] = {0};
            for (uint16_t channel = 0; channel < samples; channel++) {
                const unsigned char *row = block + (size_t)y * stride;
                size_t index = (size_t)x * samples + channel;
                if (planar == PLANARCONFIG_SEPARATE) {
                    row += channel * plane_bytes;
                    index = x;
                }
                values[channel] = tiff_sample(row, index, depth);
            }
            uint32_t rgba[4] = {0, 0, 0, maximum};
            if (photometric == PHOTOMETRIC_RGB) {
                memcpy(rgba, values, 3 * sizeof(uint32_t));
            } else if (photometric == PHOTOMETRIC_PALETTE) {
                for (int channel = 0; channel < 3; channel++) {
                    rgba[channel] = (palette[channel][values[0]] * target_max + 32767U) / 65535U;
                }
            } else if (photometric == PHOTOMETRIC_SEPARATED) {
                for (int channel = 0; channel < 3; channel++) {
                    rgba[channel] = (uint32_t)(((uint64_t)(maximum - values[channel]) *
                        (maximum - values[3]) + maximum / 2) / maximum);
                }
            } else {
                rgba[0] = rgba[1] = rgba[2] = photometric == PHOTOMETRIC_MINISWHITE ?
                    maximum - values[0] : values[0];
            }
            if (profiled_cmyk) {
                memcpy(rgba, values, 4 * sizeof(uint32_t));
            }
            if (image->alpha) {
                rgba[3] = values[samples - 1];
                if (extra == EXTRASAMPLE_ASSOCALPHA) {
                    for (int channel = 0; channel < 3; channel++) {
                        uint64_t straight = rgba[3] == 0 ? 0 :
                            ((uint64_t)rgba[channel] * maximum + rgba[3] / 2) / rgba[3];
                        rgba[channel] = straight > maximum ? maximum : (uint32_t)straight;
                    }
                }
            }
            size_t index = ((size_t)(y0 + y) * image->width + x0 + x) * 4;
            for (int channel = 0; channel < 4; channel++) {
                uint32_t value = photometric == PHOTOMETRIC_PALETTE && channel < 3 ?
                    rgba[channel] : (rgba[channel] * target_max + maximum / 2) / maximum;
                if (image->storage_depth == 16) {
                    ((uint16_t *)image->pixels)[index + channel] = (uint16_t)value;
                } else {
                    image->pixels[index + channel] = (unsigned char)value;
                }
            }
        }
    }
}

/** Copies one floating-point TIFF block without quantizing or clipping HDR values. */
static void
tiff_copy_float(Image *image, const unsigned char *block, size_t plane_bytes,
                size_t stride, uint32_t x0, uint32_t y0, uint32_t columns,
                uint32_t rows, uint16_t samples, uint16_t depth, uint16_t planar,
                uint16_t photometric, uint16_t extra)
{
    for (uint32_t y = 0; y < rows; y++) {
        for (uint32_t x = 0; x < columns; x++) {
            float values[4] = {0, 0, 0, 1};
            for (uint16_t channel = 0; channel < samples; channel++) {
                const unsigned char *row = block + (size_t)y * stride;
                size_t index = (size_t)x * samples + channel;
                if (planar == PLANARCONFIG_SEPARATE) {
                    row += channel * plane_bytes;
                    index = x;
                }
                if (depth == 16) {
                    uint16_t half;
                    memcpy(&half, row + index * 2, 2);
                    values[channel] = half_to_float(half);
                } else {
                    memcpy(&values[channel], row + index * 4, 4);
                }
            }
            float *pixel = (float *)image->pixels + ((size_t)(y0 + y) * image->width + x0 + x) * 4;
            for (int channel = 0; channel < 3; channel++) {
                pixel[channel] = photometric == PHOTOMETRIC_RGB ? values[channel] : values[0];
                if (photometric == PHOTOMETRIC_MINISWHITE) {
                    pixel[channel] = 1.0f - pixel[channel];
                }
            }
            pixel[3] = image->alpha ? values[samples - 1] : 1.0f;
            if (extra == EXTRASAMPLE_ASSOCALPHA) {
                for (int channel = 0; channel < 3; channel++) {
                    pixel[channel] = pixel[3] == 0 ? 0 : pixel[channel] / pixel[3];
                }
            }
        }
    }
}

/** Reads supported single-page integer and floating-point TIFF strips and tiles. */
static int
decode_tiff(const unsigned char *data, size_t size, Image *image)
{
    Input input = {data, size, 0};
    TIFF *tiff = TIFFClientOpen("image", "rm", (thandle_t)&input, tiff_read, tiff_write,
                               tiff_seek, tiff_close, tiff_size, NULL, NULL);
    if (tiff == NULL) {
        return STATUS_INVALID;
    }
    uint32_t pages = 1;
    while (!TIFFLastDirectory(tiff)) {
        if (pages == MAX_IMAGES || !TIFFReadDirectory(tiff)) {
            TIFFClose(tiff);
            return pages == MAX_IMAGES ? STATUS_LIMIT : STATUS_INVALID;
        }
        pages++;
    }
    int status = select_image(image, pages, 0);
    if (status || !TIFFSetDirectory(tiff, image->selected)) {
        TIFFClose(tiff);
        return status ? status : STATUS_INVALID;
    }
    status = STATUS_UNSUPPORTED;
    uint32_t width = 0;
    uint32_t height = 0;
    uint16_t depth = 0;
    uint16_t samples = 0;
    uint16_t planar = 0;
    uint16_t sample_format = 0;
    uint16_t photometric = 0;
    uint16_t orientation = 1;
    uint16_t extra_count = 0;
    uint16_t *extras = NULL;
    uint32_t profile_length = 0;
    void *profile = NULL;
    uint8_t *dng_version = NULL;
    uint16_t *transfer_red = NULL;
    uint16_t *transfer_green = NULL;
    uint16_t *transfer_blue = NULL;
    float *primaries = NULL;
    float *white_point = NULL;
    TIFFGetField(tiff, TIFFTAG_IMAGEWIDTH, &width);
    TIFFGetField(tiff, TIFFTAG_IMAGELENGTH, &height);
    TIFFGetFieldDefaulted(tiff, TIFFTAG_BITSPERSAMPLE, &depth);
    TIFFGetFieldDefaulted(tiff, TIFFTAG_SAMPLESPERPIXEL, &samples);
    TIFFGetFieldDefaulted(tiff, TIFFTAG_PLANARCONFIG, &planar);
    TIFFGetFieldDefaulted(tiff, TIFFTAG_SAMPLEFORMAT, &sample_format);
    TIFFGetFieldDefaulted(tiff, TIFFTAG_PHOTOMETRIC, &photometric);
    TIFFGetFieldDefaulted(tiff, TIFFTAG_ORIENTATION, &orientation);
    TIFFGetField(tiff, TIFFTAG_EXTRASAMPLES, &extra_count, &extras);
    uint16_t *palette[3] = {NULL, NULL, NULL};
    unsigned int base = photometric == PHOTOMETRIC_RGB ? 3 :
                        photometric == PHOTOMETRIC_SEPARATED ? 4 : 1;
    TIFFGetField(tiff, TIFFTAG_ICCPROFILE, &profile_length, &profile);
    int profiled_cmyk = profile && photometric == PHOTOMETRIC_SEPARATED;
    int calibrated = 0;
    // A valid ICC profile takes precedence over the calibrated TIFF tags.
    if (TIFFGetField(tiff, TIFFTAG_DNGVERSION, &dng_version) ||
        (profiled_cmyk && extra_count)) {
        goto done;
    }
    if (!profile) {
        calibrated = TIFFGetField(tiff, TIFFTAG_PRIMARYCHROMATICITIES, &primaries);
        calibrated |= TIFFGetField(tiff, TIFFTAG_WHITEPOINT, &white_point);
        calibrated |= TIFFGetField(tiff, TIFFTAG_TRANSFERFUNCTION, &transfer_red,
                                  &transfer_green, &transfer_blue);
        if (calibrated && (photometric == PHOTOMETRIC_SEPARATED ||
            (transfer_red && (sample_format != SAMPLEFORMAT_UINT || depth > 16)))) {
            goto done;
        }
    }
    if (profile && pages == 1 && photometric == PHOTOMETRIC_RGB &&
        sample_format == SAMPLEFORMAT_UINT && (uint64_t)width * height > MAX_PIXELS &&
        icc_is_srgb(profile, profile_length)) {
        profile = NULL;
    }
    status = check_raster_dimensions(width, height,
        pages == 1 && !profile && !calibrated && sample_format == SAMPLEFORMAT_UINT);
    if (status != 0) {
        goto done;
    }
    status = STATUS_UNSUPPORTED;
    if (photometric == PHOTOMETRIC_YCBCR && depth == 8 && samples == 3 &&
        extra_count == 0 && sample_format == SAMPLEFORMAT_UINT) {
        status = allocate_image(image, width, height, 8, 8, 0);
        if (status == 0) {
            if (!TIFFSetField(tiff, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) ||
                !TIFFReadRGBAImageOriented(tiff, width, height, (uint32_t *)image->pixels,
                                           ORIENTATION_TOPLEFT, 1)) {
                status = STATUS_INVALID;
            } else {
                for (size_t index = 0; index < (size_t)width * height; index++) {
                    uint32_t packed = ((uint32_t *)image->pixels)[index];
                    unsigned char *pixel = image->pixels + index * 4;
                    pixel[0] = TIFFGetR(packed);
                    pixel[1] = TIFFGetG(packed);
                    pixel[2] = TIFFGetB(packed);
                    pixel[3] = 255;
                }
                status = orient_image(image, orientation);
            }
        }
        goto done;
    }
    int supported_color = photometric == PHOTOMETRIC_RGB ||
        photometric == PHOTOMETRIC_MINISBLACK || photometric == PHOTOMETRIC_MINISWHITE ||
        photometric == PHOTOMETRIC_PALETTE || photometric == PHOTOMETRIC_SEPARATED;
    int floating = sample_format == SAMPLEFORMAT_IEEEFP;
    if ((!floating && sample_format != SAMPLEFORMAT_UINT) || !supported_color ||
        (floating ? ((depth != 16 && depth != 32) ||
            (photometric != PHOTOMETRIC_RGB && photometric != PHOTOMETRIC_MINISBLACK &&
             photometric != PHOTOMETRIC_MINISWHITE)) :
            (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)) ||
        (planar != PLANARCONFIG_CONTIG && planar != PLANARCONFIG_SEPARATE) ||
        extra_count > 1 || samples != base + extra_count ||
        (extra_count && (!extras || (extras[0] != EXTRASAMPLE_ASSOCALPHA &&
                                     extras[0] != EXTRASAMPLE_UNASSALPHA))) ||
        (photometric == PHOTOMETRIC_PALETTE && (extra_count ||
          !TIFFGetField(tiff, TIFFTAG_COLORMAP, &palette[0], &palette[1], &palette[2])))) {
        goto done;
    }
    if (photometric == PHOTOMETRIC_SEPARATED) {
        uint16_t ink_set = 0;
        TIFFGetFieldDefaulted(tiff, TIFFTAG_INKSET, &ink_set);
        if (ink_set != INKSET_CMYK) {
            goto done;
        }
    }
    uint32_t storage_depth = floating ? 32 :
        (depth == 16 || photometric == PHOTOMETRIC_PALETTE ? 16 : 8);
    if (floating) {
        image->hdr = 1;
        image->primaries = 1;
        image->transfer = 8;
    }
    status = allocate_image(image, width, height, depth, storage_depth, extra_count != 0);
    if (status != 0) {
        goto done;
    }
    int tiled = TIFFIsTiled(tiff);
    uint32_t block_width = width;
    uint32_t block_height = height;
    if (tiled) {
        TIFFGetField(tiff, TIFFTAG_TILEWIDTH, &block_width);
        TIFFGetField(tiff, TIFFTAG_TILELENGTH, &block_height);
    } else {
        TIFFGetFieldDefaulted(tiff, TIFFTAG_ROWSPERSTRIP, &block_height);
        if (block_height > height) {
            block_height = height;
        }
    }
    uint64_t stride = tiled ? TIFFTileRowSize64(tiff) : TIFFScanlineSize64(tiff);
    uint64_t plane_bytes = tiled ? TIFFTileSize64(tiff) : TIFFStripSize64(tiff);
    uint16_t planes = planar == PLANARCONFIG_SEPARATE ? samples : 1;
    uint64_t minimum_stride = ((uint64_t)block_width * depth *
        (planar == PLANARCONFIG_CONTIG ? samples : 1) + 7) / 8;
    if (!block_width || !block_height || stride < minimum_stride ||
        stride > MAX_PIXELS * 8ULL || plane_bytes > MAX_PIXELS * 8ULL / planes ||
        stride > plane_bytes / block_height) {
        status = STATUS_LIMIT;
        goto done;
    }
    unsigned char *block = malloc((size_t)plane_bytes * planes);
    if (block == NULL) {
        status = STATUS_LIMIT;
        goto done;
    }
    for (uint32_t y = 0; y < height && status == 0; y += block_height) {
        uint32_t rows = height - y < block_height ? height - y : block_height;
        for (uint32_t x = 0; x < width && status == 0; x += block_width) {
            uint32_t columns = width - x < block_width ? width - x : block_width;
            for (uint16_t plane = 0; plane < planes; plane++) {
                tmsize_t bytes = tiled ? TIFFReadEncodedTile(tiff,
                    TIFFComputeTile(tiff, x, y, 0, plane), block + plane * plane_bytes,
                    (tmsize_t)plane_bytes) : TIFFReadEncodedStrip(tiff,
                    TIFFComputeStrip(tiff, y, plane), block + plane * plane_bytes,
                    (tmsize_t)plane_bytes);
                if (bytes < 0 || (uint64_t)bytes < stride * rows) {
                    status = STATUS_INVALID;
                    break;
                }
            }
            if (status == 0) {
                if (floating) {
                    tiff_copy_float(image, block, (size_t)plane_bytes, (size_t)stride,
                                    x, y, columns, rows, samples, depth, planar, photometric,
                                    extra_count ? extras[0] : 0);
                } else {
                    tiff_copy_block(image, block, (size_t)plane_bytes, (size_t)stride,
                                    x, y, columns, rows, samples, depth, planar, photometric,
                                    extra_count ? extras[0] : 0, palette, profiled_cmyk);
                }
            }
        }
    }
    free(block);
    if (status == 0) {
        status = orient_image(image, orientation);
    }
done:
    if (status == 0 && profile) {
        status = apply_icc(image, profile, profile_length, profiled_cmyk ? 4 :
            photometric == PHOTOMETRIC_MINISWHITE || photometric == PHOTOMETRIC_MINISBLACK ? 1 : 3);
    }
    if (status == 0 && !profile && calibrated) {
        double xy[8] = {0.3127, 0.3290, 0.64, 0.33, 0.30, 0.60, 0.15, 0.06};
        if (white_point) {
            xy[0] = white_point[0];
            xy[1] = white_point[1];
        }
        if (primaries) {
            for (unsigned int index = 0; index < 6; index++) {
                xy[index + 2] = primaries[index];
            }
        }
        if (transfer_red) {
            // Grayscale TIFF exposes one table; RGB TIFF exposes three.
            const uint16_t *tables[3] = {transfer_red,
                transfer_green ? transfer_green : transfer_red,
                transfer_blue ? transfer_blue : transfer_red};
            status = apply_calibrated_rgb(image, xy, NULL, tables, 1U << depth);
        } else if (image->hdr) {
            status = apply_chromaticities(image, xy, 1.0);
        } else {
            // Untagged SDR transfer remains sRGB, not an arbitrary gamma 2.2 approximation.
            uint16_t table[256];
            for (unsigned int index = 0; index < 256; index++) {
                double sample = index / 255.0;
                double linear = sample <= 0.04045 ? sample / 12.92 :
                    pow((sample + 0.055) / 1.055, 2.4);
                table[index] = (uint16_t)lround(linear * 65535.0);
            }
            const uint16_t *tables[3] = {table, table, table};
            status = apply_calibrated_rgb(image, xy, NULL, tables, 256);
        }
    }
    TIFFClose(tiff);
    return status;
}

/** Reads a bounded number of encoded bytes for giflib. */
static int
gif_read(GifFileType *gif, GifByteType *buffer, int count)
{
    Input *input = gif->UserData;
    if (count < 0) {
        return 0;
    }
    size_t length = (size_t)count;
    if (length > input->size - input->offset) {
        length = input->size - input->offset;
    }
    memcpy(buffer, take(input, length), length);
    return (int)length;
}

/** Maps a GIF row onto the canvas, preserving earlier pixels under transparency. */
static int
gif_copy_row(Image *image, GifImageDesc *frame, const ColorMapObject *palette,
             const GifPixelType *row, int y, int transparent, int composite, int first)
{
    for (int x = 0; x < frame->Width; x++) {
        unsigned int index = row[x];
        if (index >= (unsigned int)palette->ColorCount) {
            return STATUS_INVALID;
        }
        if (!composite || ((int)index == transparent && !first)) {
            continue;
        }
        const GifColorType *color = palette->Colors + index;
        unsigned char *pixel = image->pixels +
            ((size_t)(frame->Top + y) * image->width + frame->Left + x) * 4;
        pixel[0] = color->Red;
        pixel[1] = color->Green;
        pixel[2] = color->Blue;
        pixel[3] = (int)index == transparent ? 0 : 255;
    }
    return 0;
}

/** Restores the prior frame's rectangle to the logical background color. */
static void
gif_background(Image *image, const GifFileType *gif, const GifImageDesc *frame, int transparent)
{
    uint8_t background[4] = {0, 0, 0, 0};
    if (!transparent) {
        background[3] = 255;
        if (gif->SColorMap && gif->SBackGroundColor >= 0 &&
            gif->SBackGroundColor < gif->SColorMap->ColorCount) {
            GifColorType color = gif->SColorMap->Colors[gif->SBackGroundColor];
            background[0] = color.Red;
            background[1] = color.Green;
            background[2] = color.Blue;
        }
    }
    for (int y = 0; y < frame->Height; y++) {
        for (int x = 0; x < frame->Width; x++) {
            memcpy(image->pixels + ((size_t)(frame->Top + y) * image->width +
                frame->Left + x) * 4, background, 4);
        }
    }
}

/** Skips compressed sub-blocks without expanding pixels on an already validated source. */
static int
gif_skip_image(GifFileType *gif)
{
    int code_size;
    GifByteType *block;
    if (DGifGetCode(gif, &code_size, &block) == GIF_ERROR) {
        return STATUS_INVALID;
    }
    while (block) {
        if (DGifGetCodeNext(gif, &block) == GIF_ERROR) {
            return STATUS_INVALID;
        }
    }
    return 0;
}

/** Scans trusted metadata or streams GIF frames into the selected canvas. */
static int
gif_pass(const unsigned char *data, size_t size, Image *image,
         int scan_only, uint32_t *restart, uint32_t *known_plays)
{
    Input input = {data, size, 0};
    int error;
    GifFileType *gif = DGifOpen(&input, gif_read, &error);
    if (gif == NULL) {
        return STATUS_INVALID;
    }
    uint32_t count = 0;
    uint32_t target = image->requested == DEFAULT_IMAGE ? 0 : image->requested;
    uint32_t validated_count = image->validated_gif_count;
    int status = check_raster_dimensions(gif->SWidth, gif->SHeight,
                                         target == 0 && !validated_count);
    uint32_t delay = 0, plays = 1;
    int transparent = -1, disposal = 0, previous_disposal = 0, previous_alpha = 0;
    GifImageDesc previous = {0};
    uint8_t *saved = NULL;
    size_t saved_capacity = 0;
    GifPixelType *row = NULL;
    size_t bytes = (size_t)gif->SWidth * gif->SHeight * 4;
    GifRecordType record = UNDEFINED_RECORD_TYPE;
    while (!status && record != TERMINATE_RECORD_TYPE) {
        if (DGifGetRecordType(gif, &record) == GIF_ERROR) {
            status = STATUS_INVALID;
            break;
        }
        if (record == EXTENSION_RECORD_TYPE) {
            int code;
            GifByteType *extension;
            if (DGifGetExtension(gif, &code, &extension) == GIF_ERROR) {
                status = STATUS_INVALID;
                break;
            }
            if (code == GRAPHICS_EXT_FUNC_CODE && extension && extension[0] == 4) {
                transparent = (extension[1] & 1) ? extension[4] : -1;
                disposal = (extension[1] >> 2) & 7;
                delay = read_u16(extension + 2, 1) * 10U;
                if (disposal > 3) {
                    status = STATUS_UNSUPPORTED;
                    break;
                }
            }
            int loop = code == APPLICATION_EXT_FUNC_CODE && extension && extension[0] == 11 &&
                (!memcmp(extension + 1, "NETSCAPE2.0", 11) ||
                 !memcmp(extension + 1, "ANIMEXTS1.0", 11));
            while (extension != NULL) {
                if (DGifGetExtensionNext(gif, &extension) == GIF_ERROR) {
                    status = STATUS_INVALID;
                    break;
                }
                if (loop && extension && extension[0] == 3 && extension[1] == 1) {
                    uint32_t repetitions = read_u16(extension + 2, 1);
                    plays = repetitions ? repetitions + 1 : 0;
                }
            }
        } else if (record == IMAGE_DESC_RECORD_TYPE) {
            if (count == MAX_IMAGES || (count &&
                (uint64_t)gif->SWidth * gif->SHeight > MAX_PIXELS)) {
                status = STATUS_LIMIT;
                break;
            }
            if (DGifGetImageDesc(gif) == GIF_ERROR) {
                status = STATUS_INVALID;
                break;
            }
            GifImageDesc *frame = &gif->Image;
            const ColorMapObject *palette = frame->ColorMap ? frame->ColorMap : gif->SColorMap;
            if (!palette || frame->Width <= 0 || frame->Height <= 0 || frame->Left < 0 ||
                frame->Top < 0 || frame->Left + frame->Width > gif->SWidth ||
                frame->Top + frame->Height > gif->SHeight) {
                status = STATUS_INVALID;
                break;
            }
            // An opaque full canvas replaces every previous pixel. Restore-to-previous
            // frames are only restart points when they are the requested presentation.
            if (scan_only && count <= target && transparent < 0 &&
                (count == target || disposal != 3) && frame->Left == 0 && frame->Top == 0 &&
                frame->Width == gif->SWidth && frame->Height == gif->SHeight) {
                *restart = count;
            }
            if (scan_only || count < *restart) {
                status = gif_skip_image(gif);
                count++;
                transparent = -1;
                disposal = 0;
                delay = 0;
                continue;
            }
            if (count == *restart) {
                status = allocate_image(image, gif->SWidth, gif->SHeight, 8, 8, transparent >= 0);
                if (status) {
                    break;
                }
                row = malloc(gif->SWidth);
                if (!row) {
                    status = STATUS_LIMIT;
                    break;
                }
                GifImageDesc canvas = {.Width = gif->SWidth, .Height = gif->SHeight};
                gif_background(image, gif, &canvas, transparent >= 0);
            } else if (count <= target) {
                if (previous_disposal == 2) {
                    gif_background(image, gif, &previous, previous_alpha);
                } else if (previous_disposal == 3 && saved) {
                    size_t stride = (size_t)previous.Width * 4;
                    if (previous.Width == gif->SWidth) {
                        memcpy(image->pixels + (size_t)previous.Top * stride,
                            saved, stride * previous.Height);
                    } else {
                        for (int y = 0; y < previous.Height; y++) {
                            size_t offset = ((size_t)(previous.Top + y) * image->width +
                                previous.Left) * 4;
                            memcpy(image->pixels + offset, saved + (size_t)y * stride, stride);
                        }
                    }
                }
            }
            if (count < target && disposal == 3) {
                // Only the rectangle modified by this frame needs to be restored.
                size_t stride = (size_t)frame->Width * 4;
                size_t required = stride * frame->Height;
                if (required > saved_capacity) {
                    uint8_t *replacement = realloc(saved, required);
                    if (!replacement) {
                        status = STATUS_LIMIT;
                        break;
                    }
                    saved = replacement;
                    saved_capacity = required;
                }
                if (frame->Width == gif->SWidth) {
                    memcpy(saved, image->pixels + (size_t)frame->Top * stride, required);
                } else {
                    for (int y = 0; y < frame->Height; y++) {
                        size_t offset = ((size_t)(frame->Top + y) * image->width +
                            frame->Left) * 4;
                        memcpy(saved + (size_t)y * stride, image->pixels + offset, stride);
                    }
                }
            }
            const int starts[] = {0, 4, 2, 1};
            const int steps[] = {8, 8, 4, 2};
            int passes = frame->Interlace ? 4 : 1;
            for (int pass = 0; pass < passes && !status; pass++) {
                int step = frame->Interlace ? steps[pass] : 1;
                for (int y = starts[pass]; y < frame->Height; y += step) {
                    if (DGifGetLine(gif, row, frame->Width) == GIF_ERROR) {
                        status = STATUS_INVALID;
                        break;
                    }
                    status = gif_copy_row(image, frame, palette, row, y, transparent,
                                          count <= target, count == 0);
                    if (status) {
                        break;
                    }
                }
            }
            if (count == target) {
                image->duration = delay ? delay : 1;
                image->alpha = transparent >= 0 && count == 0;
            }
            previous = *frame;
            previous_disposal = disposal;
            previous_alpha = transparent >= 0;
            count++;
            transparent = -1;
            disposal = 0;
            delay = 0;
            if (validated_count && count > target) {
                break;
            }
        }
    }
    if (!status && scan_only) {
        status = count == validated_count ? 0 : STATUS_INVALID;
        *known_plays = plays;
    } else if (!status) {
        if (validated_count) {
            if (count != target + 1 || !image->pixels) {
                status = STATUS_INVALID;
            }
            count = validated_count;
            plays = *known_plays;
        }
        if (!status) {
            status = select_image(image, count, 0);
        }
        if (!status && count > 1) {
            image->alpha = 0;
            for (size_t i = 3; i < bytes; i += 4) {
                image->alpha |= image->pixels[i] != 255;
            }
            image->plays = plays;
        } else if (!status) {
            image->duration = 0;
            for (size_t i = 3; i < bytes; i += 4) {
                image->alpha |= image->pixels[i] != 255;
            }
        }
    }
    free(row);
    free(saved);
    DGifCloseFile(gif, &error);
    return status;
}

/** Ordinary requests validate every LZW row; trusted requests replay only dependencies. */
static int
decode_gif(const unsigned char *data, size_t size, Image *image)
{
    uint32_t restart = 0, plays = 1;
    if (image->validated_gif_count) {
        int status = gif_pass(data, size, image, 1, &restart, &plays);
        if (status) {
            return status;
        }
    }
    return gif_pass(data, size, image, 0, &restart, &plays);
}

/** Decodes the small QOI opcode set with exact bounds and end-marker verification. */
static int
decode_qoi(const unsigned char *data, size_t size, Image *image)
{
    static const unsigned char end_marker[] = {0, 0, 0, 0, 0, 0, 0, 1};
    if (size < 22 || (data[12] != 3 && data[12] != 4) || data[13] > 1 ||
        memcmp(data + size - 8, end_marker, 8) != 0) {
        return STATUS_INVALID;
    }
    image->gamma = data[13] == 1 ? 1.0 : 0.0;
    int status = allocate_image(image, read_be32(data + 4), read_be32(data + 8),
                                8, 8, data[12] == 4);
    if (status != 0) {
        return status;
    }
    Input input = {data, size - 8, 14};
    unsigned char table[64][4] = {{0}};
    unsigned char pixel[4] = {0, 0, 0, 255};
    size_t count = (size_t)image->width * image->height;
    for (size_t index = 0; index < count;) {
        const unsigned char *opcode = take(&input, 1);
        if (opcode == NULL) {
            return STATUS_INVALID;
        }
        unsigned int tag = opcode[0];
        size_t run = 1;
        if (tag == 254 || tag == 255) {
            size_t channels = tag == 254 ? 3 : 4;
            const unsigned char *value = take(&input, channels);
            if (value == NULL) {
                return STATUS_INVALID;
            }
            memcpy(pixel, value, channels);
        } else if ((tag & 192) == 0) {
            memcpy(pixel, table[tag], 4);
        } else if ((tag & 192) == 64) {
            for (int channel = 0; channel < 3; channel++) {
                pixel[channel] += ((tag >> (4 - channel * 2)) & 3) - 2;
            }
        } else if ((tag & 192) == 128) {
            const unsigned char *value = take(&input, 1);
            if (value == NULL) {
                return STATUS_INVALID;
            }
            int green = (tag & 63) - 32;
            pixel[0] += green + (value[0] >> 4) - 8;
            pixel[1] += green;
            pixel[2] += green + (value[0] & 15) - 8;
        } else {
            run = (tag & 63) + 1;
        }
        if (run > count - index) {
            return STATUS_INVALID;
        }
        if (tag == 255 || pixel[3] != 255) {
            image->alpha = 1;
        }
        unsigned int hash = (pixel[0] * 3 + pixel[1] * 5 + pixel[2] * 7 + pixel[3] * 11) % 64;
        memcpy(table[hash], pixel, 4);
        for (size_t repeat = 0; repeat < run; repeat++) {
            memcpy(image->pixels + (index++) * 4, pixel, 4);
        }
    }
    return input.offset == input.size ? 0 : STATUS_INVALID;
}

/** Scales one contiguous BMP bitfield to the selected integer storage range. */
static uint16_t
bmp_channel(uint32_t value, uint32_t mask, uint32_t maximum)
{
    if (!mask) {
        return (uint16_t)maximum;
    }
    while (!(mask & 1)) {
        value >>= 1;
        mask >>= 1;
    }
    return (uint16_t)(((uint64_t)(value & mask) * maximum + mask / 2) / mask);
}

/** Checks that a nonempty BMP mask is a contiguous range of valid bits. */
static int
bmp_valid_mask(uint32_t mask, uint16_t bits)
{
    if (!mask || (bits < 32 && mask >> bits)) {
        return 0;
    }
    while (!(mask & 1)) {
        mask >>= 1;
    }
    return (mask & (mask + 1)) == 0;
}

/** Copies one indexed BMP pixel from a validated BGR palette. */
static int
bmp_palette_pixel(Image *image, const unsigned char *palette, uint32_t count,
                  unsigned int entry_bytes, uint32_t x, uint32_t y, unsigned int index)
{
    if (index >= count || x >= image->width || y >= image->height) {
        return STATUS_INVALID;
    }
    const unsigned char *color = palette + index * entry_bytes;
    unsigned char *pixel = image->pixels + ((size_t)y * image->width + x) * 4;
    pixel[0] = color[2];
    pixel[1] = color[1];
    pixel[2] = color[0];
    pixel[3] = 255;
    return 0;
}

/** Expands bottom-up BMP RLE4/RLE8 runs, literal packets and cursor escapes. */
static int
bmp_rle(Image *image, Input *input, const unsigned char *palette, uint32_t count,
        uint16_t bits)
{
    for (uint32_t y = 0; y < image->height; y++) {
        for (uint32_t x = 0; x < image->width; x++) {
            bmp_palette_pixel(image, palette, count, 4, x, y, 0);
        }
    }
    uint32_t x = 0;
    uint32_t y = 0;
    while (input->offset < input->size) {
        const unsigned char *packet = take(input, 2);
        if (!packet) {
            return STATUS_INVALID;
        }
        unsigned int run = packet[0];
        unsigned int value = packet[1];
        if (!run) {
            if (value == 0) {
                x = 0;
                if (++y > image->height) {
                    return STATUS_INVALID;
                }
                continue;
            }
            if (value == 1) {
                return 0;
            }
            if (value == 2) {
                const unsigned char *delta = take(input, 2);
                if (!delta || x + delta[0] >= image->width || y + delta[1] >= image->height) {
                    return STATUS_INVALID;
                }
                x += delta[0];
                y += delta[1];
                continue;
            }
            run = value;
        }
        if (y >= image->height || x > image->width || run > image->width - x) {
            return STATUS_INVALID;
        }
        const unsigned char *literal = NULL;
        if (!packet[0]) {
            size_t bytes = bits == 8 ? run : (run + 1) / 2;
            literal = take(input, bytes + (bytes & 1));
            if (!literal) {
                return STATUS_INVALID;
            }
        }
        for (unsigned int index = 0; index < run; index++) {
            unsigned int color = literal ? literal[bits == 8 ? index : index / 2] : value;
            if (bits == 4) {
                color = index & 1 ? color & 15 : color >> 4;
            }
            int status = bmp_palette_pixel(image, palette, count, 4, x,
                image->height - 1 - y, color);
            x++;
            if (status != 0) {
                return status;
            }
        }
    }
    return STATUS_INVALID;
}

/** Converts BMP calibrated CIEXYZ endpoints and fixed-point gamma into a source profile. */
static int
bmp_calibrated_color(Image *image, const unsigned char *data)
{
    double xy[8];
    double white[3] = {0, 0, 0};
    double gamma[3];
    for (unsigned int channel = 0; channel < 3; channel++) {
        double xyz[3];
        double sum = 0;
        for (unsigned int component = 0; component < 3; component++) {
            xyz[component] = (int32_t)read_le32(data + 74 + channel * 12 + component * 4) /
                1073741824.0;
            white[component] += xyz[component];
            sum += xyz[component];
        }
        if (sum <= 0) {
            return STATUS_INVALID;
        }
        xy[2 + channel * 2] = xyz[0] / sum;
        xy[3 + channel * 2] = xyz[1] / sum;
        gamma[channel] = read_le32(data + 110 + channel * 4) / 65536.0;
    }
    double sum = white[0] + white[1] + white[2];
    if (sum <= 0) {
        return STATUS_INVALID;
    }
    xy[0] = white[0] / sum;
    xy[1] = white[1] / sum;
    return apply_calibrated_rgb(image, xy, gamma, NULL, 0);
}

/** Decodes Windows/OS2 indexed and RGB BMP, bitfields, top-down rows and RLE. */
int
decode_bmp(const unsigned char *data, size_t size, Image *image)
{
    if (size < 26) {
        return STATUS_INVALID;
    }
    uint32_t file_size = read_le32(data + 2);
    uint32_t offset = read_le32(data + 10);
    uint32_t header = read_le32(data + 14);
    if (header > size - 14 || offset > size || offset < 14 + header ||
        (file_size && file_size != size)) {
        return STATUS_INVALID;
    }
    if (header != 12 && header != 40 && header != 52 && header != 56 &&
        header != 108 && header != 124) {
        return STATUS_UNSUPPORTED;
    }
    uint32_t width = header == 12 ? read_u16(data + 18, 1) : read_le32(data + 18);
    uint32_t height = header == 12 ? read_u16(data + 20, 1) : read_le32(data + 22);
    int top_down = header != 12 && height > INT32_MAX;
    if (top_down) {
        height = 0U - height;
    }
    uint16_t planes = read_u16(data + (header == 12 ? 22 : 26), 1);
    uint16_t bits = read_u16(data + (header == 12 ? 24 : 28), 1);
    uint32_t compression = header == 12 ? 0 : read_le32(data + 30);
    if (planes != 1 || (header != 12 && width > INT32_MAX)) {
        return STATUS_INVALID;
    }
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        return STATUS_UNSUPPORTED;
    }
    if (compression != 0 && !(compression == 1 && bits == 8 && !top_down) &&
        !(compression == 2 && bits == 4 && !top_down) &&
        !((compression == 3 || compression == 6) && (bits == 16 || bits == 32))) {
        return STATUS_UNSUPPORTED;
    }
    uint32_t color_space = header >= 108 ? read_le32(data + 70) : 0x73524742U;
    if (color_space != 0x73524742U && color_space != 0x57696e20U &&
        color_space != 0 && !(header == 124 && color_space == 0x4d424544U)) {
        // Linked external profiles are never accessed by the decoder.
        return STATUS_UNSUPPORTED;
    }
    uint32_t masks[4] = {0, 0, 0, 0};
    size_t palette_start = 14 + header;
    if (compression == 3 || compression == 6) {
        unsigned int mask_count = compression == 6 || header >= 56 ? 4 : 3;
        if (offset < 54 + 4 * mask_count) {
            return STATUS_INVALID;
        }
        for (unsigned int channel = 0; channel < mask_count; channel++) {
            masks[channel] = read_le32(data + 54 + channel * 4);
        }
        if (header == 40) {
            palette_start += 4 * mask_count;
        }
    } else if (bits == 16) {
        masks[0] = 0x7c00;
        masks[1] = 0x03e0;
        masks[2] = 0x001f;
    } else if (bits == 32) {
        masks[0] = 0x00ff0000;
        masks[1] = 0x0000ff00;
        masks[2] = 0x000000ff;
    }
    uint32_t depth = 8;
    if (bits == 16 || bits == 32) {
        uint32_t used = 0;
        for (unsigned int channel = 0; channel < 4; channel++) {
            if (!masks[channel] && channel == 3 && compression != 6) {
                continue;
            }
            if (!bmp_valid_mask(masks[channel], bits) || (used & masks[channel])) {
                return STATUS_INVALID;
            }
            used |= masks[channel];
            uint32_t precision = 0;
            for (uint32_t mask = masks[channel]; mask; mask >>= 1) {
                precision += mask & 1;
            }
            if (precision > depth) {
                depth = precision;
            }
        }
    }
    unsigned int entry_bytes = header == 12 ? 3 : 4;
    uint32_t palette_count = 0;
    if (bits <= 8) {
        palette_count = header == 12 ? 0 : read_le32(data + 46);
        if (!palette_count) {
            palette_count = 1U << bits;
        }
        if (palette_count > (1U << bits) || palette_start > offset ||
            (size_t)palette_count * entry_bytes > offset - palette_start) {
            return STATUS_INVALID;
        }
    }
    const unsigned char *icc = NULL;
    size_t icc_size = 0;
    size_t pixel_end = size;
    if (color_space == 0x4d424544U) {
        uint64_t start = 14ULL + read_le32(data + 126);
        icc_size = read_le32(data + 130);
        if (icc_size < 128 || icc_size > MAX_ICC_BYTES || start > size ||
            icc_size > size - start || start < palette_start + (size_t)palette_count * entry_bytes) {
            return STATUS_INVALID;
        }
        if (start >= offset) {
            pixel_end = (size_t)start;
        } else if (start + icc_size > offset) {
            return STATUS_INVALID;
        }
        icc = data + start;
    }
    // The integer SDR transport supports up to sixteen significant bits per channel.
    if (depth > 16) {
        return STATUS_UNSUPPORTED;
    }
    uint32_t storage_depth = depth > 8 ? 16 : 8;
    if (icc && (uint64_t)width * height > MAX_PIXELS && icc_is_srgb(icc, icc_size)) {
        icc = NULL;
    }
    int status = check_raster_dimensions(width, height, !icc && color_space != 0);
    if (status != 0) {
        return status;
    }
    status = allocate_image(image, width, height, depth, storage_depth, masks[3] != 0);
    if (status != 0) {
        return status;
    }
    const unsigned char *palette = data + palette_start;
    Input input = {data, pixel_end, offset};
    if (compression == 1 || compression == 2) {
        status = bmp_rle(image, &input, palette, palette_count, bits);
        if (status != 0) {
            return status;
        }
        goto color;
    }
    size_t stride = (((size_t)width * bits + 31) / 32) * 4;
    for (uint32_t row = 0; row < height; row++) {
        const unsigned char *source = take(&input, stride);
        if (!source) {
            return STATUS_INVALID;
        }
        uint32_t y = top_down ? row : height - 1 - row;
        for (uint32_t x = 0; x < width; x++) {
            size_t index = ((size_t)y * width + x) * 4;
            unsigned char *pixel = image->pixels + index * (storage_depth == 16 ? 2 : 1);
            if (bits <= 8) {
                unsigned int index = (source[x * bits / 8] >> (8 - bits - (x * bits) % 8)) &
                    ((1U << bits) - 1);
                status = bmp_palette_pixel(image, palette, palette_count, entry_bytes, x, y, index);
                if (status != 0) {
                    return status;
                }
            } else if (bits == 24 || (bits == 32 && compression == 0)) {
                // BI_RGB uses fixed BGR/BGRX bytes; the fourth source byte is not alpha.
                unsigned int bytes = bits / 8;
                pixel[0] = source[x * bytes + 2];
                pixel[1] = source[x * bytes + 1];
                pixel[2] = source[x * bytes];
                pixel[3] = 255;
            } else {
                uint32_t value = bits == 16 ? read_u16(source + x * 2, 1) :
                    read_le32(source + x * 4);
                for (int channel = 0; channel < 4; channel++) {
                    if (storage_depth == 16) {
                        ((uint16_t *)image->pixels)[index + channel] =
                            bmp_channel(value, masks[channel], 65535);
                    } else {
                        pixel[channel] = (unsigned char)bmp_channel(value, masks[channel], 255);
                    }
                }
            }
        }
    }
color:
    if (icc) {
        return apply_icc(image, icc, icc_size, 3);
    }
    if (color_space == 0) {
        return bmp_calibrated_color(image, data);
    }
    return 0;
}

/** Decodes a TGA color entry, including the common packed 15/16-bit representation. */
static void
tga_color(const unsigned char *source, unsigned int bits, int alpha, unsigned char *pixel)
{
    if (bits <= 16) {
        uint16_t value = read_u16(source, 1);
        for (unsigned int channel = 0; channel < 3; channel++) {
            unsigned int sample = (value >> (10 - channel * 5)) & 31;
            pixel[channel] = (sample * 255 + 15) / 31;
        }
        pixel[3] = alpha ? (value & 0x8000 ? 255 : 0) : 255;
    } else {
        pixel[0] = source[2];
        pixel[1] = source[1];
        pixel[2] = source[0];
        pixel[3] = alpha ? source[3] : 255;
    }
}

/** Recognizes plausible header-only TGA, which has no mandatory magic signature. */
static int
is_tga(const unsigned char *data, size_t size)
{
    if (size < 18 || data[1] > 1 || (data[17] & 192)) {
        return 0;
    }
    unsigned int type = data[2] & 7;
    unsigned int bits = data[16];
    if (data[2] != type && data[2] != type + 8) {
        return 0;
    }
    if (type == 1) {
        return data[1] == 1 && read_u16(data + 5, 1) && (bits == 8 || bits == 16);
    }
    if (data[1] != 0) {
        return 0;
    }
    return (type == 2 && (bits == 15 || bits == 16 || bits == 24 || bits == 32)) ||
           (type == 3 && (bits == 8 || bits == 16));
}

/** Decodes raw/RLE TGA grayscale, indexed and true-color images in either origin. */
static int
decode_tga(const unsigned char *data, size_t size, Image *image)
{
    unsigned int type = data[2] & 7;
    int rle = data[2] >= 9;
    unsigned int bits = data[16];
    unsigned int attributes = data[17] & 15;
    uint32_t width = read_u16(data + 12, 1);
    uint32_t height = read_u16(data + 14, 1);
    uint32_t first = read_u16(data + 3, 1);
    uint32_t count = read_u16(data + 5, 1);
    unsigned int palette_bits = data[7];
    int indexed = type == 1;
    int gray = type == 3;
    unsigned int color_bits = indexed ? palette_bits : bits;
    if ((indexed && (data[1] != 1 || !count || (bits != 8 && bits != 16))) ||
        (!indexed && data[1] != 0) ||
        (gray && bits != 8 && bits != 16) ||
        (!gray && color_bits != 15 && color_bits != 16 && color_bits != 24 && color_bits != 32)) {
        return STATUS_UNSUPPORTED;
    }
    int alpha = (gray && bits == 16 && attributes == 8) ||
        (!gray && ((color_bits == 16 && attributes == 1) || (color_bits == 32 && attributes == 8)));
    if (attributes && !alpha) {
        return STATUS_UNSUPPORTED;
    }
    int premultiplied = 0;
    const unsigned char *correction = NULL;
    size_t correction_offset = 0;
    // TGA 2.0 extension may declare premultiplied alpha or custom gamma.
    if (size >= 26 && memcmp(data + size - 18, "TRUEVISION-XFILE.\0", 18) == 0) {
        uint32_t extension = read_le32(data + size - 26);
        if (extension) {
            if (extension > size - 26 || size - 26 - extension < 495 ||
                read_u16(data + extension, 1) < 495) {
                return STATUS_INVALID;
            }
            const unsigned char *ext = data + extension;
            if (ext[494] > 4) {
                return STATUS_UNSUPPORTED;
            }
            correction_offset = read_le32(ext + 482);
            if (correction_offset) {
                if (correction_offset < 18 || correction_offset > size - 26 ||
                    size - 26 - correction_offset < 2048 ||
                    (correction_offset < (size_t)extension + 495 &&
                     correction_offset + 2048 > extension)) {
                    return STATUS_INVALID;
                }
                correction = data + correction_offset;
            }
            unsigned int numerator = read_u16(ext + 478, 1);
            unsigned int denominator = read_u16(ext + 480, 1);
            if (numerator && !denominator) {
                return STATUS_INVALID;
            }
            if (numerator) {
                double exponent = (double)numerator / denominator;
                if (exponent < 0.1 || exponent > 16) {
                    return STATUS_UNSUPPORTED;
                }
                image->gamma = 1.0 / exponent;
            }
            if (ext[494] == 0 || ext[494] == 1) {
                alpha = 0;
            } else if (ext[494] >= 3 && !alpha) {
                return STATUS_INVALID;
            }
            premultiplied = ext[494] == 4;
        }
        size -= 26;
        if (extension) {
            size = extension;
        }
        if (correction && correction_offset < size) {
            size = correction_offset;
        }
    }
    Input input = {data, size, 18};
    if (size < 18 || !take(&input, data[0])) {
        return STATUS_INVALID;
    }
    const unsigned char *palette = NULL;
    unsigned int palette_bytes = (palette_bits + 7) / 8;
    if (indexed) {
        palette = take(&input, (size_t)count * palette_bytes);
        if (!palette) {
            return STATUS_INVALID;
        }
    }
    int status = allocate_image(image, width, height, 8, 8, alpha);
    if (status != 0) {
        return status;
    }
    size_t total = (size_t)width * height;
    for (size_t index = 0; index < total;) {
        unsigned int run = 1;
        int repeat = 0;
        if (rle) {
            const unsigned char *packet = take(&input, 1);
            if (!packet) {
                return STATUS_INVALID;
            }
            run = (packet[0] & 127) + 1;
            repeat = (packet[0] & 128) != 0;
        }
        if (run > total - index) {
            return STATUS_INVALID;
        }
        const unsigned char *source = NULL;
        for (unsigned int member = 0; member < run; member++, index++) {
            if (!repeat || member == 0) {
                source = take(&input, (bits + 7) / 8);
            }
            if (!source) {
                return STATUS_INVALID;
            }
            uint32_t x = index % width;
            uint32_t y = index / width;
            if (data[17] & 16) {
                x = width - 1 - x;
            }
            if (!(data[17] & 32)) {
                y = height - 1 - y;
            }
            unsigned char *pixel = image->pixels + ((size_t)y * width + x) * 4;
            if (indexed) {
                uint32_t color = bits == 8 ? source[0] : read_u16(source, 1);
                if (color < first || color - first >= count) {
                    return STATUS_INVALID;
                }
                tga_color(palette + (color - first) * palette_bytes, palette_bits, alpha, pixel);
            } else if (gray) {
                pixel[0] = pixel[1] = pixel[2] = source[0];
                pixel[3] = alpha ? source[1] : 255;
            } else {
                tga_color(source, bits, alpha, pixel);
            }
            if (premultiplied) {
                for (unsigned int channel = 0; channel < 3; channel++) {
                    unsigned int straight = pixel[3] == 0 ? 0 :
                        (pixel[channel] * 255U + pixel[3] / 2) / pixel[3];
                    pixel[channel] = (unsigned char)(straight > 255 ? 255 : straight);
                }
            }
        }
    }
    if (correction) {
        uint16_t *corrected = malloc(total * 4 * sizeof *corrected);
        if (!corrected) {
            return STATUS_LIMIT;
        }
        for (size_t index = 0; index < total; index++) {
            const unsigned char *pixel = image->pixels + index * 4;
            for (unsigned int channel = 0; channel < 4; channel++) {
                unsigned int component = (channel + 1) % 4;
                corrected[index * 4 + channel] = channel == 3 && !alpha ? 65535 :
                    read_u16(correction + (size_t)pixel[channel] * 8 + component * 2, 1);
            }
        }
        free(image->pixels);
        image->pixels = (unsigned char *)corrected;
        image->storage_depth = 16;
    }
    return 0;
}

/** Selects an implemented codec by content inside the isolated process. */
static int
decode(const unsigned char *data, size_t size, Image *image,
       uint32_t render_width, uint32_t render_height)
{
    const int jxl = (size >= 2 && data[0] == 0xff && data[1] == 0x0a) ||
        (size >= 12 && !memcmp(data, "\0\0\0\x0cJXL \r\n\x87\n", 12));
    const int gif = size >= 6 && (!memcmp(data, "GIF87a", 6) || !memcmp(data, "GIF89a", 6));
    if ((image->validated_jxl_count && !jxl) || (image->validated_gif_count && !gif)) {
        return STATUS_INVALID;
    }
    if (size >= 8 && png_sig_cmp(data, 0, 8) == 0) {
        image->format = FORMAT_PNG;
        for (size_t offset = 8; size - offset >= 12;) {
            uint32_t length = read_be32(data + offset);
            if (length > size - offset - 12) {
                break;
            }
            if (!memcmp(data + offset + 4, "acTL", 4)) {
                return decode_apng(data, size, image);
            }
            offset += 12 + length;
        }
        return decode_png(data, size, image);
    }
    if (size >= 2 && data[0] == 255 && data[1] == 216) {
        if (is_ultra_hdr(data, size)) {
            image->format = FORMAT_ULTRA_HDR;
            return decode_ultra_hdr(data, size, image);
        }
        image->format = FORMAT_JPEG;
        return decode_jpeg(data, size, image);
    }
    if (size >= 4 && (!memcmp(data, "II\x2a\0", 4) || !memcmp(data, "MM\0\x2a", 4) ||
                      !memcmp(data, "II\x2b\0", 4) || !memcmp(data, "MM\0\x2b", 4))) {
        // A TIFF-based camera negative is not its embedded preview or ordinary TIFF raster.
        int raw_status = decode_raw(data, size, image);
        if (raw_status != STATUS_UNSUPPORTED || image->format == FORMAT_RAW) {
            return raw_status;
        }
        image->format = FORMAT_TIFF;
        return decode_tiff(data, size, image);
    }
    if (size >= 12 && !memcmp(data, "RIFF", 4) && !memcmp(data + 8, "WEBP", 4)) {
        image->format = FORMAT_WEBP;
        return decode_webp(data, size, image);
    }
    if (gif) {
        image->format = FORMAT_GIF;
        return decode_gif(data, size, image);
    }
    if (size >= 2 && !memcmp(data, "BM", 2)) {
        image->format = FORMAT_BMP;
        return decode_bmp(data, size, image);
    }
    if (size >= 4 && !memcmp(data, "qoif", 4)) {
        image->format = FORMAT_QOI;
        return decode_qoi(data, size, image);
    }
    if (size >= 4 && !memcmp(data, "DDS ", 4)) {
        image->format = FORMAT_DDS;
        return decode_dds(data, size, image);
    }
    if (size >= 12 && !memcmp(data, "\xabKTX 11\xbb\r\n\x1a\n", 12)) {
        image->format = FORMAT_KTX;
        return decode_ktx(data, size, image);
    }
    if (size >= 12 && !memcmp(data, "\xabKTX 20\xbb\r\n\x1a\n", 12)) {
        image->format = FORMAT_KTX2;
        return decode_ktx2(data, size, image);
    }
    if (size >= 4 && !memcmp(data, "\x13\xab\xa1\x5c", 4)) {
        image->format = FORMAT_ASTC;
        return decode_astc(data, size, image);
    }
    if (size >= 4 && !memcmp(data, "\0\0\1\0", 4)) {
        image->format = FORMAT_ICO;
        return decode_ico(data, size, image);
    }
    if (size >= 4 && !memcmp(data, "icns", 4)) {
        image->format = FORMAT_ICNS;
        return decode_icns(data, size, image);
    }
    if (size >= 12 && !memcmp(data, "\0\0\0\x0cjP  \r\n\x87\n", 12)) {
        image->format = FORMAT_JP2;
        return decode_jp2(data, size, image, 0, 0);
    }
    if (size >= 4 && !memcmp(data, "\xff\x4f\xff\x51", 4)) {
        image->format = FORMAT_J2K;
        return decode_jp2(data, size, image, 1, 0);
    }
    if (size >= 4 && !memcmp(data, "8BPS", 4)) {
        return decode_psd(data, size, image);
    }
    if (size >= 12 && !memcmp(data + 4, "ftypcrx ", 8)) {
        return decode_raw(data, size, image);
    }
    if (is_avif(data, size)) {
        image->format = FORMAT_AVIF;
        return decode_avif(data, size, image);
    }
    if (is_heif(data, size)) {
        image->format = FORMAT_HEIF;
        return decode_heif(data, size, image);
    }
    if (jxl) {
        image->format = FORMAT_JXL;
        return decode_jxl(data, size, image);
    }
    if (size >= 4 && !memcmp(data, "\x76\x2f\x31\x01", 4)) {
        image->format = FORMAT_EXR;
        return decode_exr(data, size, image);
    }
    if (size >= 6 && (!memcmp(data, "#?RGBE", 6) ||
                      (size >= 10 && !memcmp(data, "#?RADIANCE", 10)))) {
        image->format = FORMAT_RADIANCE;
        return decode_radiance(data, size, image);
    }
    if (size >= 3 && data[0] == 'P' && (data[1] == 'F' || data[1] == 'f') &&
        (data[2] == '\n' || data[2] == '\r' || data[2] == ' ')) {
        image->format = FORMAT_PFM;
        return decode_pfm(data, size, image);
    }
    if (size >= 2 && data[0] == 'P' && data[1] >= '1' && data[1] <= '7') {
        return decode_pnm(data, size, image);
    }
    if (size >= 8 && !memcmp(data, "farbfeld", 8)) {
        image->format = FORMAT_FARBFELD;
        return decode_farbfeld(data, size, image);
    }
    if (size && data[0] == 10 && (size < 4 ||
        ((data[1] == 0 || data[1] == 2 || data[1] == 3 || data[1] == 4 || data[1] == 5) &&
         data[2] <= 1 && (data[3] == 1 || data[3] == 2 || data[3] == 4 || data[3] == 8)))) {
        image->format = FORMAT_PCX;
        return decode_pcx(data, size, image);
    }
    if (size >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
        image->format = FORMAT_SVGZ;
        return decode_svg(data, size, image, 1, render_width, render_height);
    }
    size_t text_start = size >= 3 && !memcmp(data, "\xef\xbb\xbf", 3) ? 3 : 0;
    while (text_start < size && (data[text_start] == ' ' || data[text_start] == '\t' ||
           data[text_start] == '\r' || data[text_start] == '\n')) {
        text_start++;
    }
    // XML markup starts with text, not a TGA image-ID length of 0x3c.
    unsigned int next = size - text_start >= 2 ? data[text_start + 1] : 0;
    if ((text_start < size && data[text_start] == '<' &&
         (next == '!' || next == '?' || next == '_' || next == ':' || next >= 128 ||
          (next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z'))) ||
        (size >= 2 && (!memcmp(data, "\xff\xfe", 2) || !memcmp(data, "\xfe\xff", 2))) ||
        (size >= 4 && (!memcmp(data, "<\0?\0", 4) || !memcmp(data, "\0<\0?", 4)))) {
        image->format = FORMAT_SVG;
        return decode_svg(data, size, image, 0, render_width, render_height);
    }
    int text_format = legacy_text_format(data, size);
    if (text_format == FORMAT_XBM || text_format == FORMAT_XPM) {
        image->format = (enum Format)text_format;
        return text_format == FORMAT_XBM ? decode_xbm(data, size, image) : decode_xpm(data, size, image);
    }
    // LibRaw recognizes the remaining supported non-TIFF camera containers from bytes.
    if (size >= 128) {
        int raw_status = decode_raw(data, size, image);
        if (raw_status != STATUS_UNSUPPORTED || image->format == FORMAT_RAW) {
            return raw_status;
        }
    }
    // WBMP has no distinctive magic; an exact type-zero raster wins over footerless TGA.
    if (size >= 2 && data[0] == 0 && data[1] == 0 &&
        (is_wbmp(data, size) || !is_tga(data, size))) {
        image->format = FORMAT_WBMP;
        return decode_wbmp(data, size, image);
    }
    if (is_tga(data, size)) {
        image->format = FORMAT_TGA;
        return decode_tga(data, size, image);
    }
    return STATUS_UNSUPPORTED;
}

/** Normalizes an explicit SDR power transfer to sRGB without reducing precision. */
static int
normalize_transfer(Image *image)
{
    if (image->gamma == 0.0) {
        return 0;
    }
    unsigned int maximum = image->storage_depth == 16 ? 65535 : 255;
    uint16_t *table = malloc((maximum + 1U) * sizeof *table);
    if (table == NULL) {
        return STATUS_LIMIT;
    }
    for (unsigned int sample = 0; sample <= maximum; sample++) {
        double linear = pow(sample / (double)maximum, 1.0 / image->gamma);
        double encoded = linear <= 0.0031308 ? 12.92 * linear :
            1.055 * pow(linear, 1.0 / 2.4) - 0.055;
        table[sample] = (uint16_t)(encoded * maximum + 0.5);
    }
    size_t count = (size_t)image->width * image->height;
    for (size_t index = 0; index < count; index++) {
        for (unsigned int channel = 0; channel < 3; channel++) {
            size_t offset = index * 4 + channel;
            if (image->storage_depth == 16) {
                uint16_t *samples = (uint16_t *)image->pixels;
                samples[offset] = table[samples[offset]];
            } else {
                image->pixels[offset] = (unsigned char)table[image->pixels[offset]];
            }
        }
    }
    free(table);
    return 0;
}

/** Writes the common validated metadata header and complete native-endian pixel payload. */
static int
write_image(const Image *image, int indexed)
{
    unsigned char header[76];
    write_le32(header, image->width);
    write_le32(header + 4, image->height);
    write_le32(header + 8, image->alpha);
    write_le32(header + 12, image->format);
    write_le32(header + 16, image->depth);
    write_le32(header + 20, image->storage_depth);
    write_le32(header + 24, image->hdr);
    write_le32(header + 28, image->primaries ? image->primaries : 1);
    write_le32(header + 32, image->transfer ? image->transfer : 13);
    write_le32(header + 36, image->mastering_max);
    write_le32(header + 40, image->mastering_min);
    write_le32(header + 44, image->max_cll);
    write_le32(header + 48, image->max_fall);
    write_le32(header + 52, image->intensity_target);
    write_le32(header + 56, image->gain_headroom);
    write_le32(header + 60, image->count);
    write_le32(header + 64, image->selected);
    write_le32(header + 68, image->duration);
    write_le32(header + 72, image->plays);
    size_t header_size = indexed ? sizeof header : 60;
    size_t bytes = (size_t)image->width * image->height * (image->storage_depth / 8 * 4);
    return fwrite(header, 1, header_size, stdout) == header_size &&
        fwrite(image->pixels, 1, bytes, stdout) == bytes &&
        fflush(stdout) == 0 ? 0 : STATUS_INVALID;
}

/** Parses an unsigned decimal value within the supplied bound, without overflow. */
static int
parse_bounded_decimal(const char *text, uint32_t maximum, uint32_t *value)
{
    *value = 0;
    if (!*text) {
        return 0;
    }
    for (; *text; text++) {
        if (*text < '0' || *text > '9') {
            return 0;
        }
        unsigned int digit = (unsigned int)(*text - '0');
        if (*value > maximum / 10 ||
            (*value == maximum / 10 && digit > maximum % 10)) {
            return 0;
        }
        *value = *value * 10 + digit;
    }
    return 1;
}

/** Applies the same final metadata, layout and color checks to every response. */
static int
validate_output(Image *image, uint32_t requested)
{
    int status = 0;
    if (!status && image->count == 1) {
        image->duration = 0;
        image->plays = 1;
    }
    if (!status && ((requested != DEFAULT_IMAGE && requested != image->selected) ||
        !image->count || image->count > MAX_IMAGES || image->selected >= image->count ||
        image->duration > MAX_FRAME_MS || (!image->duration && image->plays != 1))) {
        status = STATUS_INVALID;
    }
    if (status == 0) {
        status = check_image_layout(image, image->width, image->height, image->storage_depth);
    }
    if (status == 0) {
        status = normalize_transfer(image);
    }
    if (status == 0 && image->storage_depth == 32) {
        const float *samples = (const float *)image->pixels;
        for (size_t index = 0; index < (size_t)image->width * image->height * 4; index++) {
            if (!isfinite(samples[index]) ||
                (index % 4 == 3 && (samples[index] < 0 || samples[index] > 1))) {
                status = STATUS_INVALID;
                break;
            }
        }
    }
    if (status == 0 && (image->mastering_max > 100000000U ||
            image->mastering_min > image->mastering_max || image->max_cll > 100000000U ||
            image->max_fall > 100000000U || (image->max_cll && image->max_fall > image->max_cll) ||
            image->intensity_target > 100000000U || image->gain_headroom > 16000U)) {
        status = STATUS_INVALID;
    }
    return status;
}

/** Writes a bounded AVIF window only after all of its outputs have validated. */
static int
write_avif_batch(const unsigned char *data, size_t size, uint32_t index, uint32_t frames)
{
    Image images[MAX_AVIF_BATCH_FRAMES] = {0};
    images[0].requested = index;
    int status = decode_avif_batch(data, size, images, frames);
    for (uint32_t i = 0; !status && i < frames; i++) {
        status = validate_output(&images[i], index + i);
        if (i && status) {
            status = STATUS_UNSUPPORTED;
        }
    }
    for (uint32_t i = 0; !status && i < frames; i++) {
        status = write_image(&images[i], 1);
    }
    for (uint32_t i = 0; i < frames; i++) {
        free(images[i].pixels);
    }
    return status;
}

/** Reads one bounded input, dispatches the codec and emits only successful results. */
int
main(int argc, char **argv)
{
    uint32_t render_width = 0, render_height = 0;
    int validated_jxl = argc == 4 && !strcmp(argv[1], "--validated-jxl-index");
    int validated_gif = argc == 4 && !strcmp(argv[1], "--validated-gif-index");
    int avif_batch = argc == 4 && !strcmp(argv[1], "--avif-range-index");
    int validated = validated_jxl || validated_gif;
    int indexed = avif_batch || validated || (argc == 3 && !strcmp(argv[1], "--image-index"));
    uint32_t requested = DEFAULT_IMAGE, validated_count = 0, batch_frames = 0;
    if (indexed) {
        if (strcmp(argv[2], "default") &&
            !parse_bounded_decimal(argv[2], MAX_IMAGES - 1, &requested)) {
            return STATUS_INVALID;
        }
        if (avif_batch && (!parse_bounded_decimal(argv[3], MAX_AVIF_BATCH_FRAMES, &batch_frames) ||
            batch_frames < 2 || requested == DEFAULT_IMAGE || requested > MAX_IMAGES - batch_frames)) {
            return STATUS_INVALID;
        }
        if (validated && (!parse_bounded_decimal(argv[3], MAX_IMAGES, &validated_count) ||
            validated_count < 2 || requested >= validated_count)) {
            return STATUS_INVALID;
        }
    } else if (argc != 1) {
        if (argc != 4 || strcmp(argv[1], "--vector-size") ||
            !parse_bounded_decimal(argv[2], MAX_DIMENSION, &render_width) ||
            !parse_bounded_decimal(argv[3], MAX_DIMENSION, &render_height) ||
            !render_width || !render_height) {
            return STATUS_INVALID;
        }
        int dimension_status = check_dimensions(render_width, render_height);
        if (dimension_status) {
            return dimension_status;
        }
    }
    uint8_t *input = NULL;
    size_t size = 0;
    int status = read_encoded_input(stdin, &input, &size);
    if (status) {
        return status;
    }
    if (avif_batch) {
        status = size > MAX_ENCODED_BYTES ? STATUS_LIMIT :
            write_avif_batch(input, size, requested, batch_frames);
        free(input);
        return status;
    }
    Image image = {.requested = requested,
                   .validated_jxl_count = validated_jxl ? validated_count : 0,
                   .validated_gif_count = validated_gif ? validated_count : 0,
                   .count = 1, .plays = 1};
    // The larger input allowance is reserved for recognized camera negatives.
    if (size > MAX_ENCODED_BYTES) {
        status = render_width || validated ? STATUS_LIMIT : decode_raw(input, size, &image);
        if (status == STATUS_UNSUPPORTED && image.format != FORMAT_RAW) {
            status = STATUS_LIMIT;
        }
    } else {
        status = decode(input, size, &image, render_width, render_height);
    }
    free(input);
    if (!status && render_width && image.format != FORMAT_SVG && image.format != FORMAT_SVGZ) {
        status = STATUS_UNSUPPORTED;
    }
    if (status == 0) {
        status = validate_output(&image, requested);
    }
    if (status == 0) {
        status = write_image(&image, indexed);
    }
    free(image.pixels);
    return status;
}
