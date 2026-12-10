#define _POSIX_C_SOURCE 200809L
#include "collection-writer.h"
#include "heif-hdr-metadata.h"
#include "hdr-transfer.h"
#include "metadata-heif.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <glib.h>

#include <libheif/heif.h>


#define MAX_COLLECTION_IMAGES 128u

/** Checks the exact image-item codec rather than the timed-sequence API. */
bool image_heif_collection_available(bool avif)
{
    enum heif_compression_format codec = avif ? heif_compression_AV1 : heif_compression_HEVC;
    return heif_have_encoder_for_format(codec) && heif_have_decoder_for_format(codec);
}

/** Stores the expected geometry, depth and transparency of an independent HEIF item. */
typedef struct {
    uint32_t width, height;
    bool alpha;
    ImageHdrPngMetadata metadata;
    ImageMetadataPayload descriptive;
} ItemInfo;

/** Encodes one normalized PNG raster as an independent HEVC or AV1 image item. */
static bool encode_item(struct heif_context *context, struct heif_encoder *encoder,
                        struct heif_color_profile_nclx *profile,
                        struct heif_encoding_options *options, const CollectionRaster *raster,
                        int depth, ItemInfo *expected)
{
    struct heif_image *image = NULL;
    struct heif_image_handle *handle = NULL;
    bool ok = false;
    unsigned bytes = depth == 8 ? 1 : 2;
    expected->width = raster->width;
    expected->height = raster->height;
    size_t components = (size_t)raster->width * raster->height * 4;
    for (size_t i = 3; i < components; i += 4) {
        if (bytes == 1 ? raster->pixels[i] != 255 :
            raster->pixels[2 * i] != 255 || raster->pixels[2 * i + 1] != 255) {
            expected->alpha = true;
            break;
        }
    }
    enum heif_chroma chroma = bytes == 1 ? heif_chroma_interleaved_RGBA :
        heif_chroma_interleaved_RRGGBBAA_BE;
    if (heif_image_create(raster->width, raster->height, heif_colorspace_RGB, chroma,
        &image).code != heif_error_Ok || heif_image_add_plane(image, heif_channel_interleaved,
        raster->width, raster->height, depth).code != heif_error_Ok ||
        heif_image_set_nclx_color_profile(image, profile).code != heif_error_Ok) {
        goto done;
    }
    int stride = 0;
    uint8_t *plane = heif_image_get_plane(image, heif_channel_interleaved, &stride);
    size_t row_size = (size_t)raster->width * 4 * bytes;
    if (!plane || stride < 0 || (size_t)stride < row_size) {
        goto done;
    }
    for (uint32_t y = 0; y < raster->height; y++) {
        const unsigned char *src = raster->pixels + y * row_size;
        unsigned char *dst = plane + (size_t)y * stride;
        if (bytes == 1) {
            memcpy(dst, src, row_size);
        } else {
            unsigned max = (1u << depth) - 1;
            for (uint32_t c = 0; c < raster->width * 4; c++) {
                unsigned value = ((unsigned)src[2 * c] << 8) | src[2 * c + 1];
                value = (value * max + 32767) / 65535;
                dst[2 * c] = value >> 8;
                dst[2 * c + 1] = value;
            }
        }
    }
    const ImageHdrPngMetadata *metadata = &expected->metadata;
    if (!image_codec_heif_set_hdr_metadata(image,
        metadata->has_mdcv ? metadata->mdcv : NULL,
        metadata->has_clli ? metadata->clli : NULL)) {
        goto done;
    }
    ok = heif_context_encode_image(context, image, encoder, options, &handle).code ==
        heif_error_Ok && image_metadata_heif_add(context, handle, &expected->descriptive);
done:
    if (handle) {
        heif_image_handle_release(handle);
    }
    if (image) {
        heif_image_release(image);
    }
    return ok;
}

/** Reopens the item collection and checks all independent images and their color signals. */
static bool verify_items(const char *path, uint32_t count, const ItemInfo *items,
                         int depth, int transfer, bool verify_metadata, bool verify_descriptive)
{
    struct heif_context *context = heif_context_alloc();
    heif_item_id ids[MAX_COLLECTION_IMAGES], primary;
    bool ok = context && heif_context_read_from_file(context, path, NULL).code == heif_error_Ok &&
        heif_context_get_number_of_top_level_images(context) == (int)count &&
        heif_context_get_list_of_top_level_image_IDs(context, ids, count) == (int)count &&
        heif_context_get_primary_image_ID(context, &primary).code == heif_error_Ok &&
        primary == ids[0];
    for (uint32_t i = 0; i < count && ok; i++) {
        struct heif_image_handle *handle = NULL;
        struct heif_color_profile_nclx *profile = NULL;
        struct heif_image *image = NULL;
        ok = heif_context_get_image_handle(context, ids[i], &handle).code == heif_error_Ok &&
            heif_image_handle_get_width(handle) == (int)items[i].width &&
            heif_image_handle_get_height(handle) == (int)items[i].height &&
            heif_image_handle_get_luma_bits_per_pixel(handle) == depth &&
            (!items[i].alpha || heif_image_handle_has_alpha_channel(handle)) &&
            heif_image_handle_get_nclx_color_profile(handle, &profile).code == heif_error_Ok &&
            profile && profile->color_primaries == (transfer == 13 ? 1 : 9) &&
            (int)profile->transfer_characteristics == transfer && profile->full_range_flag &&
            heif_decode_image(handle, &image, heif_colorspace_RGB,
                depth == 8 ? heif_chroma_interleaved_RGB : heif_chroma_interleaved_RRGGBB_BE,
                NULL).code == heif_error_Ok;
        if (ok && verify_descriptive) {
            ok = image_metadata_heif_verify(handle, &items[i].descriptive);
        }
        if (ok && verify_metadata) {
            const ImageHdrPngMetadata *metadata = &items[i].metadata;
            ok = image_codec_heif_verify_hdr_metadata(handle,
                metadata->has_mdcv ? metadata->mdcv : NULL,
                metadata->has_clli ? metadata->clli : NULL);
        }
        if (image) {
            heif_image_release(image);
        }
        if (profile) {
            heif_nclx_color_profile_free(profile);
        }
        if (handle) {
            heif_image_handle_release(handle);
        }
    }
    if (context) {
        heif_context_free(context);
    }
    return ok;
}

