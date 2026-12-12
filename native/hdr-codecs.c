#include "bridge.h"
#include "hdr-image-metadata.h"
#include "hdr-transfer.h"
#include "hdr-metadata.h"
#include "hdr-icc-device.h"
#include "hdr-icc-transform.h"
#include "hdr-icc-metadata.h"
#include "hdr-icc-multiplex.h"
#include "heif-hdr-metadata.h"
#include "material-tiff.h"
#include "metadata-heif.h"
#include "tiff-compression.h"
#include "tiff-layout.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libheif/heif.h>
#include <png.h>
#include <lcms2.h>
#include <tiffio.h>

/** Checks direct HDR encoder dependencies without claiming gain-map support. */
gboolean image_codec_direct_hdr_available(const char *format)
{
    if (!strcmp(format, "png")) {
        return vips_type_find("VipsOperation", "pngload") != 0;
    }
    if (!strcmp(format, "jxl")) {
        return TRUE;
    }
    if (!strcmp(format, "tiff")) {
        return vips_type_find("VipsOperation", "tiffload") != 0;
    }
    if (strcmp(format, "avif") && strcmp(format, "heif") && strcmp(format, "heic")) {
        return FALSE;
    }
    enum heif_compression_format codec = !strcmp(format, "avif") ?
        heif_compression_AV1 : heif_compression_HEVC;
    return heif_have_encoder_for_format(codec) && heif_have_decoder_for_format(codec);
}

/** Converts one bounded row of straight linear RGB(A) into big-endian integer samples. */
static gboolean encode_row(VipsRegion *region, int y, guint8 *row, int depth, int transfer,
                           double white_nits, double peak_nits, const char *policy, GError **error)
{
    VipsImage *image = region->im;
    VipsRect rect = {0, y, image->Xsize, 1};
    if (vips_region_prepare(region, &rect)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        return FALSE;
    }
    const float *pixel = (const float *)VIPS_REGION_ADDR(region, 0, y);
    unsigned maximum = (1u << depth) - 1;
    for (int x = 0; x < image->Xsize; x++, pixel += image->Bands) {
        double codes[4];
        if (!image_codec_hdr_codes_policy(pixel, transfer, white_nits, peak_nits, policy, codes) ||
            (image->Bands == 4 && !isfinite(pixel[3]))) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "HDR samples exceed the selected peak or Rec.2020 gamut");
            return FALSE;
        }
        codes[3] = image->Bands == 4 ? CLAMP(pixel[3], 0, 1) : 1;
        for (int channel = 0; channel < image->Bands; channel++) {
            unsigned value = (unsigned)lround(CLAMP(codes[channel], 0, 1) * maximum);
            *row++ = value >> 8;
            *row++ = value & 255;
        }
    }
    return TRUE;
}

/** Writes a 16-bit RGB(A) PNG with authoritative full-range Rec.2020 cICP signaling. */
static gboolean write_png(VipsImage *image, const char *path, int transfer, double white_nits,
                          double peak_nits, int compression, const char *policy,
                          const guint8 *mdcv, const guint8 *clli, GError **error)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Cannot open HDR PNG output");
        return FALSE;
    }
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    VipsRegion *region = vips_region_new(image);
    g_autofree guint8 *row = g_try_malloc_n(image->Xsize, image->Bands * 2);
    gboolean ok = FALSE;
    if (!info || !row || !region) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "HDR PNG allocation failed");
    } else if (setjmp(png_jmpbuf(png))) {
        ok = FALSE;
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "HDR PNG encoding failed");
    } else {
        png_init_io(png, file);
        png_set_IHDR(png, info, image->Xsize, image->Ysize, 16,
                     image->Bands == 4 ? PNG_COLOR_TYPE_RGB_ALPHA : PNG_COLOR_TYPE_RGB,
                     PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
        png_set_compression_level(png, compression);
        if (compression <= 3) {
            png_set_filter(png, PNG_FILTER_TYPE_BASE,
                           compression == 0 ? PNG_FILTER_NONE : PNG_FILTER_SUB);
        }
        png_write_info(png, info);
        const png_byte cicp[] = {9, (png_byte)transfer, 0, 1};
        png_write_chunk(png, (const png_byte *)"cICP", cicp, sizeof(cicp));
        if (mdcv) {
            png_write_chunk(png, (const png_byte *)"mDCV", mdcv, 24);
        }
        if (clli) {
            png_write_chunk(png, (const png_byte *)"cLLI", clli, 8);
        }
        ok = TRUE;
        for (int y = 0; y < image->Ysize; y++) {
            if (!encode_row(region, y, row, 16, transfer, white_nits, peak_nits, policy, error)) {
                ok = FALSE;
                break;
            }
            png_write_row(png, row);
        }
        if (ok) {
            png_write_end(png, info);
        }
    }
    g_clear_object(&region);
    if (png) {
        png_destroy_write_struct(&png, info ? &info : NULL);
    }
    if (fclose(file) && ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Cannot close HDR PNG output");
        ok = FALSE;
    }
    return ok;
}

/** Translates a libheif failure without losing its diagnostic. */
static gboolean heif_ok(struct heif_error status, GError **error)
{
    if (status.code != heif_error_Ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, status.message);
        return FALSE;
    }
    return TRUE;
}

