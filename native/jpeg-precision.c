#include <stdio.h>
#include <stdbool.h>
#include <glib/gstdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>

#include "bridge.h"

#define JPEG_PRECISION_PIXEL_LIMIT (16ULL * 1024 * 1024)
#define JPEG_PRECISION_BYTE_LIMIT (128ULL * 1024 * 1024)

/** Identifies JPEG frames requiring the multi-precision decoder, without decoding. */
unsigned image_codec_jpeg_extended_depth(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return 0;
    }
    unsigned result = 0;
    if (fgetc(file) == 255 && fgetc(file) == 216) {
        for (unsigned segments = 0; segments < 65536; segments++) {
            int marker = fgetc(file);
            if (marker != 255) {
                break;
            }
            do {
                marker = fgetc(file);
            } while (marker == 255);
            if (marker < 0 || marker == 0 || marker == 217 || marker == 218) {
                break;
            }
            if (marker == 1 || (marker >= 208 && marker <= 215)) {
                continue;
            }
            int high = fgetc(file), low = fgetc(file);
            if (high < 0 || low < 0 || (high * 256 + low) < 2) {
                break;
            }
            int length = high * 256 + low;
            if (marker >= 192 && marker <= 207 && marker != 196 && marker != 200 &&
                marker != 204) {
                int precision = length >= 8 ? fgetc(file) : 0;
                if (precision >= 2 && precision <= 16 &&
                    (precision != 8 || marker == 195 || marker == 203)) {
                    result = (unsigned)precision;
                }
                break;
            }
            if (fseek(file, length - 2, SEEK_CUR)) {
                break;
            }
        }
    }
    fclose(file);
    return result;
}

/** Reads a bounded high-precision JPEG and expands its integer grid to RGB16. */
VipsImage *image_codec_jpeg_precision_read(const char *path, GError **error)
{
    unsigned depth = image_codec_jpeg_extended_depth(path);
    GStatBuf status;
    if (!depth || g_stat(path, &status) || status.st_size <= 0 ||
        (uint64_t)status.st_size > JPEG_PRECISION_BYTE_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid extended JPEG");
        return NULL;
    }
    g_autofree gchar *encoded = NULL;
    gsize length = 0;
    if (!g_file_get_contents(path, &encoded, &length, error)) {
        return NULL;
    }
    tjhandle handle = tj3Init(TJINIT_DECOMPRESS);
    bool valid = handle && tj3Set(handle, TJPARAM_MAXMEMORY, 128) == 0 &&
        tj3Set(handle, TJPARAM_MAXPIXELS, JPEG_PRECISION_PIXEL_LIMIT) == 0 &&
        tj3Set(handle, TJPARAM_STOPONWARNING, 1) == 0 &&
        tj3DecompressHeader(handle, (const unsigned char *)encoded, length) == 0;
    int width = valid ? tj3Get(handle, TJPARAM_JPEGWIDTH) : 0;
    int height = valid ? tj3Get(handle, TJPARAM_JPEGHEIGHT) : 0;
    int colorspace = valid ? tj3Get(handle, TJPARAM_COLORSPACE) : -1;
    bool gray = colorspace == TJCS_GRAY;
    unsigned bands = gray ? 1 : 3;
    int pixel_format = gray ? TJPF_GRAY : TJPF_RGB;
    valid = valid && tj3Get(handle, TJPARAM_PRECISION) == (int)depth &&
        width > 0 && height > 0 && (uint64_t)width * height <= JPEG_PRECISION_PIXEL_LIMIT &&
        (gray || colorspace == TJCS_RGB || colorspace == TJCS_YCbCr);
    size_t count = valid ? (size_t)width * height * bands : 0;
    g_autofree uint16_t *pixels = count ? g_try_new(uint16_t, count) : NULL;
    valid = valid && pixels;
    if (valid && depth <= 8) {
        g_autofree uint8_t *narrow = g_try_new(uint8_t, count);
        valid = narrow && tj3Decompress8(handle, (const unsigned char *)encoded, length,
            narrow, 0, pixel_format) == 0;
        for (size_t index = 0; valid && index < count; index++) {
            pixels[index] = narrow[index];
        }
    } else if (valid && depth <= 12) {
        valid = tj3Decompress12(handle, (const unsigned char *)encoded, length,
            (short *)pixels, 0, pixel_format) == 0;
    } else if (valid) {
        valid = tj3Decompress16(handle, (const unsigned char *)encoded, length,
            pixels, 0, pixel_format) == 0;
    }
    uint32_t maximum = (1U << depth) - 1;
    for (size_t index = 0; valid && index < count; index++) {
        valid = pixels[index] <= maximum;
        pixels[index] = (uint16_t)(((uint32_t)pixels[index] * 65535U + maximum / 2) / maximum);
    }
    VipsImage *output = valid ? vips_image_new_from_memory(pixels,
        count * sizeof(uint16_t), width, height, bands, VIPS_FORMAT_USHORT) : NULL;
    if (output) {
        g_object_set_data_full(G_OBJECT(output), "jpeg-precision-pixels",
            g_steal_pointer(&pixels), g_free);
        output->Type = gray ? VIPS_INTERPRETATION_GREY16 : VIPS_INTERPRETATION_RGB16;
        vips_image_set_string(output, "vips-loader", "jpeg-precision-native");
        vips_image_set_int(output, "majoris-image-bit-depth", depth);
        vips_image_set_int(output, "majoris-image-hdr", 0);
        unsigned char *icc = NULL;
        size_t icc_size = 0;
        if (tj3GetICCProfile(handle, &icc, &icc_size) == 0 && icc &&
            icc_size && icc_size <= 16U * 1024 * 1024) {
            vips_image_set_blob_copy(output, VIPS_META_ICC_NAME, icc, icc_size);
        }
        tj3Free(icc);
    }
    if (handle) {
        tj3Destroy(handle);
    }
    if (!output) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Extended JPEG decoding failed or exceeds the raster budget");
    }
    return output;
}

