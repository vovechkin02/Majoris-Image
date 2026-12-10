#define _POSIX_C_SOURCE 200809L
#include "binary-fields.h"
#include "png-gain-map.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include <glib.h>

#include <png.h>
#include <zlib.h>

#include "gain-map.h"
#include "hdr-icc-matrix.h"
#include "hdr-icc-pair.h"
#include "hdr-icc-transform.h"
#include "hdr-transfer.h"

#define PNG_GAIN_MAX_BYTES (128u * 1024u * 1024u)
#define PNG_GAIN_MAX_PIXELS (16u * 1024u * 1024u)
#define PNG_GAIN_MAX_EDGE 32768u
#define PNG_GAIN_MAX_ICC (16u * 1024u * 1024u)
#define PNG_GAIN_MAX_CHUNKS 65536u

static const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};

/** Borrows the two carrier payloads and explicit color signaling. */
typedef struct {
    const uint8_t *metadata;
    size_t metadata_size;
    const uint8_t *map;
    size_t map_size;
    bool animated;
    bool cicp;
    bool srgb;
    bool icc;
    bool chromaticities;
    uint8_t color[4];
    double xy[8];
} Carrier;

/** Owns a decoded PNG raster and an optional matrix-shaper profile. */
typedef struct {
    uint32_t width;
    uint32_t height;
    unsigned bands;
    unsigned depth;
    uint8_t *pixels;
    uint8_t *icc;
    size_t icc_size;
    png_bytep *rows;
    const uint8_t *input;
    size_t remaining;
    bool gamma_present;
    double gamma;
} Raster;

/** Holds an RGB math-space transform and three borrowed ICC transfer curves. */
typedef struct {
    double matrix[3][3];
    int primaries;
    int transfer;
    double gamma;
    const uint8_t *curve[3];
    size_t curve_size[3];
} ColorSpace;

/** Detects carrier markers without allocating ordinary PNG payloads. */
static int probe(FILE *file)
{
    uint8_t header[8];
    if (fread(header, 1, 8, file) != 8 || memcmp(header, signature, 8)) {
        return 0;
    }
    for (unsigned i = 0; i < PNG_GAIN_MAX_CHUNKS; i++) {
        if (fread(header, 1, 8, file) != 8) {
            return 0;
        }
        if (!memcmp(header + 4, "gmAP", 4) || !memcmp(header + 4, "gdAT", 4)) {
            return 1;
        }
        if (!memcmp(header + 4, "IEND", 4)) {
            return 0;
        }
        if (fseeko(file, (off_t)image_read_be32(header) + 4, SEEK_CUR)) {
            return 0;
        }
    }
    return 0;
}

/** Validates complete PNG chunk framing, CRCs, unique carrier chunks and IEND. */
static bool scan(const uint8_t *bytes, size_t size, Carrier *carrier)
{
    if (!bytes || size < 33 || size > PNG_GAIN_MAX_BYTES || memcmp(bytes, signature, 8)) {
        return false;
    }
    memset(carrier, 0, sizeof(*carrier));
    size_t offset = 8;
    bool idat = false;
    for (unsigned i = 0; i < PNG_GAIN_MAX_CHUNKS && size - offset >= 12; i++) {
        size_t length = image_read_be32(bytes + offset);
        const uint8_t *type = bytes + offset + 4;
        const uint8_t *data = type + 4;
        if (length > size - offset - 12 ||
            (i == 0 && (length != 13 || memcmp(type, "IHDR", 4))) ||
            (i != 0 && !memcmp(type, "IHDR", 4)) ||
            crc32(crc32(0, type, 4), data, (uInt)length) != image_read_be32(data + length)) {
            return false;
        }
        offset += length + 12;
        if (!memcmp(type, "gmAP", 4)) {
            if (carrier->metadata || length < 4 || length > 141) {
                return false;
            }
            carrier->metadata = data;
            carrier->metadata_size = length;
        } else if (!memcmp(type, "gdAT", 4)) {
            if (carrier->map || length < 33) {
                return false;
            }
            carrier->map = data;
            carrier->map_size = length;
        } else if (!memcmp(type, "cICP", 4)) {
            if (carrier->cicp || length != 4 || idat) {
                return false;
            }
            memcpy(carrier->color, data, 4);
            carrier->cicp = true;
        } else if (!memcmp(type, "sRGB", 4)) {
            if (carrier->srgb || length != 1 || data[0] > 3 || idat) {
                return false;
            }
            carrier->srgb = true;
        } else if (!memcmp(type, "iCCP", 4)) {
            if (carrier->icc || idat) {
                return false;
            }
            carrier->icc = true;
        } else if (!memcmp(type, "cHRM", 4)) {
            if (carrier->chromaticities || length != 32 || idat) {
                return false;
            }
            for (unsigned j = 0; j < 8; j++) {
                carrier->xy[j] = image_read_be32(data + 4 * j) / 100000.0;
            }
            carrier->chromaticities = true;
        } else if (!memcmp(type, "acTL", 4)) {
            carrier->animated = true;
        } else if (!memcmp(type, "IDAT", 4)) {
            idat = true;
        } else if (!memcmp(type, "IEND", 4)) {
            return !length && idat && offset == size;
        }
    }
    return false;
}