/** Writes a direct PQ/HLG HEIF or AVIF image with explicit output NCLX. */
static gboolean write_heif(VipsImage *image, const char *path, const char *format, int depth,
                           int transfer, double white_nits, double peak_nits, int quality,
                           const char *policy, const guint8 *mdcv, const guint8 *clli, GError **error)
{
    struct heif_context *context = heif_context_alloc();
    struct heif_encoder *encoder = NULL;
    struct heif_image *encoded = NULL;
    struct heif_image_handle *handle = NULL;
    struct heif_color_profile_nclx *profile = heif_nclx_color_profile_alloc();
    struct heif_encoding_options *options = heif_encoding_options_alloc();
    VipsRegion *region = vips_region_new(image);
    gboolean ok = FALSE;
    ImageMetadataPayload descriptive = {0};
    const char *donor = NULL;
    enum heif_compression_format codec = !strcmp(format, "avif") ?
        heif_compression_AV1 : heif_compression_HEVC;
    enum heif_chroma chroma = image->Bands == 4 ? heif_chroma_interleaved_RRGGBBAA_BE :
        heif_chroma_interleaved_RRGGBB_BE;
    if (!context || !profile || !options || !region) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "HDR HEIF allocation failed");
        goto done;
    }
    if (!heif_ok(heif_context_get_encoder_for_format(context, codec, &encoder), error) ||
        !heif_ok(heif_encoder_set_lossy_quality(encoder, quality), error) ||
        !heif_ok(heif_image_create(image->Xsize, image->Ysize, heif_colorspace_RGB, chroma,
                                  &encoded), error) ||
        !heif_ok(heif_image_add_plane(encoded, heif_channel_interleaved,
                                     image->Xsize, image->Ysize, depth), error) ||
        !heif_ok(heif_nclx_color_profile_set_color_primaries(profile, 9), error) ||
        !heif_ok(heif_nclx_color_profile_set_transfer_characteristics(profile, transfer), error) ||
        !heif_ok(heif_nclx_color_profile_set_matrix_coefficients(profile, 9), error)) {
        goto done;
    }
    profile->full_range_flag = 1;
    if (!heif_ok(heif_image_set_nclx_color_profile(encoded, profile), error)) {
        goto done;
    }
    int stride = 0;
    guint8 *pixels = heif_image_get_plane(encoded, heif_channel_interleaved, &stride);
    if (!pixels || stride < image->Xsize * image->Bands * 2) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid HEIF plane");
        goto done;
    }
    for (int y = 0; y < image->Ysize; y++) {
        if (!encode_row(region, y, pixels + (size_t)y * stride, depth, transfer,
                        white_nits, peak_nits, policy, error)) {
            goto done;
        }
    }
    if (!image_codec_heif_set_hdr_metadata(encoded, mdcv, clli)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Invalid HEIF static HDR metadata");
        goto done;
    }
    options->output_nclx_profile = profile;
    options->macOS_compatibility_workaround_no_nclx_profile = 0;
    if (!heif_ok(heif_context_encode_image(context, encoded, encoder, options, &handle), error)) {
        goto done;
    }
    if (vips_image_get_typeof(image, "imagekit-metadata-donor") &&
        (vips_image_get_string(image, "imagekit-metadata-donor", &donor) ||
            !image_metadata_payload_read(donor, &descriptive) ||
            !image_metadata_heif_add(context, handle, &descriptive))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot attach filtered HEIF metadata");
        goto done;
    }
    if (!heif_ok(heif_context_write_to_file(context, path), error)) {
        goto done;
    }
    // Reopen the container rather than trusting the encoder's input metadata.
    heif_image_handle_release(handle);
    handle = NULL;
    heif_context_free(context);
    context = heif_context_alloc();
    struct heif_color_profile_nclx *actual = NULL;
    if (!context) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Cannot verify HDR HEIF");
        goto done;
    }
    if (heif_ok(heif_context_read_from_file(context, path, NULL), error) &&
        heif_ok(heif_context_get_primary_image_handle(context, &handle), error) &&
        heif_ok(heif_image_handle_get_nclx_color_profile(handle, &actual), error)) {
        ok = actual && actual->color_primaries == 9 &&
            actual->transfer_characteristics == transfer && actual->matrix_coefficients == 9 &&
            actual->full_range_flag && heif_image_handle_get_luma_bits_per_pixel(handle) == depth &&
            heif_image_handle_get_width(handle) == image->Xsize &&
            heif_image_handle_get_height(handle) == image->Ysize &&
            (!vips_image_hasalpha(image) || heif_image_handle_has_alpha_channel(handle)) &&
            image_codec_heif_verify_hdr_metadata(handle, mdcv, clli) &&
            (!donor || image_metadata_heif_verify(handle, &descriptive));
        if (!ok) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Encoded HDR HEIF signaling, precision, or metadata changed");
        }
    }
    if (actual) {
        heif_nclx_color_profile_free(actual);
    }
done:
    image_metadata_payload_clear(&descriptive);
    g_clear_object(&region);
    if (handle) {
        heif_image_handle_release(handle);
    }
    if (encoded) {
        heif_image_release(encoded);
    }
    if (encoder) {
        heif_encoder_release(encoder);
    }
    if (options) {
        heif_encoding_options_free(options);
    }
    if (profile) {
        heif_nclx_color_profile_free(profile);
    }
    if (context) {
        heif_context_free(context);
    }
    return ok;
}

/** Creates an ICC v4 RGB profile with authoritative full-range CICP signaling. */
static cmsHPROFILE make_hdr_profile(int transfer, gboolean gray)
{
    cmsCIExyY white = {.3127, .3290, 1};
    cmsCIExyYTRIPLE primaries = {{.708, .292, 1}, {.170, .797, 1}, {.131, .046, 1}};
    // The matrix/TRC fallback is normalized PQ or scene-linear HLG. CICP-aware
    // readers perform the display OOTF and absolute luminance reconstruction.
    cmsUInt16Number samples[4096];
    for (int i = 0; i < 4096; i++) {
        double code = i / 4095.0;
        double linear = transfer == 16 ? image_codec_pq_to_linear(code) / 10000 :
            image_codec_hlg_to_linear(code);
        samples[i] = gray ? image_codec_hdr_gray_curve_sample(transfer, i) :
            (cmsUInt16Number)lround(CLAMP(linear, 0, 1) * 65535);
    }
    cmsToneCurve *curve = cmsBuildTabulatedToneCurve16(NULL, 4096, samples);
    if (!curve) {
        return NULL;
    }
    cmsToneCurve *curves[] = {curve, curve, curve};
    cmsHPROFILE profile = gray ? cmsCreateGrayProfile(cmsD50_xyY(), curve) :
        cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    if (profile) {
        cmsSetProfileVersion(profile, 4.4);
        const guint8 cicp[] = {'c','i','c','p',0,0,0,0,9,(guint8)transfer,0,1};
        cmsCIEXYZ luminance = {0, transfer == 16 ? 10000 : 1000, 0};
        if ((!gray && !cmsWriteRawTag(profile, (cmsTagSignature)0x63696370, cicp, sizeof(cicp))) ||
            !cmsWriteTag(profile, cmsSigLuminanceTag, &luminance)) {
            cmsCloseProfile(profile);
            return NULL;
        }
    }
    return profile;
}

/** Inspects an original RGB ICC profile for a standardized full-range HDR CICP tag. */
int image_codec_hdr_icc_signaling(const void *data, size_t size, int *primaries, int *transfer)
{
    return image_hdr_icc_signaling(data, size, primaries, transfer);
}

