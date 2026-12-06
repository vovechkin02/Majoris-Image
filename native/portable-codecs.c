#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "bridge.h"

/** Checks the explicit libvips reader and writer for portable image formats. */
gboolean image_codec_portable_available(const char *format)
{
    gboolean radiance = !strcmp(format, "hdr");
    if (!radiance && strcmp(format, "pbm") && strcmp(format, "pgm") &&
        strcmp(format, "ppm") && strcmp(format, "pfm") && strcmp(format, "pfm-gray")) {
        return FALSE;
    }
    return vips_type_find("VipsOperation", radiance ? "radload" : "ppmload") &&
           vips_type_find("VipsOperation", radiance ? "radsave" : "ppmsave");
}

/** Writes a portable bitmap or linear-light HDR image using an explicit saver. */
gboolean image_codec_portable_write(VipsImage *image, const char *path, const char *format,
                                     GError **error)
{
    if (!image_codec_portable_available(format)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "Required portable codec is unavailable");
        return FALSE;
    }
    g_autoptr(VipsImage) gray = NULL;
    int result = -1;
    if (!strcmp(format, "pfm-gray")) {
        // PFM stores bottom-up float rows and a signed endian/scale marker.
        if (image->Bands != 3 || image->BandFmt != VIPS_FORMAT_FLOAT ||
            image->Xsize < 1 || image->Ysize < 1 || image->Xsize > 1000000) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid grayscale PFM raster");
            return FALSE;
        }
        FILE *file = fopen(path, "wb");
        VipsRegion *region = vips_region_new(image);
        gboolean ok = file && region && fprintf(file, "Pf\n%d %d\n-1.0\n", image->Xsize, image->Ysize) > 0;
        for (int y = image->Ysize - 1; ok && y >= 0; y--) {
            VipsRect rect = {0, y, image->Xsize, 1};
            ok = vips_region_prepare(region, &rect) == 0;
            if (!ok) {
                break;
            }
            const float *row = (const float *)VIPS_REGION_ADDR(region, 0, y);
            for (int x = 0; ok && x < image->Xsize; x++) {
                const float *sample = row + (size_t)x * 3;
                uint32_t bits;
                memcpy(&bits, sample, sizeof(bits));
                bits = GUINT32_TO_LE(bits);
                ok = isfinite(sample[0]) && sample[0] == sample[1] && sample[1] == sample[2] &&
                    fwrite(&bits, 1, sizeof(bits), file) == sizeof(bits);
            }
        }
        g_clear_object(&region);
        if (file) {
            ok = fclose(file) == 0 && ok;
        }
        if (!ok) {
            remove(path);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "PFM grayscale requires finite neutral RGB samples");
        }
        return ok;
    }
    if (!strcmp(format, "hdr") || !strcmp(format, "pfm")) {
        double minimum, maximum;
        if (image->Bands != 3 || image->BandFmt != VIPS_FORMAT_FLOAT ||
            vips_min(image, &minimum, NULL) || vips_max(image, &maximum, NULL) ||
            !isfinite(minimum) || !isfinite(maximum) ||
            (!strcmp(format, "hdr") && (minimum < 0 || maximum > 1.0e38))) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Invalid samples for portable HDR encoding");
            return FALSE;
        }
        result = !strcmp(format, "hdr") ? vips_radsave(image, path, NULL) :
            vips_ppmsave(image, path, "format", VIPS_FOREIGN_PPM_FORMAT_PFM, NULL);
    } else if (!strcmp(format, "pbm") || !strcmp(format, "pgm")) {
        gboolean wide = image->BandFmt == VIPS_FORMAT_USHORT;
        if (!vips_colourspace(image, &gray,
                              wide ? VIPS_INTERPRETATION_GREY16 : VIPS_INTERPRETATION_B_W, NULL)) {
            result = !strcmp(format, "pbm") ?
                vips_ppmsave(gray, path, "format", VIPS_FOREIGN_PPM_FORMAT_PBM,
                             "bitdepth", 1, NULL) :
                vips_ppmsave(gray, path, "format", VIPS_FOREIGN_PPM_FORMAT_PGM, NULL);
        }
    } else {
        result = vips_ppmsave(image, path, "format", VIPS_FOREIGN_PPM_FORMAT_PPM, NULL);
    }
    if (result) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        vips_error_clear();
    }
    return result == 0;
}

/** Unpacks Radiance RGBE samples before image geometry and color processing. */
VipsImage *image_codec_radiance_unpack(VipsImage *image, GError **error)
{
    VipsImage *output = NULL;
    if (vips_rad2float(image, &output, NULL)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        vips_error_clear();
        return NULL;
    }
    if (output->Type == VIPS_INTERPRETATION_XYZ) {
        VipsImage *rgb = NULL;
        if (vips_colourspace(output, &rgb, VIPS_INTERPRETATION_scRGB, NULL)) {
            g_object_unref(output);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
            vips_error_clear();
            return NULL;
        }
        g_object_unref(output);
        output = rgb;
    }
    output->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(output, "majoris-image-hdr", 1);
    return output;
}

/** Normalizes one- or three-channel PFM data without applying an SDR transfer curve. */
VipsImage *image_codec_floatmap_normalize(VipsImage *image, GError **error)
{
    g_autoptr(VipsImage) rgb = NULL;
    VipsImage *output = NULL;
    if (image->BandFmt == VIPS_FORMAT_FLOAT) {
        if (image->Bands == 1) {
            VipsImage *bands[] = {image, image, image};
            if (vips_bandjoin(bands, &rgb, 3, NULL)) {
                rgb = NULL;
            }
        } else if (image->Bands == 3) {
            rgb = g_object_ref(image);
        }
    }
    if (!rgb || vips_copy(rgb, &output, "interpretation", VIPS_INTERPRETATION_scRGB, NULL)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Invalid PFM sample layout");
        return NULL;
    }
    vips_image_set_int(output, "majoris-image-hdr", 1);
    return output;
}
