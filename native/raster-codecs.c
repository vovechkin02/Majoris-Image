#include <MagickWand/MagickWand.h>
#include <math.h>
#include <lcms2.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <glib.h>
#include <glib/gstdio.h>

#include "advanced-texture.h"
#include "binary-fields.h"
#include "ktx-basis.h"
#include "bridge.h"
#include "farbfeld.h"
#include "icon-container.h"
#include "raster-variants.h"
#include "texture-codecs.h"

#define RASTER_PIXEL_LIMIT (32ULL * 1024 * 1024)
#define RASTER_PAGE_LIMIT 256

/** Identifies an explicitly selected exact palette depth. */
static unsigned indexed_depth(const char *format)
{
    if (strncmp(format, "bmp-indexed", 11) && strncmp(format, "ico-indexed", 11)) {
        return 0;
    }
    const char *suffix = format + 11;
    if (!strcmp(suffix, "1")) {
        return 1;
    }
    if (!strcmp(suffix, "4")) {
        return 4;
    }
    if (!strcmp(suffix, "8")) {
        return 8;
    }
    return 0;
}

/** Maps only the explicitly supported still raster identifiers to Magick coders. */
static const char *raster_coder(const char *format)
{
    if (!strcmp(format, "bmp") || !strcmp(format, "bmp-rgb565") ||
        !strcmp(format, "bmp-rgb555") || !strcmp(format, "bmp-bgra") ||
        !strcmp(format, "bmp-rle4") || !strcmp(format, "bmp-rle8") ||
        (indexed_depth(format) && !strncmp(format, "bmp", 3))) {
        return "BMP";
    }
    if (!strcmp(format, "ico") || !strcmp(format, "ico-dib") ||
        (indexed_depth(format) && !strncmp(format, "ico", 3))) {
        return "ICO";
    }
    if (!strcmp(format, "qoi")) {
        return "QOI";
    }
    if (!strcmp(format, "tga") || !strcmp(format, "tga-none") || !strcmp(format, "tga-rle")) {
        return "TGA";
    }
    if (!strcmp(format, "dds") || !strcmp(format, "dds-bc1") ||
        !strcmp(format, "dds-bc2") || !strcmp(format, "dds-bc3") ||
        !strcmp(format, "ktx-bc1") || !strcmp(format, "ktx-bc2") || !strcmp(format, "ktx-bc3") ||
        !strcmp(format, "ktx2-bc1") || !strcmp(format, "ktx2-bc2") || !strcmp(format, "ktx2-bc3")) {
        return "DDS";
    }
    static const struct {
        const char *format;
        const char *coder;
    } extensions[] = {
        {"pam", "PAM"}, {"pam-grayscale", "PAM"}, {"pam-grayscale-alpha", "PAM"}, {"pcx", "PCX"}, {"xbm", "XBM"}, {"xpm", "XPM"},
        {"wbmp", "WBMP"}, {"psd", "PSD"}, {"psb", "PSB"},
        {"psd-none", "PSD"}, {"psd-rle", "PSD"}, {"psd-zip", "PSD"},
        {"psb-none", "PSB"}, {"psb-rle", "PSB"}, {"psb-zip", "PSB"},
        {"icns", "PNG"}, {"icns-mono", "PNG"}, {"icns-jp2", "PNG"},
        {"icns-indexed4", "PNG"}, {"icns-indexed8", "PNG"},
    };
    for (unsigned index = 0; index < G_N_ELEMENTS(extensions); index++) {
        if (!strcmp(format, extensions[index].format)) {
            return extensions[index].coder;
        }
    }
    return NULL;
}

/** Identifies unsigned single- and dual-channel texture selectors. */
static gboolean is_data_texture(const char *format)
{
    return !strcmp(format, "dds-bc4") || !strcmp(format, "dds-bc5") ||
        !strcmp(format, "ktx-bc4") || !strcmp(format, "ktx-bc5") ||
        !strcmp(format, "ktx2-bc4") || !strcmp(format, "ktx2-bc5") ||
        !strcmp(format, "dds-bc4-snorm") || !strcmp(format, "dds-bc5-snorm") ||
        !strcmp(format, "ktx-bc4-snorm") || !strcmp(format, "ktx-bc5-snorm") ||
        !strcmp(format, "ktx2-bc4-snorm") || !strcmp(format, "ktx2-bc5-snorm");
}

