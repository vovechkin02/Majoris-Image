#include "metadata-heif.h"

#include <stdlib.h>
#include <string.h>

#include <glib.h>

/** Adds metadata via libheif so item offsets and relationships remain consistent. */
bool image_metadata_heif_add(struct heif_context *context,
    const struct heif_image_handle *handle, const ImageMetadataPayload *payload)
{
    return (!payload->exif || (payload->exif_size > 6 &&
        heif_context_add_exif_metadata(context, handle, payload->exif + 6,
            (int)payload->exif_size - 6).code == heif_error_Ok)) &&
        (!payload->xmp || heif_context_add_XMP_metadata(context, handle, payload->xmp,
            (int)payload->xmp_size).code == heif_error_Ok);
}

/** Checks the HEIF EXIF offset and the exact normalized TIFF payload. */
static bool match_exif(const uint8_t *bytes, size_t size, const ImageMetadataPayload *payload)
{
    if (size < 4 || payload->exif_size <= 6) {
        return false;
    }
    uint32_t offset = ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
        ((uint32_t)bytes[2] << 8) | bytes[3];
    return offset <= size - 4 && size - 4 - offset == payload->exif_size - 6 &&
        !memcmp(bytes + 4 + offset, payload->exif + 6, payload->exif_size - 6);
}

/** Reopens only bounded metadata items, matching types and their exact contents. */
bool image_metadata_heif_verify(const struct heif_image_handle *handle,
    const ImageMetadataPayload *payload)
{
    heif_item_id ids[64];
    int count = heif_image_handle_get_number_of_metadata_blocks(handle, NULL);
    if (count < 0 || count > 64 ||
        heif_image_handle_get_list_of_metadata_block_IDs(handle, NULL, ids, count) != count) {
        return false;
    }
    bool exif = false, xmp = false;
    for (int index = 0; index < count; index++) {
        const char *type = heif_image_handle_get_metadata_type(handle, ids[index]);
        bool is_exif = type && !strcmp(type, "Exif");
        const char *content = heif_image_handle_get_metadata_content_type(handle, ids[index]);
        bool is_xmp = content && !strcmp(content, "application/rdf+xml");
        if (!is_exif && !is_xmp) {
            continue;
        }
        size_t size = heif_image_handle_get_metadata_size(handle, ids[index]);
        if (!size || size > 1048576) {
            return false;
        }
        uint8_t *bytes = g_try_malloc(size);
        if (!bytes) {
            return false;
        }
        bool ok = heif_image_handle_get_metadata(handle, ids[index], bytes).code == heif_error_Ok;
        if (is_exif) {
            ok = ok && !exif && payload->exif && match_exif(bytes, size, payload);
            exif = true;
        } else {
            ok = ok && !xmp && payload->xmp && size == payload->xmp_size &&
                !memcmp(bytes, payload->xmp, size);
            xmp = true;
        }
        g_free(bytes);
        if (!ok) {
            return false;
        }
    }
    return exif == (payload->exif != NULL) && xmp == (payload->xmp != NULL);
}

/** Extracts the exact selected item's descriptive payloads for independent filtering. */
bool image_metadata_heif_read(const struct heif_image_handle *handle,
    ImageMetadataPayload *payload)
{
    heif_item_id ids[64];
    int count = heif_image_handle_get_number_of_metadata_blocks(handle, NULL);
    memset(payload, 0, sizeof(*payload));
    if (count < 0 || count > 64 ||
        heif_image_handle_get_list_of_metadata_block_IDs(handle, NULL, ids, count) != count) {
        return false;
    }
    bool ok = true;
    for (int index = 0; ok && index < count; index++) {
        const char *type = heif_image_handle_get_metadata_type(handle, ids[index]);
        const char *content = heif_image_handle_get_metadata_content_type(handle, ids[index]);
        bool exif = type && !strcmp(type, "Exif");
        bool xmp = content && !strcmp(content, "application/rdf+xml");
        if (!exif && !xmp) {
            continue;
        }
        size_t size = heif_image_handle_get_metadata_size(handle, ids[index]);
        if (!size || size > 1048576 || (exif && payload->exif) || (xmp && payload->xmp)) {
            ok = false;
            break;
        }
        uint8_t *bytes = g_try_malloc(size);
        ok = bytes && heif_image_handle_get_metadata(handle, ids[index], bytes).code == heif_error_Ok;
        if (ok && exif) {
            uint32_t offset = size >= 4 ? ((uint32_t)bytes[0] << 24) |
                ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) | bytes[3] : 0;
            ok = size >= 12 && offset <= size - 12;
            if (ok) {
                payload->exif_size = size - 4 - offset + 6;
                payload->exif = g_try_malloc(payload->exif_size);
                ok = payload->exif != NULL;
                if (ok) {
                    memcpy(payload->exif, "Exif\0", 6);
                    memcpy(payload->exif + 6, bytes + 4 + offset, payload->exif_size - 6);
                }
            }
        } else if (ok && xmp) {
            payload->xmp = bytes;
            payload->xmp_size = size;
            bytes = NULL;
        }
        g_free(bytes);
    }
    if (!ok) {
        image_metadata_payload_clear(payload);
    }
    return ok;
}
