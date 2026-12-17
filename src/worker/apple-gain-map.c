#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <libheif/heif.h>

#include "decode-private.h"

/** Reads a bounded TIFF field in its declared byte order. */
static uint32_t
field(const unsigned char *data, unsigned int bytes, int little)
{
    uint32_t value = 0;
    for (unsigned int index = 0; index < bytes; index++) {
        value = (value << 8) | data[little ? bytes - index - 1 : index];
    }
    return value;
}

/** Locates one unique entry in a bounded TIFF directory, without following arbitrary links. */
static const unsigned char *
entry_for(const unsigned char *data, size_t size, size_t offset, int little, unsigned int tag)
{
    if (offset > size || size - offset < 2) {
        return NULL;
    }
    unsigned int count = field(data + offset, 2, little);
    if (count > (size - offset - 2) / 12) {
        return NULL;
    }
    const unsigned char *found = NULL;
    for (unsigned int index = 0; index < count; index++) {
        const unsigned char *entry = data + offset + 2 + index * 12;
        if (field(entry, 2, little) == tag) {
            if (found) {
                return NULL;
            }
            found = entry;
        }
    }
    return found;
}

/** Reads one signed rational from Apple's big-endian MakerNote. */
static int
maker_value(const unsigned char *data, size_t size, unsigned int tag, double *value)
{
    const unsigned char *entry = entry_for(data, size, 14, 0, tag);
    if (!entry || field(entry + 2, 2, 0) != 10 || field(entry + 4, 4, 0) != 1) {
        return 0;
    }
    size_t offset = field(entry + 8, 4, 0);
    if (offset > size || size - offset < 8) {
        return 0;
    }
    int32_t numerator = (int32_t)field(data + offset, 4, 0);
    int32_t denominator = (int32_t)field(data + offset + 4, 4, 0);
    if (!denominator) {
        return 0;
    }
    *value = (double)numerator / denominator;
    return 1;
}

/** Interprets only the documented Apple gain-map headroom tags in the HEIF Exif item. */
int
apple_gain_headroom(const unsigned char *data, size_t size, double *headroom)
{
    if (size < 12) {
        return 0;
    }
    size_t offset = field(data, 4, 0);
    if (offset > size - 12) {
        return 0;
    }
    data += 4 + offset;
    size -= 4 + offset;
    int little = !memcmp(data, "II", 2);
    if ((!little && memcmp(data, "MM", 2)) || field(data + 2, 2, little) != 42) {
        return 0;
    }
    const unsigned char *exif = entry_for(data, size, field(data + 4, 4, little), little, 0x8769);
    if (!exif || field(exif + 2, 2, little) != 4 || field(exif + 4, 4, little) != 1) {
        return 0;
    }
    const unsigned char *maker = entry_for(data, size, field(exif + 8, 4, little), little, 0x927c);
    if (!maker || field(maker + 2, 2, little) != 7) {
        return 0;
    }
    size_t length = field(maker + 4, 4, little);
    offset = field(maker + 8, 4, little);
    if (length < 16 || offset > size || length > size - offset) {
        return 0;
    }
    const unsigned char *note = data + offset;
    double first, second;
    if (memcmp(note, "Apple iOS\0\0\1MM", 14) ||
        !maker_value(note, length, 33, &first) || !maker_value(note, length, 48, &second)) {
        return 0;
    }
    // Apple documents four branches, using MakerNote 33 to select the exposure model.
    double stops = first < 1 ? (second <= 0.01 ? 1.8 - 20 * second : 1.601 - 0.101 * second) :
        (second <= 0.01 ? 3.0 - 70 * second : 2.303 - 0.303 * second);
    if (!isfinite(stops) || stops > 16) {
        return 0;
    }
    *headroom = fmax(0, stops);
    return 1;
}

