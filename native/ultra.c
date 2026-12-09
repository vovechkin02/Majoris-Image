#include <math.h>
#include <stdio.h>
#include <string.h>

#include <ultrahdr_api.h>

#include "bridge.h"
#include "gain-map.h"
#include "metadata-carrier.h"

// GNU11 binary16 samples match libuhdr's half-float layout before C23.
__extension__ typedef _Float16 HalfFloat;

/** Converts an Ultra HDR codec status into a human-readable GIO error. */
static gboolean ultra_error(uhdr_error_info_t status, GError **error)
{
    if (status.error_code == UHDR_CODEC_OK) {
        return FALSE;
    }
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Ultra HDR: %s",
                status.has_detail ? status.detail : "Codec operation failed");
    return TRUE;
}

/** Creates an Ultra HDR decoder and initializes it from a bounded input file. */
static uhdr_codec_private_t *open_ultra(const char *path, GMappedFile **mapping, GError **error)
{
    *mapping = g_mapped_file_new(path, FALSE, error);
    if (!*mapping) {
        return NULL;
    }
    if (!g_mapped_file_get_length(*mapping) ||
        g_mapped_file_get_length(*mapping) > 268435456u) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Ultra HDR compressed input exceeds the gain-map byte budget");
        return NULL;
    }
    uhdr_codec_private_t *decoder = uhdr_create_decoder();
    if (!decoder) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Cannot allocate Ultra HDR decoder");
        return NULL;
    }
    uhdr_compressed_image_t source = {0};
    source.data = g_mapped_file_get_contents(*mapping);
    source.data_sz = source.capacity = g_mapped_file_get_length(*mapping);
    source.cg = UHDR_CG_UNSPECIFIED;
    source.ct = UHDR_CT_UNSPECIFIED;
    source.range = UHDR_CR_UNSPECIFIED;
    if (ultra_error(uhdr_dec_set_image(decoder, &source), error)) {
        uhdr_release_decoder(decoder);
        return NULL;
    }
    return decoder;
}

/** Checks whether a source has a supported Ultra HDR gain-map representation. */
gboolean image_codec_ultra_probe(const char *path)
{
    // Do not map and copy huge native/TIFF/EXR intermediates into a JPEG/HEIF
    // parser. Only the actual container signature can select this backend.
    guint8 signature[16];
    FILE *file = fopen(path, "rb");
    if (!file) {
        return FALSE;
    }
    size_t length = fread(signature, 1, sizeof(signature), file);
    fclose(file);
    if (length < 12 || !((signature[0] == 0xff && signature[1] == 0xd8 && signature[2] == 0xff) ||
                         !memcmp(signature + 4, "ftyp", 4))) {
        return FALSE;
    }
    GMappedFile *mapping = NULL;
    GError *error = NULL;
    uhdr_codec_private_t *decoder = open_ultra(path, &mapping, &error);
    gboolean result = decoder && !ultra_error(uhdr_dec_probe(decoder), &error) &&
                      uhdr_dec_get_gainmap_width(decoder) > 0;
    if (decoder) {
        uhdr_release_decoder(decoder);
    }
    if (mapping) {
        g_mapped_file_unref(mapping);
    }
    g_clear_error(&error);
    return result;
}

