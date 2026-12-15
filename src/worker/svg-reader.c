#include "decode-private.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <cairo.h>
#include <librsvg/rsvg.h>
#include <zlib.h>

/** Inflates one complete gzip member within the existing encoded-input budget. */
static int
svg_inflate(const uint8_t *data, size_t size, uint8_t **output, size_t *length)
{
    *output = malloc(MAX_ENCODED_BYTES + 1U);
    if (!*output) {
        return STATUS_LIMIT;
    }
    z_stream stream = {0};
    stream.next_in = (Bytef *)data;
    stream.avail_in = (uInt)size;
    stream.next_out = *output;
    stream.avail_out = MAX_ENCODED_BYTES + 1U;
    if (inflateInit2(&stream, 15 + 16) != Z_OK) {
        return STATUS_INVALID;
    }
    int result = inflate(&stream, Z_FINISH);
    *length = stream.total_out;
    int status = *length > MAX_ENCODED_BYTES || !stream.avail_out ? STATUS_LIMIT :
        result == Z_STREAM_END && stream.avail_in == 0 ? 0 : STATUS_INVALID;
    inflateEnd(&stream);
    return status;
}

/** Converts an absolute SVG length to CSS pixels at the viewing DPI. */
static int
svg_absolute_length(RsvgLength length, double *pixels)
{
    double scale;
    switch (length.unit) {
        case RSVG_UNIT_PX:
            scale = 1;
            break;
        case RSVG_UNIT_IN:
            scale = 96;
            break;
        case RSVG_UNIT_CM:
            scale = 96 / 2.54;
            break;
        case RSVG_UNIT_MM:
            scale = 96 / 25.4;
            break;
        case RSVG_UNIT_PT:
            scale = 96 / 72.0;
            break;
        case RSVG_UNIT_PC:
            scale = 16;
            break;
        default:
            return 0;
    }
    *pixels = length.length * scale;
    return 1;
}

/** Resolves an SVG's intrinsic viewport, using the viewBox for relative dimensions. */
static int
svg_viewport(RsvgHandle *handle, uint32_t *width, uint32_t *height)
{
    double w, h;
    if (!rsvg_handle_get_intrinsic_size_in_pixels(handle, &w, &h)) {
        gboolean has_width, has_height, has_box;
        RsvgLength intrinsic_width, intrinsic_height;
        RsvgRectangle box;
        rsvg_handle_get_intrinsic_dimensions(handle, &has_width, &intrinsic_width,
            &has_height, &intrinsic_height, &has_box, &box);
        w = has_box ? box.width : 300;
        h = has_box ? box.height : 150;
        double absolute_width, absolute_height;
        int fixed_width = has_width && svg_absolute_length(intrinsic_width, &absolute_width);
        int fixed_height = has_height && svg_absolute_length(intrinsic_height, &absolute_height);
        if (fixed_width) {
            if (has_box && box.width > 0) {
                h *= absolute_width / box.width;
            }
            w = absolute_width;
        }
        if (fixed_height) {
            if (has_box && box.height > 0 && !fixed_width) {
                w *= absolute_height / box.height;
            }
            h = absolute_height;
        }
    }
    if (!isfinite(w) || !isfinite(h) || w <= 0 || h <= 0) {
        return STATUS_INVALID;
    }
    if (w > MAX_DIMENSION || h > MAX_DIMENSION) {
        return STATUS_LIMIT;
    }
    *width = (uint32_t)ceil(w);
    *height = (uint32_t)ceil(h);
    return check_dimensions(*width, *height);
}

/** Renders an isolated static SVG/SVGZ document at intrinsic or requested bounded resolution. */
int
decode_svg(const uint8_t *data, size_t size, Image *image, int compressed,
           uint32_t render_width, uint32_t render_height)
{
    uint8_t *expanded = NULL;
    int status = 0;
    if (compressed) {
        status = svg_inflate(data, size, &expanded, &size);
        if (status) {
            free(expanded);
            return status;
        }
        data = expanded;
        if (size >= 2 && data[0] == 0x1f && data[1] == 0x8b) {
            free(expanded);
            return STATUS_INVALID;
        }
    }
    // No base URI: librsvg disallows external file/network references. No unlimited parser flag.
    RsvgHandle *handle = rsvg_handle_new_from_data(data, size, NULL);
    free(expanded);
    if (!handle) {
        return STATUS_INVALID;
    }
    rsvg_handle_set_dpi(handle, 96);
    uint32_t intrinsic_width = 0, intrinsic_height = 0;
    status = svg_viewport(handle, &intrinsic_width, &intrinsic_height);
    uint32_t width = render_width ? render_width : intrinsic_width;
    uint32_t height = render_height ? render_height : intrinsic_height;
    if (!status) {
        status = allocate_image(image, width, height, 8, 8, 0);
    }
    if (status) {
        g_object_unref(handle);
        return status;
    }
    cairo_surface_t *surface = cairo_image_surface_create_for_data(image->pixels,
        CAIRO_FORMAT_ARGB32, (int)width, (int)height, (int)width * 4);
    cairo_t *context = cairo_create(surface);
    // Preserve the intrinsic CSS viewport; only the raster sampling density changes.
    cairo_scale(context, (double)width / intrinsic_width, (double)height / intrinsic_height);
    RsvgRectangle viewport = {0, 0, intrinsic_width, intrinsic_height};
    if (cairo_status(context) != CAIRO_STATUS_SUCCESS ||
        !rsvg_handle_render_document(handle, context, &viewport, NULL) ||
        cairo_status(context) != CAIRO_STATUS_SUCCESS) {
        status = STATUS_INVALID;
    }
    cairo_destroy(context);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);
    g_object_unref(handle);
    if (status) {
        return status;
    }
    // Cairo uses native-endian premultiplied ARGB32; the wire uses straight RGBA8.
    for (size_t i = 0; i < (size_t)width * height; i++) {
        uint32_t value;
        memcpy(&value, image->pixels + i * 4, 4);
        unsigned int alpha = value >> 24;
        image->alpha |= alpha != 255;
        for (unsigned int c = 0; c < 3; c++) {
            unsigned int sample = (value >> (16 - c * 8)) & 255;
            unsigned int straight = alpha ? (sample * 255 + alpha / 2) / alpha : 0;
            image->pixels[i * 4 + c] = straight > 255 ? 255 : straight;
        }
        image->pixels[i * 4 + 3] = alpha;
    }
    return 0;
}