/** Identifies formats handled by the bounded native texture container adapter. */
static gboolean is_texture(const char *format)
{
    char payload[24];
    bool zstd;
    return image_basis_available(format) || image_texture_supercompressed_bc(format, payload, &zstd) ||
        is_data_texture(format) || !strcmp(format, "ktx") ||
        !strcmp(format, "ktx2") ||
        !strcmp(format, "ktx-bc1") || !strcmp(format, "ktx-bc2") || !strcmp(format, "ktx-bc3") ||
        !strcmp(format, "ktx2-bc1") || !strcmp(format, "ktx2-bc2") || !strcmp(format, "ktx2-bc3") ||
        !strcmp(format, "ktx2-zlib") || !strcmp(format, "ktx2-zstd") ||
        !strcmp(format, "astc");
}

/** Identifies bitmap formats whose file samples are intrinsically monochrome. */
static gboolean is_bitmap(const char *format)
{
    return !strcmp(format, "xbm") || !strcmp(format, "wbmp");
}

/** Identifies flattened Adobe documents rather than individual editable layers. */
static gboolean is_adobe(const char *format)
{
    return !strcmp(format, "psd") || !strcmp(format, "psb") ||
        !strcmp(format, "psd-none") || !strcmp(format, "psd-rle") || !strcmp(format, "psd-zip") ||
        !strcmp(format, "psb-none") || !strcmp(format, "psb-rle") || !strcmp(format, "psb-zip");
}

/** Checks the emitted ordinary TGA or Adobe compression identifier without decoding samples. */
static gboolean verify_raster_compression(const char *path, const char *format)
{
    gboolean tga = !strncmp(format, "tga-", 4);
    gboolean adobe = is_adobe(format) && strlen(format) > 3;
    if (!tga && !adobe) {
        return TRUE;
    }
    struct stat status;
    if (g_stat(path, &status) || status.st_size < 3) {
        return FALSE;
    }
    FILE *file = g_fopen(path, "rb");
    if (!file) {
        return FALSE;
    }
    uint8_t header[26];
    gboolean valid = FALSE;
    if (tga) {
        unsigned expected = !strcmp(format + 4, "rle") ? 10 : 2;
        valid = fread(header, 1, 3, file) == 3 &&
            (header[2] == expected || header[2] == expected + 1);
    } else if (fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !memcmp(header, "8BPS", 4) && image_read_be16(header + 4) ==
            (!strncmp(format, "psb", 3) ? 2 : 1)) {
        uint64_t offset = sizeof(header);
        uint64_t length = (uint64_t)status.st_size;
        gboolean sections = TRUE;
        for (unsigned index = 0; index < 3; index++) {
            size_t width = index == 2 && !strncmp(format, "psb", 3) ? 8 : 4;
            uint8_t field[8];
            if (offset > length || width > length - offset ||
                fread(field, 1, width, file) != width) {
                sections = FALSE;
                break;
            }
            uint64_t size = width == 8 ? image_read_be64(field) : image_read_be32(field);
            offset += width;
            if (size > length - offset || fseeko(file, (off_t)(offset + size), SEEK_SET)) {
                sections = FALSE;
                break;
            }
            offset += size;
        }
        unsigned expected = !strcmp(format + 4, "none") ? 0 :
            !strcmp(format + 4, "rle") ? 1 : 2;
        valid = sections && length - offset >= 2 && fread(header, 1, 2, file) == 2 &&
            image_read_be16(header) == expected;
    }
    fclose(file);
    return valid;
}

/** Initializes Magick once in the isolated codec process, never in Core. */
static void initialize_magick(void)
{
    static gsize initialized;
    if (g_once_init_enter(&initialized)) {
        MagickWandGenesis();
        MagickSetResourceLimit(ThreadResource, 2);
        MagickSetResourceLimit(WidthResource, 1000000);
        MagickSetResourceLimit(HeightResource, 1000000);
        MagickSetResourceLimit(AreaResource, RASTER_PIXEL_LIMIT);
        g_once_init_leave(&initialized, 1);
    }
}

/** Checks the exact coder's read and write entry points rather than file suffixes. */
gboolean image_codec_raster_available(const char *format)
{
    char payload[24];
    bool zstd;
    if (image_texture_supercompressed_bc(format, payload, &zstd)) {
        return image_codec_raster_available(payload);
    }
    if (is_data_texture(format) || (is_texture(format) && strncmp(format, "ktx-bc", 6) &&
         strncmp(format, "ktx2-bc", 7)) ||
        !strcmp(format, "farbfeld")) {
        return TRUE; // Native Farbfeld/KTX and the required linked ASTC library.
    }
    const char *coder = raster_coder(format);
    if (!coder) {
        return FALSE;
    }
    initialize_magick();
    ExceptionInfo *exception = AcquireExceptionInfo();
    const MagickInfo *info = GetMagickInfo(coder, exception);
    gboolean available = info && GetImageDecoder(info) && GetImageEncoder(info);
    DestroyExceptionInfo(exception);
    return available;
}

