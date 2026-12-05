#include <json-glib/json-glib.h>
#include <lcms2.h>

#include "bridge.h"
#include "hdr-metadata.h"
#include "tiff-metadata.h"
#include <string.h>

/** Extracts normalized image metadata and color details as JSON. */
char *image_codec_image_details(VipsImage *image)
{
    JsonObject *info = json_object_new();
    const void *profile = NULL;
    size_t size = 0;
    const char *field = vips_image_get_typeof(image, "majoris-image-source-icc")
                            ? "majoris-image-source-icc"
                            : VIPS_META_ICC_NAME;
    if (vips_image_get_typeof(image, field) &&
        !vips_image_get_blob(image, field, &profile, &size)) {
        cmsHPROFILE icc = size > 0 && size <= 4 * 1024 * 1024 ?
            cmsOpenProfileFromMem(profile, (cmsUInt32Number)size) : NULL;
        if (icc) {
            cmsUInt32Number length =
                cmsGetProfileInfoASCII(icc, cmsInfoDescription, "en", "US", NULL, 0);
            char *description = g_malloc0(MAX(1, length));
            cmsGetProfileInfoASCII(icc, cmsInfoDescription, "en", "US", description, length);
            json_object_set_string_member(info, "profile", description);
            g_free(description);
            char *version = g_strdup_printf("%.1f", cmsGetProfileVersion(icc));
            json_object_set_string_member(info, "icc-version", version);
            g_free(version);
            json_object_set_string_member(info, "colour-space",
                                          cmsGetColorSpace(icc) == cmsSigRgbData    ? "RGB"
                                          : cmsGetColorSpace(icc) == cmsSigCmykData ? "CMYK"
                                          : cmsGetColorSpace(icc) == cmsSigGrayData
                                              ? "Gray"
                                              : "ICC-defined");
            cmsCloseProfile(icc);
        } else {
            json_object_set_string_member(info, "profile-error", "Invalid ICC profile");
        }
    }
    int transfer = 0;
    int primaries = 0;
    if (vips_image_get_typeof(image, "majoris-image-transfer")) {
        vips_image_get_int(image, "majoris-image-transfer", &transfer);
    }
    if (vips_image_get_typeof(image, "majoris-image-primaries")) {
        vips_image_get_int(image, "majoris-image-primaries", &primaries);
    }
    json_object_set_string_member(
        info, "transfer",
        transfer == 16                                              ? "PQ / ST 2084"
        : transfer == 18                                            ? "HLG"
        : transfer == 8 || image->Type == VIPS_INTERPRETATION_scRGB ? "Linear"
        : vips_image_get_typeof(image, VIPS_META_ICC_NAME)          ? "ICC-defined"
                                                                    : "sRGB (assumed)");
    if (primaries) {
        json_object_set_string_member(info, "primaries",
                                      primaries == 9    ? "Rec.2020"
                                      : primaries == 12 ? "Display P3"
                                      : primaries == 1  ? "Rec.709 / sRGB"
                                      : primaries == 2  ? "ICC matrix-defined"
                                                        : "CICP-defined");
    }
    if (transfer) {
        char *cicp = g_strdup_printf("%d / %d / 0 / full", primaries, transfer);
        json_object_set_string_member(info, "cicp", cicp);
        g_free(cicp);
    }
    JsonNode *root = json_node_new(JSON_NODE_OBJECT);
    json_node_take_object(root, info);
    char *result = json_to_string(root, FALSE);
    json_node_free(root);
    return result;
}

/** Returns the animation frame duration in milliseconds for the selected page. */
int image_codec_frame_duration(VipsImage *image, int page)
{
    int *delays = NULL;
    int count = 0;
    if (vips_image_get_typeof(image, "delay") &&
        !vips_image_get_array_int(image, "delay", &delays, &count) && page >= 0 && page < count) {
        return MAX(delays[page], 0);
    }
    return 0;
}

