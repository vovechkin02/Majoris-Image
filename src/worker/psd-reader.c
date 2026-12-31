#include "decode-private.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/** Reads an unsigned big-endian Photoshop field of up to eight bytes. */
static uint64_t
psd_number(const uint8_t *data, unsigned int bytes)
{
    uint64_t value = 0;
    for (unsigned int i = 0; i < bytes; i++) {
        value = (value << 8) | data[i];
    }
    return value;
}

/** Consumes one length-prefixed section without interpreting its contents. */
static int
psd_section(const uint8_t **data, size_t *size, unsigned int length_bytes,
            const uint8_t **section, size_t *length)
{
    if (*size < length_bytes) {
        return STATUS_INVALID;
    }
    uint64_t count = psd_number(*data, length_bytes);
    if (count > *size - length_bytes) {
        return STATUS_INVALID;
    }
    *section = *data + length_bytes;
    *length = (size_t)count;
    *data += length_bytes + *length;
    *size -= length_bytes + *length;
    return 0;
}

/** Extracts the embedded composite ICC profile and optional indexed transparency. */
static int
psd_resources(const uint8_t *data, size_t size, const uint8_t **icc, size_t *icc_size,
              int *transparent, int *merged)
{
    while (size) {
        if (size < 12 || memcmp(data, "8BIM", 4)) {
            return STATUS_INVALID;
        }
        unsigned int id = (unsigned int)psd_number(data + 4, 2);
        size_t name = ((size_t)data[6] + 2) & ~(size_t)1;
        if (name > size - 10) {
            return STATUS_INVALID;
        }
        data += 6 + name;
        size -= 6 + name;
        const uint8_t *resource;
        size_t length;
        int status = psd_section(&data, &size, 4, &resource, &length);
        if (status || (length & 1 && !size)) {
            return STATUS_INVALID;
        }
        if (id == 1039) {
            if (*icc || length < 128 || length > MAX_ICC_BYTES) {
                return STATUS_INVALID;
            }
            *icc = resource;
            *icc_size = length;
        } else if (id == 1047 && length == 2) {
            *transparent = (int)psd_number(resource, 2);
        } else if (id == 1057 && length >= 5) {
            // Version-info resource identifies documents saved without a merged image.
            *merged = resource[4] != 0;
        }
        data += length & 1;
        size -= length & 1;
    }
    return 0;
}

/** Reads the merged-alpha flag from ordinary or high-precision layer-info headers. */
static int
psd_merged_alpha(const uint8_t *data, size_t size, unsigned int version,
                 unsigned int depth, int *alpha)
{
    if (!size) {
        return 0;
    }
    const uint8_t *info;
    size_t length;
    if (psd_section(&data, &size, version == 2 ? 8 : 4, &info, &length) ||
        (length && length < 2)) {
        return STATUS_INVALID;
    }
    if (length) {
        *alpha = (info[0] & 128) != 0;
        return 0;
    }
    if (!size || depth < 16) {
        return 0;
    }
    // High-precision Photoshop files may store layer info in Lr16/Lr32 instead.
    // Skip the global mask, then inspect only bounded tagged-block headers.
    if (psd_section(&data, &size, 4, &info, &length)) {
        return STATUS_INVALID;
    }
    while (size) {
        if (size < 12 || (memcmp(data, "8BIM", 4) && memcmp(data, "8B64", 4))) {
            return STATUS_INVALID;
        }
        const uint8_t *key = data + 4;
        int matching = !memcmp(key, depth == 16 ? "Lr16" : "Lr32", 4);
        int wide = !memcmp(data, "8B64", 4);
        if (version == 2 && !wide) {
            const char *keys[] = {"LMsk", "Lr16", "Lr32", "Layr", "Mt16", "Mt32", "Mtrn",
                                  "Alph", "FMsk", "lnk2", "FEid", "FXid", "PxSD"};
            for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
                wide |= !memcmp(key, keys[i], 4);
            }
        }
        data += 8;
        size -= 8;
        if (psd_section(&data, &size, wide ? 8 : 4, &info, &length)) {
            return STATUS_INVALID;
        }
        if (matching) {
            if (length < 2) {
                return STATUS_INVALID;
            }
            *alpha = (info[0] & 128) != 0;
            return 0;
        }
        size_t padding = (4 - length % 4) % 4;
        if (padding > size) {
            return STATUS_INVALID;
        }
        data += padding;
        size -= padding;
    }
    return 0;
}

