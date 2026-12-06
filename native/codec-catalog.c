#include <json-glib/json-glib.h>
#include <libheif/heif.h>
#include <libraw/libraw.h>
#include <string.h>

#include "bridge.h"
#include "capability-flags.h"
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
#include <avif/avif.h>
#endif

/** Collection context for deterministic codec catalog construction. */
typedef struct {
    JsonBuilder *builder;
    gboolean encoder;
} CodecCatalogContext;

/** Stable table mapping native libvips loaders to advertised capabilities. */
static const struct NativeLoader {
    const char *operation;
    const char *mimes;
    unsigned capabilities;
    const char *desktop_baseline;
} loaders[] = {
    {
        .operation = "jpegload",
        .mimes = "image/jpeg",
        .capabilities =
            IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = "image/jpeg",
    },
    {
        .operation = "pngload",
        .mimes = "image/png;image/apng",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH |
                        IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = "image/png",
    },
    {
        .operation = "tiffload",
        .mimes = "image/tiff",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_MULTI_IMAGE |
                        IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                        IMAGE_CAPABILITY_REGION | IMAGE_CAPABILITY_THUMBNAIL |
                        IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = "image/tiff",
    },
    {
        .operation = "webpload",
        .mimes = "image/webp",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_ANIMATION |
                        IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = NULL,
    },
    {
        .operation = "gifload",
        .mimes = "image/gif",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_ANIMATION |
                        IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = NULL,
    },
    {
        .operation = "jp2kload",
        .mimes = "image/jp2;image/x-jp2-codestream",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH |
                        IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = NULL,
    },
    {
        .operation = "jxlload",
        .mimes = "image/jxl",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH |
                        IMAGE_CAPABILITY_HDR | IMAGE_CAPABILITY_THUMBNAIL |
                        IMAGE_CAPABILITY_METADATA,
        .desktop_baseline = NULL,
    },
    {
        .operation = "svgload",
        .mimes = "image/svg+xml;image/svg+xml-compressed",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_REGION |
                        IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_VECTOR,
        .desktop_baseline = NULL,
    },
    {
        .operation = "radload",
        .mimes = "image/vnd.radiance",
        .capabilities = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH |
                        IMAGE_CAPABILITY_HDR | IMAGE_CAPABILITY_THUMBNAIL,
        .desktop_baseline = NULL,
    },
    {
        .operation = "ppmload",
        .mimes = "image/x-portable-anymap;image/x-portable-bitmap;image/x-portable-graymap;image/"
                 "x-portable-pixmap;image/x-portable-floatmap",
        .capabilities =
            IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_THUMBNAIL,
        .desktop_baseline = NULL,
    },
};

/** Adds supported MIME types and flags for a concrete codec family. */
static void add_format_capabilities(JsonBuilder *builder, const char *mimes, unsigned capabilities)
{
    json_builder_set_member_name(builder, "mime-types");
    json_builder_begin_array(builder);
    g_auto(GStrv) list = g_strsplit(mimes, ";", -1);
    for (char **mime = list; *mime; mime++) {
        if (**mime) {
            json_builder_add_string_value(builder, *mime);
        }
    }
    json_builder_end_array(builder);
    json_builder_set_member_name(builder, "capability-flags");
    json_builder_add_int_value(builder, capabilities);
    json_builder_set_member_name(builder, "thumbnail");
    json_builder_add_boolean_value(builder, (capabilities & IMAGE_CAPABILITY_THUMBNAIL) != 0);
    // Flags are decoder potential. Inspect the individual file to negotiate.
    json_builder_set_member_name(builder, "conditional");
    json_builder_add_boolean_value(builder, TRUE);
}

/** Appends the codec backend description to the capability catalog. */
static void add_decoder_backend(JsonBuilder *builder, const char *operation, const char *mimes,
                                unsigned capabilities)
{
    json_builder_begin_object(builder);
    json_builder_set_member_name(builder, "operation");
    json_builder_add_string_value(builder, operation);
    json_builder_set_member_name(builder, "encoder");
    json_builder_add_boolean_value(builder, FALSE);
    add_format_capabilities(builder, mimes, capabilities);
    json_builder_end_object(builder);
}

