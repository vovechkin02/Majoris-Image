#include <lcms2.h>

#include "bridge.h"

int main(int argc, char **argv)
{
    if (argc != 12 || VIPS_INIT(argv[0])) {
        return 1;
    }
    VipsImage *pattern = NULL, *repeated = NULL, *tiff = NULL, *raster = NULL;
    VipsImage *still = NULL, *webp = NULL;
    VipsImage *photo_region = NULL, *photo_rgb = NULL;
    VipsImage *working = NULL, *profiled = NULL, *gray = NULL;
    g_autoptr(GError) error = NULL;
    int rc = 1;
    // Position-dependent, lossless tile references. These prime periods
    // prevent a one-tile or one-row shift from reproducing the same samples.
    guint16 reference[127 * 131 * 3];
    for (int y = 0; y < 131; y++) {
        for (int x = 0; x < 127; x++) {
            guint16 *pixel = reference + (y * 127 + x) * 3;
            pixel[0] = x < 61 ? 65535 : 0;
            pixel[1] = y < 67 ? 65535 : 0;
            pixel[2] = x + y < 111 ? 65535 : 0;
        }
    }
    pattern = vips_image_new_from_memory_copy(reference, sizeof reference, 127, 131, 3,
                                              VIPS_FORMAT_USHORT);
    if (!pattern) {
        goto done;
    }
    pattern->Type = VIPS_INTERPRETATION_RGB16;
    if (vips_replicate(pattern, &repeated, 158, 77, NULL) ||
        vips_crop(repeated, &tiff, 0, 0, 20000, 10000, NULL) ||
        vips_tiffsave(tiff, argv[1], "tile", TRUE, "bigtiff", TRUE, "compression",
                      VIPS_FOREIGN_TIFF_COMPRESSION_DEFLATE, NULL)) {
        goto done;
    }

    // A deterministic 12-megapixel photographic-size workload, independent
    // of licensed external fixtures. Keep the tiny JPEG for pixel regressions.
    if (vips_crop(repeated, &photo_region, 0, 0, 4000, 3000, NULL) ||
        vips_colourspace(photo_region, &photo_rgb, VIPS_INTERPRETATION_sRGB, NULL) ||
        vips_jpegsave(photo_rgb, argv[11], "Q", 90, NULL)) {
        goto done;
    }

    guint8 pixels[8 * 24 * 3];
    for (int i = 0; i < 8 * 24; i++) {
        pixels[i * 3] = 255 * (i / 64 == 0);
        pixels[i * 3 + 1] = 255 * (i / 64 == 1);
        pixels[i * 3 + 2] = 255 * (i / 64 == 2);
    }
    raster = vips_image_new_from_memory(pixels, sizeof pixels, 8, 24, 3, VIPS_FORMAT_UCHAR);
    int delays[] = {100, 100, 100};
    vips_image_set_int(raster, "page-height", 8);
    vips_image_set_int(raster, "loop", 1);
    vips_image_set_array_int(raster, "delay", delays, 3);
    if (vips_gifsave(raster, argv[2], NULL)) {
        goto done;
    }
    // Give WebP its own source so cached libvips conversions cannot reuse GIF metadata.
    webp = vips_image_new_from_memory(pixels, sizeof pixels, 8, 24, 3, VIPS_FORMAT_UCHAR);
    if (!webp) {
        goto done;
    }
    vips_image_set_int(webp, "page-height", 8);
    vips_image_set_int(webp, "loop", 0);
    int alternate[] = {40, 170, 250};
    vips_image_set_array_int(webp, "delay", alternate, 3);
    if (vips_webpsave(webp, argv[3], "lossless", TRUE, NULL)) {
        goto done;
    }
    still = vips_image_new_from_memory(pixels, 8 * 8 * 3, 8, 8, 3, VIPS_FORMAT_UCHAR);
    if (!still || vips_webpsave(still, argv[9], "lossless", TRUE, NULL) ||
        vips_jpegsave(still, argv[10], "Q", 95, NULL)) {
        goto done;
    }
    if (vips_type_find("VipsOperation", "jp2ksave")) {
        VipsImage *first = NULL;
        if (vips_crop(raster, &first, 0, 0, 8, 8, NULL)) {
            goto done;
        }
        int result = vips_jp2ksave(first, argv[4], "lossless", TRUE, NULL);
        g_object_unref(first);
        if (result) {
            goto done;
        }
    } else {
        g_printerr("Required JPEG 2000 saver is unavailable\n");
        goto done;
    }
    const float linear[] = {.18f, .32f, .12f, .5f, .4f, .2f};
    working = vips_image_new_from_memory_copy(linear, sizeof linear, 2, 1, 3, VIPS_FORMAT_FLOAT);
    working->Type = VIPS_INTERPRETATION_scRGB;
    profiled = image_codec_convert_profile(working, "display-p3", 16, &error);
    if (!profiled) {
        g_printerr("%s\n", error->message);
        goto done;
    }
    if (vips_pngsave(profiled, argv[5], "bitdepth", 16, NULL) ||
        vips_tiffsave(profiled, argv[6], NULL)) {
        goto done;
    }
    g_clear_object(&profiled);
    profiled = image_codec_convert_profile(working, "adobe-rgb", 16, &error);
    if (!profiled || vips_pngsave(profiled, argv[7], "bitdepth", 16, NULL)) {
        goto done;
    }

    guint16 gray_alpha[] = {18820, 32768, 32768, 0};
    gray =
        vips_image_new_from_memory_copy(gray_alpha, sizeof gray_alpha, 2, 1, 2, VIPS_FORMAT_USHORT);
    gray->Type = VIPS_INTERPRETATION_GREY16;
    cmsToneCurve *curve = cmsBuildGamma(NULL, 1.8);
    cmsHPROFILE gray_profile = curve ? cmsCreateGrayProfile(cmsD50_xyY(), curve) : NULL;
    if (curve) {
        cmsFreeToneCurve(curve);
    }
    if (!gray_profile) {
        goto done;
    }
    guint8 profile_bytes[4096];
    cmsUInt32Number profile_size = sizeof profile_bytes;
    gboolean saved = cmsSaveProfileToMem(gray_profile, profile_bytes, &profile_size);
    cmsCloseProfile(gray_profile);
    if (!saved) {
        goto done;
    }
    vips_image_set_blob_copy(gray, VIPS_META_ICC_NAME, profile_bytes, profile_size);
    if (vips_pngsave(gray, argv[8], "bitdepth", 16, NULL)) {
        goto done;
    }
    rc = 0;
done:
    g_clear_object(&photo_rgb);
    g_clear_object(&photo_region);
    g_clear_object(&still);
    g_clear_object(&webp);
    g_clear_object(&gray);
    if (rc) {
        g_printerr("%s\n", vips_error_buffer());
    }
    g_clear_object(&profiled);
    g_clear_object(&working);
    g_clear_object(&raster);
    g_clear_object(&tiff);
    g_clear_object(&repeated);
    g_clear_object(&pattern);
    vips_shutdown();
    return rc;
}