/** Expands one PackBits row, rejecting runs beyond either declared boundary. */
static int
psd_packbits(const uint8_t *data, size_t size, uint8_t *row, size_t length)
{
    size_t written = 0;
    while (size) {
        unsigned int control = *data++;
        size--;
        if (control == 128) {
            continue;
        }
        size_t count = control < 128 ? control + 1 : 257 - control;
        size_t consumed = control < 128 ? count : 1;
        if (count > length - written || consumed > size) {
            return STATUS_INVALID;
        }
        if (control < 128) {
            memcpy(row + written, data, count);
        } else {
            memset(row + written, *data, count);
        }
        written += count;
        data += consumed;
        size -= consumed;
    }
    return written == length ? 0 : STATUS_INVALID;
}

/** Reverses Photoshop's row-local ZIP predictors in big-endian sample order. */
static int
psd_prediction(uint8_t *pixels, size_t rows, size_t stride, unsigned int depth)
{
    if (depth != 8 && depth != 16 && depth != 32) {
        return STATUS_UNSUPPORTED;
    }
    uint8_t *temporary = depth == 32 ? malloc(stride) : NULL;
    if (depth == 32 && !temporary) {
        return STATUS_LIMIT;
    }
    for (size_t y = 0; y < rows; y++) {
        uint8_t *row = pixels + y * stride;
        if (depth == 16) {
            uint16_t previous = 0;
            for (size_t x = 0; x < stride; x += 2) {
                previous = (uint16_t)(previous + psd_number(row + x, 2));
                row[x] = previous >> 8;
                row[x + 1] = previous & 255;
            }
        } else {
            for (size_t x = 1; x < stride; x++) {
                row[x] = (uint8_t)(row[x] + row[x - 1]);
            }
            if (depth == 32) {
                size_t width = stride / 4;
                for (size_t x = 0; x < width; x++) {
                    for (unsigned int c = 0; c < 4; c++) {
                        temporary[x * 4 + c] = row[c * width + x];
                    }
                }
                memcpy(row, temporary, stride);
            }
        }
    }
    free(temporary);
    return 0;
}

/** Obtains the bounded composite planes; raw data borrows the original input. */
static int
psd_planes(const uint8_t *data, size_t size, unsigned int version, unsigned int depth,
           size_t rows, size_t stride, const uint8_t **planes, uint8_t **owned)
{
    if (size < 2 || rows > (size_t)MAX_PIXELS * 16 / stride) {
        return size < 2 ? STATUS_INVALID : STATUS_LIMIT;
    }
    size_t total = rows * stride;
    unsigned int compression = (unsigned int)psd_number(data, 2);
    data += 2;
    size -= 2;
    if (compression == 0) {
        if (size != total) {
            return STATUS_INVALID;
        }
        *planes = data;
        return 0;
    }
    if (compression > 3) {
        return STATUS_UNSUPPORTED;
    }
    *owned = malloc(total);
    if (!*owned) {
        return STATUS_LIMIT;
    }
    *planes = *owned;
    if (compression == 1) {
        unsigned int count_bytes = version == 2 ? 4 : 2;
        if (rows > size / count_bytes) {
            return STATUS_INVALID;
        }
        const uint8_t *counts = data;
        data += rows * count_bytes;
        size -= rows * count_bytes;
        for (size_t y = 0; y < rows; y++) {
            size_t length = (size_t)psd_number(counts + y * count_bytes, count_bytes);
            if (length > size || psd_packbits(data, length, *owned + y * stride, stride)) {
                return STATUS_INVALID;
            }
            data += length;
            size -= length;
        }
        return size == 0 ? 0 : STATUS_INVALID;
    }
    uLongf expanded = total;
    uLong encoded = size;
    if (uncompress2(*owned, &expanded, data, &encoded) != Z_OK || expanded != total ||
        encoded != size) {
        return STATUS_INVALID;
    }
    return compression == 3 ? psd_prediction(*owned, rows, stride, depth) : 0;
}