/** Supplies bounded PNG bytes to libpng without allowing a read past the carrier. */
static void read_png(png_structp png, png_bytep destination, png_size_t count)
{
    Raster *raster = png_get_io_ptr(png);
    if (count > raster->remaining) {
        png_error(png, "Truncated gain-map PNG");
    }
    memcpy(destination, raster->input, count);
    raster->input += count;
    raster->remaining -= count;
}

/** Releases the heap-owned decode state, including longjmp error paths. */
static void clear_raster(Raster *raster)
{
    g_free(raster->rows);
    g_free(raster->pixels);
    g_free(raster->icc);
    memset(raster, 0, sizeof(*raster));
}

/** Decodes raw PNG integer samples with no implicit gamma or ICC conversion. */
static bool decode(const uint8_t *bytes, size_t size, Raster *raster, bool map)
{
    raster->input = bytes;
    raster->remaining = size;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    if (!png || !info) {
        png_destroy_read_struct(&png, &info, NULL);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, NULL);
        clear_raster(raster);
        return false;
    }
    png_set_read_fn(png, raster, read_png);
    png_set_user_limits(png, PNG_GAIN_MAX_EDGE, PNG_GAIN_MAX_EDGE);
    png_set_chunk_malloc_max(png, PNG_GAIN_MAX_ICC);
    png_set_chunk_cache_max(png, 128);
    png_set_crc_action(png, PNG_CRC_ERROR_QUIT, PNG_CRC_ERROR_QUIT);
    png_read_info(png, info);
    raster->width = png_get_image_width(png, info);
    raster->height = png_get_image_height(png, info);
    if (!raster->width || !raster->height ||
        (uint64_t)raster->width * raster->height > PNG_GAIN_MAX_PIXELS) {
        png_error(png, "Gain-map raster exceeds budget");
    }
    png_charp name;
    png_bytep profile;
    png_uint_32 profile_size;
    int method;
    if (png_get_iCCP(png, info, &name, &method, &profile, &profile_size)) {
        if (profile_size < 132 || profile_size > PNG_GAIN_MAX_ICC ||
            !(raster->icc = g_try_malloc(profile_size))) {
            png_error(png, "Invalid gain-map ICC profile");
        }
        memcpy(raster->icc, profile, profile_size);
        raster->icc_size = profile_size;
    }
    raster->gamma_present = png_get_gAMA(png, info, &raster->gamma) != 0;
    png_set_expand(png);
    if (!map) {
        png_set_gray_to_rgb(png);
    } else {
        png_set_strip_alpha(png);
    }
    png_set_interlace_handling(png);
    png_read_update_info(png, info);
    raster->bands = png_get_channels(png, info);
    raster->depth = png_get_bit_depth(png, info);
    size_t stride = (size_t)raster->width * raster->bands * (raster->depth / 8);
    if ((raster->depth != 8 && raster->depth != 16) ||
        (map ? (raster->bands != 1 && raster->bands != 3) :
            (raster->bands != 3 && raster->bands != 4)) ||
        stride != png_get_rowbytes(png, info) ||
        !(raster->pixels = g_try_malloc(stride * raster->height)) ||
        !(raster->rows = g_try_malloc(sizeof(*raster->rows) * raster->height))) {
        png_error(png, "Invalid gain-map sample layout");
    }
    for (uint32_t y = 0; y < raster->height; y++) {
        raster->rows[y] = raster->pixels + y * stride;
    }
    png_read_image(png, raster->rows);
    png_read_end(png, NULL);
    png_destroy_read_struct(&png, &info, NULL);
    return true;
}

