#include "heif-hdr-metadata.h"
#include "hdr-metadata.h"

#include <string.h>

/** Reads an unsigned network-order integer. */
static uint16_t read_u16(const uint8_t *data)
{
    return ((uint16_t)data[0] << 8) | data[1];
}

/** Reads an unsigned network-order luminance field. */
static uint32_t read_u32(const uint8_t *data)
{
    return ((uint32_t)read_u16(data) << 16) | read_u16(data + 2);
}

/** Stores a network-order coordinate. */
static void put_u16(uint8_t *data, uint16_t value)
{
    data[0] = value >> 8;
    data[1] = value & 255;
}

/** Stores a network-order luminance field. */
static void put_u32(uint8_t *data, uint32_t value)
{
    put_u16(data, value >> 16);
    put_u16(data + 2, value & 65535);
}

/** Maps complete RGB mastering metadata to the HEVC component order. */
bool image_codec_heif_pack_mastering(const uint8_t data[24],
    struct heif_mastering_display_colour_volume *volume)
{
    if (!data || !volume || !image_codec_hdr_valid_mastering(data)) {
        return false;
    }
    memset(volume, 0, sizeof(*volume));
    for (unsigned index = 0; index < 3; index++) {
        unsigned rgb = (index + 1) % 3;
        volume->display_primaries_x[index] = read_u16(data + rgb * 4);
        volume->display_primaries_y[index] = read_u16(data + rgb * 4 + 2);
    }
    volume->white_point_x = read_u16(data + 12);
    volume->white_point_y = read_u16(data + 14);
    volume->max_display_mastering_luminance = read_u32(data + 16);
    volume->min_display_mastering_luminance = read_u32(data + 20);
    return true;
}

/** Restores RGB ordering and rejects incomplete or invalid mastering data. */
bool image_codec_heif_unpack_mastering(const struct heif_mastering_display_colour_volume *volume,
    uint8_t data[24])
{
    if (!volume || !data) {
        return false;
    }
    for (unsigned index = 0; index < 3; index++) {
        unsigned rgb = (index + 1) % 3;
        put_u16(data + rgb * 4, volume->display_primaries_x[index]);
        put_u16(data + rgb * 4 + 2, volume->display_primaries_y[index]);
    }
    put_u16(data + 12, volume->white_point_x);
    put_u16(data + 14, volume->white_point_y);
    put_u32(data + 16, volume->max_display_mastering_luminance);
    put_u32(data + 20, volume->min_display_mastering_luminance);
    return image_codec_hdr_valid_mastering(data);
}

#define MAX_HEIF_ITEMS 128

/** Resolves a bounded item index using the decoder's primary-first ordering. */
struct heif_image_handle *image_codec_heif_item_at(struct heif_context *context, int page)
{
    if (!context || page < 0) {
        return NULL;
    }
    int count = heif_context_get_number_of_top_level_images(context);
    heif_item_id ids[MAX_HEIF_ITEMS], primary;
    if (count < 1 || count > MAX_HEIF_ITEMS || page >= count ||
        heif_context_get_list_of_top_level_image_IDs(context, ids, count) != count ||
        heif_context_get_primary_image_ID(context, &primary).code != heif_error_Ok) {
        return NULL;
    }
    int primary_index = 0;
    while (primary_index < count && ids[primary_index] != primary) {
        primary_index++;
    }
    if (primary_index == count) {
        return NULL;
    }
    for (int index = primary_index; index > 0; index--) {
        ids[index] = ids[index - 1];
    }
    ids[0] = primary;
    struct heif_image_handle *handle = NULL;
    if (heif_context_get_image_handle(context, ids[page], &handle).code != heif_error_Ok) {
        if (handle) {
            heif_image_handle_release(handle);
        }
        return NULL;
    }
    return handle;
}

/** Reads mastering metadata from a selected HDR item or an unambiguous single still. */
static bool read_mastering(const char *path, int page, uint8_t data[24])
{
    struct heif_context *context = heif_context_alloc();
    struct heif_image_handle *handle = NULL;
    struct heif_color_profile_nclx *profile = NULL;
    struct heif_mastering_display_colour_volume volume;
    bool ok = context && path && data &&
        heif_context_read_from_file(context, path, NULL).code == heif_error_Ok;
    if (ok) {
        if (page >= 0) {
            handle = image_codec_heif_item_at(context, page);
        } else if (heif_context_get_number_of_top_level_images(context) == 1) {
            ok = heif_context_get_primary_image_handle(context, &handle).code == heif_error_Ok;
        }
    }
    ok = ok && handle &&
        heif_image_handle_get_nclx_color_profile(handle, &profile).code == heif_error_Ok &&
        profile && (profile->transfer_characteristics == 16 ||
        profile->transfer_characteristics == 18) &&
        heif_image_handle_get_mastering_display_colour_volume(handle, &volume) &&
        image_codec_heif_unpack_mastering(&volume, data);
    if (profile) {
        heif_nclx_color_profile_free(profile);
    }
    if (handle) {
        heif_image_handle_release(handle);
    }
    if (context) {
        heif_context_free(context);
    }
    return ok;
}

/** Preserves the single-image source mastering contract. */
bool image_codec_heif_read_mastering(const char *path, uint8_t data[24])
{
    return read_mastering(path, -1, data);
}

/** Reads only the specified item, never falling back to the primary image. */
bool image_codec_heif_read_item_mastering(const char *path, int page, uint8_t data[24])
{
    return page >= 0 && read_mastering(path, page, data);
}

/** Attaches requested metadata with exact unit conversion, never rounded CLL values. */
bool image_codec_heif_set_hdr_metadata(struct heif_image *image,
    const uint8_t *mdcv, const uint8_t *clli)
{
    struct heif_mastering_display_colour_volume volume;
    struct heif_content_light_level light;
    if (!image || (mdcv && !image_codec_heif_pack_mastering(mdcv, &volume))) {
        return false;
    }
    if (clli) {
        uint32_t maximum = read_u32(clli);
        uint32_t average = read_u32(clli + 4);
        if (!maximum || !average || maximum > 100000000 || average > maximum ||
            maximum % 10000 || average % 10000) {
            return false;
        }
        light.max_content_light_level = maximum / 10000;
        light.max_pic_average_light_level = average / 10000;
        heif_image_set_content_light_level(image, &light);
    }
    if (mdcv) {
        heif_image_set_mastering_display_colour_volume(image, &volume);
    }
    return true;
}

/** Rejects missing, unexpected, or altered static metadata after publication staging. */
bool image_codec_heif_verify_hdr_metadata(const struct heif_image_handle *handle,
    const uint8_t *mdcv, const uint8_t *clli)
{
    struct heif_mastering_display_colour_volume volume;
    struct heif_content_light_level light;
    uint8_t actual[24];
    if (!handle) {
        return false;
    }
    bool has_mastering = heif_image_handle_get_mastering_display_colour_volume(handle, &volume);
    bool has_light = heif_image_handle_get_content_light_level(handle, &light);
    return has_mastering == (mdcv != NULL) && has_light == (clli != NULL) &&
        (!mdcv || (image_codec_heif_unpack_mastering(&volume, actual) &&
        !memcmp(mdcv, actual, sizeof(actual)))) &&
        (!clli || (read_u32(clli) == (uint32_t)light.max_content_light_level * 10000 &&
        read_u32(clli + 4) == (uint32_t)light.max_pic_average_light_level * 10000));
}