/** Returns whether a selected raster fits the bounded materialization contract. */
static gboolean valid_geometry(size_t width, size_t height)
{
    return width > 0 && height > 0 && width <= 1000000 && height <= 1000000 &&
           (guint64)width * height <= RASTER_PIXEL_LIMIT;
}

/** Translates one Magick failure into the existing native error contract. */
static void raster_error(MagickWand *wand, GError **error)
{
    ExceptionType severity;
    char *message = MagickGetException(wand, &severity);
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        message && *message ? message : "Raster codec operation failed");
    if (message) {
        MagickRelinquishMemory(message);
    }
}

/** Reads a canonical WBMP multibyte integer without accepting overflow. */
static gboolean read_wbmp_integer(FILE *file, uint32_t *value)
{
    *value = 0;
    for (unsigned index = 0; index < 5; index++) {
        int byte = fgetc(file);
        if (byte == EOF || *value > (UINT32_MAX >> 7) || (!index && byte == 0x80)) {
            return FALSE;
        }
        *value = (*value << 7) | (byte & 127);
        if (!(byte & 128)) {
            return TRUE;
        }
    }
    return FALSE;
}

/** Distinguishes a type-zero WBMP from arbitrary bytes using its exact raster length. */
gboolean image_codec_wbmp_signature(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return FALSE;
    }
    uint32_t width, height;
    gboolean valid = fgetc(file) == 0 && fgetc(file) == 0 &&
        read_wbmp_integer(file, &width) && read_wbmp_integer(file, &height) &&
        valid_geometry(width, height);
    if (valid) {
        long start = ftell(file);
        valid = start >= 0 && !fseek(file, 0, SEEK_END) &&
            ftell(file) == start + (long)(((uint64_t)width + 7) / 8 * height);
    }
    fclose(file);
    return valid;
}

/** Recognizes bounded XBM declarations without treating arbitrary C source as an image. */
gboolean image_codec_xbm_signature(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return FALSE;
    }
    char text[4097] = {0};
    size_t length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    return length > 0 && !memchr(text, 0, length) && strstr(text, "#define ") &&
        strstr(text, "_width ") && strstr(text, "_height ") && strstr(text, "_bits[");
}

/** Converts a selected advanced texture without quantizing linear HDR samples. */
static VipsImage *read_advanced_texture(const char *path, const char *format, int page,
                                        GError **error)
{
    uint32_t width = 0, height = 0, count = 0;
    ImageAdvancedTextureFormat representation = IMAGE_TEXTURE_UNRECOGNIZED;
    g_autofree float *samples = page >= 0 ? image_advanced_texture_read(path, format, (unsigned)page,
        &width, &height, &count, &representation) : NULL;
    VipsImage *output = NULL;
    if (samples) {
        gboolean sdr = image_advanced_texture_is_sdr(representation);
        size_t length = (size_t)width * height * 4;
        g_autoptr(VipsImage) memory = NULL;
        if (sdr) {
            // Reuse the allocation: the forward conversion cannot overwrite unread floats.
            uint8_t *bytes = (uint8_t *)samples;
            for (size_t index = 0; index < length; index++) {
                float value = samples[index];
                if (index % 4 != 3 && image_advanced_texture_is_linear_sdr(representation)) {
                    value = value <= 0.0031308f ? value * 12.92f :
                        1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
                }
                bytes[index] = (uint8_t)lroundf(fminf(1, fmaxf(0, value)) * 255.0f);
            }
            memory = vips_image_new_from_memory_copy(bytes, length, width, height, 4,
                VIPS_FORMAT_UCHAR);
        } else {
            gboolean opaque = representation == IMAGE_TEXTURE_BC6H_UFLOAT ||
                representation == IMAGE_TEXTURE_BC6H_SFLOAT;
            unsigned bands = opaque ? 3 : 4;
            if (opaque) {
                for (size_t pixel = 0; pixel < (size_t)width * height; pixel++) {
                    memmove(samples + pixel * 3, samples + pixel * 4, 3 * sizeof(float));
                }
            }
            size_t bytes = (size_t)width * height * bands * sizeof(float);
            if (opaque) {
                // Keep the compact three-channel allocation, not the original four channels.
                memory = vips_image_new_from_memory_copy(samples, bytes, width, height, bands,
                    VIPS_FORMAT_FLOAT);
            } else {
                memory = vips_image_new_from_memory(samples, bytes, width, height, bands,
                    VIPS_FORMAT_FLOAT);
                if (memory) {
                    g_object_set_data_full(G_OBJECT(memory), "advanced-texture-samples",
                        g_steal_pointer(&samples), g_free);
                }
            }
        }
        // Compact paths release the larger input allocation after copying.
        g_clear_pointer(&samples, g_free);
        if (memory && !vips_copy(memory, &output, "interpretation",
            sdr ? VIPS_INTERPRETATION_sRGB : VIPS_INTERPRETATION_scRGB, NULL)) {
            vips_image_set_string(output, "vips-loader", "raster-native");
            vips_image_set_int(output, "n-pages", count);
            vips_image_set_int(output, "majoris-image-bit-depth", sdr ? 8 :
                representation == IMAGE_TEXTURE_RGBA32F ? 32 : 16);
            vips_image_set_int(output, "majoris-image-hdr", !sdr);
            if (!sdr) {
                image_codec_tag_linear(output);
                vips_image_set_int(output, "majoris-image-working-linear", 1);
            }
            return output;
        }
        g_clear_object(&output);
    }
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
        "Invalid advanced texture or unsupported block mode or layout");
    return NULL;
}