/** Annotates original integer RGB pixels when their ICC declares supported HDR signaling. */
static gboolean annotate_hdr_icc(VipsImage *image, gboolean require_16_bit, GError **error)
{
    if (!vips_image_get_typeof(image, VIPS_META_ICC_NAME)) {
        return TRUE;
    }
    const void *data = NULL;
    size_t size = 0;
    if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &data, &size)) {
        return TRUE;
    }
    unsigned material_channels = image_hdr_icc_material_channels(data, size);
    if (material_channels && !image_hdr_icc_multiplex_source(data, size)) {
        const uint8_t *signature = (const uint8_t *)data + 16;
        gboolean gray = image->Type == VIPS_INTERPRETATION_B_W ||
            image->Type == VIPS_INTERPRETATION_GREY16;
        gboolean multiink = image_hdr_icc_multiink_channels(signature) != 0;
        int alpha = vips_image_hasalpha(image);
        // Only the dedicated TIFF transport may attest original multi-ink samples.
        gboolean layout = multiink ? image->Type == VIPS_INTERPRETATION_MULTIBAND &&
            !vips_image_get_int(image, "majoris-image-original-material-alpha", &alpha) &&
            (alpha == 0 || alpha == 1) :
            !memcmp(signature, "GRAY", 4) ? gray : image->Type == VIPS_INTERPRETATION_CMYK;
        if (!require_16_bit || !layout ||
            image->Bands != (int)material_channels + alpha ||
            (image->BandFmt != VIPS_FORMAT_UCHAR && image->BandFmt != VIPS_FORMAT_USHORT)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                "Material device samples require an attested original TIFF raster");
            return FALSE;
        }
        unsigned inputs;
        double reference_nits;
        ImageHdrIccTransform *transform = image_hdr_icc_transform_new_material(data, size,
            &inputs, &reference_nits);
        if (!transform || inputs != material_channels) {
            image_hdr_icc_transform_free(transform);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                "Missing or unsupported material visualization transform");
            return FALSE;
        }
        image_hdr_icc_transform_free(transform);
        vips_image_set_int(image, "majoris-image-icc-multiplex", 1);
        vips_image_set_int(image, "majoris-image-icc-material-channels", (int)inputs);
        vips_image_set_int(image, "majoris-image-icc-material-alpha", alpha);
        vips_image_set_double(image, "majoris-image-icc-material-reference-nits", reference_nits);
        vips_image_set_int(image, "majoris-image-hdr", reference_nits > IMAGE_WORKING_WHITE_NITS);
        return TRUE;
    }
    int primaries;
    int transfer;
    int gray_transfer = require_16_bit && (image->Bands == 1 || image->Bands == 2) ?
        image_codec_hdr_gray_profile(data, size) : 0;
    if (gray_transfer && image->BandFmt == VIPS_FORMAT_USHORT) {
        vips_image_set_int(image, "majoris-image-primaries", 9);
        vips_image_set_int(image, "majoris-image-transfer", gray_transfer);
        vips_image_set_int(image, "majoris-image-hdr", 1);
        return TRUE;
    }
    int status = image_codec_hdr_icc_signaling(data, size, &primaries, &transfer);
    if (!status) {
        return TRUE;
    }
    if (status < 0 || (image->Bands != 3 && image->Bands != 4) ||
        (image->BandFmt != VIPS_FORMAT_USHORT &&
         (require_16_bit || image->BandFmt != VIPS_FORMAT_UCHAR))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Unsupported HDR ICC CICP representation");
        return FALSE;
    }
    int lut = image_hdr_icc_profile_lut(data, size);
    if (lut < 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Unsupported HDR ICC colorimetric input transform");
        return FALSE;
    }
    if (lut == 1) {
        vips_image_set_int(image, "majoris-image-icc-lut", 1);
    }
    vips_image_set_int(image, "majoris-image-primaries", primaries);
    vips_image_set_int(image, "majoris-image-transfer", transfer);
    vips_image_set_int(image, "majoris-image-hdr", 1);
    if (image_hdr_icc_multiplex_source(data, size)) {
        vips_image_set_int(image, "majoris-image-icc-multiplex", 1);
    }
    return TRUE;
}

/** Recognizes the standardized 16-bit RGB TIFF HDR ICC profile. */
gboolean image_codec_annotate_tiff_hdr(VipsImage *image, GError **error)
{
    if (!annotate_hdr_icc(image, TRUE, error)) {
        return FALSE;
    }
    if (vips_image_get_typeof(image, "majoris-image-hdr") &&
        !vips_image_get_typeof(image, "majoris-image-icc-material-channels") &&
        vips_image_get_typeof(image, VIPS_META_ICC_NAME)) {
        const void *profile = NULL;
        size_t size = 0;
        ImageHdrPngMetadata metadata;
        if (!vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &size) &&
            image_hdr_icc_metadata_read(profile, size, &metadata)) {
            image_codec_annotate_static_metadata(image, &metadata);
        }
    }
    return TRUE;
}

/** Opens original multi-ink TIFF codes and normalizes them with the selected visualization. */
VipsImage *image_codec_material_tiff_read(const char *path, int page, GError **error)
{
    ImageMaterialTiff raster = {0};
    int status = page < 0 ? -1 : image_material_tiff_read(path, (unsigned)page, &raster);
    if (status == 0) {
        return NULL;
    }
    if (status < 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "Invalid or unsupported original material TIFF raster");
        return NULL;
    }
    VipsImage *image = vips_image_new_from_memory(raster.pixels, raster.bytes,
        raster.width, raster.height, raster.channels + raster.alpha,
        raster.depth == 16 ? VIPS_FORMAT_USHORT : VIPS_FORMAT_UCHAR);
    VipsImage *linear = NULL;
    if (image) {
        image->Type = VIPS_INTERPRETATION_MULTIBAND;
        g_object_set_data_full(G_OBJECT(image), "material-tiff-pixels", raster.pixels, g_free);
        raster.pixels = NULL;
        vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, raster.profile, raster.profile_size);
        vips_image_set_string(image, "vips-loader", "tiff-material-native");
        vips_image_set_int(image, "n-pages", (int)raster.pages);
        vips_image_set_int(image, "orientation", (int)raster.orientation);
        vips_image_set_int(image, "majoris-image-bit-depth", (int)raster.depth);
        vips_image_set_int(image, "majoris-image-original-material-alpha", raster.alpha);
        if (image_codec_annotate_tiff_hdr(image, error)) {
            linear = image_codec_to_linear(image, error);
        }
        g_object_unref(image);
    } else {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
            "Cannot allocate material TIFF image");
    }
    image_material_tiff_clear(&raster);
    return linear;
}

/** Maps additive direct HDR TIFF layout selectors to the existing lossless layout writer. */
static const char *hdr_tiff_layout(int compression)
{
    return compression == 8 ? "planar" : compression == 9 ? "tiled" :
        compression == 10 ? "grayscale" : compression == 11 ? "grayscale-alpha" : NULL;
}