/** Extracts matrix-shaper colorants and validates each complete monotonic TRC. */
static bool icc_space(const Raster *raster, ColorSpace *space, bool curves)
{
    ImageHdrIccMatrix matrix;
    const uint8_t *profile = raster->icc;
    size_t size = raster->icc_size;
    if (!image_codec_icc_linear_matrix(profile, size, false, &matrix)) {
        return false;
    }
    memcpy(space->matrix, matrix.rgb, sizeof(space->matrix));
    space->primaries = 2;
    if (!curves) {
        return true;
    }
    const char *names[] = {"rTRC", "gTRC", "bTRC"};
    unsigned count = image_read_be32(profile + 128);
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = profile + 132 + 12 * i;
        size_t offset = image_read_be32(entry + 4), length = image_read_be32(entry + 8);
        for (unsigned c = 0; c < 3; c++) {
            if (!memcmp(entry, names[c], 4)) {
                if (space->curve[c] || offset > size || length > size - offset) {
                    return false;
                }
                space->curve[c] = profile + offset;
                space->curve_size[c] = length;
            }
        }
    }
    for (unsigned c = 0; c < 3; c++) {
        if (!space->curve[c]) {
            return false;
        }
        double previous = -1;
        for (unsigned i = 0; i <= 4096; i++) {
            double value;
            if (!image_icc_curve_value(space->curve[c], space->curve_size[c], i / 4096.0, &value) ||
                value < previous - 1e-7) {
                return false;
            }
            previous = value;
        }
    }
    return true;
}

/** Builds a D65 native RGB matrix from the PNG chromaticity coordinates. */
static bool chromaticity_space(const Carrier *carrier, ColorSpace *space)
{
    if (fabs(carrier->xy[0] - .3127) > .002 || fabs(carrier->xy[1] - .3290) > .002) {
        return false;
    }
    double native[3][3], inverse[3][3], weights[3];
    for (unsigned c = 0; c < 3; c++) {
        double x = carrier->xy[2 + 2 * c], y = carrier->xy[3 + 2 * c];
        if (x < 0 || y <= 0 || x + y > 1) {
            return false;
        }
        native[0][c] = x / y;
        native[1][c] = 1;
        native[2][c] = (1 - x - y) / y;
    }
    double white[] = {carrier->xy[0] / carrier->xy[1], 1,
        (1 - carrier->xy[0] - carrier->xy[1]) / carrier->xy[1]};
    if (!image_codec_hdr_invert_matrix(native, inverse) ||
        !image_codec_hdr_apply_matrix(inverse, white, weights)) {
        return false;
    }
    const double working[3][3] = {{3.24097, -1.53738, -.49861},
        {-.96924, 1.87597, .04156}, {.05563, -.20398, 1.05697}};
    for (unsigned c = 0; c < 3; c++) {
        if (weights[c] <= 0) {
            return false;
        }
        double xyz[] = {native[0][c] * weights[c], native[1][c] * weights[c],
            native[2][c] * weights[c]}, rgb[3];
        if (!image_codec_hdr_apply_matrix(working, xyz, rgb)) {
            return false;
        }
        for (unsigned row = 0; row < 3; row++) {
            space->matrix[row][c] = rgb[row];
        }
    }
    space->primaries = 2;
    return true;
}

/** Selects explicit CICP, matrix ICC, or the ordinary PNG sRGB/gamma contract. */
static bool color_space(const Raster *raster, const Carrier *carrier, ColorSpace *space,
    bool curves)
{
    memset(space, 0, sizeof(*space));
    space->primaries = 1;
    space->transfer = 13;
    if (carrier->cicp) {
        space->primaries = carrier->color[0];
        space->transfer = carrier->color[1];
        return (space->primaries == 1 || space->primaries == 9 || space->primaries == 12) &&
            (space->transfer == 1 || space->transfer == 6 || space->transfer == 8 ||
             space->transfer == 13 || space->transfer == 14 || space->transfer == 15 ||
             space->transfer == 16 || space->transfer == 18) &&
            carrier->color[2] == 0 && carrier->color[3] == 1;
    }
    if (carrier->icc) {
        if (!raster->icc) {
            return false;
        }
        int primaries, transfer;
        int color = image_hdr_icc_profile_color(raster->icc, raster->icc_size,
            &primaries, &transfer);
        if (color < 0) {
            return false;
        }
        if (color == 1 && (transfer == 16 || transfer == 18 || !curves ||
            image_hdr_icc_profile_lut(raster->icc, raster->icc_size) == 1)) {
            space->transfer = transfer;
            space->primaries = primaries;
            if (primaries != 2) {
                return true;
            }
            ImageHdrIccMatrix matrix;
            if (!image_codec_icc_linear_matrix(raster->icc, raster->icc_size, transfer == 18,
                &matrix)) {
                return false;
            }
            memcpy(space->matrix, matrix.rgb, sizeof(space->matrix));
            return true;
        }
        return icc_space(raster, space, curves);
    }
    if (!carrier->srgb && carrier->chromaticities && !chromaticity_space(carrier, space)) {
        return false;
    }
    if (!carrier->srgb && raster->gamma_present) {
        if (raster->gamma < .0625 || raster->gamma > 16) {
            return false;
        }
        space->gamma = 1 / raster->gamma;
    }
    return true;
}

