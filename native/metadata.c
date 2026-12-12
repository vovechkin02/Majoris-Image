#include <math.h>
#include <stdio.h>

#include <json-glib/json-glib.h>
#include <lcms2.h>

#include "bridge.h"
#include "apng-timing.h"
#include "sequence-writer.h"
#include "sequence-codecs.h"
#include "hdr-metadata.h"
#include "metadata-carrier.h"
#include "metadata-heif.h"
#include "heif-hdr-metadata.h"
#include "hdr-icc-device.h"
#include "hdr-icc-transform.h"
#include "hdr-icc-multiplex.h"
#include "tiff-metadata.h"
#include <string.h>

/** Records the embedded profile identity separately from working-image ICC metadata. */
void image_codec_annotate_gain_map_icc(VipsImage *image, const void *profile, size_t size,
    gboolean alternate)
{
    if (!image || !profile || size < 132 || size > 16u * 1024u * 1024u) {
        return;
    }
    g_autofree char *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, profile, size);
    vips_image_set_string(image, alternate ? "majoris-image-gainmap-alternate-icc-sha256" :
        "majoris-image-gainmap-base-icc-sha256", digest);
    vips_image_set_int(image, alternate ? "majoris-image-gainmap-alternate-icc-bytes" :
        "majoris-image-gainmap-base-icc-bytes", (int)size);
}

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
        // Report source identity separately from any decoded-frame color assertion.
        if (size && size <= 16u * 1024u * 1024u) {
            g_autofree char *digest = g_compute_checksum_for_data(G_CHECKSUM_SHA256, profile, size);
            json_object_set_string_member(info, "source-icc-sha256", digest);
            if (vips_image_get_typeof(image, "majoris-image-synthesized-icc")) {
                json_object_set_boolean_member(info, "source-icc-synthesized", TRUE);
            }
            json_object_set_int_member(info, "source-icc-bytes", size);
        }
        const uint8_t *bytes = profile;
        int profile_primaries = 0, profile_transfer = 0;
        gboolean icc2 = size >= 132 && bytes[8] == 5;
        int material_channels = 0;
        double reference_nits = 0;
        if (icc2 && vips_image_get_typeof(image, "majoris-image-icc-material-channels") &&
            !vips_image_get_int(image, "majoris-image-icc-material-channels", &material_channels) &&
            material_channels > 0 && material_channels <= (int)IMAGE_HDR_MAX_DEVICE_CHANNELS &&
            image_hdr_icc_material_channels(profile, size) == (unsigned)material_channels &&
            !vips_image_get_double(image, "majoris-image-icc-material-reference-nits", &reference_nits) &&
            isfinite(reference_nits) && reference_nits >= 100 && reference_nits <= 10000) {
            json_object_set_string_member(info, "profile", "ICC.2 material identification");
            json_object_set_string_member(info, "icc-version", "5");
            const uint8_t *signature = bytes + 16;
            json_object_set_string_member(info, "colour-space",
                !memcmp(signature, "GRAY", 4) ? "Gray" :
                !memcmp(signature, "CMYK", 4) ? "CMYK" : "Multi-ink");
            g_autofree char *device = g_strdup_printf("%02x%02x%02x%02x", signature[0],
                signature[1], signature[2], signature[3]);
            json_object_set_string_member(info, "material-device-signature", device);
            json_object_set_string_member(info, "source-icc-validation", "bounded-material-contract");
            json_object_set_int_member(info, "material-device-channels", material_channels);
            json_object_set_double_member(info, "material-reference-nits", reference_nits);
        } else if (icc2 && image_hdr_icc_signaling(profile, size, &profile_primaries, &profile_transfer) == 1) {
            json_object_set_string_member(info, "profile", image_hdr_icc_multiplex_source(profile, size) ?
                "ICC.2 material identification" : "ICC.2 HDR colorimetric profile");
            json_object_set_string_member(info, "icc-version", "5");
            json_object_set_string_member(info, "colour-space", "RGB");
            json_object_set_string_member(info, "source-icc-validation", "bounded-hdr-contract");
        } else {
            cmsHPROFILE icc = !icc2 && size > 0 && size <= 4 * 1024 * 1024 ?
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
                json_object_set_string_member(info, "source-icc-validation", "lcms-profile-opened");
                json_object_set_boolean_member(info, "rgb-output-profile-supported",
                    cmsGetColorSpace(icc) == cmsSigRgbData &&
                    cmsIsIntentSupported(icc, INTENT_RELATIVE_COLORIMETRIC, LCMS_USED_AS_OUTPUT));
                cmsCloseProfile(icc);
            } else {
                json_object_set_string_member(info, "profile-error", icc2 ?
                    "Unsupported or invalid ICC.2 profile contract" : "Invalid ICC profile");
                json_object_set_string_member(info, "source-icc-validation", "unverified");
            }
        }
    }
    const char *gain_map_hashes[] = {"gainmap-base-icc-sha256", "gainmap-alternate-icc-sha256"};
    const char *gain_map_sizes[] = {"gainmap-base-icc-bytes", "gainmap-alternate-icc-bytes"};
    for (unsigned i = 0; i < G_N_ELEMENTS(gain_map_hashes); i++) {
        g_autofree char *hash_field = g_strconcat("majoris-image-", gain_map_hashes[i], NULL);
        g_autofree char *size_field = g_strconcat("majoris-image-", gain_map_sizes[i], NULL);
        const char *digest = NULL;
        int bytes = 0;
        if (vips_image_get_typeof(image, hash_field) && vips_image_get_typeof(image, size_field) &&
            !vips_image_get_string(image, hash_field, &digest) &&
            !vips_image_get_int(image, size_field, &bytes) && digest && strlen(digest) == 64 &&
            bytes >= 132 && bytes <= 16 * 1024 * 1024) {
            json_object_set_string_member(info, gain_map_hashes[i], digest);
            json_object_set_int_member(info, gain_map_sizes[i], bytes);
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
    if (!transfer && vips_image_get_typeof(image, "majoris-image-source-transfer")) {
        vips_image_get_int(image, "majoris-image-source-transfer", &transfer);
        vips_image_get_int(image, "majoris-image-source-primaries", &primaries);
    }
    json_object_set_string_member(
        info, "transfer",
        transfer == 16                                              ? "PQ / ST 2084"
        : transfer == 18                                            ? "HLG"
        : transfer == 8                                           ? "Linear"
        : transfer == 13                                          ? "sRGB"
        : transfer == 1 || transfer == 6                           ? "BT.709 / BT.601"
        : transfer == 14 || transfer == 15                         ? "BT.2020"
        : vips_image_get_typeof(image, field)                      ? "ICC-defined"
        : image->Type == VIPS_INTERPRETATION_scRGB                   ? "Linear"
                                                                    : "sRGB (assumed)");
    if (primaries) {
        json_object_set_string_member(info, "primaries",
                                      primaries == 9    ? "Rec.2020"
                                      : primaries == 12 ? "Display P3"
                                      : primaries == 1  ? "Rec.709 / sRGB"
                                      : primaries == 2  ? "ICC-defined"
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

/** Returns bounded frame durations using container metadata instead of decoded rasters. */
char *image_codec_frame_timing(const char *path, gboolean heif_route)
{
    ImageSequenceFrame animation;
    int apng = image_sequence_probe_apng(path, &animation);
    GString *result = NULL;
    if (apng == 1) {
        if (animation.count < 2 || animation.count > 65536) {
            return NULL;
        }
        g_autofree uint64_t *durations = g_new(uint64_t, animation.count);
        if (!image_apng_read_timing(path, animation.count, durations)) {
            return NULL;
        }
        result = g_string_new("[");
        for (unsigned i = 0; i < animation.count; i++) {
            g_string_append_printf(result, "%s%" G_GUINT64_FORMAT,
                i ? "," : "", (guint64)durations[i]);
        }
    } else {
        unsigned char magic[12] = {0};
        FILE *input = fopen(path, "rb");
        if (!input) {
            return NULL;
        }
        size_t size = fread(magic, 1, sizeof(magic), input);
        fclose(input);
        bool jxl = size >= 2 && magic[0] == 0xff && magic[1] == 0x0a;
        jxl = jxl || (size == sizeof(magic) && !memcmp(magic + 4, "JXL ", 4));
        bool bmff = size == sizeof(magic) && !memcmp(magic + 4, "ftyp", 4);
        if (jxl || bmff) {
            g_autofree uint64_t *durations = g_new(uint64_t, 10000);
            unsigned count = jxl ? image_sequence_jxl_timing(path, durations, 10000) :
                heif_route ? image_codec_heif_timing(path, durations, 10000) :
                    image_codec_avif_timing(path, durations, 10000);
            if (count < 2) {
                return NULL;
            }
            result = g_string_new("[");
            for (unsigned i = 0; i < count; i++) {
                g_string_append_printf(result, "%s%" G_GUINT64_FORMAT,
                    i ? "," : "", (guint64)durations[i]);
            }
            g_string_append_c(result, ']');
            return g_string_free(result, FALSE);
        }
        // Identify GIF/WebP before opening a foreign header; never send arbitrary
        // input to a second decoder merely to discover whether it has timing.
        const char *loader = vips_foreign_find_load(path);
        g_autofree char *name = loader ? g_ascii_strdown(loader, -1) : NULL;
        if (!name || (!strstr(name, "gif") && !strstr(name, "webp"))) {
            vips_error_clear();
            return NULL;
        }
        g_autoptr(VipsImage) image = vips_image_new_from_file(path, "fail_on",
            VIPS_FAIL_ON_ERROR, NULL);
        int pages = 0, count = 0, *delays = NULL;
        if (!image || vips_image_get_int(image, "n-pages", &pages) ||
            pages < 2 || pages > 65536 ||
            vips_image_get_array_int(image, "delay", &delays, &count) || count != pages) {
            vips_error_clear();
            return NULL;
        }
        result = g_string_new("[");
        for (int i = 0; i < count; i++) {
            if (delays[i] <= 0) {
                g_string_free(result, TRUE);
                return NULL;
            }
            g_string_append_printf(result, "%s%" G_GINT64_FORMAT,
                i ? "," : "", (gint64)delays[i] * 1000);
        }
    }
    g_string_append_c(result, ']');
    return g_string_free(result, FALSE);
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
    // Hash decoded samples in bounded strips; never allocate another full raster.
    g_autoptr(GObject) region_owner = G_OBJECT(vips_region_new(image));
    VipsRegion *region = (VipsRegion *)region_owner;
    g_autoptr(GChecksum) pixels = g_checksum_new(G_CHECKSUM_SHA256);
    size_t pixel_size = VIPS_IMAGE_SIZEOF_PEL(image);
    if (!region || !pixels || !pixel_size || image->Xsize <= 0 || image->Ysize <= 0 ||
        (size_t)image->Xsize > G_MAXSSIZE / pixel_size) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot verify output raster");
        return NULL;
    }
    size_t row_bytes = (size_t)image->Xsize * pixel_size;
    for (int y = 0; y < image->Ysize;) {
        VipsRect strip = {0, y, image->Xsize, MIN(16, image->Ysize - y)};
        if (vips_region_prepare(region, &strip)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
            vips_error_clear();
            return NULL;
        }
        for (int row = 0; row < strip.height; row++) {
            g_checksum_update(pixels, VIPS_REGION_ADDR(region, 0, y + row), row_bytes);
        }
        y += strip.height;
    }
    return g_strdup_printf("%d:%d:%d:%d:%d:%d:%s:%s", image->Xsize, image->Ysize, image->Bands,
                           image->BandFmt, image->Type, orientation, digest ? digest : "none",
                           g_checksum_get_string(pixels));
}

/** Attaches filtered container metadata without re-encoding the target. */
gboolean image_codec_attach_descriptive_metadata(const char *donor, const char *target,
    const char *format, GError **error)
{
    g_autofree char *temporary = g_strconcat(target, ".metadata", NULL);
    gboolean ok = FALSE;
    if (!strcmp(format, "png")) {
        ok = image_metadata_png_item_copy(donor, target, temporary);
    } else if (!strcmp(format, "png-item")) {
        // Canonicalize the verified JPEG donor into an uncompressed EXIF/XMP PNG
        // envelope. The collection writer accepts only this private subset.
        g_autofree char *surrogate = g_strconcat(target, ".item-tags.png", NULL);
        ImageMetadataPayload payload = {0};
        ok = image_metadata_payload_read(donor, &payload) &&
            image_metadata_png_surrogate(&payload, surrogate) &&
            image_metadata_png_item_copy(surrogate, target, temporary);
        remove(surrogate);
        image_metadata_payload_clear(&payload);
    } else if (!strcmp(format, "jxl") || !strcmp(format, "webp-animation")) {
        ImageMetadataPayload payload = {0};
        ok = image_metadata_payload_read(donor, &payload) &&
            (!strcmp(format, "jxl") ? image_metadata_jxl_copy(&payload, target, temporary) :
                image_metadata_webp_animation_copy(&payload, target, temporary));
        image_metadata_payload_clear(&payload);
    }
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot attach filtered container metadata");
    }
    return ok;
}

/** Tests for a validated mastering-display payload on the selected decoded raster. */
gboolean image_codec_has_mastering_payload(VipsImage *image)
{
    const void *payload = NULL;
    size_t size = 0;
    return vips_image_get_typeof(image, "majoris-image-mastering-payload") &&
        !vips_image_get_blob(image, "majoris-image-mastering-payload", &payload, &size) &&
        size == 24 && image_codec_hdr_valid_mastering(payload);
}

/** Captures only a validated source mastering payload, as fixed-length base64. */
char *image_codec_capture_editable_mastering(VipsImage *image)
{
    const void *payload = NULL;
    size_t size = 0;
    if (!image_codec_has_mastering_payload(image) ||
        vips_image_get_blob(image, "majoris-image-mastering-payload", &payload, &size)) {
        return g_strdup("");
    }
    return g_base64_encode(payload, size);
}

/** Revalidates and restores an immutable mastering payload on the private pixel transport. */
gboolean image_codec_restore_editable_mastering(VipsImage *image, const guint8 *bytes, size_t size)
{
    if (!image || !bytes || size != 24 || !image_codec_hdr_valid_mastering(bytes)) {
        return FALSE;
    }
    vips_image_set_blob_copy(image, "majoris-image-mastering-payload", bytes, size);
    return TRUE;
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

/** Extracts the selected HEIF/AVIF item into a metadata-only private PNG. */
gboolean image_codec_heif_metadata_surrogate(const char *source, int page, const char *target,
    GError **error)
{
    struct heif_context *context = heif_context_alloc();
    struct heif_image_handle *handle = NULL;
    ImageMetadataPayload payload = {0};
    gboolean ok = context && heif_context_read_from_file(context, source, NULL).code == heif_error_Ok;
    if (ok) {
        handle = image_codec_heif_item_at(context, page);
        ok = handle && image_metadata_heif_read(handle, &payload) &&
            image_metadata_png_surrogate(&payload, target);
    }
    image_metadata_payload_clear(&payload);
    if (handle) {
        heif_image_handle_release(handle);
    }
    if (context) {
        heif_context_free(context);
    }
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot read selected HEIF item metadata");
    }
    return ok;
}

/** Extracts standardized JPEG XL EXIF/XML boxes into a metadata-only private PNG. */
gboolean image_codec_jxl_metadata_surrogate(const char *source, const char *target, GError **error)
{
    ImageMetadataPayload payload = {0};
    gboolean ok = image_metadata_jxl_read(source, &payload) &&
        image_metadata_png_surrogate(&payload, target);
    image_metadata_payload_clear(&payload);
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot read JPEG XL descriptive metadata boxes");
    }
    return ok;
}

/** Extracts global WebP animation tags into a bounded metadata-only PNG. */
gboolean image_codec_webp_animation_metadata_surrogate(const char *source, const char *target,
    GError **error)
{
    ImageMetadataPayload payload = {0};
    gboolean ok = image_metadata_webp_animation_read(source, &payload) &&
        image_metadata_png_surrogate(&payload, target);
    image_metadata_payload_clear(&payload);
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot read WebP animation descriptive metadata");
    }
    return ok;
}

/** Supplies filtered metadata to the SDR libvips HEIF saver, never altering color fields. */
gboolean image_codec_apply_metadata_donor(VipsImage *image, const char *donor, GError **error)
{
    ImageMetadataPayload payload = {0};
    gboolean ok = image_metadata_payload_read(donor, &payload) &&
        (payload.exif || payload.xmp);
    if (ok && payload.exif) {
        vips_image_set_blob_copy(image, "exif-data", payload.exif, payload.exif_size);
    }
    if (ok && payload.xmp) {
        vips_image_set_blob_copy(image, "xmp-data", payload.xmp, payload.xmp_size);
    }
    image_metadata_payload_clear(&payload);
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot apply filtered metadata donor");
    }
    return ok;
}