/** Writes a single 16-bit TIFF with an embedded HDR ICC profile and straight alpha. */
static gboolean write_tiff(VipsImage *image, const char *path, int transfer, double white_nits,
                           double peak_nits, int compression, const char *policy,
                           const uint8_t *mdcv, const uint8_t *clli, GError **error)
{
    const char *layout = hdr_tiff_layout(compression);
    gboolean gray = layout && !strncmp(layout, "grayscale", 9);
    cmsHPROFILE profile = make_hdr_profile(transfer, gray);
    cmsUInt32Number size = 0;
    g_autofree void *icc = NULL;
    g_autofree guint8 *row = g_try_malloc_n(image->Xsize, image->Bands * 2);
    VipsRegion *region = vips_region_new(image);
    TIFF *file = NULL;
    gboolean ok = FALSE;
    if (!profile || !row || !region) {
        goto done;
    }
    if (mdcv || clli) {
        uint8_t dictionary[256];
        size_t length;
        if (!image_hdr_icc_metadata_encode(mdcv, clli, dictionary, sizeof(dictionary), &length) ||
            !cmsWriteRawTag(profile, (cmsTagSignature)0x6d657461, dictionary,
                (cmsUInt32Number)length)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "HDR metadata cannot be represented in the ICC dictionary");
            goto done;
        }
    }
    if (!cmsSaveProfileToMem(profile, NULL, &size)) {
        goto done;
    }
    icc = g_try_malloc(size);
    if (!icc || !cmsSaveProfileToMem(profile, icc, &size)) {
        goto done;
    }
    if (layout) {
        size_t row_size = (size_t)image->Xsize * image->Bands * 2;
        if ((uint64_t)image->Xsize * image->Ysize > 16ULL * 1024 * 1024) {
            goto done;
        }
        g_autofree uint16_t *samples = g_try_malloc_n(image->Ysize, row_size);
        if (!samples) {
            goto done;
        }
        for (int y = 0; y < image->Ysize; y++) {
            if (!encode_row(region, y, row, 16, transfer, white_nits, peak_nits, policy, error)) {
                goto done;
            }
            uint16_t *destination = samples + (size_t)y * image->Xsize * image->Bands;
            for (size_t i = 0; i < row_size / 2; i++) {
                destination[i] = ((uint16_t)row[2 * i] << 8) | row[2 * i + 1];
            }
            if (gray) {
                const float *linear = (const float *)VIPS_REGION_ADDR(region, 0, y);
                for (int x = 0; x < image->Xsize; x++) {
                    size_t index = (size_t)x * image->Bands;
                    if (linear[index] != linear[index + 1] || linear[index] != linear[index + 2]) {
                        goto done;
                    }
                    destination[index + 1] = destination[index + 2] = destination[index];
                }
            }
        }
        ok = image_tiff_write_layout(path, image->Xsize, image->Ysize, image->Bands, 16,
            samples, layout, icc, size);
        goto done;
    }
    file = TIFFOpen(path, "w");
    if (!file || !TIFFSetField(file, TIFFTAG_IMAGEWIDTH, (uint32_t)image->Xsize) ||
        !TIFFSetField(file, TIFFTAG_IMAGELENGTH, (uint32_t)image->Ysize) ||
        !TIFFSetField(file, TIFFTAG_SAMPLESPERPIXEL, image->Bands) ||
        !TIFFSetField(file, TIFFTAG_BITSPERSAMPLE, 16) ||
        !TIFFSetField(file, TIFFTAG_SAMPLEFORMAT, SAMPLEFORMAT_UINT) ||
        !TIFFSetField(file, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG) ||
        !TIFFSetField(file, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB) ||
        !TIFFSetField(file, TIFFTAG_ORIENTATION, ORIENTATION_TOPLEFT) ||
        !TIFFSetField(file, TIFFTAG_COMPRESSION, image_tiff_compression_from_wire(compression)) ||
        !TIFFSetField(file, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize(file, 0)) ||
        !TIFFSetField(file, TIFFTAG_ICCPROFILE, size, icc)) {
        goto done;
    }
    uint16_t alpha = EXTRASAMPLE_UNASSALPHA;
    if (image->Bands == 4 && !TIFFSetField(file, TIFFTAG_EXTRASAMPLES, 1, &alpha)) {
        goto done;
    }
    for (int y = 0; y < image->Ysize; y++) {
        if (!encode_row(region, y, row, 16, transfer, white_nits, peak_nits, policy, error)) {
            goto done;
        }
        // TIFFWriteScanline expects host-order samples, unlike PNG.
        for (int i = 0; i < image->Xsize * image->Bands; i++) {
            guint16 value = ((guint16)row[2 * i] << 8) | row[2 * i + 1];
            memcpy(row + 2 * i, &value, sizeof(value));
        }
        if (TIFFWriteScanline(file, row, (uint32_t)y, 0) < 0) {
            goto done;
        }
    }
    ok = TIFFWriteDirectory(file) && TIFFFlush(file);
done:
    if (file) {
        TIFFClose(file);
    }
    g_clear_object(&region);
    if (profile) {
        cmsCloseProfile(profile);
    }
    if (ok) {
        g_autoptr(VipsImage) actual = vips_image_new_from_file(path, "revalidate", TRUE, NULL);
        int actual_transfer = 0;
        TIFF *encoded = TIFFOpen(path, "r");
        uint16_t method = 0;
        uint32_t encoded_size = 0;
        void *encoded_profile = NULL;
        ImageHdrPngMetadata metadata;
        ok = encoded && TIFFGetFieldDefaulted(encoded, TIFFTAG_COMPRESSION, &method) &&
            method == image_tiff_compression_from_wire(layout ? 6 : compression) &&
            TIFFGetField(encoded, TIFFTAG_ICCPROFILE, &encoded_size, &encoded_profile) &&
            encoded_profile && encoded_size == size && !memcmp(encoded_profile, icc, size) &&
            image_hdr_icc_metadata_read(encoded_profile, encoded_size, &metadata) &&
            metadata.has_mdcv == (mdcv != NULL) && metadata.has_clli == (clli != NULL) &&
            (!mdcv || !memcmp(metadata.mdcv, mdcv, 24)) &&
            (!clli || !memcmp(metadata.clli, clli, 8));
        if (encoded) {
            TIFFClose(encoded);
        }
        ok = ok && actual && actual->Xsize == image->Xsize && actual->Ysize == image->Ysize &&
            actual->Bands == (gray ? (compression == 11 ? 2 : 1) : image->Bands) &&
            image_codec_annotate_tiff_hdr(actual, error) &&
            !vips_image_get_int(actual, "majoris-image-transfer", &actual_transfer) &&
            actual_transfer == transfer;
    }
    if (!ok && (!error || !*error)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED, "Direct HDR TIFF failed");
    }
    return ok;
}

