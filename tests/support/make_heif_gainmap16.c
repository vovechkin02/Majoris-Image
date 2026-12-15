#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <libheif/heif.h>
#include <libheif/heif_items.h>
#include <libheif/heif_properties.h>

/** Writes a bounded big-endian word into a test metadata payload. */
static void
write_word(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value >> 24);
    data[1] = (uint8_t)(value >> 16);
    data[2] = (uint8_t)(value >> 8);
    data[3] = (uint8_t)value;
}

/** Encodes one lossless native 16-bit RGB input with adjacent distinct gain samples. */
static int
encode_input(struct heif_context *context, struct heif_encoder *encoder,
             struct heif_image_handle **handle, int map, int hlg)
{
    struct heif_image *image = NULL;
    struct heif_color_profile_nclx *profile = NULL;
    struct heif_encoding_options *options = NULL;
    int status = 1;
    if (heif_image_create(4, 2, heif_colorspace_RGB, heif_chroma_interleaved_RRGGBB_BE, &image).code != heif_error_Ok) {
        goto done;
    }
    if (heif_image_add_plane(image, heif_channel_interleaved, 4, 2, 16).code != heif_error_Ok) {
        goto done;
    }
    int stride;
    uint8_t *plane = heif_image_get_plane(image, heif_channel_interleaved, &stride);
    if (!plane || stride < 24) {
        goto done;
    }
    for (unsigned int y = 0; y < 2; y++) {
        for (unsigned int x = 0; x < 4; x++) {
            uint16_t sample = map ? (uint16_t)(32768 + x + y * 4) : 51400;
            for (unsigned int c = 0; c < 3; c++) {
                plane[y * stride + x * 6 + c * 2] = (uint8_t)(sample >> 8);
                plane[y * stride + x * 6 + c * 2 + 1] = (uint8_t)sample;
            }
        }
    }
    profile = heif_nclx_color_profile_alloc();
    if (!profile) {
        goto done;
    }
    profile->color_primaries = heif_color_primaries_ITU_R_BT_709_5;
    profile->transfer_characteristics = hlg && !map ? heif_transfer_characteristic_ITU_R_BT_2100_0_HLG :
        heif_transfer_characteristic_IEC_61966_2_1;
    profile->matrix_coefficients = heif_matrix_coefficients_RGB_GBR;
    profile->full_range_flag = 1;
    options = heif_encoding_options_alloc();
    if (!options) {
        goto done;
    }
    options->macOS_compatibility_workaround_no_nclx_profile = 0;
    options->output_nclx_profile = profile;
    if (heif_image_set_nclx_color_profile(image, profile).code == heif_error_Ok &&
        heif_context_encode_image(context, image, encoder, options, handle).code == heif_error_Ok) {
        status = 0;
    }
done:
    if (options) {
        heif_encoding_options_free(options);
    }
    if (profile) {
        heif_nclx_color_profile_free(profile);
    }
    if (image) {
        heif_image_release(image);
    }
    return status;
}

/** Adds a test clean aperture of width two, with a signed horizontal offset. */
static int
add_aperture(struct heif_context *context, heif_item_id id, int offset)
{
    const uint32_t words[] = {2, 1, 2, 1, (uint32_t)offset, 1, 0, 1};
    uint8_t aperture[32];
    for (unsigned int index = 0; index < 8; index++) {
        write_word(aperture + index * 4, words[index]);
    }
    return heif_item_add_raw_property(context, id, heif_fourcc('c', 'l', 'a', 'p'),
        NULL, aperture, sizeof aperture, 1, NULL).code == heif_error_Ok ? 0 : 1;
}

/** Creates an ISO gain-map test container without relying on a lossy HEVC encoder. */
int
main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        return 1;
    }
    int crop = argc == 3 && !strcmp(argv[2], "--crop");
    int bad_crop = argc == 3 && !strcmp(argv[2], "--bad-crop");
    int hlg = argc == 3 && !strcmp(argv[2], "--hlg");
    if (argc == 3 && !crop && !bad_crop && !hlg) {
        return 1;
    }
    struct heif_context *context = heif_context_alloc();
    struct heif_encoder *encoder = NULL;
    struct heif_image_handle *base = NULL, *map = NULL;
    int status = 1;
    if (!context || heif_context_get_encoder_for_format(context, heif_compression_uncompressed,
        &encoder).code != heif_error_Ok || encode_input(context, encoder, &base, 0, hlg) ||
        encode_input(context, encoder, &map, 1, 0)) {
        goto done;
    }
    heif_item_id ids[] = {heif_image_handle_get_item_id(base), heif_image_handle_get_item_id(map)};
    if (hlg) {
        struct heif_color_profile_nclx *encoded = NULL;
        struct heif_error error = heif_image_handle_get_nclx_color_profile(base, &encoded);
        if (error.code == heif_error_Ok && encoded) {
            int valid = encoded->color_primaries == heif_color_primaries_ITU_R_BT_709_5 &&
                encoded->transfer_characteristics == heif_transfer_characteristic_ITU_R_BT_2100_0_HLG;
            heif_nclx_color_profile_free(encoded);
            if (!valid) {
                goto done;
            }
        } else {
            if (encoded) {
                heif_nclx_color_profile_free(encoded);
            }
            // Some uncompressed encoders omit the source NCLX property.
            const uint8_t color[] = {'n', 'c', 'l', 'x', 0, 1, 0, 18, 0, 0, 128};
            if (error.code != heif_error_Color_profile_does_not_exist ||
                heif_item_add_raw_property(context, ids[0], heif_fourcc('c', 'o', 'l', 'r'),
                    NULL, color, sizeof color, 0, NULL).code != heif_error_Ok) {
                goto done;
            }
        }
    }
    uint8_t metadata[38] = {0};
    metadata[5] = 0x48; // Common denominator, base application space, one gain channel.
    const uint32_t words[] = {1, 0, 4, 0, 4, 1, 0, 0};
    for (unsigned int index = 0; index < 8; index++) {
        write_word(metadata + 6 + index * 4, words[index]);
    }
    heif_item_id item = 0;
    if (heif_context_add_item(context, "tmap", metadata, sizeof metadata, &item).code != heif_error_Ok ||
        heif_context_add_item_references(context, heif_fourcc('d', 'i', 'm', 'g'), item, ids, 2).code != heif_error_Ok) {
        goto done;
    }
    uint8_t extent[12] = {0};
    write_word(extent + 4, 4);
    write_word(extent + 8, 2);
    if (heif_item_add_raw_property(context, item, heif_fourcc('i', 's', 'p', 'e'), NULL,
        extent, sizeof extent, 1, NULL).code != heif_error_Ok) {
        goto done;
    }
    if ((crop || bad_crop) && (add_aperture(context, ids[0], 0) ||
        add_aperture(context, ids[1], bad_crop ? -1 : 0))) {
        goto done;
    }
    if (heif_context_write_to_file(context, argv[1]).code == heif_error_Ok) {
        status = 0;
    }
done:
    if (map) {
        heif_image_handle_release(map);
    }
    if (base) {
        heif_image_handle_release(base);
    }
    if (encoder) {
        heif_encoder_release(encoder);
    }
    if (context) {
        heif_context_free(context);
    }
    if (status) {
        fprintf(stderr, "Native 16-bit HEIF gain-map fixture generation failed\n");
    }
    return status;
}