/** Reads one normalized integer sample without applying any display curve. */
static double sample(const Raster *raster, uint32_t x, uint32_t y, unsigned c)
{
    size_t index = ((size_t)y * raster->width + x) * raster->bands + c;
    return raster->depth == 8 ? raster->pixels[index] / 255.0 :
        image_read_be16(raster->pixels + 2 * index) / 65535.0;
}

/** Reconstructs gain at pixel centers with clamped bilinear interpolation. */
static double map_sample(const Raster *map, uint32_t x, uint32_t y,
    uint32_t width, uint32_t height, unsigned c)
{
    double px = fmax(0, fmin(map->width - 1, (x + .5) * map->width / width - .5));
    double py = fmax(0, fmin(map->height - 1, (y + .5) * map->height / height - .5));
    uint32_t x0 = (uint32_t)px, y0 = (uint32_t)py;
    uint32_t x1 = x0 + (x0 + 1 < map->width), y1 = y0 + (y0 + 1 < map->height);
    double dx = px - x0, dy = py - y0;
    return (sample(map, x0, y0, c) * (1 - dx) + sample(map, x1, y0, c) * dx) * (1 - dy) +
        (sample(map, x0, y1, c) * (1 - dx) + sample(map, x1, y1, c) * dx) * dy;
}

/** Decodes the base transfer once, keeping the native RGB math space. */
static bool linearize(const ColorSpace *space, double rgb[3])
{
    for (unsigned c = 0; c < 3; c++) {
        double code = rgb[c];
        if (space->curve[c]) {
            if (!image_icc_curve_value(space->curve[c], space->curve_size[c], code, rgb + c)) {
                return false;
            }
        } else if (space->gamma) {
            rgb[c] = pow(code, space->gamma);
        } else if (space->transfer == 16) {
            rgb[c] = image_codec_pq_to_linear(code) / IMAGE_WORKING_WHITE_NITS;
        } else if (space->transfer == 18) {
            rgb[c] = image_codec_hlg_to_linear(code);
        } else {
            rgb[c] = image_codec_sdr_transfer_decode(code, space->transfer);
        }
        if (!isfinite(rgb[c])) {
            return false;
        }
    }
    if (space->transfer == 18) {
        double scale;
        if (space->primaries == 2) {
            double working[3];
            if (!image_codec_hdr_apply_matrix(space->matrix, rgb, working)) {
                return false;
            }
            scale = image_codec_hlg_display_scale(working, 1);
        } else {
            scale = image_codec_hlg_display_scale(rgb, space->primaries);
        }
        for (unsigned c = 0; c < 3; c++) {
            rgb[c] *= scale;
        }
    }
    return true;
}

/** Converts a supported native math space to extended linear working RGB. */
static bool to_working(const ColorSpace *space, double rgb[3])
{
    return space->primaries == 2 ? image_codec_hdr_apply_matrix(space->matrix, rgb, rgb) :
        image_codec_hdr_convert_primaries(rgb, space->primaries, 1, rgb);
}

/** Converts ICC-coded base pixels once, in bounded CMM batches, before gain arithmetic. */
static bool decode_icc_base(const Raster *base, ImageHdrIccTransform *transform, float *pixels)
{
    enum { BATCH = 128 };
    float codes[BATCH * 4];
    size_t total = (size_t)base->width * base->height;
    for (size_t first = 0; first < total;) {
        size_t count = total - first < BATCH ? total - first : BATCH;
        for (size_t i = 0; i < count; i++) {
            size_t index = first + i;
            for (unsigned c = 0; c < base->bands; c++) {
                codes[i * base->bands + c] = (float)sample(base, index % base->width,
                    index / base->width, c);
            }
        }
        if (!image_hdr_icc_transform_apply(transform, codes, pixels + first * base->bands,
            count, base->bands, 1, 1)) {
            return false;
        }
        first += count;
    }
    return true;
}