/** Measures edited export-ready samples using the same quantization as the writer. */
static gboolean measure_content_light(VipsImage *image, int depth, int transfer,
    double white_nits, double peak_nits, const char *policy, gboolean gray,
    int *cll, int *fall, GError **error)
{
    VipsRegion *region = vips_region_new(image);
    size_t row_size = (size_t)image->Xsize * image->Bands * 2;
    guint8 *row = g_try_malloc(row_size);
    ImageHdrLightMeasurement measurement = {0};
    unsigned maximum = (1u << depth) - 1;
    gboolean ok = region && row;
    for (int y = 0; ok && y < image->Ysize; y++) {
        ok = encode_row(region, y, row, depth, transfer, white_nits, peak_nits, policy, error);
        for (int x = 0; ok && x < image->Xsize; x++) {
            double codes[3];
            const guint8 *pixel = row + (size_t)x * image->Bands * 2;
            for (unsigned c = 0; c < 3; c++) {
                codes[c] = ((unsigned)pixel[c * 2] << 8 | pixel[c * 2 + 1]) /
                    (double)maximum;
            }
            if (gray) {
                codes[1] = codes[2] = codes[0];
            }
            ok = image_hdr_light_add(&measurement, codes, transfer);
        }
    }
    g_clear_object(&region);
    g_free(row);
    ok = ok && image_hdr_light_finish(&measurement, cll, fall);
    if (!ok && (!error || !*error)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot measure HDR export content light");
    }
    return ok;
}

/** Encodes direct HDR with explicit, measured, or source mastering metadata. */
static gboolean write_hdr_policy(VipsImage *image, const char *path, const char *format,
    int depth, int transfer, double white_nits, double peak_nits, int quality, int compression,
    gboolean lossless, const char *policy, const char *display, double mastering_min,
    double mastering_max, int max_cll, int max_fall, const char *mastering_source, int mastering_page,
    VipsImage *mastering_frame, double minimum, double threshold, gboolean relative,
    GError **error)
{
    if (!image || !path || !format || !display || !policy) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Missing direct HDR encoder argument");
        return FALSE;
    }
    gboolean png = !strcmp(format, "png");
    gboolean jxl = !strcmp(format, "jxl");
    gboolean tiff = !strcmp(format, "tiff");
    gboolean static_metadata = !jxl;
    gboolean has_mastering = strcmp(display, "none") != 0 || mastering_source != NULL || mastering_frame != NULL;
    gboolean measure_light = max_cll == -1 && max_fall == -1;
    guint8 mdcv[24], clli[8];
    double test_codes[3];
    const float black[3] = {0, 0, 0};
    if ((!jxl && (minimum != 0 || threshold != 0 || relative)) ||
        !image_codec_direct_hdr_available(format) || image->BandFmt != VIPS_FORMAT_FLOAT ||
        (image->Bands != 3 && image->Bands != 4) || image->Xsize < 1 || image->Ysize < 1 ||
        image->Xsize > 32768 || image->Ysize > 32768 ||
        (guint64)image->Xsize * image->Ysize > 33554432 ||
        ((png || jxl || tiff) ? depth != 16 : (depth != 10 && depth != 12)) ||
        (lossless && !(png || jxl || tiff)) || quality < 1 || quality > 100 ||
        (png && (compression < 0 || compression > 9)) ||
        (tiff && !image_tiff_compression_from_wire(hdr_tiff_layout(compression) ? 6 : compression)) ||
        !image_codec_hdr_metadata_pack(display, mastering_min, mastering_max,
            measure_light ? 0 : max_cll, measure_light ? 0 : max_fall, mdcv, clli) ||
        (!static_metadata && (has_mastering || max_cll)) ||
        ((mastering_source || mastering_frame) && strcmp(display, "none")) ||
        (mastering_source && mastering_frame) ||
        !image_codec_hdr_codes_policy(black, transfer, white_nits, peak_nits, policy, test_codes)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Unsupported HDR raster or encoder configuration");
        return FALSE;
    }
    if (measure_light && (!measure_content_light(image, depth, transfer, white_nits,
            peak_nits, policy, tiff && (compression == 10 || compression == 11),
            &max_cll, &max_fall, error) ||
            !image_codec_hdr_metadata_pack(display, mastering_min, mastering_max,
                max_cll, max_fall, mdcv, clli))) {
        return FALSE;
    }
    if (mastering_frame) {
        const void *payload = NULL;
        size_t size = 0;
        if (vips_image_get_blob(mastering_frame, "majoris-image-mastering-payload", &payload,
                &size) || size != sizeof(mdcv) || !image_codec_hdr_valid_mastering(payload)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Selected frame has no validated mastering metadata");
            return FALSE;
        }
        memcpy(mdcv, payload, sizeof(mdcv));
    } else if (mastering_source) {
        ImageHdrPngMetadata source;
        gboolean retained = mastering_page < 0 &&
            image_codec_hdr_png_metadata(mastering_source, &source) &&
            source.has_cicp && source.has_mdcv &&
            (source.cicp[1] == 16 || source.cicp[1] == 18) &&
            source.cicp[2] == 0 && source.cicp[3] == 1 &&
            image_codec_hdr_valid_mastering(source.mdcv);
        if (retained) {
            memcpy(mdcv, source.mdcv, sizeof(mdcv));
        } else {
            retained = mastering_page >= 0 ?
                image_codec_heif_read_item_mastering(mastering_source, mastering_page, mdcv) :
                image_codec_heif_read_mastering(mastering_source, mdcv);
        }
        if (!retained) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Source cannot supply valid HDR mastering metadata");
            return FALSE;
        }
    }
    if (png) {
        if (!write_png(image, path, transfer, white_nits, peak_nits, compression, policy,
                       has_mastering ? mdcv : NULL, max_cll ? clli : NULL, error)) {
            return FALSE;
        }
        ImageHdrPngMetadata actual;
        const guint8 cicp[] = {9, (guint8)transfer, 0, 1};
        if (!image_codec_hdr_png_metadata(path, &actual) || !actual.has_cicp ||
            memcmp(actual.cicp, cicp, 4) || actual.has_mdcv != has_mastering ||
            actual.has_clli != (max_cll != 0) ||
            (actual.has_mdcv && memcmp(actual.mdcv, mdcv, 24)) ||
            (actual.has_clli && memcmp(actual.clli, clli, 8))) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Encoded PNG HDR signaling or metadata changed");
            return FALSE;
        }
        return TRUE;
    }
    if (jxl) {
        if (!image_codec_jxl_direct_encode_tone(image, path, transfer, white_nits, peak_nits,
                quality, lossless, policy, minimum, threshold, relative, error)) {
            return FALSE;
        }
        g_autoptr(VipsImage) actual = image_codec_jxl_direct_read(path, error);
        int actual_transfer = 0;
        if (!actual || actual->Xsize != image->Xsize || actual->Ysize != image->Ysize ||
            actual->Bands != image->Bands || vips_image_get_int(actual, "majoris-image-transfer",
            &actual_transfer) || actual_transfer != transfer) {
            if (!error || !*error) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                    "Encoded JPEG XL HDR signaling or geometry changed");
            }
            return FALSE;
        }
        return TRUE;
    }
    if (tiff) {
        return write_tiff(image, path, transfer, white_nits, peak_nits, compression, policy,
            has_mastering ? mdcv : NULL, max_cll ? clli : NULL, error);
    }
    return write_heif(image, path, format, depth, transfer, white_nits, peak_nits, quality,
                      policy, has_mastering ? mdcv : NULL, max_cll ? clli : NULL, error);
}