/** Writes explicit floating-point or BPTC samples from the worker's normalized image. */
gboolean image_codec_advanced_texture_write(VipsImage *image, const char *path,
    const char *format, int depth, const char *compression, GError **error)
{
    char outer_base[64];
    unsigned scheme = image_texture_split_supercompression(compression, outer_base);
    compression = outer_base;
    if (!strcmp(compression, "generate-mipmaps") || !strncmp(compression, "generate-mipmaps-", 17)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
            "Generating texture mipmaps was retired");
        return FALSE;
    }
    if (scheme && strcmp(format, "ktx2")) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Outer texture compression requires KTX2");
        return FALSE;
    }
    ImageAdvancedTextureFormat representation = image_advanced_texture_selector(format,
        depth, compression);
    gboolean sdr = image_advanced_texture_is_sdr(representation);
    if (representation == IMAGE_TEXTURE_UNRECOGNIZED || image->Xsize <= 0 || image->Ysize <= 0 ||
        image->Xsize > 16384 || image->Ysize > 16384 ||
        (guint64)image->Xsize * image->Ysize > 8ULL * 1024 * 1024 ||
        (image->Bands != 3 && image->Bands != 4) ||
        image->BandFmt != (sdr ? VIPS_FORMAT_UCHAR : VIPS_FORMAT_FLOAT)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
            "Advanced texture exceeds its normalized raster contract");
        return FALSE;
    }
    size_t length = 0;
    size_t count = (size_t)image->Xsize * image->Ysize * image->Bands;
    g_autofree void *raw = vips_image_write_to_memory(image, &length);
    g_autofree float *normalized = NULL;
    gboolean valid = raw && length == count * (sdr ? 1 : sizeof(float));
    if (valid && sdr) {
        normalized = g_try_new(float, count);
        valid = normalized != NULL;
        for (size_t index = 0; valid && index < count; index++) {
            normalized[index] = ((const uint8_t *)raw)[index] / 255.0f;
        }
    }
    if (valid) {
        valid = image_advanced_texture_write(path, format, representation,
            image->Xsize, image->Ysize, image->Bands, sdr ? normalized : raw);
        if (valid && scheme) {
            valid = image_texture_supercompress_file(path, scheme);
            if (!valid) {
                remove(path);
            }
        }
    }
    if (!valid) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
            "Cannot encode requested advanced texture representation");
    }
    return valid;
}

/** Converts a selected native texture surface to the standard worker raster. */
static VipsImage *read_texture(const char *path, const char *format, int page, GError **error)
{
    uint32_t width = 0, height = 0, count = 0;
    g_autofree uint8_t *pixels = page >= 0 ? (!strcmp(format, "ktx2") && image_basis_signature(path) ?
        image_basis_read(path, (unsigned)page, &width, &height, &count) :
        image_texture_read_page(path, format, (unsigned)page, &width, &height, &count)) : NULL;
    VipsImage *output = NULL;
    if (pixels) {
        g_autoptr(VipsImage) memory = vips_image_new_from_memory(pixels,
            (size_t)width * height * 4, width, height, 4, VIPS_FORMAT_UCHAR);
        if (memory) {
            g_object_set_data_full(G_OBJECT(memory), "texture-pixels",
                g_steal_pointer(&pixels), g_free);
        }
        if (memory && !vips_copy(memory, &output, "interpretation", VIPS_INTERPRETATION_sRGB,
                                 NULL)) {
            vips_image_set_string(output, "vips-loader", "raster-native");
            vips_image_set_int(output, "n-pages", count);
            vips_image_set_int(output, "majoris-image-bit-depth", 8);
            return output;
        }
        g_clear_object(&output);
    }
    g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "Unsupported or invalid texture surface");
    return NULL;
}