/** Reconstructs the HDR rendition and keeps alpha independent of gain. */
static bool reconstruct(const Raster *base, const Carrier *base_carrier, const Raster *map,
    const Carrier *map_carrier, const ImageGainMapMetadata *metadata, ImagePngGainMap *result)
{
    ColorSpace base_space, math_space;
    double inverse[3][3];
    bool base_space_known = color_space(base, base_carrier, &base_space, true);
    ImageHdrIccTransform *transform = NULL;
    if (base_carrier->icc && !base_carrier->cicp) {
        int lut = image_hdr_icc_profile_lut(base->icc, base->icc_size);
        if (lut < 0) {
            return false;
        }
        if (lut > 0) {
            int primaries, transfer;
            int hdr = image_hdr_icc_signaling(base->icc, base->icc_size, &primaries, &transfer);
            transform = hdr == 1 ? image_hdr_icc_transform_new(base->icc, base->icc_size,
                transfer) : hdr == 0 ? image_hdr_icc_transform_new_sdr(base->icc,
                base->icc_size) : NULL;
            if (!transform) {
                return false;
            }
        }
    }
    if (!base_space_known && (!transform || metadata->use_base_color_space)) {
        image_hdr_icc_transform_free(transform);
        return false;
    }
    ImageGainMapMetadata parameters = *metadata;
    if (map->bands == 3 && parameters.channels == 1) {
        parameters.channels = 3;
    }
    math_space = base_space;
    if (!metadata->use_base_color_space) {
        if ((!map->icc && !map_carrier->cicp && !map_carrier->srgb &&
             !map_carrier->chromaticities) ||
            !color_space(map, map_carrier, &math_space, false)) {
            image_hdr_icc_transform_free(transform);
            return false;
        }
    }
    if ((transform || !metadata->use_base_color_space) && math_space.primaries == 2 &&
        !image_codec_hdr_invert_matrix(math_space.matrix, inverse)) {
        image_hdr_icc_transform_free(transform);
        return false;
    }
    size_t count = (size_t)base->width * base->height * base->bands;
    float *pixels = g_try_malloc(count * sizeof(float));
    if (!pixels) {
        image_hdr_icc_transform_free(transform);
        return false;
    }
    bool converted = transform != NULL;
    bool valid = !converted || decode_icc_base(base, transform, pixels);
    image_hdr_icc_transform_free(transform);
    if (!valid) {
        g_free(pixels);
        return false;
    }
    double headroom = fmax(metadata->base_headroom, metadata->alternate_headroom);
    for (uint32_t y = 0; y < base->height; y++) {
        for (uint32_t x = 0; x < base->width; x++) {
            double rgb[3], gain[3], output[3];
            size_t index = ((size_t)y * base->width + x) * base->bands;
            for (unsigned c = 0; c < 3; c++) {
                rgb[c] = converted ? pixels[index + c] : sample(base, x, y, c);
                gain[c] = map_sample(map, x, y, base->width, base->height,
                    map->bands == 1 ? 0 : c);
            }
            bool ok = converted || linearize(&base_space, rgb);
            if (ok && (converted || !metadata->use_base_color_space)) {
                ok = (converted || to_working(&base_space, rgb)) && (math_space.primaries == 2 ?
                    image_codec_hdr_apply_matrix(inverse, rgb, rgb) :
                    image_codec_hdr_convert_primaries(rgb, 1, math_space.primaries, rgb));
                for (unsigned c = 0; c < 3; c++) {
                    if (rgb[c] >= -1e-6 && rgb[c] < 0) {
                        rgb[c] = 0;
                    }
                }
            }
            if (!ok || !image_codec_gain_map_apply(&parameters, rgb, gain, headroom, output) ||
                !to_working(&math_space, output)) {
                g_free(pixels);
                return false;
            }
            for (unsigned c = 0; c < 3; c++) {
                pixels[index + c] = (float)output[c];
            }
            if (base->bands == 4) {
                pixels[index + 3] = (float)sample(base, x, y, 3);
            }
        }
    }
    result->width = base->width;
    result->height = base->height;
    result->bands = base->bands;
    result->depth = base->depth;
    result->min_capacity = exp2(fmin(metadata->base_headroom, metadata->alternate_headroom));
    result->max_capacity = exp2(headroom);
    result->gamma = metadata->gamma[0];
    result->pixels = pixels;
    return true;
}