/** Encodes direct HDR with explicit gamut and optional static metadata policies. */
gboolean image_codec_direct_hdr_write_policy(VipsImage *image, const char *path, const char *format,
    int depth, int transfer, double white_nits, double peak_nits, int quality, int compression,
    gboolean lossless, const char *policy, const char *display, double mastering_min,
    double mastering_max, int max_cll, int max_fall, GError **error)
{
    return write_hdr_policy(image, path, format, depth, transfer, white_nits, peak_nits, quality,
        compression, lossless, policy, display, mastering_min, mastering_max, max_cll, max_fall,
        NULL, -1, NULL, 0, 0, FALSE, error);
}

/** Writes native JPEG XL tone metadata using the verified direct-HDR publication path. */
gboolean image_codec_direct_jxl_write_tone(VipsImage *image, const char *path, int depth,
    int transfer, double white_nits, double peak_nits, int quality, gboolean lossless,
    const char *policy, double minimum, double threshold, gboolean relative, GError **error)
{
    return write_hdr_policy(image, path, "jxl", depth, transfer, white_nits, peak_nits, quality,
        0, lossless, policy, "none", 0, 0, 0, 0, NULL, -1, NULL, minimum, threshold,
        relative, error);
}

/** Retains validated source mastering metadata while encoding new transfer-coded pixels. */
gboolean image_codec_direct_hdr_write_retaining_mastering(VipsImage *image, const char *path,
    const char *format, int depth, int transfer, double white_nits, double peak_nits, int quality,
    int compression, gboolean lossless, const char *policy, const char *source,
    int max_cll, int max_fall, GError **error)
{
    if (!source) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Missing source mastering metadata path");
        return FALSE;
    }
    return write_hdr_policy(image, path, format, depth, transfer, white_nits, peak_nits, quality,
        compression, lossless, policy, "none", 0, 0, max_cll, max_fall, source, -1, NULL, 0, 0, FALSE, error);
}

/** Retains mastering metadata from exactly the selected HEIF/AVIF item. */
gboolean image_codec_direct_hdr_write_retaining_item_mastering(VipsImage *image, const char *path,
    const char *format, int depth, int transfer, double white_nits, double peak_nits, int quality,
    int compression, gboolean lossless, const char *policy, const char *source, int page,
    int max_cll, int max_fall, GError **error)
{
    if (!source || page < 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Missing source HDR item index");
        return FALSE;
    }
    return write_hdr_policy(image, path, format, depth, transfer, white_nits, peak_nits, quality,
        compression, lossless, policy, "none", 0, 0, max_cll, max_fall, source, page, NULL, 0, 0, FALSE, error);
}

/** Encodes with mastering bytes attached by the selected native frame decoder. */
gboolean image_codec_direct_hdr_write_retaining_frame_mastering(VipsImage *image,
    const char *path, const char *format, int depth, int transfer, double white_nits,
    double peak_nits, int quality, int compression, gboolean lossless, const char *policy,
    VipsImage *frame, int max_cll, int max_fall, GError **error)
{
    if (!frame) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Missing decoded HDR frame");
        return FALSE;
    }
    return write_hdr_policy(image, path, format, depth, transfer, white_nits, peak_nits, quality,
        compression, lossless, policy, "none", 0, 0, max_cll, max_fall, NULL, -1, frame, 0, 0, FALSE, error);
}

/** Preserves the original direct HDR writer entry point and strict policy. */
gboolean image_codec_direct_hdr_write(VipsImage *image, const char *path, const char *format,
                                      int depth, int transfer, double white_nits, double peak_nits,
                                      int quality, int compression, GError **error)
{
    if (transfer == 18 && peak_nits != 1000) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Legacy HLG requires the 1000-nit reference peak");
        return FALSE;
    }
    return image_codec_direct_hdr_write_policy(image, path, format, depth, transfer,
        white_nits, peak_nits, quality, compression, FALSE, "reject", "none", 0, 0, 0, 0, error);
}

/** Reads an unsigned big-endian HDR metadata field. */
static guint32 metadata_u32(const guint8 *value)
{
    return ((guint32)value[0] << 24) | ((guint32)value[1] << 16) |
        ((guint32)value[2] << 8) | value[3];
}

/** Exposes normalized static metadata from the common RGB payload. */
void image_codec_annotate_static_metadata(VipsImage *image, const ImageHdrPngMetadata *metadata)
{
    if (metadata->has_mdcv && image_codec_hdr_valid_mastering(metadata->mdcv)) {
        vips_image_set_blob_copy(image, "majoris-image-mastering-payload", metadata->mdcv, 24);
        const char *fields[] = {"hdr-mastering-red-x", "hdr-mastering-red-y",
            "hdr-mastering-green-x", "hdr-mastering-green-y", "hdr-mastering-blue-x",
            "hdr-mastering-blue-y", "hdr-mastering-white-x", "hdr-mastering-white-y"};
        for (int i = 0; i < 8; i++) {
            guint16 coordinate = ((guint16)metadata->mdcv[2 * i] << 8) | metadata->mdcv[2 * i + 1];
            vips_image_set_double(image, fields[i], coordinate / 50000.0);
        }
        vips_image_set_double(image, "hdr-mastering-max-nits",
                              metadata_u32(metadata->mdcv + 16) / 10000.0);
        vips_image_set_double(image, "hdr-mastering-min-nits",
                              metadata_u32(metadata->mdcv + 20) / 10000.0);
    }
    if (metadata->has_clli && image_codec_hdr_valid_content_light(metadata->clli)) {
        vips_image_set_double(image, "hdr-max-cll-nits", metadata_u32(metadata->clli) / 10000.0);
        vips_image_set_double(image, "hdr-max-fall-nits",
                              metadata_u32(metadata->clli + 4) / 10000.0);
    }
}

/** Attaches known integer content-light values without fabricating absent measurements. */
void image_codec_annotate_content_light(VipsImage *image, unsigned cll, unsigned fall)
{
    if (cll > 10000 || fall > 10000 || (cll && fall > cll)) {
        return;
    }
    if (cll) {
        vips_image_set_double(image, "hdr-max-cll-nits", cll);
    }
    if (fall) {
        vips_image_set_double(image, "hdr-max-fall-nits", fall);
    }
}