/** Encodes 12-bit DCT or predictive lossless JPEG without using the 8-bit saver. */
gboolean image_codec_jpeg_precision_write(VipsImage *image, const char *path, int depth,
                                            int quality, gboolean lossless, GError **error)
{
    if ((depth != 8 && depth != 12 && depth != 16) || (depth == 16 && !lossless) ||
        (depth == 8 && !lossless) || quality < 1 || quality > 100 ||
        image->Bands != 3 || image->Xsize <= 0 || image->Ysize <= 0 ||
        (uint64_t)image->Xsize * image->Ysize > JPEG_PRECISION_PIXEL_LIMIT ||
        image->BandFmt != (depth == 8 ? VIPS_FORMAT_UCHAR : VIPS_FORMAT_USHORT)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid high-precision JPEG export raster");
        return FALSE;
    }
    size_t count = (size_t)image->Xsize * image->Ysize * 3, length = 0;
    g_autofree void *pixels = vips_image_write_to_memory(image, &length);
    bool valid = pixels && length == count * (depth == 8 ? 1 : 2);
    if (valid && depth == 12) {
        uint16_t *wide = pixels;
        for (size_t index = 0; index < count; index++) {
            wide[index] = (uint16_t)(((uint32_t)wide[index] * 4095U + 32767U) / 65535U);
        }
    }
    tjhandle handle = valid ? tj3Init(TJINIT_COMPRESS) : NULL;
    valid = handle && tj3Set(handle, TJPARAM_MAXMEMORY, 128) == 0 &&
        tj3Set(handle, TJPARAM_PRECISION, depth) == 0 &&
        tj3Set(handle, TJPARAM_SUBSAMP, TJSAMP_444) == 0 &&
        tj3Set(handle, TJPARAM_QUALITY, quality) == 0 &&
        tj3Set(handle, TJPARAM_LOSSLESS, lossless) == 0;
    if (valid && lossless) {
        valid = tj3Set(handle, TJPARAM_COLORSPACE, TJCS_RGB) == 0 &&
            tj3Set(handle, TJPARAM_LOSSLESSPSV, 1) == 0 &&
            tj3Set(handle, TJPARAM_LOSSLESSPT, 0) == 0;
    }
    unsigned char *encoded = NULL;
    size_t size = 0;
    if (valid) {
        int result = depth == 8 ? tj3Compress8(handle, pixels, image->Xsize, 0,
            image->Ysize, TJPF_RGB, &encoded, &size) : depth == 12 ?
            tj3Compress12(handle, pixels, image->Xsize, 0, image->Ysize, TJPF_RGB, &encoded, &size) :
            tj3Compress16(handle, pixels, image->Xsize, 0, image->Ysize, TJPF_RGB, &encoded, &size);
        valid = result == 0 && size && size <= JPEG_PRECISION_BYTE_LIMIT;
    }
    if (valid) {
        FILE *file = fopen(path, "wb");
        valid = file && fwrite(encoded, 1, size, file) == size;
        if (file) {
            valid = fclose(file) == 0 && valid;
        }
        valid = valid && image_codec_jpeg_extended_depth(path) == (unsigned)depth;
    }
    tj3Free(encoded);
    if (handle) {
        tj3Destroy(handle);
    }
    if (!valid) {
        remove(path);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "High-precision JPEG encoding failed");
    }
    return valid;
}