/** Checks the version property on the recognized gain-map item or its primary image. */
static int
has_gain_version(const struct heif_image_handle *handle)
{
    int count = heif_image_handle_get_number_of_metadata_blocks(handle, "mime");
    if (count <= 0 || count > 64) {
        return 0;
    }
    heif_item_id ids[64];
    count = heif_image_handle_get_list_of_metadata_block_IDs(handle, "mime", ids, count);
    for (int index = 0; index < count; index++) {
        const char *type = heif_image_handle_get_metadata_content_type(handle, ids[index]);
        if (!type || strcmp(type, "application/rdf+xml")) {
            continue;
        }
        size_t size = heif_image_handle_get_metadata_size(handle, ids[index]);
        if (!size || size > 1024 * 1024) {
            continue;
        }
        char *text = malloc(size + 1);
        if (!text) {
            return 0;
        }
        int valid = 0;
        if (heif_image_handle_get_metadata(handle, ids[index], text).code == heif_error_Ok) {
            text[size] = 0;
            // The documented Apple version is 65536, in either RDF attribute or element form.
            valid = strstr(text, ":HDRGainMapVersion=\"65536\"") != NULL ||
                strstr(text, ":HDRGainMapVersion='65536'") != NULL ||
                strstr(text, ":HDRGainMapVersion>65536</") != NULL;
        }
        free(text);
        if (valid) {
            return 1;
        }
    }
    return 0;
}

/** Linearizes an SDR sample with the source's qualified transfer function. */
static double
linear_sample(double value, unsigned int transfer)
{
    if (transfer == 8) {
        return value;
    }
    if (transfer == 1) {
        return value < 0.081 ? value / 4.5 : pow((value + 0.099) / 1.099, 1.0 / 0.45);
    }
    return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
}

/** Samples a reduced gain plane bilinearly at the base pixel center, extending edge samples. */
static double
sample_gain(const uint8_t *map, size_t stride, uint32_t width, uint32_t height, double x, double y)
{
    x = fmax(0, fmin(width - 1, x));
    y = fmax(0, fmin(height - 1, y));
    uint32_t x0 = (uint32_t)x, y0 = (uint32_t)y;
    uint32_t x1 = x0 + (x0 + 1 < width), y1 = y0 + (y0 + 1 < height);
    double a = x - x0, b = y - y0;
    double top = map[(size_t)y0 * stride + x0] * (1 - a) + map[(size_t)y0 * stride + x1] * a;
    double bottom = map[(size_t)y1 * stride + x0] * (1 - a) + map[(size_t)y1 * stride + x1] * a;
    return linear_sample((top * (1 - b) + bottom * b) / 255.0, 1);
}

/** Reconstructs the documented legacy Apple rendition in linear RGB, retaining straight alpha. */
int
apply_apple_gain(Image *image, const uint8_t *map, size_t stride, uint32_t width,
                 uint32_t height, double stops)
{
    if (!image || !image->pixels || check_dimensions(image->width, image->height) != 0 ||
        (image->storage_depth != 8 && image->storage_depth != 16 && image->storage_depth != 32) ||
        !map || !width || !height || stride < width || !isfinite(stops) || stops < 0 || stops > 16 ||
        image->hdr || (image->transfer != 1 && image->transfer != 8 && image->transfer != 13) ||
        check_dimensions(width, height) != 0) {
        return STATUS_INVALID;
    }
    size_t count = (size_t)image->width * image->height;
    float *pixels = image->storage_depth == 32 ? (float *)image->pixels :
        malloc(count * 4 * sizeof *pixels);
    if (!pixels) {
        return STATUS_LIMIT;
    }
    double headroom = exp2(stops);
    double table[256];
    int use_table = image->storage_depth == 8 && count > 256 / 3;
    if (use_table) {
        for (unsigned int index = 0; index < 256; index++) {
            table[index] = linear_sample(index / 255.0, image->transfer);
        }
    }
    for (uint32_t y = 0; y < image->height; y++) {
        for (uint32_t x = 0; x < image->width; x++) {
            double gain = sample_gain(map, stride, width, height,
                (x + 0.5) * width / image->width - 0.5, (y + 0.5) * height / image->height - 0.5);
            size_t index = ((size_t)y * image->width + x) * 4;
            double scale = 1 + (headroom - 1) * gain;
            for (unsigned int c = 0; c < 4; c++) {
                double sample = image->storage_depth == 32 ? ((float *)image->pixels)[index + c] :
                    image->storage_depth == 16 ? ((uint16_t *)image->pixels)[index + c] / 65535.0 :
                    image->pixels[index + c] / 255.0;
                pixels[index + c] = (float)(c == 3 ? sample :
                    (use_table ? table[image->pixels[index + c]] :
                     linear_sample(sample, image->transfer)) * scale);
            }
        }
    }
    if ((unsigned char *)pixels != image->pixels) {
        free(image->pixels);
        image->pixels = (unsigned char *)pixels;
    }
    image->storage_depth = 32;
    image->transfer = 8;
    image->hdr = stops > 0;
    image->gain_headroom = (uint32_t)lround(stops * 1000);
    if (image->hdr && !image->gain_headroom) {
        image->gain_headroom = 1;
    }
    return 0;
}