/** Fingerprints the encoded geometry, sample layout and exact ICC bytes before metadata edits. */
char *image_codec_metadata_color_identity(const char *path, GError **error)
{
    // This isolated writer has finished encoding. Disable the operation cache so
    // the second inspection cannot reuse a loader from before metadata rewriting.
    vips_cache_set_max(0);
    g_autoptr(VipsImage) image = vips_image_new_from_file(path, "fail_on", VIPS_FAIL_ON_ERROR,
                                                       NULL);
    if (!image) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        vips_error_clear();
        return NULL;
    }
    const void *profile = NULL;
    size_t size = 0;
    g_autofree char *digest = NULL;
    if (vips_image_get_typeof(image, VIPS_META_ICC_NAME)) {
        if (vips_image_get_blob(image, VIPS_META_ICC_NAME, &profile, &size)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Cannot verify output ICC profile");
            return NULL;
        }
        digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, profile, size);
    }
    int orientation = 1;
    if (vips_image_get_typeof(image, "orientation")) {
        vips_image_get_int(image, "orientation", &orientation);
    }
    return g_strdup_printf("%d:%d:%d:%d:%d:%d:%s", image->Xsize, image->Ysize, image->Bands,
                           image->BandFmt, image->Type, orientation, digest ? digest : "none");
}

/** Transfers verified descriptive fields from the exact selected TIFF directory. */
gboolean image_codec_transfer_tiff_metadata(const char *source, int page, const char *target,
                                             const char *policy, GError **error)
{
    if (page < 0 || !image_tiff_transfer_page_metadata(source, (unsigned)page, target, policy)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot safely retain selected TIFF page metadata");
        return FALSE;
    }
    return TRUE;
}

/** Copies source mastering-display data without changing generated PNG color or pixels. */
gboolean image_codec_retain_hdr_mastering(const char *source, const char *target, GError **error)
{
    g_autofree char *temporary = g_strdup_printf("%s.mastering", target);
    if (!image_codec_hdr_copy_mastering(source, target, temporary)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot retain source PNG mastering-display metadata");
        return FALSE;
    }
    return TRUE;
}

/** Reopens encoded pixels and checks the exact requested source ICC bytes. */
gboolean image_codec_verify_source_icc(VipsImage *image, const char *target, GError **error)
{
    if (!vips_image_get_typeof(image, "majoris-image-source-icc")) {
        return TRUE;
    }
    const void *expected = NULL, *actual = NULL;
    size_t expected_size = 0, actual_size = 0;
    vips_cache_set_max(0);
    g_autoptr(VipsImage) output = vips_image_new_from_file(target, NULL);
    if (!output || vips_image_get_blob(image, "majoris-image-source-icc", &expected,
        &expected_size) || vips_image_get_blob(output, VIPS_META_ICC_NAME, &actual,
        &actual_size) || expected_size != actual_size || !expected_size ||
        memcmp(expected, actual, expected_size)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Encoded file did not retain the exact source ICC profile");
        return FALSE;
    }
    return TRUE;
}

/** Maps TIFF page-local tag numbers to stable descriptive JSON field names. */
static void add_page_metadata(uint32_t tag, const char *value, void *context)
{
    const char *name = NULL;
    switch (tag) {
        case TIFFTAG_DOCUMENTNAME: name = "document-name"; break;
        case TIFFTAG_IMAGEDESCRIPTION: name = "description"; break;
        case TIFFTAG_MAKE: name = "camera-make"; break;
        case TIFFTAG_MODEL: name = "camera-model"; break;
        case TIFFTAG_SOFTWARE: name = "software"; break;
        case TIFFTAG_DATETIME: name = "date-time"; break;
        case TIFFTAG_ARTIST: name = "creator"; break;
        case TIFFTAG_HOSTCOMPUTER: name = "host-computer"; break;
        case TIFFTAG_COPYRIGHT: name = "copyright"; break;
        case TIFFTAG_PAGENAME: name = "page-name"; break;
        default: break;
    }
    if (name) {
        json_object_set_string_member(context, name, value);
    }
}

/** Reads the selected TIFF directory's descriptive metadata as an owned JSON object. */
char *image_codec_tiff_page_details(const char *source, int page, GError **error)
{
    JsonObject *details = json_object_new();
    if (page < 0 || !image_tiff_visit_metadata(source, (unsigned)page, add_page_metadata, details)) {
        json_object_unref(details);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot inspect selected TIFF page metadata");
        return NULL;
    }
    JsonNode *node = json_node_new(JSON_NODE_OBJECT);
    json_node_take_object(node, details);
    char *result = json_to_string(node, FALSE);
    json_node_free(node);
    return result;
}
