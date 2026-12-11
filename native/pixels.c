#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <glib/gstdio.h>

#include "bridge.h"
#include "pixel-transport-limits.h"

/** Owns one output row buffer and error state for bounded MIF1 writes and raster strip sets. */
typedef struct {
    FILE *file;
    float *row;
    gsize row_bytes;
    int bands;
    int write_errno;
    const char *write_operation;
    const char *path;
    int width;
    int height;
    int strip_height;
    int rows_written;
    gboolean striped;
} PixelOutput;

/** Converts a failed filesystem pixel write into the expected GIO error. */
static void set_pixel_file_error(GError **error, const char *operation, int saved_errno)
{
    g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "Cannot %s decoded pixels: %s",
                operation, g_strerror(saved_errno));
}

/** Opens the next private strip and writes its exact MIF1 geometry. */
static gboolean open_pixel_strip(PixelOutput *output)
{
    g_autofree char *name = output->striped ?
        g_strdup_printf("%s.%d", output->path, output->rows_written / output->strip_height) :
        g_strdup(output->path);
    output->file = g_fopen(name, "wb");
    if (!output->file) {
        output->write_errno = errno ? errno : EIO;
        output->write_operation = "open output for";
        return FALSE;
    }
    guint32 dimensions[] = {GUINT32_TO_BE(output->width),
        GUINT32_TO_BE(MIN(output->strip_height, output->height - output->rows_written))};
    if (fwrite("MIF1", 1, 4, output->file) != 4 ||
        fwrite(dimensions, sizeof dimensions, 1, output->file) != 1) {
        output->write_errno = errno ? errno : EIO;
        output->write_operation = "write header for";
        return FALSE;
    }
    return TRUE;
}

/** Closes the active strip, reporting delayed filesystem write failures. */
static gboolean close_pixel_strip(PixelOutput *output)
{
    if (!output->file) {
        return TRUE;
    }
    FILE *file = output->file;
    output->file = NULL;
    if (fclose(file) != 0) {
        output->write_errno = errno ? errno : EIO;
        output->write_operation = "close output for";
        return FALSE;
    }
    return TRUE;
}

/** Writes a bounded libvips pixel strip without retaining an entire decoded image. */
static int write_pixel_strip(VipsRegion *region, VipsRect *area, void *data)
{
    PixelOutput *output = data;
    float *row = output->row;
    int bands = output->bands;
    if (area->left != 0 || area->width != output->width || area->top != output->rows_written ||
        VIPS_RECT_BOTTOM(area) > output->height) {
        output->write_errno = EIO;
        output->write_operation = "write";
        return -1;
    }
    for (int y = area->top; y < VIPS_RECT_BOTTOM(area); y++) {
        if (!output->file && !open_pixel_strip(output)) {
            return -1;
        }
        const float *in = (const float *)VIPS_REGION_ADDR(region, area->left, y);
        for (int x = 0; x < area->width; x++, in += bands) {
            for (int c = 0; c < 3; c++) {
                row[4 * x + c] = isfinite(in[c]) ? in[c] : 0;
            }
            row[4 * x + 3] = bands == 4 && isfinite(in[3]) ? CLAMP(in[3], 0, 1) : 1;
        }
        if (fwrite(row, 1, output->row_bytes, output->file) != output->row_bytes) {
            output->write_errno = errno ? errno : EIO;
            output->write_operation = "write";
            return -1;
        }
        output->rows_written++;
        if ((output->rows_written % output->strip_height == 0 ||
             output->rows_written == output->height) && !close_pixel_strip(output)) {
            return -1;
        }
    }
    return 0;
}