/** Decodes Ultra HDR content with HDR or SDR presentation as requested. */
VipsImage *image_codec_ultra_decode(const char *path, gboolean sdr, GError **error)
{
    GMappedFile *mapping = NULL;
    VipsImage *image = NULL;
    VipsImage *linear = NULL;
    uhdr_codec_private_t *decoder = open_ultra(path, &mapping, error);
    if (!decoder) {
        goto done;
    }
    if (ultra_error(uhdr_dec_set_out_img_format(decoder, sdr ? UHDR_IMG_FMT_32bppRGBA8888
                                                             : UHDR_IMG_FMT_64bppRGBAHalfFloat),
                    error) ||
        ultra_error(uhdr_dec_set_out_color_transfer(decoder, sdr ? UHDR_CT_SRGB : UHDR_CT_LINEAR),
                    error) ||
        ultra_error(uhdr_dec_probe(decoder), error)) {
        goto done;
    }
    int width = uhdr_dec_get_image_width(decoder), height = uhdr_dec_get_image_height(decoder);
    if (width <= 0 || height <= 0 || (guint64)width * height > 67108864) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Gain-map reconstruction exceeds the worker memory budget");
        goto done;
    }
    if (ultra_error(uhdr_decode(decoder), error)) {
        goto done;
    }
    uhdr_raw_image_t *decoded = uhdr_get_decoded_image(decoder);
    size_t row_bytes = 0, bytes = 0;
    if (!decoded || !decoded->planes[0] ||
        decoded->fmt != (sdr ? UHDR_IMG_FMT_32bppRGBA8888 : UHDR_IMG_FMT_64bppRGBAHalfFloat) ||
        !image_codec_gain_map_rgba_layout(width, height, decoded->w, decoded->h,
            decoded->stride[0], sdr ? 1 : 2, &row_bytes, &bytes)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid Ultra HDR decoded raster or stride");
        goto done;
    }
    void *buffer = g_try_malloc(bytes);
    if (!buffer) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Insufficient memory for Ultra HDR");
        goto done;
    }
    for (unsigned y = 0; y < decoded->h; y++) {
        if (sdr) {
            memcpy((guint8 *)buffer + (size_t)y * decoded->w * 4,
                   (guint8 *)decoded->planes[0] + (size_t)y * row_bytes,
                   decoded->w * 4);
        } else {
            const guint8 *source = (const guint8 *)decoded->planes[0] + (size_t)y * row_bytes;
            float *target = (float *)buffer + (size_t)y * decoded->w * 4;
            for (unsigned x = 0; x < decoded->w * 4; x++) {
                HalfFloat half;
                memcpy(&half, source + (size_t)x * 2, 2);
                target[x] = (float)half;
                if (!isfinite(target[x]) || (x % 4 == 3 && (target[x] < 0 || target[x] > 1))) {
                    g_free(buffer);
                    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                        "Ultra HDR decoder returned invalid samples");
                    goto done;
                }
            }
        }
    }
    image = vips_image_new_from_memory(buffer, bytes, decoded->w, decoded->h, 4,
                                       sdr ? VIPS_FORMAT_UCHAR : VIPS_FORMAT_FLOAT);
    if (!image) {
        g_free(buffer);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        goto done;
    }
    g_object_set_data_full(G_OBJECT(image), "majoris-image-ultra-pixels", buffer, g_free);
    image->Type = sdr ? VIPS_INTERPRETATION_sRGB : VIPS_INTERPRETATION_scRGB;
    if (decoded->cg != UHDR_CG_BT_709 && decoded->cg != UHDR_CG_DISPLAY_P3 &&
        decoded->cg != UHDR_CG_BT_2100) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "Ultra HDR decoder did not identify the decoded RGB gamut");
        goto done;
    }
    vips_image_set_int(image, "majoris-image-transfer", sdr ? 13 : 8);
    vips_image_set_int(image, "majoris-image-primaries",
        decoded->cg == UHDR_CG_BT_2100 ? 9 : decoded->cg == UHDR_CG_DISPLAY_P3 ? 12 : 1);
    linear = image_codec_to_linear(image, error);
    if (linear) {
        vips_image_set_int(linear, "majoris-image-gain-map", 1);
        vips_image_set_int(linear, "majoris-image-hdr", sdr ? 0 : 1);
        uhdr_mem_block_t *profile = uhdr_dec_get_icc(decoder);
        if (profile) {
            image_codec_annotate_gain_map_icc(linear, profile->data, profile->data_sz, FALSE);
        }
        uhdr_gainmap_metadata_t *metadata = uhdr_dec_get_gainmap_metadata(decoder);
        if (metadata) {
            vips_image_set_double(linear, "majoris-image-gainmap-capacity-min",
                                  metadata->hdr_capacity_min);
            vips_image_set_double(linear, "majoris-image-gainmap-capacity-max",
                                  metadata->hdr_capacity_max);
            vips_image_set_double(linear, "majoris-image-gainmap-gamma", metadata->gamma[0]);
        }
    }