/** Converts PNG chromaticity integers to bounded CIE xy coordinates. */
static gboolean png_chromaticity(const guint8 *data, cmsCIExyY *point)
{
    point->x = metadata_u32(data) / 100000.0;
    point->y = metadata_u32(data + 4) / 100000.0;
    point->Y = 1;
    return point->x >= 0 && point->y > 0 && point->x + point->y <= 1.00001;
}

/** Builds an ICC interpretation for PNG gAMA/cHRM when no stronger signal exists. */
static gboolean annotate_png_legacy_color(VipsImage *image, const ImageHdrPngMetadata *metadata)
{
    if (metadata->has_icc) {
        return vips_image_get_typeof(image, VIPS_META_ICC_NAME) != 0;
    }
    if (metadata->has_srgb || (!metadata->has_gamma && !metadata->has_chromaticities)) {
        return TRUE;
    }
    cmsCIExyY white = {.3127, .3290, 1};
    cmsCIExyYTRIPLE primaries = {{.64, .33, 1}, {.30, .60, 1}, {.15, .06, 1}};
    if (metadata->has_chromaticities &&
        (!png_chromaticity(metadata->chromaticities, &white) ||
         !png_chromaticity(metadata->chromaticities + 8, &primaries.Red) ||
         !png_chromaticity(metadata->chromaticities + 16, &primaries.Green) ||
         !png_chromaticity(metadata->chromaticities + 24, &primaries.Blue))) {
        return FALSE;
    }
    cmsHPROFILE srgb = NULL;
    cmsToneCurve *curve = NULL;
    if (metadata->has_gamma) {
        double gamma = 100000.0 / metadata_u32(metadata->gamma);
        if (!isfinite(gamma) || gamma < .0625 || gamma > 16) {
            return FALSE;
        }
        curve = cmsBuildGamma(NULL, gamma);
    } else {
        srgb = cmsCreate_sRGBProfile();
        const cmsToneCurve *standard = srgb ? cmsReadTag(srgb, cmsSigRedTRCTag) : NULL;
        curve = standard ? cmsDupToneCurve(standard) : NULL;
    }
    if (srgb) {
        cmsCloseProfile(srgb);
    }
    if (!curve) {
        return FALSE;
    }
    cmsToneCurve *curves[] = {curve, curve, curve};
    cmsHPROFILE profile = image->Bands <= 2 ? cmsCreateGrayProfile(&white, curve) :
        cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    cmsUInt32Number size = 0;
    gboolean ok = profile && cmsSaveProfileToMem(profile, NULL, &size) &&
        size >= 132 && size <= 4 * 1024 * 1024;
    g_autofree guint8 *data = ok ? g_try_malloc(size) : NULL;
    ok = data && cmsSaveProfileToMem(profile, data, &size);
    if (ok) {
        // A synthesized profile has no original creation date or profile ID.
        // Use a deterministic valid header so separate workers agree on identity.
        const guint8 date[] = {0x07, 0xd0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0};
        memcpy(data + 24, date, sizeof(date));
        memset(data + 84, 0, 16);
        vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, data, size);
        // This is a source interpretation, not an embedded profile identity.
        vips_image_set_int(image, "majoris-image-synthesized-icc", 1);
        vips_image_set_int(image, "majoris-image-hdr", 0);
    }
    if (profile) {
        cmsCloseProfile(profile);
    }
    return ok;
}

/** Imports validated PNG color and static HDR metadata without changing pixels. */
gboolean image_codec_annotate_png_hdr(VipsImage *image, const char *path, GError **error)
{
    ImageHdrPngMetadata metadata;
    if (!image_codec_hdr_png_metadata(path, &metadata)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid PNG HDR chunk framing");
        return FALSE;
    }
    if (!metadata.has_cicp) {
        if (!annotate_png_legacy_color(image, &metadata)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Invalid or unsupported PNG source color profile");
            return FALSE;
        }
        if (!annotate_hdr_icc(image, FALSE, error)) {
            return FALSE;
        }
        if (vips_image_get_typeof(image, "majoris-image-hdr")) {
            image_codec_annotate_static_metadata(image, &metadata);
        }
        return TRUE;
    }
    const guint8 *cicp = metadata.cicp;
    gboolean hdr = cicp[1] == 16 || cicp[1] == 18;
    if ((cicp[0] != 1 && cicp[0] != 9 && cicp[0] != 12) || cicp[2] != 0 || cicp[3] != 1 ||
        cicp[1] == 0 || (!hdr && !isfinite(image_codec_sdr_transfer_decode(.5, cicp[1]))) ||
        image->Bands < 1 || image->Bands > 4) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Unsupported PNG color signaling");
        return FALSE;
    }
    vips_image_set_int(image, "majoris-image-primaries", cicp[0]);
    vips_image_set_int(image, "majoris-image-transfer", cicp[1]);
    vips_image_set_int(image, "majoris-image-hdr", hdr ? 1 : 0);
    if (hdr) {
        image_codec_annotate_static_metadata(image, &metadata);
    }
    return TRUE;
}