/** Reads the two explicitly framed PNGs and rejects malformed or recursive carriers. */
int image_png_gain_map_read(const char *path, ImagePngGainMap *result)
{
    if (!path || !result) {
        return -1;
    }
    memset(result, 0, sizeof(*result));
    FILE *file = fopen(path, "rb");
    if (!file) {
        return -1;
    }
    if (!probe(file)) {
        fclose(file);
        return 0;
    }
    off_t length = fseeko(file, 0, SEEK_END) ? -1 : ftello(file);
    if (length < 33 || length > PNG_GAIN_MAX_BYTES || fseeko(file, 0, SEEK_SET)) {
        fclose(file);
        return -1;
    }
    uint8_t *bytes = g_try_malloc((size_t)length);
    bool ok = bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length;
    fclose(file);
    Carrier outer, inner;
    ImageGainMapMetadata metadata;
    Raster base = {0}, map = {0};
    ok = ok && scan(bytes, (size_t)length, &outer) && !outer.animated && outer.map &&
        outer.metadata && outer.metadata_size == 4 && !image_read_be32(outer.metadata) &&
        scan(outer.map, outer.map_size, &inner) && !inner.animated && !inner.map &&
        image_codec_gain_map_parse(inner.metadata, inner.metadata_size, &metadata) &&
        decode(bytes, (size_t)length, &base, false) &&
        decode(outer.map, outer.map_size, &map, true) &&
        reconstruct(&base, &outer, &map, &inner, &metadata, result);
    if (ok) {
        result->base_icc = base.icc;
        result->base_icc_size = base.icc_size;
        base.icc = NULL;
        if (!metadata.use_base_color_space) {
            result->math_icc = map.icc;
            result->math_icc_size = map.icc_size;
            map.icc = NULL;
        }
    }
    clear_raster(&base);
    clear_raster(&map);
    g_free(bytes);
    return ok ? 1 : -1;
}

/** Writes a single raster with the requested carrier chunks, using network-order samples. */
static bool encode(FILE *file, uint32_t width, uint32_t height, unsigned bands,
    const uint8_t *pixels, int transfer, int primaries, const uint8_t *metadata, size_t metadata_size,
    const uint8_t *map, size_t map_size, const uint8_t *icc, size_t icc_size)
{
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    if (!png || !info) {
        png_destroy_write_struct(&png, &info);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return false;
    }
    png_init_io(png, file);
    png_set_IHDR(png, info, width, height, 16, bands == 1 ? PNG_COLOR_TYPE_GRAY :
        bands == 3 ? PNG_COLOR_TYPE_RGB : PNG_COLOR_TYPE_RGB_ALPHA, PNG_INTERLACE_NONE,
        PNG_COMPRESSION_TYPE_BASE, PNG_FILTER_TYPE_BASE);
    if (icc) {
        png_set_iCCP(png, info, "RGB color profile", PNG_COMPRESSION_TYPE_BASE, icc,
            (png_uint_32)icc_size);
    } else if (transfer == 13 && primaries == 1) {
        png_set_sRGB(png, info, PNG_sRGB_INTENT_RELATIVE);
    }
    png_write_info(png, info);
    if (!icc && transfer && (transfer != 13 || primaries != 1)) {
        uint8_t cicp[] = {(uint8_t)primaries, (uint8_t)transfer, 0, 1};
        png_write_chunk(png, (const png_byte *)"cICP", cicp, 4);
    }
    if (metadata) {
        png_write_chunk(png, (const png_byte *)"gmAP", metadata, metadata_size);
    }
    if (map) {
        png_write_chunk(png, (const png_byte *)"gdAT", map, map_size);
    }
    for (uint32_t y = 0; y < height; y++) {
        png_write_row(png, pixels + (size_t)y * width * bands * 2);
    }
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    return !ferror(file);
}

/** Stores a normalized sample in PNG network byte order. */
static void store(uint8_t *target, uint16_t value)
{
    target[0] = (uint8_t)(value >> 8);
    target[1] = (uint8_t)value;
}