done:
    g_clear_object(&image);
    if (decoder) {
        uhdr_release_decoder(decoder);
    }
    if (mapping) {
        g_mapped_file_unref(mapping);
    }
    return linear;
}

/** Encodes an image into the requested Ultra HDR output representation. */
gboolean image_codec_ultra_encode(VipsImage *image, const char *path, int format, int quality,
                                  GError **error)
{
    if (!image || !path || quality < 1 || quality > 100 ||
        !image_codec_gain_map_encoder_available(format)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid or unavailable Ultra HDR encoder settings");
        return FALSE;
    }
    VipsImage *linear = image_codec_to_linear(image, error);
    if (!linear) {
        return FALSE;
    }
    uhdr_codec_private_t *encoder = uhdr_create_encoder();
    VipsRegion *region = NULL;
    guint16 *buffer = NULL;
    gboolean ok = FALSE;
    ImageMetadataPayload descriptive = {0};
    const char *donor = NULL;
    if (!encoder) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Cannot allocate Ultra HDR encoder");
        goto done;
    }
    if (linear->BandFmt != VIPS_FORMAT_FLOAT || (linear->Bands != 3 && linear->Bands != 4) ||
        linear->Xsize <= 0 || linear->Ysize <= 0 ||
        (guint64)linear->Xsize * linear->Ysize > 67108864) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid Ultra HDR working raster");
        goto done;
    }
    size_t count = (size_t)linear->Xsize * linear->Ysize * 4;
    buffer = g_try_malloc_n(count, sizeof(guint16));
    if (!buffer) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Ultra HDR encoding exceeds memory");
        goto done;
    }
    region = vips_region_new(linear);
    if (!region) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Cannot allocate Ultra HDR encoder region");
        goto done;
    }
    for (int y = 0; y < linear->Ysize; y++) {
        VipsRect row = {0, y, linear->Xsize, 1};
        if (vips_region_prepare(region, &row)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
            goto done;
        }
        const float *source = (float *)VIPS_REGION_ADDR(region, 0, y);
        for (int x = 0; x < linear->Xsize; x++, source += linear->Bands) {
            if (linear->Bands == 4 && (!isfinite(source[3]) ||
                source[3] < .99999f || source[3] > 1)) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                    "This gain-map encoder cannot preserve transparency; choose "
                                    "OpenEXR, TIFF or JPEG XL");
                goto done;
            }
            double rgb[4] = {.627404 * source[0] + .329283 * source[1] + .043313 * source[2],
                             .069097 * source[0] + .919540 * source[1] + .011362 * source[2],
                             .016391 * source[0] + .088013 * source[1] + .895595 * source[2], 1};
            for (int c = 0; c < 4; c++) {
                if (!isfinite(rgb[c]) || rgb[c] < -.001 || rgb[c] > 65504) {
                    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                        "Pixel is outside the gain-map encoder's Rec.2020 "
                                        "half-float gamut; export linear EXR instead");
                    goto done;
                }
                HalfFloat half = (HalfFloat)MAX(rgb[c], 0);
                memcpy(buffer + ((size_t)y * linear->Xsize + x) * 4 + c, &half, 2);
            }
        }
    }
    uhdr_raw_image_t raw = {0};
    raw.fmt = UHDR_IMG_FMT_64bppRGBAHalfFloat;
    raw.cg = UHDR_CG_BT_2100;
    raw.ct = UHDR_CT_LINEAR;
    raw.range = UHDR_CR_FULL_RANGE;
    raw.w = linear->Xsize;
    raw.h = linear->Ysize;
    raw.planes[0] = buffer;
    raw.stride[0] = raw.w;
#ifndef IMAGE_CODEC_UHDR_CONTAINERS
    if (format != 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Installed gain-map codec only supports JPEG output");
        goto done;
    }
#endif
    uhdr_codec_t container = UHDR_CODEC_JPG;
#ifdef IMAGE_CODEC_UHDR_CONTAINERS
    if (format == 1) {
        container = UHDR_CODEC_HEIF;
    }
    if (format == 2) {
        container = UHDR_CODEC_AVIF;
    }