/** Obtains the bounded legacy gain-map auxiliary and its declared headroom through libheif. */
int
decode_apple_gain(const struct heif_image_handle *base, const struct heif_image_handle *gain,
                  Image *image)
{
    if (!has_gain_version(gain) && !has_gain_version(base)) {
        return STATUS_UNSUPPORTED;
    }
    heif_item_id id;
    if (heif_image_handle_get_number_of_metadata_blocks(base, "Exif") != 1 ||
        heif_image_handle_get_list_of_metadata_block_IDs(base, "Exif", &id, 1) != 1) {
        return STATUS_UNSUPPORTED;
    }
    size_t size = heif_image_handle_get_metadata_size(base, id);
    if (size < 12 || size > 1024 * 1024) {
        return STATUS_INVALID;
    }
    unsigned char *exif = malloc(size);
    if (!exif) {
        return STATUS_LIMIT;
    }
    double stops;
    int valid = heif_image_handle_get_metadata(base, id, exif).code == heif_error_Ok &&
        apple_gain_headroom(exif, size, &stops);
    free(exif);
    if (!valid || stops <= 0) {
        return STATUS_INVALID;
    }
    int width = heif_image_handle_get_ispe_width(gain), height = heif_image_handle_get_ispe_height(gain);
    if (check_dimensions(width, height) != 0 || heif_image_handle_has_alpha_channel(gain) ||
        heif_image_handle_get_luma_bits_per_pixel(gain) != 8 ||
        image->width != (uint32_t)heif_image_handle_get_ispe_width(base) ||
        image->height != (uint32_t)heif_image_handle_get_ispe_height(base)) {
        return STATUS_UNSUPPORTED;
    }
    // Restrict to aligned proportional geometry, allowing one pixel of rounding in a reduced map.
    if (fabs((double)width * image->height - (double)height * image->width) >
        fmax(image->width, image->height)) {
        return STATUS_UNSUPPORTED;
    }
    struct heif_image *decoded = NULL;
    struct heif_decoding_options *options = heif_decoding_options_alloc();
    if (!options) {
        return STATUS_LIMIT;
    }
    options->ignore_transformations = 1;
    options->strict_decoding = 1;
#if LIBHEIF_HAVE_VERSION(1, 21, 0)
    // Match primary HEIF decoding under the worker's single-process limit.
    if (options->version >= 8) {
        options->num_codec_threads = 1;
    }
#endif
    int status = STATUS_INVALID;
    if (heif_decode_image(gain, &decoded, heif_colorspace_monochrome,
                          heif_chroma_monochrome, options).code == heif_error_Ok) {
        int stride;
        const uint8_t *map = heif_image_get_plane_readonly(decoded, heif_channel_Y, &stride);
        if (map && stride >= width && heif_image_get_width(decoded, heif_channel_Y) == width &&
            heif_image_get_height(decoded, heif_channel_Y) == height &&
            heif_image_get_bits_per_pixel_range(decoded, heif_channel_Y) == 8) {
            status = apply_apple_gain(image, map, stride, width, height, stops);
        }
    }
    if (decoded) {
        heif_image_release(decoded);
    }
    heif_decoding_options_free(options);
    return status;
}