/** Publishes the encoded base and map and verifies the result through the reader. */
static bool write_carrier(const char *path, uint32_t width, uint32_t height,
    unsigned bands, unsigned channels, const uint8_t *base, const uint8_t *gain,
    int transfer, int primaries, const uint8_t *metadata, size_t metadata_size,
    const uint8_t *icc, size_t icc_size)
{
    bool ok = true;
    char *map_bytes = NULL;
    size_t map_size = 0;
    FILE *stream = ok ? open_memstream(&map_bytes, &map_size) : NULL;
    if (stream) {
        ok = encode(stream, width, height, channels, gain, 0, 1, metadata, metadata_size, NULL, 0, NULL, 0);
        ok = fclose(stream) == 0 && ok && map_size <= PNG_GAIN_MAX_BYTES;
    } else {
        ok = false;
    }
    FILE *file = ok ? fopen(path, "wb") : NULL;
    if (file) {
        const uint8_t version[4] = {0};
        ok = encode(file, width, height, bands, base, transfer, primaries, version, sizeof(version),
            (const uint8_t *)map_bytes, map_size, icc, icc_size);
        ok = fclose(file) == 0 && ok;
    } else {
        ok = false;
    }
    // open_memstream returns a POSIX-owned buffer, not a GLib allocation.
    free(map_bytes);
    if (file) {
        ImagePngGainMap reopened = {0};
        ok = ok && image_png_gain_map_read(path, &reopened) == 1 && reopened.width == width &&
            reopened.height == height && reopened.bands == bands;
        image_png_gain_map_clear(&reopened);
        if (!ok) {
            remove(path);
        }
    }
    return ok;
}

/** Encodes a PNG gain-map pair with fixed ISO parameters and checked output framing. */
bool image_png_gain_map_write(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *pixels, int transfer, unsigned channels)
{
    if (!path || !pixels || !width || !height || width > PNG_GAIN_MAX_EDGE ||
        height > PNG_GAIN_MAX_EDGE || (uint64_t)width * height > PNG_GAIN_MAX_PIXELS ||
        (bands != 3 && bands != 4) || (channels != 1 && channels != 3) ||
        (transfer != 13 && transfer != 16 && transfer != 18)) {
        return false;
    }
    size_t count = (size_t)width * height;
    uint8_t *base = g_try_malloc(count * bands * 2), *gain = g_try_malloc(count * channels * 2);
    bool ok = base && gain;
    double peak = 1;
    for (size_t i = 0; ok && i < count; i++) {
        double rgb[] = {pixels[i * bands], pixels[i * bands + 1], pixels[i * bands + 2]};
        uint16_t codes[3], map[3];
        double maximum;
        ok = transfer == 18 ? image_codec_gain_map_author_hlg_pixel(rgb, channels, codes, map,
            &maximum) : image_codec_gain_map_author_pixel(rgb, transfer == 16, channels,
            codes, map, &maximum);
        if (!ok) {
            break;
        }
        peak = fmax(peak, maximum);
        for (unsigned c = 0; c < 3; c++) {
            store(base + 2 * (i * bands + c), codes[c]);
        }
        for (unsigned c = 0; c < channels; c++) {
            store(gain + 2 * (i * channels + c), map[c]);
        }
        if (bands == 4) {
            double alpha = pixels[i * bands + 3];
            if (!isfinite(alpha) || alpha < 0 || alpha > 1) {
                ok = false;
                break;
            }
            store(base + 2 * (i * bands + 3), (uint16_t)lround(alpha * 65535));
        }
    }
    uint8_t metadata[77];
    size_t metadata_size = 17 + 20 * channels;
    double headroom = fmax(1.0 / 65536, log2(peak));
    ok = ok && image_codec_gain_map_pack_rendition(headroom, 6, transfer != 13, channels,
        metadata, metadata_size);
    ok = ok && write_carrier(path, width, height, bands, channels, base, gain,
        transfer, transfer == 18 ? 9 : 1, metadata, metadata_size, NULL, 0);
    g_free(gain);
    g_free(base);
    return ok;
}

