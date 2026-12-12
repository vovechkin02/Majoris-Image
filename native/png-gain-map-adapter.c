#include <stdlib.h>

#include "bridge.h"
#include "png-gain-map.h"
#include "hdr-image-metadata.h"
#include "hdr-metadata.h"

/** Reconstructs the Android PNG gain-map representation in working-light RGB. */
VipsImage *image_codec_png_gain_map_read(const char *path, GError **error)
{
    ImagePngGainMap result = {0};
    int status = image_png_gain_map_read(path, &result);
    if (status <= 0) {
        if (status < 0) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                "Invalid or unsupported PNG gain map");
        }
        return NULL;
    }
    VipsImage *image = vips_image_new_from_memory(result.pixels,
        (size_t)result.width * result.height * result.bands * sizeof(float),
        result.width, result.height, result.bands, VIPS_FORMAT_FLOAT);
    if (!image) {
        image_png_gain_map_clear(&result);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
            "Cannot allocate decoded PNG gain-map raster");
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(image), "png-gain-map-pixels", result.pixels, g_free);
    result.pixels = NULL;
    image->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(image, "majoris-image-working-linear", 1);
    vips_image_set_int(image, "majoris-image-gain-map", 1);
    vips_image_set_int(image, "majoris-image-hdr", 1);
    vips_image_set_int(image, "majoris-image-bit-depth", result.depth);
    vips_image_set_double(image, "majoris-image-gainmap-capacity-min", result.min_capacity);
    vips_image_set_double(image, "majoris-image-gainmap-capacity-max", result.max_capacity);
    vips_image_set_double(image, "majoris-image-gainmap-gamma", result.gamma);
    vips_image_set_string(image, "vips-loader", "png-gain-map-native");
    image_codec_annotate_gain_map_icc(image, result.base_icc, result.base_icc_size, FALSE);
    image_codec_annotate_gain_map_icc(image, result.math_icc, result.math_icc_size, TRUE);
    ImageHdrPngMetadata metadata;
    if (image_codec_hdr_png_metadata(path, &metadata) && metadata.has_cicp &&
        (metadata.cicp[1] == 16 || metadata.cicp[1] == 18)) {
        image_codec_annotate_static_metadata(image, &metadata);
    }
    image_png_gain_map_clear(&result);
    return image;
}

/** Encodes and reopens a PNG gain map from bounded normalized working pixels. */
gboolean image_codec_png_gain_map_write(VipsImage *image, const char *path, int transfer,
    int channels, GError **error)
{
    if (!image || image->Xsize < 1 || image->Ysize < 1 ||
        image->Xsize > 32768 || image->Ysize > 32768 ||
        (guint64)image->Xsize * image->Ysize > 16u * 1024u * 1024u ||
        (image->Bands != 3 && image->Bands != 4)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Invalid PNG gain-map raster");
        return FALSE;
    }
    g_autoptr(VipsImage) linear = image_codec_to_linear(image, error);
    if (!linear) {
        return FALSE;
    }
    size_t size = 0;
    g_autofree float *pixels = vips_image_write_to_memory(linear, &size);
    if (!pixels || linear->BandFmt != VIPS_FORMAT_FLOAT ||
        size != (size_t)linear->Xsize * linear->Ysize * linear->Bands * sizeof(float) ||
        !image_png_gain_map_write(path, linear->Xsize, linear->Ysize, linear->Bands,
            pixels, transfer, channels)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
            "PNG gain-map encoding or validation failed");
        return FALSE;
    }
    return TRUE;
}