/** Maps Farbfeld samples and lazily converts byte order for tile or scanline evaluation. */
static VipsImage *read_farbfeld(const char *path, int page, GError **error)
{
    GStatBuf info;
    if (page != 0 || g_stat(path, &info) || !S_ISREG(info.st_mode) || info.st_size < 16 ||
        (uint64_t)info.st_size > 16 + IMAGE_FARBFELD_INPUT_PIXELS * 8) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid Farbfeld file size or page");
        return NULL;
    }
    GMappedFile *mapping = g_mapped_file_new(path, FALSE, error);
    if (!mapping) {
        return NULL;
    }
    size_t length = g_mapped_file_get_length(mapping);
    const uint8_t *data = (const uint8_t *)g_mapped_file_get_contents(mapping);
    uint32_t width, height;
    if (!image_farbfeld_geometry(data, length, &width, &height)) {
        g_mapped_file_unref(mapping);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid Farbfeld header or payload");
        return NULL;
    }
    g_autoptr(VipsImage) mapped = vips_image_new_from_memory(data + 16, length - 16,
        width, height, 4, VIPS_FORMAT_USHORT);
    if (!mapped) {
        g_mapped_file_unref(mapping);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(mapped), "farbfeld-mapping", mapping,
                           (GDestroyNotify)g_mapped_file_unref);
    mapped->Type = VIPS_INTERPRETATION_RGB16;
    VipsImage *output = NULL;
#if G_BYTE_ORDER == G_LITTLE_ENDIAN
    if (vips_byteswap(mapped, &output, NULL)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        return NULL;
    }
#else
    output = g_object_ref(mapped);
#endif
    output->Type = VIPS_INTERPRETATION_RGB16;
    vips_image_set_string(output, "vips-loader", "raster-native");
    vips_image_set_int(output, "n-pages", 1);
    vips_image_set_int(output, "majoris-image-bit-depth", 16);
    return output;
}

/** Writes Farbfeld in scanline order without materializing the source raster. */
static gboolean write_farbfeld(VipsImage *image, const char *path, GError **error)
{
    uint8_t header[16];
    if (image->BandFmt != VIPS_FORMAT_USHORT || (image->Bands != 3 && image->Bands != 4) ||
        image->Xsize <= 0 || image->Ysize <= 0 ||
        !image_farbfeld_header(header, image->Xsize, image->Ysize)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid Farbfeld output geometry or samples");
        return FALSE;
    }
    size_t row_size = (size_t)image->Xsize * 8;
    g_autofree uint8_t *row = g_try_malloc(row_size);
    VipsRegion *region = vips_region_new(image);
    FILE *file = row && region ? fopen(path, "wb") : NULL;
    gboolean ok = file && fwrite(header, 1, sizeof(header), file) == sizeof(header);
    for (int y = 0; ok && y < image->Ysize; y++) {
        VipsRect area = {0, y, image->Xsize, 1};
        if (vips_region_prepare(region, &area)) {
            ok = FALSE;
            break;
        }
        image_farbfeld_pack_row((const uint16_t *)VIPS_REGION_ADDR(region, 0, y), row,
                                image->Xsize, image->Bands);
        ok = fwrite(row, 1, row_size, file) == row_size;
    }
    if (file) {
        ok = fclose(file) == 0 && ok;
        if (!ok) {
            g_unlink(path);
        }
    }
    g_clear_object(&region);
    if (!ok) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Farbfeld scanline encoding failed");
    }
    return ok;
}

/** Decodes one explicitly identified raster image inside the existing worker sandbox. */
VipsImage *image_codec_raster_read(const char *path, const char *format, int page, GError **error)
{
    if (image_advanced_texture_format(path, format) != IMAGE_TEXTURE_UNRECOGNIZED) {
        return read_advanced_texture(path, format, page, error);
    }
    if (!image_codec_raster_available(format)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Required raster codec is unavailable");
        return NULL;
    }
    if (!strcmp(format, "farbfeld")) {
        return read_farbfeld(path, page, error);
    }
    if (is_texture(format) || (!strcmp(format, "dds") &&
        image_texture_is_dds_array(path))) {
        return read_texture(path, format, page, error);
    }
    if (is_adobe(format) && page != 0) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Flattened Adobe documents expose only the composite");
        return NULL;
    }
    MagickWand *wand = NewMagickWand();
    g_autofree char *input = g_strdup_printf("%s:%s%s", raster_coder(format), path,
                                            is_adobe(format) ? "[0]" : "");
    VipsImage *output = NULL;
    g_autofree void *pixels = NULL;
    g_autoptr(VipsImage) memory = NULL;
    size_t pages = 0;
    if (!strcmp(format, "icns")) {
        if (!image_icon_read(wand, path, page, &pages)) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Unsupported or invalid ICNS icon");
            goto done;
        }
        goto decoded;
    }
    // Ping and bound all image entries before requesting their decoded pixels.
    if (MagickPingImage(wand, input) == MagickFalse) {
        goto fail;
    }
    pages = MagickGetNumberImages(wand);
    if (!pages || pages > RASTER_PAGE_LIMIT || page < 0 || (size_t)page >= pages) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Raster page is outside the supported range");
        goto done;
    }
    guint64 total = 0;
    MagickResetIterator(wand);
    while (MagickNextImage(wand) != MagickFalse) {
        size_t width = MagickGetImageWidth(wand);
        size_t height = MagickGetImageHeight(wand);
        if (!valid_geometry(width, height) || (total += (guint64)width * height) > RASTER_PIXEL_LIMIT) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                "Raster exceeds its decoded pixel budget");
            goto done;
        }
    }
    ClearMagickWand(wand);
    if (MagickReadImage(wand, input) == MagickFalse ||
        MagickGetNumberImages(wand) != pages ||
        MagickSetIteratorIndex(wand, page) == MagickFalse) {
        goto fail;
    }