#endif
    if (vips_image_get_typeof(image, "imagekit-metadata-donor")) {
        if (format != 0 || vips_image_get_string(image, "imagekit-metadata-donor", &donor) ||
            !image_metadata_payload_read(donor, &descriptive) || !descriptive.exif ||
            descriptive.xmp) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Cannot attach filtered Ultra HDR EXIF");
            goto done;
        }
        uhdr_mem_block_t exif = {0};
        exif.data = descriptive.exif;
        exif.data_sz = exif.capacity = descriptive.exif_size;
        if (ultra_error(uhdr_enc_set_exif_data(encoder, &exif), error)) {
            goto done;
        }
    }
    if (ultra_error(uhdr_enc_set_raw_image(encoder, &raw, UHDR_HDR_IMG), error) ||
        ultra_error(uhdr_enc_set_output_format(encoder, container), error) ||
        ultra_error(uhdr_enc_set_quality(encoder, quality, UHDR_BASE_IMG), error) ||
        ultra_error(uhdr_encode(encoder), error)) {
        goto done;
    }
    uhdr_compressed_image_t *encoded = uhdr_get_encoded_stream(encoder);
    if (!encoded || !encoded->data || !encoded->data_sz ||
        encoded->data_sz > 268435456u) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Ultra HDR encoder returned no data");
        goto done;
    }
    ok = g_file_set_contents(path, encoded->data, encoded->data_sz, error);
    if (ok && donor) {
        GMappedFile *mapping = NULL;
        uhdr_codec_private_t *decoder = open_ultra(path, &mapping, error);
        ok = decoder && !ultra_error(uhdr_dec_probe(decoder), error);
        if (ok) {
            uhdr_mem_block_t *actual = uhdr_dec_get_exif(decoder);
            ok = actual && actual->data_sz == descriptive.exif_size &&
                !memcmp(actual->data, descriptive.exif, descriptive.exif_size);
            if (!ok) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                    "Encoded Ultra HDR EXIF changed");
            }
        }
        if (decoder) {
            uhdr_release_decoder(decoder);
        }
        if (mapping) {
            g_mapped_file_unref(mapping);
        }
    }