/** Collects a libvips operation and its codec registration metadata. */
static void *collect_codec_operation(GType type, void *data)
{
    if (G_TYPE_IS_ABSTRACT(type)) {
        return NULL;
    }
    CodecCatalogContext *ctx = data;
    VipsObjectClass *klass = g_type_class_ref(type);
    VipsForeignClass *foreign = VIPS_FOREIGN_CLASS(klass);
    if (klass->nickname) {
        JsonBuilder *builder = ctx->builder;
        json_builder_begin_object(builder);
        json_builder_set_member_name(builder, "operation");
        json_builder_add_string_value(builder, klass->nickname);
        json_builder_set_member_name(builder, "encoder");
        json_builder_add_boolean_value(builder, ctx->encoder);
        json_builder_set_member_name(builder, "suffixes");
        json_builder_begin_array(builder);
        if (foreign->suffs) {
            for (const char **suffix = foreign->suffs; *suffix; suffix++) {
                json_builder_add_string_value(builder, *suffix);
            }
        }
        json_builder_end_array(builder);
        if (!ctx->encoder) {
            for (guint i = 0; i < G_N_ELEMENTS(loaders); i++) {
                if (g_str_equal(klass->nickname, loaders[i].operation)) {
                    add_format_capabilities(builder, loaders[i].mimes, loaders[i].capabilities);
                    break;
                }
            }
        }
        json_builder_end_object(builder);
    }
    g_type_class_unref(klass);
    return NULL;
}

// The package descriptor must be reproducible on hosts with different plugins.
/** Returns the baseline MIME types supported by the desktop image pipeline. */
char **image_codec_desktop_baseline(void)
{
    GPtrArray *types = g_ptr_array_new();
    for (guint i = 0; i < G_N_ELEMENTS(loaders); i++) {
        if (loaders[i].desktop_baseline) {
            g_ptr_array_add(types, g_strdup(loaders[i].desktop_baseline));
        }
    }
    g_ptr_array_add(types, g_strdup("image/x-exr"));
    g_ptr_array_add(types, NULL);
    return (char **)g_ptr_array_free(types, FALSE);
}