decoded:;
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    size_t depth = MagickGetImageDepth(wand);
    if (!valid_geometry(width, height) || depth > 16) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Raster dimensions or precision exceed decoder limits");
        goto done;
    }
    // A non-RGB profile cannot be attached to exported RGB samples. Reject that
    // combination before conversion; unprofiled non-RGB composites may be normalized.
    ColorspaceType color_space = MagickGetImageColorspace(wand);
    if (color_space != sRGBColorspace && color_space != RGBColorspace) {
        size_t profile_size = 0;
        unsigned char *profile = MagickGetImageProfile(wand, "icc", &profile_size);
        if (profile) {
            MagickRelinquishMemory(profile);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Non-RGB composite ICC conversion is unsupported");
            goto done;
        }
        if (MagickTransformImageColorspace(wand, sRGBColorspace) == MagickFalse) {
            goto fail;
        }
    }
    gboolean alpha = MagickGetImageAlphaChannel(wand) != MagickFalse;
    int bands = alpha ? 4 : 3;
    gboolean wide = !is_bitmap(format) && depth > 8;
    size_t length = width * height * bands * (wide ? 2 : 1);
    pixels = g_try_malloc(length);
    if (!pixels) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE, "Raster allocation failed");
        goto done;
    }
    if (MagickExportImagePixels(wand, 0, 0, width, height, alpha ? "RGBA" : "RGB",
                                wide ? ShortPixel : CharPixel, pixels) == MagickFalse) {
        goto fail;
    }
    memory = vips_image_new_from_memory(pixels, length,
        (int)width, (int)height, bands, wide ? VIPS_FORMAT_USHORT : VIPS_FORMAT_UCHAR);
    if (memory) {
        g_object_set_data_full(G_OBJECT(memory), "raster-pixels", g_steal_pointer(&pixels), g_free);
    }
    if (!memory || vips_copy(memory, &output, "interpretation",
                              wide ? VIPS_INTERPRETATION_RGB16 : VIPS_INTERPRETATION_sRGB, NULL)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        vips_error_clear();
        g_clear_object(&output);
        goto done;
    }
    vips_image_set_string(output, "vips-loader", "raster-native");
    vips_image_set_int(output, "n-pages", (int)pages);
    vips_image_set_int(output, "majoris-image-bit-depth", is_bitmap(format) ? 1 : wide ? 16 : 8);
    // Preserve an RGB ICC profile when supplied. QOI has only a transfer flag.
    size_t profile_length = 0;
    unsigned char *profile = MagickGetImageProfile(wand, "icc", &profile_length);
    gboolean has_profile = profile != NULL;
    if (profile) {
        cmsHPROFILE icc = profile_length > 0 && profile_length <= 16 * 1024 * 1024 ?
            cmsOpenProfileFromMem(profile, (cmsUInt32Number)profile_length) : NULL;
        gboolean valid = icc && cmsGetColorSpace(icc) == cmsSigRgbData;
        if (icc) {
            cmsCloseProfile(icc);
        }
        if (valid) {
            vips_image_set_blob_copy(output, VIPS_META_ICC_NAME, profile, profile_length);
        }
        MagickRelinquishMemory(profile);
        if (!valid) {
            g_clear_object(&output);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Unsupported or invalid raster ICC profile");
            goto done;
        }
    }
    if (color_space == RGBColorspace && !has_profile && strcmp(format, "qoi")) {
        vips_image_set_int(output, "majoris-image-transfer", 8);
        vips_image_set_int(output, "majoris-image-primaries", 1);
        vips_image_set_int(output, "majoris-image-hdr", 0);
    }
    if (!strcmp(format, "qoi")) {
        unsigned char header[14];
        FILE *file = fopen(path, "rb");
        gboolean valid = file && fread(header, 1, sizeof(header), file) == sizeof(header) &&
                         (header[12] == 3 || header[12] == 4) && header[13] <= 1;
        if (file) {
            fclose(file);
        }
        if (!valid) {
            g_clear_object(&output);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid QOI color flag");
            goto done;
        }
        if (header[13] == 1) {
            vips_image_set_int(output, "majoris-image-transfer", 8);
            vips_image_set_int(output, "majoris-image-primaries", 1);
            vips_image_set_int(output, "majoris-image-hdr", 0);
        }
    }
    goto done;