/** Reads a normalized integer or IEEE float sample from a planar composite. */
static float
psd_sample(const uint8_t *row, size_t x, unsigned int depth)
{
    if (depth == 1) {
        return (float)((row[x / 8] >> (7 - x % 8)) & 1);
    }
    if (depth == 32) {
        uint32_t bits = (uint32_t)psd_number(row + x * 4, 4);
        float value;
        memcpy(&value, &bits, sizeof value);
        return value;
    }
    unsigned int bytes = depth / 8;
    return (float)psd_number(row + x * bytes, bytes) / (depth == 8 ? 255 : 65535);
}

/** Decodes only the stored flattened PSD/PSB image, never layer content or effects. */
int
decode_psd(const uint8_t *data, size_t size, Image *image)
{
    if (size < 26 || memcmp(data, "8BPS", 4) || memcmp(data + 6, "\0\0\0\0\0\0", 6)) {
        return STATUS_INVALID;
    }
    unsigned int version = (unsigned int)psd_number(data + 4, 2);
    unsigned int channels = (unsigned int)psd_number(data + 12, 2);
    uint32_t height = (uint32_t)psd_number(data + 14, 4);
    uint32_t width = (uint32_t)psd_number(data + 18, 4);
    unsigned int depth = (unsigned int)psd_number(data + 22, 2);
    unsigned int mode = (unsigned int)psd_number(data + 24, 2);
    unsigned int colors = mode == 3 ? 3 : mode == 4 ? 4 : 1;
    if ((version != 1 && version != 2) || channels < colors || channels > 56) {
        return STATUS_INVALID;
    }
    image->format = version == 1 ? FORMAT_PSD : FORMAT_PSB;
    int status = check_raster_dimensions(width, height, depth != 32);
    if (status) {
        return status;
    }
    if (mode > 4 || (mode == 0 ? depth != 1 : mode == 2 ? depth != 8 :
        (depth != 8 && depth != 16 && (depth != 32 || mode == 4)))) {
        return STATUS_UNSUPPORTED;
    }
    data += 26;
    size -= 26;
    const uint8_t *palette, *resources, *layers, *icc = NULL;
    size_t palette_size, resource_size, layer_size, icc_size = 0;
    if (psd_section(&data, &size, 4, &palette, &palette_size) ||
        psd_section(&data, &size, 4, &resources, &resource_size) ||
        psd_section(&data, &size, version == 2 ? 8 : 4, &layers, &layer_size) ||
        (mode == 2 && palette_size != 768)) {
        return STATUS_INVALID;
    }
    int transparent = -1, merged = 1;
    status = psd_resources(resources, resource_size, &icc, &icc_size, &transparent, &merged);
    if (status || !merged) {
        return status ? status : STATUS_UNSUPPORTED;
    }
    // Only exact sRGB RGB composites can retain integer storage above the float limit.
    if (icc && mode == 3 && depth != 32 && (uint64_t)width * height > MAX_PIXELS &&
        icc_is_srgb(icc, icc_size)) {
        icc = NULL;
    }
    status = check_raster_dimensions(width, height, depth != 32 && !icc);
    if (status) {
        return status;
    }
    int alpha = 0;
    status = psd_merged_alpha(layers, layer_size, version, depth, &alpha);
    if (status) {
        return status;
    }
    if (alpha && channels <= colors) {
        return STATUS_INVALID;
    }
    // Separate CMYK alpha cannot use the existing four-component ICC transport.
    if (alpha && mode == 4 && icc) {
        return STATUS_UNSUPPORTED;
    }
    int indexed_alpha = mode == 2 && transparent >= 0 && transparent <= 255;
    size_t stride = ((size_t)width * depth + 7) / 8;
    size_t plane_size = stride * height;
    const uint8_t *planes;
    uint8_t *owned = NULL;
    status = psd_planes(data, size, version, depth, (size_t)height * channels, stride,
                        &planes, &owned);
    uint32_t storage = depth == 32 ? 32 : depth == 16 ? 16 : 8;
    if (!status) {
        status = allocate_image(image, width, height, depth, storage, alpha || indexed_alpha);
    }
    if (status) {
        free(owned);
        return status;
    }
    image->alpha = 0;
    if (depth == 8 && mode == 3 && !alpha && !icc) {
        // Ordinary opaque RGB samples already match the RGBA8 output precision.
        for (size_t index = 0; index < plane_size; index++) {
            uint8_t *pixel = image->pixels + index * 4;
            pixel[0] = planes[index];
            pixel[1] = planes[plane_size + index];
            pixel[2] = planes[2 * plane_size + index];
            pixel[3] = 255;
        }
        free(owned);
        return 0;
    }
    for (size_t y = 0; y < height && !status; y++) {
        for (size_t x = 0; x < width; x++) {
            float rgba[4] = {0, 0, 0, 1};
            for (unsigned int c = 0; c < colors; c++) {
                rgba[c] = psd_sample(planes + c * plane_size + y * stride, x, depth);
            }
            if (mode == 2) {
                unsigned int index = planes[y * stride + x];
                for (unsigned int c = 0; c < 3; c++) {
                    rgba[c] = palette[c * 256 + index] / 255.0f;
                }
                rgba[3] = indexed_alpha && index == (unsigned int)transparent ? 0 : 1;
            } else if (mode == 4) {
                if (icc) {
                    for (unsigned int c = 0; c < 4; c++) {
                        rgba[c] = 1 - rgba[c];
                    }
                } else {
                    for (unsigned int c = 0; c < 3; c++) {
                        rgba[c] *= rgba[3];
                    }
                    rgba[3] = 1;
                }
            } else if (colors == 1) {
                rgba[0] = mode == 0 ? 1 - rgba[0] : rgba[0];
                rgba[1] = rgba[2] = rgba[0];
            }
            if (alpha) {
                rgba[3] = psd_sample(planes + colors * plane_size + y * stride, x, depth);
            }
            if (!(mode == 4 && icc)) {
                if (!isfinite(rgba[3]) || rgba[3] < 0 || rgba[3] > 1) {
                    status = STATUS_INVALID;
                    break;
                }
                image->alpha |= rgba[3] < 1;
                // Photoshop's conventional merged RGB/gray preview is white-matted.
                // No reliable field distinguishes nonstandard straight-alpha writers.
                if (alpha && (mode == 1 || mode == 3) && rgba[3] < 1) {
                    for (unsigned int c = 0; c < 3; c++) {
                        if (!isfinite(rgba[c])) {
                            status = STATUS_INVALID;
                            break;
                        }
                        double straight = rgba[3] > 0 ?
                            ((double)rgba[c] - (1.0 - rgba[3])) / rgba[3] : 0;
                        if (storage == 32 && fabs(straight) > FLT_MAX) {
                            status = STATUS_INVALID;
                            break;
                        }
                        rgba[c] = (float)(storage == 32 ? straight : fmin(1, fmax(0, straight)));
                    }
                }
            }
            if (status) {
                break;
            }
            size_t index = (y * width + x) * 4;
            for (unsigned int c = 0; c < 4; c++) {
                if (!isfinite(rgba[c])) {
                    status = STATUS_INVALID;
                    break;
                }
                if (storage == 32) {
                    ((float *)image->pixels)[index + c] = rgba[c];
                } else if (storage == 16) {
                    ((uint16_t *)image->pixels)[index + c] = (uint16_t)lroundf(rgba[c] * 65535);
                } else {
                    image->pixels[index + c] = (uint8_t)lroundf(rgba[c] * 255);
                }
            }
        }
    }
    free(owned);
    if (!status && icc) {
        status = apply_icc(image, icc, icc_size, mode == 2 ? 3 : colors);
    }
    if (!status && depth == 32) {
        image->hdr = 1;
        image->transfer = 8;
    }
    return status;
}