/** Generates the installed codec capability catalog in JSON. */
char *image_codec_catalog_json(void)
{
    g_autoptr(JsonBuilder) builder = json_builder_new();
    json_builder_begin_array(builder);
    CodecCatalogContext ctx = {builder, FALSE};
    vips_type_map_all(VIPS_TYPE_FOREIGN_LOAD, collect_codec_operation, &ctx);
    ctx.encoder = TRUE;
    vips_type_map_all(VIPS_TYPE_FOREIGN_SAVE, collect_codec_operation, &ctx);

    static const struct {
        const char *format;
        const char *mime;
    } raster_formats[] = {
        {"bmp", "image/bmp"}, {"ico", "image/vnd.microsoft.icon"},
        {"qoi", "image/qoi"}, {"tga", "image/x-tga"}, {"dds", "image/vnd-ms.dds"},
        {"pam", "image/x-portable-arbitrarymap"},
        {"pcx", "image/x-pcx"},
        {"xbm", "image/x-xbitmap"},
        {"xpm", "image/x-xpixmap"},
        {"icns", "image/x-icns"},
        {"wbmp", "image/vnd.wap.wbmp"},
        {"farbfeld", "image/x-farbfeld"},
        {"psd", "image/vnd.adobe.photoshop"},
        {"psb", "image/x-photoshop-large"},
        {"ktx", "image/ktx"},
        {"ktx2", "image/ktx2"},
        {"astc", "image/astc"},
    };
    for (guint i = 0; i < G_N_ELEMENTS(raster_formats); i++) {
        if (image_codec_raster_available(raster_formats[i].format)) {
            unsigned flags = IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_THUMBNAIL;
            if (!strcmp(raster_formats[i].format, "ico") ||
                !strcmp(raster_formats[i].format, "icns") ||
                !strcmp(raster_formats[i].format, "dds") ||
                !strcmp(raster_formats[i].format, "ktx") ||
                !strcmp(raster_formats[i].format, "ktx2")) {
                flags |= IMAGE_CAPABILITY_MULTI_IMAGE;
            }
            if (!strcmp(raster_formats[i].format, "pam") ||
                !strcmp(raster_formats[i].format, "farbfeld") ||
                !strcmp(raster_formats[i].format, "psd") ||
                !strcmp(raster_formats[i].format, "psb")) {
                flags |= IMAGE_CAPABILITY_HIGH_DEPTH;
            }
            if (!strcmp(raster_formats[i].format, "dds") ||
                !strcmp(raster_formats[i].format, "ktx") ||
                !strcmp(raster_formats[i].format, "ktx2") ||
                !strcmp(raster_formats[i].format, "astc")) {
                flags |= IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR;
            }
            if (!strcmp(raster_formats[i].format, "farbfeld")) {
                flags |= IMAGE_CAPABILITY_REGION;
            }
            add_decoder_backend(builder, "raster-native", raster_formats[i].mime, flags);
        }
    }

    // The mandatory TurboJPEG precision adapter supports DCT and predictive samples.
    add_decoder_backend(builder, "jpeg-precision-native", "image/jpeg",
                        IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH |
                            IMAGE_CAPABILITY_THUMBNAIL);

    // Native APNG handles bounded independent and composited frames.
    add_decoder_backend(builder, "apng-native", "image/apng",
                        IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_ANIMATION |
                            IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                            IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA);
    add_decoder_backend(builder, "png-gain-map-native", "image/png",
                        IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH |
                            IMAGE_CAPABILITY_HDR | IMAGE_CAPABILITY_THUMBNAIL);
    add_decoder_backend(builder, "jxl-sequence-native", "image/jxl",
                        IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_ANIMATION |
                            IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                            IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA);
    add_decoder_backend(builder, "openexr-native", "image/x-exr",
                        IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_MULTI_IMAGE |
                            IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                            IMAGE_CAPABILITY_REGION | IMAGE_CAPABILITY_THUMBNAIL |
                            IMAGE_CAPABILITY_METADATA);
    if (libraw_cameraCount() > 0) {
        add_decoder_backend(
            builder, "libraw",
            "image/x-adobe-dng;image/x-canon-cr2;image/x-canon-cr3;image/x-canon-crw;"
            "image/x-nikon-nef;image/x-nikon-nrw;image/x-sony-arw;image/x-sony-sr2;"
            "image/x-fuji-raf;image/x-panasonic-rw2;image/x-olympus-orf;"
            "image/x-pentax-pef;image/x-samsung-srw;image/x-minolta-mrw",
            IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_THUMBNAIL |
                IMAGE_CAPABILITY_EMBEDDED_PREVIEW | IMAGE_CAPABILITY_METADATA);
    }
    if (vips_type_find("VipsOperation", "heifload")) {
        if (heif_have_decoder_for_format(heif_compression_AV1)) {
            add_decoder_backend(builder, "heifload-avif", "image/avif",
                                IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_MULTI_IMAGE |
                                    IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                                    IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA);
        }
        if (heif_have_decoder_for_format(heif_compression_HEVC)) {
            add_decoder_backend(builder, "heifload-hevc", "image/heif;image/heic",
                                IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_MULTI_IMAGE |
                                    IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                                    IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA);
        }
    }
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    if (avifCodecName(AVIF_CODEC_CHOICE_AUTO, AVIF_CODEC_FLAG_CAN_DECODE)) {
        add_decoder_backend(builder, "libavif-sequence", "image/avif-sequence",
                            IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_ANIMATION |
                                IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                                IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA);
    }
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    if (heif_have_decoder_for_format(heif_compression_HEVC)) {
        add_decoder_backend(builder, "libheif-sequence", "image/heif-sequence;image/heic-sequence",
                            IMAGE_CAPABILITY_STILL | IMAGE_CAPABILITY_ANIMATION |
                                IMAGE_CAPABILITY_HIGH_DEPTH | IMAGE_CAPABILITY_HDR |
                                IMAGE_CAPABILITY_THUMBNAIL | IMAGE_CAPABILITY_METADATA);
    }
#endif
    json_builder_end_array(builder);
    g_autoptr(JsonNode) root = json_builder_get_root(builder);
    return json_to_string(root, FALSE);
}