fail:
    raster_error(wand, error);
done:
    DestroyMagickWand(wand);
    return output;
}

/** Encodes normalized SDR pixels using an explicit still raster coder. */
gboolean image_codec_raster_write(VipsImage *image, const char *path, const char *format,
                                   GError **error)
{
    if (!image_codec_raster_available(format)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Required raster codec is unavailable");
        return FALSE;
    }
    if (!strcmp(format, "farbfeld")) {
        return write_farbfeld(image, path, error);
    }
    gboolean wide = image->BandFmt == VIPS_FORMAT_USHORT;
    gboolean allows_wide = !strcmp(format, "pam") || !strcmp(format, "pam-grayscale") ||
        !strcmp(format, "pam-grayscale-alpha") || is_adobe(format);
    if (!valid_geometry(image->Xsize, image->Ysize) ||
        (image->BandFmt != VIPS_FORMAT_UCHAR && !(wide && allows_wide)) ||
        (image->Bands != 3 && image->Bands != 4) ||
        ((!strcmp(format, "ico") || !strcmp(format, "ico-dib") ||
          (indexed_depth(format) && !strncmp(format, "ico", 3))) &&
         (image->Xsize > 256 || image->Ysize > 256)) ||
        (!strcmp(format, "icns") && (image->Xsize != image->Ysize ||
         image->Xsize < 16 || image->Xsize > 1024 ||
         (image->Xsize != 48 && (image->Xsize & (image->Xsize - 1))))) ||
        (!strncmp(format, "tga", 3) && (image->Xsize > 65535 || image->Ysize > 65535)) ||
        (!strcmp(format, "pcx") && (image->Xsize > 65534 || image->Ysize > 65535)) ||
        (!strncmp(format, "psd", 3) && (image->Xsize > 30000 || image->Ysize > 30000)) ||
        (!strncmp(format, "psb", 3) && (image->Xsize > 300000 || image->Ysize > 300000))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "Raster output exceeds format dimensions or sample limits");
        return FALSE;
    }
    size_t length = 0;
    g_autofree void *pixels = vips_image_write_to_memory(image, &length);
    if (!pixels || length != (size_t)image->Xsize * image->Ysize * image->Bands * (wide ? 2 : 1)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Cannot materialize raster");
        return FALSE;
    }
    // A generated layer record is necessary to identify merged transparency.
    // Preserve the existing opaque flattened encoding when all alpha is opaque.
    gboolean adobe_alpha = FALSE;
    if (is_adobe(format) && image->Bands == 4) {
        size_t samples = length / (wide ? 2 : 1);
        for (size_t index = 3; index < samples; index += 4) {
            if (wide ? ((const uint16_t *)pixels)[index] != UINT16_MAX :
                       ((const uint8_t *)pixels)[index] != UINT8_MAX) {
                adobe_alpha = TRUE;
                break;
            }
        }
    }
    if (!strcmp(format, "dds-bc1") && image->Bands == 4) {
        const uint8_t *samples = pixels;
        for (size_t index = 3; index < length; index += 4) {
            if (samples[index] != UINT8_MAX) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                    "BC1 DDS requires an opaque composite");
                return FALSE;
            }
        }
    }
    if (is_texture(format)) {
        g_autofree uint8_t *rgba = NULL;
        const uint8_t *samples = pixels;
        if (image->Bands == 3) {
            rgba = g_try_malloc((size_t)image->Xsize * image->Ysize * 4);
            if (!rgba) {
                g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                    "Cannot allocate RGBA texture samples");
                return FALSE;
            }
            for (size_t index = 0; index < length / 3; index++) {
                memcpy(rgba + 4 * index, samples + 3 * index, 3);
                rgba[4 * index + 3] = 255;
            }
            samples = rgba;
        }
        if (image_basis_available(format) ? image_basis_write(path, format, image->Xsize,
                image->Ysize, samples) : image_texture_write(path, format, image->Xsize,
                image->Ysize, samples)) {
            return TRUE;
        }
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot encode requested texture layout");
        return FALSE;
    }
    MagickWand *wand = NewMagickWand();
    gboolean success = FALSE;
    g_autofree char *target = g_strdup_printf("%s:%s", raster_coder(format), path);
    if (MagickConstituteImage(wand, image->Xsize, image->Ysize,
                              image->Bands == 4 ? "RGBA" : "RGB",
                              wide ? ShortPixel : CharPixel, pixels) == MagickFalse ||
        MagickSetImageColorspace(wand, sRGBColorspace) == MagickFalse ||
        MagickSetImageDepth(wand, wide ? 16 : 8) == MagickFalse ||
        MagickSetImageFormat(wand, raster_coder(format)) == MagickFalse ||
        MagickStripImage(wand) == MagickFalse) {
        goto done;
    }
    const char *dds_compression = !strcmp(format, "dds") ? "none" :
        !strcmp(format, "dds-bc1") ? "dxt1" : !strcmp(format, "dds-bc2") ? "dxt3" :
        !strcmp(format, "dds-bc3") ? "dxt5" : NULL;
    if (dds_compression && !image_raster_configure_dds(wand, dds_compression)) {
        goto done;
    }
    if (is_bitmap(format) &&
        (MagickSetImageType(wand, BilevelType) == MagickFalse ||
         MagickSetImageDepth(wand, 1) == MagickFalse)) {
        goto done;
    }
    // Keep the explicit precision for portable and flattened document output.
    if (!strcmp(format, "pam") &&
        MagickSetImageType(wand, image->Bands == 4 ? TrueColorAlphaType : TrueColorType) ==
            MagickFalse) {
        goto done;
    }
    if (is_adobe(format) && !image_raster_configure_adobe(wand, adobe_alpha,
                                                        g_str_has_suffix(format, "-zip"))) {
        goto done;
    }
    // Select true-color TGA rather than allowing automatic palette quantization.
    if (!strncmp(format, "tga-", 4) &&
        MagickSetImageType(wand, image->Bands == 4 ? TrueColorAlphaType : TrueColorType) == MagickFalse) {
        goto done;
    }
    // Apply ordinary compression to the wand and every generated flattened record.
    if (!strncmp(format, "tga-", 4) || (is_adobe(format) && strlen(format) > 3)) {
        CompressionType compression = !strcmp(format + 4, "none") ? NoCompression :
            !strcmp(format + 4, "rle") ? RLECompression : ZipCompression;
        if (MagickSetCompression(wand, compression) == MagickFalse) {
            goto done;
        }
        MagickResetIterator(wand);
        while (MagickNextImage(wand) != MagickFalse) {
            if (MagickSetImageCompression(wand, compression) == MagickFalse) {
                goto done;
            }
        }
        if (MagickSetIteratorIndex(wand, 0) == MagickFalse) {
            goto done;
        }
    }
    if (!strcmp(format, "dds-bc2")) {
        success = image_raster_write_dds_bc2(wand, path);
    } else if (indexed_depth(format)) {
        success = image_raster_write_indexed(wand, path, indexed_depth(format),
                                             !strncmp(format, "ico", 3));
    } else if (!strcmp(format, "bmp-rle4") || !strcmp(format, "bmp-rle8")) {
        success = image_raster_write_bmp_rle(wand, path, format[7] == '4' ? 4 : 8);
    } else if (!strcmp(format, "bmp-rgb565")) {
        success = image_raster_write_bmp_rgb565(wand, path);
    } else if (!strcmp(format, "bmp-rgb555")) {
        success = image_raster_write_bmp_rgb555(wand, path);
    } else if (!strcmp(format, "bmp-bgra")) {
        success = image_raster_write_bmp_bgra(wand, path);
    } else if (!strcmp(format, "pam-grayscale") || !strcmp(format, "pam-grayscale-alpha")) {
        success = image_raster_write_pam_gray(wand, path, wide ? 16 : 8,
                                               !strcmp(format, "pam-grayscale-alpha"));
    } else if (!strcmp(format, "ico-dib")) {
        success = image_raster_write_ico_dib(wand, path);
    } else if (!strcmp(format, "icns-jp2")) {
        success = image_icon_write_jp2(wand, path);
    } else if (!strcmp(format, "icns-indexed4") || !strcmp(format, "icns-indexed8")) {
        success = image_icon_write_indexed(wand, path, format[12] == '4' ? 4 : 8);
    } else if (!strcmp(format, "icns-mono")) {
        success = image_icon_write_monochrome(wand, path);
    } else if (!strcmp(format, "icns")) {
        success = image_icon_write(wand, path);
    } else {
        success = MagickWriteImage(wand, target) != MagickFalse;
    }
    if (success && !verify_raster_compression(path, format)) {
        g_unlink(path);
        success = FALSE;
    }
    if (success && dds_compression && strcmp(dds_compression, "none") &&
        !image_raster_verify_dds(path, image->Xsize, image->Ysize, dds_compression)) {
        g_unlink(path);
        success = FALSE;
    }
done:
    if (!success) {
        raster_error(wand, error);
    }
    DestroyMagickWand(wand);
    return success;
}