done:
    image_metadata_payload_clear(&descriptive);
    g_clear_object(&region);
    g_clear_object(&linear);
    g_free(buffer);
    if (encoder) {
        uhdr_release_encoder(encoder);
    }
    return ok;
}

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Encodes independently supplied opaque renditions in an explicit supported RGB gamut. */
gboolean image_codec_ultra_encode_pair_primaries(VipsImage *sdr, VipsImage *hdr, const char *path,
    int format, int primaries, GError **error)
{
    if (!sdr || !hdr || !path || sdr->Xsize < 8 || sdr->Ysize < 8 ||
        sdr->Xsize != hdr->Xsize || sdr->Ysize != hdr->Ysize ||
        sdr->Bands != 4 || hdr->Bands != 4 || sdr->BandFmt != VIPS_FORMAT_FLOAT ||
        hdr->BandFmt != VIPS_FORMAT_FLOAT || sdr->Xsize > 8192 || sdr->Ysize > 8192 ||
        (guint64)sdr->Xsize * sdr->Ysize > 160u * 1024u * 1024u / 32 ||
        (primaries != 1 && primaries != 9 && primaries != 12) ||
        !image_codec_gain_map_encoder_available(format)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Invalid or unavailable Ultra HDR rendition pair");
        return FALSE;
    }
    size_t count = (size_t)sdr->Xsize * sdr->Ysize;
    g_autofree uint8_t *base = g_try_malloc_n(count, 4);
    g_autofree uint16_t *high = g_try_malloc_n(count, 8);
    VipsRegion *low_region = vips_region_new(sdr);
    VipsRegion *high_region = vips_region_new(hdr);
    uhdr_codec_private_t *encoder = uhdr_create_encoder();
    gboolean ok = base && high && low_region && high_region && encoder;
    for (int y = 0; ok && y < sdr->Ysize; y++) {
        VipsRect row = {0, y, sdr->Xsize, 1};
        ok = !vips_region_prepare(low_region, &row) &&
            !vips_region_prepare(high_region, &row);
        if (!ok) {
            break;
        }
        const float *low_pixels = (const float *)VIPS_REGION_ADDR(low_region, 0, y);
        const float *high_pixels = (const float *)VIPS_REGION_ADDR(high_region, 0, y);
        for (int x = 0; ok && x < sdr->Xsize; x++) {
            size_t index = ((size_t)y * sdr->Xsize + x) * 4;
            float values[4];
            ok = image_codec_gain_map_ultra_samples_primaries(low_pixels + 4 * x,
                high_pixels + 4 * x, primaries, base + index, values);
            if (ok) {
                for (unsigned c = 0; c < 4; c++) {
                    HalfFloat half = (HalfFloat)values[c];
                    memcpy(high + index + c, &half, sizeof(half));
                }
            }
        }
    }
    uhdr_raw_image_t low = {0}, upper = {0};
    low.fmt = UHDR_IMG_FMT_32bppRGBA8888;
    low.cg = upper.cg = primaries == 9 ? UHDR_CG_BT_2100 :
        primaries == 12 ? UHDR_CG_DISPLAY_P3 : UHDR_CG_BT_709;
    low.ct = UHDR_CT_SRGB;
    low.range = upper.range = UHDR_CR_FULL_RANGE;
    low.w = upper.w = sdr->Xsize;
    low.h = upper.h = sdr->Ysize;
    low.planes[0] = base;
    low.stride[0] = upper.stride[0] = low.w;
    upper.fmt = UHDR_IMG_FMT_64bppRGBAHalfFloat;
    upper.ct = UHDR_CT_LINEAR;
    upper.planes[0] = high;
    uhdr_codec_t container = UHDR_CODEC_JPG;
#ifdef IMAGE_CODEC_UHDR_CONTAINERS
    if (format == 1) {
        container = UHDR_CODEC_HEIF;
    } else if (format == 2) {
        container = UHDR_CODEC_AVIF;
    }
#endif
    if (ok) {
        ok = !ultra_error(uhdr_enc_set_raw_image(encoder, &upper, UHDR_HDR_IMG), error) &&
            !ultra_error(uhdr_enc_set_raw_image(encoder, &low, UHDR_SDR_IMG), error) &&
            !ultra_error(uhdr_enc_set_output_format(encoder, container), error) &&
            !ultra_error(uhdr_enc_set_quality(encoder, 100, UHDR_BASE_IMG), error) &&
            !ultra_error(uhdr_enc_set_quality(encoder, 100, UHDR_GAIN_MAP_IMG), error) &&
            !ultra_error(uhdr_enc_set_using_multi_channel_gainmap(encoder, 1), error) &&
            !ultra_error(uhdr_enc_set_gainmap_scale_factor(encoder, 1), error) &&
            !ultra_error(uhdr_encode(encoder), error);
    }
    if (ok) {
        uhdr_compressed_image_t *encoded = uhdr_get_encoded_stream(encoder);
        ok = encoded && encoded->data && encoded->data_sz &&
            encoded->data_sz <= 256u * 1024u * 1024u &&
            g_file_set_contents(path, encoded->data, encoded->data_sz, error);
    }
    if (encoder) {
        uhdr_release_encoder(encoder);
    }
    g_clear_object(&low_region);
    g_clear_object(&high_region);
    // Publication requires an actual gain-map carrier and both decoded renditions.
    if (ok) {
        ok = image_codec_ultra_probe(path);
        for (unsigned rendition = 0; ok && rendition < 2; rendition++) {
            VipsImage *decoded = image_codec_ultra_decode(path, rendition == 0, error);
            ok = decoded && decoded->Xsize == sdr->Xsize && decoded->Ysize == sdr->Ysize;
            g_clear_object(&decoded);
        }
    }
    if (!ok && (!error || !*error)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "Ultra HDR rendition pair validation or readback failed");
    }
    return ok;
}

/** Preserves the original opaque sRGB rendition-pair entry point. */
gboolean image_codec_ultra_encode_pair(VipsImage *sdr, VipsImage *hdr, const char *path,
    int format, GError **error)
{
    return image_codec_ultra_encode_pair_primaries(sdr, hdr, path, format, 1, error);
}
#endif