/** Measures the quantized item input and prepares the exact static metadata payload. */
static bool measure_item(const CollectionRaster *raster, int depth, int transfer,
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

/** Encodes untimed HEIF/AVIF items with a shared output profile and independent dimensions. */
bool image_heif_collection_write(CollectionInput *input, const char *target, bool avif,
                        int depth, int transfer, int quality,
                        const ImageHdrPngMetadata *expected, bool retain_mastering,
                        bool measure_light)
{
    return image_heif_collection_write_descriptive(input, target, avif, depth, transfer,
        quality, expected, retain_mastering, measure_light, false);
}

/** Encodes and verifies independent items with optional descriptive payload retention. */
bool image_heif_collection_write_descriptive(CollectionInput *input, const char *target, bool avif,
    int depth, int transfer, int quality, const ImageHdrPngMetadata *expected,
    bool retain_mastering, bool measure_light, bool retain_descriptive)
{
    if (!input || !target || input->count < 2 || input->count > MAX_COLLECTION_IMAGES ||
        (measure_light && (!expected || expected->has_clli ||
            (transfer != 16 && transfer != 18)))) {
        return false;
    }
    struct heif_context *context = heif_context_alloc();
    struct heif_encoder *encoder = NULL;
    struct heif_color_profile_nclx *profile = heif_nclx_color_profile_alloc();
    struct heif_encoding_options *options = heif_encoding_options_alloc();
    ItemInfo items[MAX_COLLECTION_IMAGES] = {{0}};
    uint64_t total = 0;
    size_t descriptive_bytes = 0;
    bool ok = context && profile && options &&
        heif_context_get_encoder_for_format(context, avif ? heif_compression_AV1 :
            heif_compression_HEVC, &encoder).code == heif_error_Ok &&
        heif_encoder_set_lossy_quality(encoder, quality).code == heif_error_Ok &&
        heif_nclx_color_profile_set_color_primaries(profile, transfer == 13 ? 1 : 9).code ==
            heif_error_Ok && heif_nclx_color_profile_set_transfer_characteristics(profile,
            transfer).code == heif_error_Ok && heif_nclx_color_profile_set_matrix_coefficients(
            profile, transfer == 13 ? 1 : 9).code == heif_error_Ok;
    if (ok) {
        profile->full_range_flag = 1;
        options->output_nclx_profile = profile;
        options->macOS_compatibility_workaround_no_nclx_profile = 0;
        options->save_alpha_channel = 1;
    }
    for (uint32_t i = 0; i < input->count && ok; i++) {
        uint32_t length;
        unsigned char *data = image_collection_next(input, &length);
        CollectionRaster raster = {0};
        if (data && retain_descriptive) {
            ok = image_metadata_png_item_read(data, length, &items[i].descriptive);
            descriptive_bytes += items[i].descriptive.exif_size + items[i].descriptive.xmp_size;
            ok = ok && descriptive_bytes <= 16u * 1024u * 1024u;
        }
        if (ok && data && expected) {
            FILE *record = fmemopen(data, length, "rb");
            ok = record && image_codec_hdr_png_metadata_record(record, length,
                &items[i].metadata) && image_codec_hdr_match_item_metadata(
                &items[i].metadata, expected, transfer, retain_mastering);
            if (record) {
                fclose(record);
            }
        }
        ok = ok && data && image_collection_decode_png(data, length, depth == 8 ? 8 : 16,
            transfer, &raster, &total) &&
            (!measure_light || measure_item(&raster, depth, transfer, &items[i].metadata)) &&
            encode_item(context, encoder, profile, options,
            &raster, depth, &items[i]);
        g_free(data);
        g_free(raster.pixels);
    }
    ok = ok && image_collection_complete(input) &&
        heif_context_write_to_file(context, target).code == heif_error_Ok;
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
    struct stat status;
    ok = ok && !stat(target, &status) && status.st_size > 0 &&
        status.st_size <= 268435456 && verify_items(target, input->count, items, depth, transfer,
            expected != NULL, retain_descriptive);
    for (uint32_t i = 0; i < input->count; i++) {
        image_metadata_payload_clear(&items[i].descriptive);
    }
    return ok;
}