/** Evaluates a canonical image once into one preview or a bounded set of strip files. */
static gboolean write_pixel_transport(VipsImage *image, const char *path, gboolean striped,
                                      GError **error)
{
    int width = vips_image_get_width(image);
    int height = vips_image_get_height(image);
    int bands = vips_image_get_bands(image);
    gboolean ok = FALSE;

    if (width < 1 || height < 1 || width > 16384 || height > 16384 ||
        (guint64)width * height > (striped ? IMAGE_STAGED_PIXEL_LIMIT : IMAGE_PREVIEW_PIXEL_LIMIT) ||
        (bands != 3 && bands != 4) ||
        vips_image_get_format(image) != VIPS_FORMAT_FLOAT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid linear image geometry or layout");
        return FALSE;
    }

    // The width limit bounds the converted row to 256 KiB.
    gsize row_bytes = (gsize)width * 4 * sizeof(float);
    g_autofree float *row = g_try_malloc(row_bytes);
    if (!row) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Cannot allocate decoded pixel row");
        return FALSE;
    }
    PixelOutput output = {.row = row, .row_bytes = row_bytes, .bands = bands,
        .path = path, .width = width, .height = height,
        .strip_height = striped ? MIN(4096, (int)(IMAGE_IMPORT_STRIP_BYTES / row_bytes)) : height,
        .striped = striped};
    if (!open_pixel_strip(&output)) {
        set_pixel_file_error(error, output.write_operation, output.write_errno);
        goto done;
    }
    // The sink evaluates on libvips workers and delivers full-width strips in order,
    // one callback at a time. The region belongs to libvips for the duration of the call.
    if (vips_sink_disc(image, write_pixel_strip, &output)) {
        if (output.write_errno) {
            set_pixel_file_error(error, output.write_operation, output.write_errno);
        } else {
            g_set_error(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                        "Cannot prepare decoded pixel rows: %s", vips_error_buffer());
            vips_error_clear();
        }
        goto done;
    }
    if (output.rows_written != height) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Decoder did not produce every pixel row");
        goto done;
    }
    ok = TRUE;
done:
    if (!close_pixel_strip(&output) && ok) {
        set_pixel_file_error(error, "close output for", output.write_errno);
        ok = FALSE;
    }
    return ok;
}

/** Writes a validated canonical preview with the unchanged MIF1 geometry budget. */
gboolean image_codec_write_pixels(VipsImage *image, const char *path, GError **error)
{
    return write_pixel_transport(image, path, FALSE, error);
}

/** Writes sequential bounded MIF1 strips without retaining the full canonical image. */
gboolean image_codec_write_pixel_strips(VipsImage *image, const char *path, GError **error)
{
    return write_pixel_transport(image, path, TRUE, error);
}

/** Validates the private transport before mapping only the bounded regular file. */
static VipsImage *read_pixel_transport(const char *path, gboolean staged, GError **error)
{
    GStatBuf info;
    guint64 limit = staged ? IMAGE_STAGED_BYTE_LIMIT : 268435468;
    if (g_stat(path, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 12 ||
        (guint64)info.st_size > limit) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid pixel transport file size or type");
        return NULL;
    }
    GMappedFile *mapping = g_mapped_file_new(path, FALSE, error);
    if (!mapping) {
        return NULL;
    }
    gsize length = g_mapped_file_get_length(mapping);
    const char *data = g_mapped_file_get_contents(mapping);
    guint32 dimensions[2] = {0};
    if (length >= 12 && memcmp(data, staged ? "MIF2" : "MIF1", 4) == 0) {
        memcpy(dimensions, data + 4, 8);
    }
    guint32 width = GUINT32_FROM_BE(dimensions[0]), height = GUINT32_FROM_BE(dimensions[1]);
    guint32 edge_limit = staged ? IMAGE_STAGED_EDGE_LIMIT : IMAGE_PREVIEW_EDGE_LIMIT;
    if (!width || !height || width > edge_limit || height > edge_limit ||
        (guint64)width * height > (staged ? IMAGE_STAGED_PIXEL_LIMIT : IMAGE_PREVIEW_PIXEL_LIMIT) ||
        length > limit || length != 12 + (guint64)width * height * 16) {
        g_mapped_file_unref(mapping);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid linear RGBA input buffer");
        return NULL;
    }
    VipsImage *image =
        vips_image_new_from_memory(data + 12, length - 12, width, height, 4, VIPS_FORMAT_FLOAT);
    if (!image) {
        g_mapped_file_unref(mapping);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(image), "frame-mapping", mapping,
                           (GDestroyNotify)g_mapped_file_unref);
    image->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(image, "majoris-image-working-linear", 1);
    return image;
}

/** Maps the original preview transport with its unchanged allocation budget. */
VipsImage *image_codec_read_pixels(const char *path, GError **error)
{
    return read_pixel_transport(path, FALSE, error);
}

/** Maps export-only row storage; libvips evaluates the mapped samples on demand. */
VipsImage *image_codec_read_staged_pixels(const char *path, GError **error)
{
    return read_pixel_transport(path, TRUE, error);
}
