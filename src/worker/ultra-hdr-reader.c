#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include <ultrahdr_api.h>

#include "decode-private.h"

/** Distinguishes recognized gain-map containers using libultrahdr. */
int
is_ultra_hdr(const unsigned char *data, size_t size)
{
    return size <= INT_MAX && is_uhdr_image((void *)data, (int)size);
}

/** Reconstructs the full HDR rendition at the encoded maximum gain-map headroom. */
int
decode_ultra_hdr(const unsigned char *data, size_t size, Image *image)
{
    uhdr_codec_private_t *decoder = uhdr_create_decoder();
    if (!decoder) {
        return STATUS_LIMIT;
    }
    uhdr_compressed_image_t input = {0};
    input.data = (void *)data;
    input.data_sz = size;
    input.capacity = size;
    input.cg = UHDR_CG_UNSPECIFIED;
    input.ct = UHDR_CT_UNSPECIFIED;
    input.range = UHDR_CR_UNSPECIFIED;
    int status = STATUS_INVALID;
    if (uhdr_dec_set_image(decoder, &input).error_code != UHDR_CODEC_OK ||
        uhdr_dec_probe(decoder).error_code != UHDR_CODEC_OK) {
        goto done;
    }
    int width = uhdr_dec_get_image_width(decoder);
    int height = uhdr_dec_get_image_height(decoder);
    status = check_dimensions(width, height);
    if (status != 0) {
        goto done;
    }
    status = check_dimensions(uhdr_dec_get_gainmap_width(decoder), uhdr_dec_get_gainmap_height(decoder));
    if (status != 0) {
        goto done;
    }
    status = STATUS_INVALID;
    const uhdr_gainmap_metadata_t *metadata = uhdr_dec_get_gainmap_metadata(decoder);
    if (!metadata || !isfinite(metadata->hdr_capacity_max) || metadata->hdr_capacity_max < 1 ||
        metadata->hdr_capacity_max > 65536) {
        goto done;
    }
    float boost = metadata->hdr_capacity_max;
    // Some libultrahdr builds lock settings during probe. Configure a reset
    // decoder before decoding the same input at its full encoded headroom.
    uhdr_reset_decoder(decoder);
    if (uhdr_dec_set_image(decoder, &input).error_code != UHDR_CODEC_OK ||
        uhdr_dec_set_out_max_display_boost(decoder, boost).error_code != UHDR_CODEC_OK ||
        uhdr_dec_set_out_img_format(decoder, UHDR_IMG_FMT_64bppRGBAHalfFloat).error_code != UHDR_CODEC_OK ||
        uhdr_dec_set_out_color_transfer(decoder, UHDR_CT_LINEAR).error_code != UHDR_CODEC_OK ||
        uhdr_decode(decoder).error_code != UHDR_CODEC_OK) {
        goto done;
    }
    const uhdr_raw_image_t *output = uhdr_get_decoded_image(decoder);
    if (!output || output->w != (unsigned int)width || output->h != (unsigned int)height ||
        output->fmt != UHDR_IMG_FMT_64bppRGBAHalfFloat || output->ct != UHDR_CT_LINEAR ||
        !output->planes[0] || output->stride[0] < output->w) {
        goto done;
    }
    unsigned int primaries;
    switch (output->cg) {
        case UHDR_CG_BT_709:
            primaries = 1;
            break;
        case UHDR_CG_BT_2100:
            primaries = 9;
            break;
        case UHDR_CG_DISPLAY_P3:
            primaries = 12;
            break;
        default:
            status = STATUS_UNSUPPORTED;
            goto done;
    }
    status = allocate_image(image, width, height, 8, 32, 0);
    if (status != 0) {
        goto done;
    }
    image->hdr = 1;
    image->primaries = primaries;
    image->transfer = 8;
    image->gain_headroom = (uint32_t)lround(log2(boost) * 1000.0);
    for (int y = 0; y < height; y++) {
        const uint16_t *row = (const uint16_t *)output->planes[0] + (size_t)y * output->stride[0] * 4;
        float *destination = (float *)image->pixels + (size_t)y * width * 4;
        for (int x = 0; x < width; x++) {
            for (int channel = 0; channel < 3; channel++) {
                destination[x * 4 + channel] = half_to_float(row[x * 4 + channel]);
            }
            destination[x * 4 + 3] = 1;
        }
    }
    // EXIF belongs to the primary SDR image and orients the reconstructed pair.
    const uhdr_mem_block_t *exif = uhdr_dec_get_exif(decoder);
    // ISO BMFF geometry is handled by the container decoder; do not apply JPEG EXIF twice.
    if (image->format == FORMAT_ULTRA_HDR && exif && exif->data && exif->data_sz) {
        const unsigned char *bytes = (const unsigned char *)exif->data;
        size_t length = exif->data_sz;
        if (length >= 6 && !memcmp(bytes, "Exif\0\0", 6)) {
            bytes += 6;
            length -= 6;
        }
        status = orient_image(image, exif_orientation(bytes, length));
    }
done:
    uhdr_release_decoder(decoder);
    return status;
}
