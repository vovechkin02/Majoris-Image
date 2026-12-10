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

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Encodes independent canonical working-light rasters without deriving either rendition. */
static gboolean write_pair(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, int primaries, const uint8_t *profile, size_t profile_size,
    GError **error)
{
    if (!sdr || !hdr || sdr->Xsize < 1 || sdr->Ysize < 1 ||
        sdr->Xsize != hdr->Xsize || sdr->Ysize != hdr->Ysize || sdr->Bands != hdr->Bands ||
        (sdr->Bands != 3 && sdr->Bands != 4) || sdr->Xsize > 32768 || sdr->Ysize > 32768 ||
        (guint64)sdr->Xsize * sdr->Ysize > 160u * 1024u * 1024u / 14 ||
        sdr->BandFmt != VIPS_FORMAT_FLOAT || hdr->BandFmt != VIPS_FORMAT_FLOAT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Invalid PNG gain-map rendition pair");
        return FALSE;
    }
    size_t expected = (size_t)sdr->Xsize * sdr->Ysize * sdr->Bands * sizeof(float);
    size_t low_size = 0, high_size = 0;
    g_autofree float *low = vips_image_write_to_memory(sdr, &low_size);
    g_autofree float *high = vips_image_write_to_memory(hdr, &high_size);
    if (!low || !high || low_size != expected || high_size != expected ||
        !(profile ? image_png_gain_map_write_pair_icc_transfer(path, sdr->Xsize, sdr->Ysize, sdr->Bands,
            low, high, transfer, profile, profile_size) : image_png_gain_map_write_pair_primaries(path,
            sdr->Xsize, sdr->Ysize, sdr->Bands, low, high, transfer, primaries))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
            "PNG gain-map rendition pair encoding or validation failed");
        return FALSE;
    }
    return TRUE;
}

/** Encodes independent PNG renditions with explicit conventional primaries. */
gboolean image_codec_png_gain_map_write_pair_primaries(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, int primaries, GError **error)
{
    return write_pair(sdr, hdr, path, transfer, primaries, NULL, 0, error);
}

/** Encodes independent PNG renditions using explicit custom SDR ICC curves. */
gboolean image_codec_png_gain_map_write_pair_icc(VipsImage *sdr, VipsImage *hdr,
    const char *path, const uint8_t *profile, size_t profile_size, GError **error)
{
    if (!profile || !profile_size) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Missing ICC profile");
        return FALSE;
    }
    return write_pair(sdr, hdr, path, 13, 0, profile, profile_size, error);
}

/** Encodes independent PNG renditions with a custom ICC and explicit base transfer. */
gboolean image_codec_png_gain_map_write_pair_icc_transfer(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, const uint8_t *profile, size_t profile_size, GError **error)
{
    if (!profile || !profile_size) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Missing ICC profile");
        return FALSE;
    }
    return write_pair(sdr, hdr, path, transfer, 0, profile, profile_size, error);
}

/** Preserves the default independent PNG rendition-pair contract. */
gboolean image_codec_png_gain_map_write_pair(VipsImage *sdr, VipsImage *hdr,
    const char *path, int transfer, GError **error)
{
    return image_codec_png_gain_map_write_pair_primaries(sdr, hdr, path, transfer, 0, error);
}
#endif