#ifdef IMAGE_CODEC_TEST_FIXTURES
/** Writes independently supplied, aligned SDR and HDR renditions as an RGB gain map. */
bool image_png_gain_map_write_pair_primaries(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer, int primaries)
{
    if (!path || !sdr || !hdr || !width || !height || width > PNG_GAIN_MAX_EDGE ||
        height > PNG_GAIN_MAX_EDGE || (uint64_t)width * height > PNG_GAIN_MAX_PIXELS ||
        (bands != 3 && bands != 4) || (transfer != 13 && transfer != 16 && transfer != 18)) {
        return false;
    }
    size_t count = (size_t)width * height;
    uint8_t *base = g_try_malloc(count * bands * 2);
    uint8_t *gain = g_try_malloc(count * 6);
    bool ok = base && gain;
    double peak = 1;
    for (size_t i = 0; ok && i < count; i++) {
        double low[3], high[3], maximum;
        uint16_t codes[3], map[3];
        for (unsigned c = 0; c < 3; c++) {
            low[c] = sdr[i * bands + c];
            high[c] = hdr[i * bands + c];
        }
        ok = primaries ? image_codec_gain_map_author_pair_primaries(low, high, transfer,
            primaries, codes, map, &maximum) :
            image_codec_gain_map_author_pair(low, high, transfer, codes, map, &maximum);
        if (!ok) {
            break;
        }
        peak = fmax(peak, maximum);
        for (unsigned c = 0; c < 3; c++) {
            store(base + 2 * (i * bands + c), codes[c]);
            store(gain + 2 * (i * 3 + c), map[c]);
        }
        if (bands == 4) {
            double alpha = sdr[i * bands + 3];
            if (!isfinite(alpha) || alpha < 0 || alpha > 1 || alpha != hdr[i * bands + 3]) {
                ok = false;
                break;
            }
            store(base + 2 * (i * bands + 3), (uint16_t)lround(alpha * 65535));
        }
    }
    uint8_t metadata[77];
    double headroom = fmax(1.0 / 65536, log2(peak));
    ok = ok && image_codec_gain_map_pack_pair(headroom, transfer != 13, metadata) &&
        write_carrier(path, width, height, bands, 3, base, gain, transfer,
            primaries ? primaries : transfer == 18 ? 9 : 1, metadata,
            sizeof(metadata), NULL, 0);
    g_free(base);
    g_free(gain);
    return ok;
}

/** Authors independent PNG renditions in an explicit custom matrix-shaper profile. */
bool image_png_gain_map_write_pair_icc_transfer(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer,
    const uint8_t *profile, size_t profile_size)
{
    ImageIccPairProfile space = {0};
    if (!path || !sdr || !hdr || !width || !height || width > PNG_GAIN_MAX_EDGE ||
        height > PNG_GAIN_MAX_EDGE || (uint64_t)width * height > PNG_GAIN_MAX_PIXELS ||
        (bands != 3 && bands != 4) || !image_icc_pair_init_colorimetric(&space, profile, profile_size, transfer)) {
        return false;
    }
    size_t count = (size_t)width * height;
    uint8_t *base = g_try_malloc(count * bands * 2), *gain = g_try_malloc(count * 6);
    bool ok = base && gain;
    double peak = 1;
    for (size_t i = 0; ok && i < count; i++) {
        const double low[] = {sdr[i * bands], sdr[i * bands + 1], sdr[i * bands + 2]};
        const double high[] = {hdr[i * bands], hdr[i * bands + 1], hdr[i * bands + 2]};
        uint16_t codes[3], map[3];
        double maximum;
        ok = image_icc_pair_author(&space, low, high, codes, map, &maximum);
        if (!ok) {
            break;
        }
        peak = fmax(peak, maximum);
        for (unsigned c = 0; c < 3; c++) {
            store(base + 2 * (i * bands + c), codes[c]);
            store(gain + 2 * (i * 3 + c), map[c]);
        }
        if (bands == 4) {
            double alpha = sdr[i * bands + 3];
            if (!isfinite(alpha) || alpha < 0 || alpha > 1 || alpha != hdr[i * bands + 3]) {
                ok = false;
                break;
            }
            store(base + 2 * (i * bands + 3), (uint16_t)lround(alpha * UINT16_MAX));
        }
    }
    uint8_t metadata[77];
    ok = ok && image_codec_gain_map_pack_pair(fmax(1.0 / 65536, log2(peak)), transfer != 13, metadata) &&
        write_carrier(path, width, height, bands, 3, base, gain, transfer, 2, metadata,
            sizeof(metadata), profile, profile_size);
    g_free(gain);
    g_free(base);
    image_icc_pair_clear(&space);
    return ok;
}

/** Preserves the original custom SDR ICC authoring API. */
bool image_png_gain_map_write_pair_icc(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, const uint8_t *profile, size_t profile_size)
{
    return image_png_gain_map_write_pair_icc_transfer(path, width, height, bands, sdr, hdr, 13,
        profile, profile_size);
}

/** Preserves the original independent rendition-pair API. */
bool image_png_gain_map_write_pair(const char *path, uint32_t width, uint32_t height,
    unsigned bands, const float *sdr, const float *hdr, int transfer)
{
    return image_png_gain_map_write_pair_primaries(path, width, height, bands, sdr, hdr,
        transfer, 0);
}
#endif

/** Releases a decoded raster and clears all associated facts. */
void image_png_gain_map_clear(ImagePngGainMap *result)
{
    if (result) {
        g_free(result->pixels);
        g_free(result->base_icc);
        g_free(result->math_icc);
        memset(result, 0, sizeof(*result));
    }
}