/** Reads selected independent HEIF items in primary-first order, preserving CICP samples. */
static VipsImage *read_heif_item(const char *path, int page, gboolean collection, GError **error)
{
    struct heif_context *context = heif_context_alloc();
    struct heif_image_handle *handle = NULL;
    struct heif_color_profile_nclx *profile = NULL;
    struct heif_image *decoded = NULL;
    struct heif_decoding_options *options = NULL;
    g_autofree guint8 *source_icc = NULL;
    size_t source_icc_size = 0;
    guint16 *samples = NULL;
    VipsImage *image = NULL;
    if (!context) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Cannot allocate HEIF reader");
        return NULL;
    }
    if (page < 0 || heif_context_read_from_file(context, path, NULL).code != heif_error_Ok) {
        goto done;
    }
    int item_count = heif_context_get_number_of_top_level_images(context);
    if (collection && item_count <= 1) {
        if (item_count != 1 || page != 0) {
            goto done;
        }
        // Reuse this open context for a primary direct HDR still, avoiding a second probe.
        collection = FALSE;
    }
    if (collection) {
        handle = image_codec_heif_item_at(context, page);
        if (!handle) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Invalid HEIF collection index or item count");
            goto done;
        }
    } else if (heif_context_get_primary_image_handle(context, &handle).code != heif_error_Ok) {
        goto done;
    }
    if (heif_image_handle_get_nclx_color_profile(handle, &profile).code != heif_error_Ok ||
        !profile) {
        goto done;
    }
    gboolean hdr = profile->transfer_characteristics == 16 ||
        profile->transfer_characteristics == 18;
    // Decode supported unprofiled NCLX SDR images in their original RGB gamut.
    // An embedded ICC on SDR input retains the existing managed libvips route.
    if (!hdr && (heif_image_handle_get_raw_color_profile_size(handle) ||
        profile->transfer_characteristics == 0 ||
        !isfinite(image_codec_sdr_transfer_decode(.5, profile->transfer_characteristics)) ||
        (profile->color_primaries != 1 && profile->color_primaries != 9 &&
         profile->color_primaries != 12))) {
        goto done;
    }
    if (!hdr && !collection && profile->transfer_characteristics == 13 &&
        profile->color_primaries == 1) {
        goto done;
    }
    int primaries = profile->color_primaries;
    if (hdr && primaries == 2) {
        source_icc_size = heif_image_handle_get_raw_color_profile_size(handle);
        int icc_transfer;
        if (!source_icc_size || source_icc_size > 16U * 1024 * 1024 ||
            !(source_icc = g_try_malloc(source_icc_size)) ||
            heif_image_handle_get_raw_color_profile(handle, source_icc).code != heif_error_Ok ||
            image_codec_hdr_icc_signaling(source_icc, source_icc_size, &primaries,
                                         &icc_transfer) != 1 ||
            icc_transfer != profile->transfer_characteristics) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Unspecified HEIF HDR primaries require matching ICC signaling");
            goto done;
        }
    }
    int width = heif_image_handle_get_width(handle);
    int height = heif_image_handle_get_height(handle);
    int depth = heif_image_handle_get_luma_bits_per_pixel(handle);
    int bands = heif_image_handle_has_alpha_channel(handle) ? 4 : 3;
    if (width < 1 || height < 1 || (guint64)width * height > 33554432 ||
        depth < 8 || depth > 16 || (primaries != 1 &&
        primaries != 9 && primaries != 12 && !(primaries == 2 && source_icc))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Direct HDR HEIF exceeds the supported raster or color contract");
        goto done;
    }
    options = heif_decoding_options_alloc();
    if (!options) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Cannot allocate HEIF options");
        goto done;
    }
    options->convert_hdr_to_8bit = 0;
    unsigned component = depth == 8 && !hdr ? 1 : 2;
    enum heif_chroma chroma = component == 1 ? (bands == 4 ? heif_chroma_interleaved_RGBA :
        heif_chroma_interleaved_RGB) : (bands == 4 ? heif_chroma_interleaved_RRGGBBAA_BE :
        heif_chroma_interleaved_RRGGBB_BE);
    if (!heif_ok(heif_decode_image(handle, &decoded, heif_colorspace_RGB, chroma, options),
                 error)) {
        goto done;
    }
    width = heif_image_get_width(decoded, heif_channel_interleaved);
    height = heif_image_get_height(decoded, heif_channel_interleaved);
    int bits = heif_image_get_bits_per_pixel_range(decoded, heif_channel_interleaved);
    int stride = 0;
    const guint8 *pixels = heif_image_get_plane_readonly(decoded, heif_channel_interleaved,
                                                        &stride);
    if (!pixels || width < 1 || height < 1 || (guint64)width * height > 33554432 ||
        bits < 8 || bits > 16 || stride < width * bands * (int)component) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid HDR HEIF plane");
        goto done;
    }
    unsigned maximum = (1u << bits) - 1;
    size_t count = (size_t)width * height * bands;
    samples = g_try_malloc_n(count, sizeof(guint16));
    if (!samples) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "HDR HEIF exceeds memory");
        goto done;
    }
    gboolean premultiplied = bands == 4 && heif_image_is_premultiplied_alpha(decoded);
    for (int y = 0; y < height; y++) {
        const guint8 *row = pixels + (size_t)y * stride;
        for (int x = 0; x < width; x++, row += bands * component) {
            guint16 *pixel = samples + ((size_t)y * width + x) * bands;
            for (int c = 0; c < bands; c++) {
                unsigned value = component == 1 ? row[c] :
                    ((unsigned)row[2 * c] << 8) | row[2 * c + 1];
                pixel[c] = (guint16)((MIN(value, maximum) * 65535u + maximum / 2) / maximum);
            }
            if (premultiplied) {
                for (int c = 0; c < 3; c++) {
                    pixel[c] = pixel[3] ? (guint16)MIN(65535u,
                        ((unsigned)pixel[c] * 65535u + pixel[3] / 2) / pixel[3]) : 0;
                }
            }
        }
    }
    image = vips_image_new_from_memory(samples, count * sizeof(guint16), width, height,
                                       bands, VIPS_FORMAT_USHORT);
    if (!image) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        goto done;
    }
    g_object_set_data_full(G_OBJECT(image), "hdr-heif-samples", g_steal_pointer(&samples), g_free);
    image->Type = VIPS_INTERPRETATION_RGB16;
    vips_image_set_int(image, "majoris-image-bit-depth", depth);
    if (primaries == 2 && source_icc) {
        vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, source_icc, source_icc_size);
    }
    vips_image_set_int(image, "majoris-image-primaries", primaries);
    vips_image_set_int(image, "majoris-image-transfer", profile->transfer_characteristics);
    vips_image_set_int(image, "majoris-image-hdr", hdr ? 1 : 0);
    vips_image_set_string(image, "vips-loader", collection ? "libheif-collection" :
        hdr ? "libheif-direct-hdr" : "libheif-direct-sdr");
    if (hdr) {
        ImageHdrPngMetadata metadata = {0};
        struct heif_mastering_display_colour_volume volume;
        struct heif_content_light_level light;
        metadata.has_mdcv = heif_image_handle_get_mastering_display_colour_volume(handle,
            &volume) && image_codec_heif_unpack_mastering(&volume, metadata.mdcv);
        image_codec_annotate_static_metadata(image, &metadata);
        if (heif_image_handle_get_content_light_level(handle, &light)) {
            image_codec_annotate_content_light(image, light.max_content_light_level,
                                               light.max_pic_average_light_level);
        }
    }
    if (collection) {
        vips_image_set_int(image, "n-pages", item_count);
    }
done:
    g_free(samples);
    if (decoded) {
        heif_image_release(decoded);
    }
    if (options) {
        heif_decoding_options_free(options);
    }
    if (profile) {
        heif_nclx_color_profile_free(profile);
    }
    if (handle) {
        heif_image_handle_release(handle);
    }
    heif_context_free(context);
    return image;
}

/** Reads the existing primary HDR image contract. */
VipsImage *image_codec_direct_heif_read(const char *path, GError **error)
{
    return read_heif_item(path, 0, FALSE, error);
}

/** Reads a normalized HEIF/AVIF item or primary direct HDR still; defers other profiles. */
VipsImage *image_codec_heif_collection_read(const char *path, int page, GError **error)
{
    return read_heif_item(path, page, TRUE, error);
}
