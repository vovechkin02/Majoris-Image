#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <avif/avif.h>
#include <libheif/heif.h>
#include <libheif/heif_items.h>
#include <libheif/heif_properties.h>

#include "decode-private.h"

/** Identifies AVIF using the library's bounded file-type probe. */
int
is_avif(const unsigned char *data, size_t size)
{
    avifROData input = {data, size};
    return avifPeekCompatibleFileType(&input);
}

/** Identifies HEIF still-image brands, including uncompressed HEIF. */
int
is_heif(const unsigned char *data, size_t size)
{
    if (size < 16 || memcmp(data + 4, "ftyp", 4)) {
        return 0;
    }
    uint32_t length = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
    if (length < 16 || length > size || length % 4) {
        return 0;
    }
    const char *brands[] = {"heic", "heix", "heim", "heis", "mif1", "mif2", "miaf",
                            "hevc", "hevx", "msf1"};
    for (size_t offset = 8; offset < length; offset += 4) {
        if (offset == 12) {
            continue;
        }
        for (size_t index = 0; index < sizeof brands / sizeof brands[0]; index++) {
            if (!memcmp(data + offset, brands[index], 4)) {
                return 1;
            }
        }
    }
    return 0;
}

/** Applies AVIF clean aperture and orientation without resampling the image. */
static int
avif_geometry(Image *image, const avifImage *source)
{
    int status = 0;
    if (source->transformFlags & AVIF_TRANSFORM_CLAP) {
        avifCropRect crop;
        avifDiagnostics diagnostics = {0};
        if (!avifCropRectConvertCleanApertureBox(&crop, &source->clap, source->width,
                source->height, source->yuvFormat, &diagnostics) || !crop.width ||
            !crop.height || crop.x > image->width || crop.width > image->width - crop.x ||
            crop.y > image->height || crop.height > image->height - crop.y) {
            return STATUS_INVALID;
        }
        size_t tuple = image->storage_depth / 8 * 4;
        for (uint32_t y = 0; y < crop.height; y++) {
            memmove(image->pixels + (size_t)y * crop.width * tuple,
                    image->pixels + ((size_t)(crop.y + y) * image->width + crop.x) * tuple,
                    (size_t)crop.width * tuple);
        }
        image->width = crop.width;
        image->height = crop.height;
    }
    if (source->transformFlags & AVIF_TRANSFORM_IROT) {
        const unsigned int orientations[] = {1, 8, 3, 6};
        if (source->irot.angle > 3) {
            return STATUS_INVALID;
        }
        status = orient_image(image, orientations[source->irot.angle]);
    }
    if (status == 0 && (source->transformFlags & AVIF_TRANSFORM_IMIR)) {
        if (source->imir.axis > 1) {
            return STATUS_INVALID;
        }
        status = orient_image(image, source->imir.axis == 0 ? 4 : 2);
    }
    return status;
}

/** Copies decoded AVIF gain samples to normalized native RGBA16 storage. */
static int
read_avif_gain_pixels(const avifImage *map, Image *pixels)
{
    int status = allocate_image(pixels, map->width, map->height, map->depth, 16, 0);
    if (status != 0) {
        return status;
    }
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, map);
    rgb.depth = 16;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.ignoreAlpha = AVIF_TRUE;
    rgb.pixels = pixels->pixels;
    rgb.rowBytes = pixels->width * 8;
    return avifImageYUVToRGB(map, &rgb) == AVIF_RESULT_OK ? 0 : STATUS_INVALID;
}

/** Samples a decoded gain plane at the base pixel center with bounded bilinear interpolation. */
static double
gain_sample(const Image *map, double x, double y, unsigned int channel)
{
    x = fmin(fmax(x, 0), map->width - 1);
    y = fmin(fmax(y, 0), map->height - 1);
    uint32_t x0 = (uint32_t)x, y0 = (uint32_t)y;
    uint32_t x1 = x0 + (x0 + 1 < map->width), y1 = y0 + (y0 + 1 < map->height);
    const uint16_t *samples = (const uint16_t *)map->pixels;
    double left = samples[((size_t)y0 * map->width + x0) * 4 + channel] * (1 - (y - y0)) +
        samples[((size_t)y1 * map->width + x0) * 4 + channel] * (y - y0);
    double right = samples[((size_t)y0 * map->width + x1) * 4 + channel] * (1 - (y - y0)) +
        samples[((size_t)y1 * map->width + x1) * 4 + channel] * (y - y0);
    return (left * (1 - (x - x0)) + right * (x - x0)) / 65535.0;
}

/** Applies one full-headroom ISO gain calculation for every AVIF and HEIF input. */
static int
reconstruct_gain_map(Image *image, Image *base, const Image *map, const avifGainMap *gain,
    unsigned int primaries, unsigned int transfer, const void *base_icc, size_t base_size,
    unsigned int alternate, const void *alternate_icc, size_t alternate_size)
{
    if (!gain->baseHdrHeadroom.d || !gain->alternateHdrHeadroom.d || map->storage_depth != 16 ||
        !map->pixels) {
        return STATUS_INVALID;
    }
    int status = check_dimensions(map->width, map->height);
    if (status != 0) {
        return status;
    }
    double base_stops = (double)gain->baseHdrHeadroom.n / gain->baseHdrHeadroom.d;
    double alternate_stops = (double)gain->alternateHdrHeadroom.n / gain->alternateHdrHeadroom.d;
    double headroom = fmax(base_stops, alternate_stops);
    if (headroom <= 0 || headroom > 16) {
        return STATUS_INVALID;
    }
    int apply = alternate_stops > base_stops;
    double minimum[3], maximum[3], gamma[3], base_offset[3], alternate_offset[3];
    for (unsigned int c = 0; c < 3; c++) {
        if (!gain->gainMapMin[c].d || !gain->gainMapMax[c].d || !gain->gainMapGamma[c].n ||
            !gain->gainMapGamma[c].d || !gain->baseOffset[c].d || !gain->alternateOffset[c].d) {
            return STATUS_INVALID;
        }
        minimum[c] = (double)gain->gainMapMin[c].n / gain->gainMapMin[c].d;
        maximum[c] = (double)gain->gainMapMax[c].n / gain->gainMapMax[c].d;
        gamma[c] = (double)gain->gainMapGamma[c].d / gain->gainMapGamma[c].n;
        base_offset[c] = (double)gain->baseOffset[c].n / gain->baseOffset[c].d;
        alternate_offset[c] = (double)gain->alternateOffset[c].n / gain->alternateOffset[c].d;
        if (maximum[c] < minimum[c] || !isfinite(gamma[c])) {
            return STATUS_INVALID;
        }
    }
    unsigned int application = !apply || gain->useBaseColorSpace ? primaries : alternate;
    const void *application_icc = !apply || gain->useBaseColorSpace ? base_icc : alternate_icc;
    size_t application_size = !apply || gain->useBaseColorSpace ? base_size : alternate_size;
    status = prepare_gain_linear(base, primaries, transfer, base_icc, base_size,
        application, application_icc, application_size);
    if (status != 0) {
        return status;
    }
    float *pixels = (float *)base->pixels;
    if (apply) {
        for (uint32_t y = 0; y < base->height; y++) {
            double map_y = ((double)y + 0.5) * map->height / base->height - 0.5;
            for (uint32_t x = 0; x < base->width; x++) {
                double map_x = ((double)x + 0.5) * map->width / base->width - 0.5;
                for (unsigned int c = 0; c < 3; c++) {
                    size_t index = ((size_t)y * base->width + x) * 4 + c;
                    double log_gain = minimum[c] + (maximum[c] - minimum[c]) *
                        pow(gain_sample(map, map_x, map_y, c), gamma[c]);
                    double value = (pixels[index] + base_offset[c]) * exp2(log_gain) - alternate_offset[c];
                    if (!isfinite(value) || fabs(value) > FLT_MAX) {
                        return STATUS_INVALID;
                    }
                    pixels[index] = (float)value;
                }
            }
        }
    }
    status = finish_gain_linear(base, application, application_icc, application_size);
    if (status == 0) {
        image->width = base->width;
        image->height = base->height;
        image->depth = base->depth;
        image->storage_depth = 32;
        image->alpha = base->alpha;
        image->pixels = base->pixels;
        base->pixels = NULL;
        image->hdr = 1;
        image->primaries = 9;
        image->transfer = 8;
        image->gain_headroom = (uint32_t)lround(headroom * 1000.0);
    }
    return status;
}

/** Reconstructs the higher-headroom AVIF rendition using the shared gain-map math. */
static int
avif_gain_map(Image *image, const avifImage *source, int alpha)
{
    const avifGainMap *gain = source->gainMap;
    if (!gain || !gain->image) {
        return STATUS_INVALID;
    }
    unsigned int primaries = source->colorPrimaries;
    unsigned int transfer = source->transferCharacteristics;
    avifGainMap resolved = *gain;
    int status = resolve_gain_encoding(source->icc.data, source->icc.size, &primaries, &transfer);
    if (status != 0) {
        return status;
    }
    if (gain->altICC.size) {
        unsigned int alternate_primaries;
        status = icc_gain_primaries(gain->altICC.data, gain->altICC.size, &alternate_primaries);
        if (status != 0) {
            return status;
        }
        resolved.altColorPrimaries = alternate_primaries;
        resolved.altICC = (avifRWData)AVIF_DATA_EMPTY;
    }
    Image base = {0};
    status = allocate_image(&base, source->width, source->height, source->depth, 16, alpha);
    if (status != 0) {
        return status;
    }
    avifRGBImage input;
    avifRGBImageSetDefaults(&input, source);
    input.depth = 16;
    input.isFloat = AVIF_FALSE;
    input.format = AVIF_RGB_FORMAT_RGBA;
    input.alphaPremultiplied = AVIF_FALSE;
    input.pixels = base.pixels;
    input.rowBytes = source->width * 8;
    if (avifImageYUVToRGB(source, &input) != AVIF_RESULT_OK) {
        status = STATUS_INVALID;
    }
    unsigned int alternate = resolved.useBaseColorSpace || (!gain->altICC.size &&
        resolved.altColorPrimaries == AVIF_COLOR_PRIMARIES_UNSPECIFIED) ? primaries : resolved.altColorPrimaries;
    if (status == 0) {
        Image map = {0};
        status = read_avif_gain_pixels(gain->image, &map);
        if (status == 0) {
            status = reconstruct_gain_map(image, &base, &map, gain, primaries, transfer,
                source->icc.data, source->icc.size, alternate, gain->altICC.data, gain->altICC.size);
        }
        free(map.pixels);
    }
    free(base.pixels);
    if (status == 0 && (double)gain->alternateHdrHeadroom.n / gain->alternateHdrHeadroom.d >
        (double)gain->baseHdrHeadroom.n / gain->baseHdrHeadroom.d) {
        image->max_cll = (uint32_t)gain->altCLLI.maxCLL * 10000U;
        image->max_fall = (uint32_t)gain->altCLLI.maxPALL * 10000U;
    }
    return status == 0 ? avif_geometry(image, source) : status;
}

/** Allows exact reference SDR ICC samples to retain their integer representation. */
static int
avif_large_still(const avifDecoder *decoder)
{
    const avifImage *source = decoder->image;
    return decoder->imageCount == 1 && !source->gainMap &&
        (!source->icc.size || ((uint64_t)source->width * source->height > MAX_PIXELS &&
            source->transferCharacteristics != 16 &&
            source->transferCharacteristics != 18 &&
            icc_is_srgb(source->icc.data, source->icc.size)));
}

/** Converts the selected codec frame with the ordinary AVIF color and geometry policy. */
static int
avif_output(avifDecoder *decoder, Image *image)
{
    avifImage *source = decoder->image;
    int large = avif_large_still(decoder);
    int status = check_raster_dimensions(source->width, source->height, large);
    if (status != 0) {
        return status;
    }
    if (decoder->imageCount > 1) {
        double duration = decoder->imageTiming.duration * 1000;
        if (!isfinite(duration) || duration < 0 || duration > MAX_FRAME_MS) {
            status = STATUS_INVALID;
            return status;
        }
        image->duration = (uint32_t)fmax(1, round(duration));
        image->plays = decoder->repetitionCount == AVIF_REPETITION_COUNT_INFINITE ? 0 :
            decoder->repetitionCount < 0 ? 1 : (uint32_t)decoder->repetitionCount + 1;
    }
    image->max_cll = (uint32_t)source->clli.maxCLL * 10000U;
    image->max_fall = (uint32_t)source->clli.maxPALL * 10000U;
    if (source->gainMap) {
        status = avif_gain_map(image, source, decoder->alphaPresent != 0);
        return status;
    }
    int direct_icc = source->icc.size && large && (uint64_t)source->width * source->height > MAX_PIXELS;
    if (direct_icc || !source->icc.size) {
        status = direct_icc ? set_color(image, 1, 13) :
            set_color(image, source->colorPrimaries, source->transferCharacteristics);
        if (status != 0) {
            return status;
        }
    } else {
        image->primaries = source->colorPrimaries;
        image->transfer = source->transferCharacteristics;
    }
    unsigned int storage = source->depth > 8 ? 16 : 8;
    status = allocate_image(image, source->width, source->height, source->depth, storage,
                            decoder->alphaPresent != 0);
    if (status != 0) {
        return status;
    }
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, source);
    rgb.depth = storage;
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.alphaPremultiplied = AVIF_FALSE;
    rgb.pixels = image->pixels;
    rgb.rowBytes = source->width * (storage / 8 * 4);
    if (avifImageYUVToRGB(source, &rgb) != AVIF_RESULT_OK) {
        status = STATUS_INVALID;
        return status;
    }
    if (source->icc.size && !direct_icc) {
        status = apply_icc(image, source->icc.data, source->icc.size,
            source->yuvFormat == AVIF_PIXEL_FORMAT_YUV400 ? 1 : 3);
    }
    if (status == 0) {
        status = avif_geometry(image, source);
    }
    return status;
}

/** Limits optional lookahead to small, ordinary integer SDR frames before allocation. */
static int
avif_batch_eligible(const avifImage *source, uint32_t frames)
{
    return source->depth == 8 && !source->gainMap && !source->icc.size &&
        source->colorPrimaries == AVIF_COLOR_PRIMARIES_BT709 &&
        source->transferCharacteristics == AVIF_TRANSFER_CHARACTERISTICS_SRGB &&
        (uint64_t)source->width * source->height <= MAX_AVIF_BATCH_BYTES / (4 * frames);
}

/** Opens one bounded decoder and resolves adjacent selections without replaying their prefix. */
static int
decode_avif_images(const unsigned char *data, size_t size, Image *images, uint32_t frames)
{
    Image *image = &images[0];
    avifDecoder *decoder = avifDecoderCreate();
    if (!decoder) {
        return STATUS_LIMIT;
    }
    decoder->maxThreads = 1;
    decoder->imageSizeLimit = MAX_LARGE_RASTER_PIXELS;
    decoder->imageDimensionLimit = MAX_DIMENSION;
    decoder->ignoreExif = AVIF_TRUE;
    decoder->ignoreXMP = AVIF_TRUE;
    // Parse gain-map metadata as well, so a deferred alternate rendition cannot be flattened.
    decoder->imageContentToDecode = AVIF_IMAGE_CONTENT_ALL;
    int status = STATUS_INVALID;
    if (avifDecoderSetIOMemory(decoder, data, size) != AVIF_RESULT_OK ||
        avifDecoderParse(decoder) != AVIF_RESULT_OK) {
        goto done;
    }
    avifImage *source = decoder->image;
    status = select_image(image, decoder->imageCount, 0);
    if (status) {
        goto done;
    }
    int large = avif_large_still(decoder);
    status = check_raster_dimensions(source->width, source->height, large);
    if (status != 0) {
        goto done;
    }
    // Auxiliary gain planes and sequences retain the original codec limit.
    if (!large) {
        decoder->imageSizeLimit = MAX_PIXELS;
    }
    if (source->gainMap && source->gainMap->image &&
        source->gainMap->image->width && source->gainMap->image->height) {
        status = check_dimensions(source->gainMap->image->width, source->gainMap->image->height);
        if (status != 0) {
            goto done;
        }
    }
    if (source->depth != 8 && source->depth != 10 && source->depth != 12) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    if (frames > 1 && (decoder->imageCount < 2 ||
        frames > (uint32_t)decoder->imageCount - image->selected || decoder->alphaPresent ||
        !avif_batch_eligible(source, frames))) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    uint32_t first = image->selected;
    for (uint32_t offset = 0; offset < frames; offset++) {
        Image *selected = &images[offset];
        if (offset) {
            selected->requested = first + offset;
            selected->selected = first + offset;
            selected->count = image->count;
            selected->format = FORMAT_AVIF;
            selected->plays = 1;
        }
        if (avifDecoderNthImage(decoder, selected->selected) != AVIF_RESULT_OK) {
            status = offset ? STATUS_UNSUPPORTED : STATUS_INVALID;
            goto done;
        }
        if (frames > 1 && (decoder->alphaPresent || !avif_batch_eligible(decoder->image, frames))) {
            status = STATUS_UNSUPPORTED;
            goto done;
        }
        status = avif_output(decoder, selected);
        if (status) {
            // A later invalid frame must not make an earlier valid selection fail.
            if (offset) {
                status = STATUS_UNSUPPORTED;
            }
            goto done;
        }
    }
done:
    avifDecoderDestroy(decoder);
    return status;
}

/** Decodes AVIF at its native color precision and retains its CICP RGB state. */
int
decode_avif(const unsigned char *data, size_t size, Image *image)
{
    return decode_avif_images(data, size, image, 1);
}

/** Decodes a small consecutive SDR8 window, with ordinary selection on ineligibility. */
int
decode_avif_batch(const unsigned char *data, size_t size, Image *images, uint32_t frames)
{
    if (frames < 2 || frames > MAX_AVIF_BATCH_FRAMES || !is_avif(data, size)) {
        return STATUS_INVALID;
    }
    images[0].format = FORMAT_AVIF;
    return decode_avif_images(data, size, images, frames);
}

/** Selects a recognized legacy gain map; rejects unsupported renditions before decoding. */
static int
heif_check_renditions(const struct heif_image_handle *handle,
                      struct heif_image_handle **gain)
{
    int status = 0;
    if (status == 0) {
        int auxiliary = heif_image_handle_get_number_of_auxiliary_images(handle,
            LIBHEIF_AUX_IMAGE_FILTER_OMIT_ALPHA | LIBHEIF_AUX_IMAGE_FILTER_OMIT_DEPTH);
        if (auxiliary == 1) {
            heif_item_id id;
            int filter = LIBHEIF_AUX_IMAGE_FILTER_OMIT_ALPHA | LIBHEIF_AUX_IMAGE_FILTER_OMIT_DEPTH;
            if (heif_image_handle_get_list_of_auxiliary_image_IDs(handle, filter, &id, 1) != 1 ||
                heif_image_handle_get_auxiliary_image_handle(handle, id, gain).code != heif_error_Ok) {
                return STATUS_INVALID;
            }
            const char *type = NULL;
            if (heif_image_handle_get_auxiliary_type(*gain, &type).code != heif_error_Ok ||
                !type || strcmp(type, "urn:com:apple:photo:2020:aux:hdrgainmap")) {
                status = STATUS_UNSUPPORTED;
            }
            if (type) {
                heif_image_handle_release_auxiliary_type(*gain, &type);
            }
        } else if (auxiliary != 0) {
            status = auxiliary > 0 ? STATUS_UNSUPPORTED : STATUS_INVALID;
        }
    }
    return status;
}

/** Crops an already validated image to its source-declared clean aperture. */
static void
crop_gain_image(Image *image, int left, int top, int right, int bottom)
{
    uint32_t width = image->width - left - right, height = image->height - top - bottom;
    size_t tuple = image->storage_depth / 8 * 4;
    for (uint32_t y = 0; y < height; y++) {
        memmove(image->pixels + (size_t)y * width * tuple,
            image->pixels + ((size_t)(top + y) * image->width + left) * tuple,
            (size_t)width * tuple);
    }
    image->width = width;
    image->height = height;
}

/** Applies qualified base geometry, or paired input geometry before gain interpolation. */
static int
heif_gain_geometry(struct heif_context *context, const struct heif_image_handle *base,
                   const struct heif_image_handle *gain, Image *image, Image *map_pixels)
{
    heif_item_id base_id = heif_image_handle_get_item_id(base);
    heif_item_id gain_id = heif_image_handle_get_item_id(gain);
    heif_property_id base_properties[8], gain_properties[8];
    int count = heif_item_get_transformation_properties(context, base_id, NULL, 0);
    int gain_count = heif_item_get_transformation_properties(context, gain_id, NULL, 0);
    if (count < 0 || count > 8 || gain_count < 0 || gain_count > 8 ||
        (gain_count && gain_count != count) ||
        heif_item_get_transformation_properties(context, base_id, base_properties, 8) != count ||
        heif_item_get_transformation_properties(context, gain_id, gain_properties, 8) != gain_count) {
        return STATUS_UNSUPPORTED;
    }
    if (map_pixels && !gain_count) {
        return STATUS_INVALID;
    }
    int map_width = heif_image_handle_get_ispe_width(gain);
    int map_height = heif_image_handle_get_ispe_height(gain);
    if (map_width <= 0 || map_height <= 0) {
        return STATUS_INVALID;
    }
    for (int index = 0; index < count; index++) {
        heif_property_id property = base_properties[index];
        enum heif_item_property_type type = heif_item_get_property_type(context, base_id, property);
        if (gain_count && heif_item_get_property_type(context, gain_id, gain_properties[index]) != type) {
            return STATUS_UNSUPPORTED;
        }
        unsigned int orientation;
        if (type == heif_item_property_type_transform_rotation) {
            int angle = heif_item_get_property_transform_rotation_ccw(context, base_id, property);
            if (angle < 0 || angle > 270 || angle % 90 || (gain_count && angle !=
                heif_item_get_property_transform_rotation_ccw(context, gain_id, gain_properties[index]))) {
                return STATUS_UNSUPPORTED;
            }
            const unsigned int orientations[] = {1, 8, 3, 6};
            orientation = orientations[angle / 90];
            if (angle == 90 || angle == 270) {
                int swap = map_width;
                map_width = map_height;
                map_height = swap;
            }
        } else if (type == heif_item_property_type_transform_mirror) {
            int direction = heif_item_get_property_transform_mirror(context, base_id, property);
            if (direction < 0 || direction > 1 || (gain_count && direction !=
                heif_item_get_property_transform_mirror(context, gain_id, gain_properties[index]))) {
                return STATUS_UNSUPPORTED;
            }
            orientation = direction == 0 ? 4 : 2;
        } else if (type == heif_item_property_type_transform_crop) {
            int left, top, right, bottom;
            heif_item_get_property_transform_crop_borders(context, base_id, property,
                image->width, image->height, &left, &top, &right, &bottom);
            if (left < 0 || top < 0 || right < 0 || bottom < 0 ||
                (uint64_t)left + right >= image->width || (uint64_t)top + bottom >= image->height) {
                return STATUS_INVALID;
            }
            if (gain_count) {
                // Both apertures must select the same normalized region. Crop
                // both inputs before interpolation so cropped-out samples cannot bleed in.
                if (!map_pixels) {
                    return STATUS_UNSUPPORTED;
                }
                int ml, mt, mr, mb;
                heif_item_get_property_transform_crop_borders(context, gain_id, gain_properties[index],
                    map_width, map_height, &ml, &mt, &mr, &mb);
                if (ml < 0 || mt < 0 || mr < 0 || mb < 0 || (int64_t)ml + mr >= map_width ||
                    (int64_t)mt + mb >= map_height || (int64_t)ml * image->width != (int64_t)left * map_width ||
                    (int64_t)mr * image->width != (int64_t)right * map_width ||
                    (int64_t)mt * image->height != (int64_t)top * map_height ||
                    (int64_t)mb * image->height != (int64_t)bottom * map_height) {
                    return STATUS_UNSUPPORTED;
                }
                crop_gain_image(map_pixels, ml, mt, mr, mb);
                map_width -= ml + mr;
                map_height -= mt + mb;
            }
            crop_gain_image(image, left, top, right, bottom);
            continue;
        } else {
            // Independent crop geometry cannot be inferred from image dimensions alone.
            return STATUS_UNSUPPORTED;
        }
        int status = orient_image(image, orientation);
        if (status == 0 && map_pixels) {
            status = orient_image(map_pixels, orientation);
        }
        if (status != 0) {
            return status;
        }
    }
    return image->width == (uint32_t)heif_image_handle_get_width(base) &&
        image->height == (uint32_t)heif_image_handle_get_height(base) &&
        (!map_pixels || (map_pixels->width == (uint32_t)heif_image_handle_get_width(gain) &&
                         map_pixels->height == (uint32_t)heif_image_handle_get_height(gain))) ? 0 : STATUS_INVALID;
}

/** Copies decoded HEIF samples, normalizing precision and associated alpha once. */
static int
heif_unpack(struct heif_image *decoded, Image *image, int depth, int alpha,
            unsigned int storage, unsigned int target_storage)
{
    int width = heif_image_get_width(decoded, heif_channel_interleaved);
    int height = heif_image_get_height(decoded, heif_channel_interleaved);
    int range = heif_image_get_bits_per_pixel_range(decoded, heif_channel_interleaved);
    int stride = 0;
    const uint8_t *pixels = heif_image_get_plane_readonly(decoded, heif_channel_interleaved, &stride);
    unsigned int channels = alpha ? 4 : 3;
    int status;
    if (!pixels || range < depth || range > (int)storage || width <= 0 || height <= 0 ||
        stride < 0 || (uint64_t)stride < (uint64_t)width * channels * (storage / 8)) {
        return STATUS_INVALID;
    }
    status = allocate_image(image, width, height, depth, target_storage, alpha);
    if (status != 0) {
        return status;
    }
    uint32_t maximum = (1U << range) - 1;
    uint32_t target = (1U << target_storage) - 1;
    int associated = alpha && heif_image_is_premultiplied_alpha(decoded);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const uint8_t *source = pixels + (size_t)y * stride + (size_t)x * channels * (storage / 8);
            uint32_t values[4] = {0, 0, 0, maximum};
            for (unsigned int c = 0; c < channels; c++) {
                values[c] = storage == 8 ? source[c] : source[c * 2] | ((uint32_t)source[c * 2 + 1] << 8);
                if (values[c] > maximum) {
                    return STATUS_INVALID;
                }
            }
            size_t index = ((size_t)y * width + x) * 4;
            for (unsigned int c = 0; c < 4; c++) {
                uint32_t value = values[c];
                if (associated && c < 3) {
                    value = values[3] ? (uint32_t)(((uint64_t)value * target + values[3] / 2) /
                        values[3]) : 0;
                    if (value > target) {
                        value = target;
                    }
                } else {
                    value = (uint32_t)(((uint64_t)value * target + maximum / 2) / maximum);
                }
                if (target_storage == 8) {
                    image->pixels[index + c] = (uint8_t)value;
                } else {
                    ((uint16_t *)image->pixels)[index + c] = (uint16_t)value;
                }
            }
        }
    }
    return 0;
}

/** Reads a big-endian 32-bit ISO gain-map metadata word. */
static uint32_t
gain_word(const uint8_t **cursor)
{
    const uint8_t *p = *cursor;
    *cursor += 4;
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/** Decodes the bounded version-zero tone-map item metadata; libavif validates its math. */
static int
read_iso_gain_metadata(const uint8_t *data, size_t size, avifGainMap *gain)
{
    // ISO 23008-12 tone-map item: version, ISO 21496-1 versions, flags, rational values.
    if (!data || size < 6) {
        return STATUS_INVALID;
    }
    if (data[0] || data[1] || data[2] || data[3] || data[4] || (data[5] & 0x33)) {
        return STATUS_UNSUPPORTED;
    }
    unsigned int channels = data[5] & 0x80 ? 3 : 1;
    int common = (data[5] & 8) != 0;
    int backward = (data[5] & 4) != 0;
    if (size != (common ? 18 + channels * 20 : 22 + channels * 40)) {
        return STATUS_INVALID;
    }
    gain->useBaseColorSpace = (data[5] & 0x40) != 0;
    const uint8_t *cursor = data + 6;
    uint32_t denominator = common ? gain_word(&cursor) : 0;
    gain->baseHdrHeadroom.n = gain_word(&cursor);
    gain->baseHdrHeadroom.d = common ? denominator : gain_word(&cursor);
    gain->alternateHdrHeadroom.n = gain_word(&cursor);
    gain->alternateHdrHeadroom.d = common ? denominator : gain_word(&cursor);
    if (!gain->baseHdrHeadroom.d || !gain->alternateHdrHeadroom.d ||
        (backward && (uint64_t)gain->baseHdrHeadroom.n * gain->alternateHdrHeadroom.d <
            (uint64_t)gain->alternateHdrHeadroom.n * gain->baseHdrHeadroom.d)) {
        return STATUS_INVALID;
    }
    for (unsigned int c = 0; c < channels; c++) {
        gain->gainMapMin[c].n = (int32_t)gain_word(&cursor);
        gain->gainMapMin[c].d = common ? denominator : gain_word(&cursor);
        gain->gainMapMax[c].n = (int32_t)gain_word(&cursor);
        gain->gainMapMax[c].d = common ? denominator : gain_word(&cursor);
        gain->gainMapGamma[c].n = gain_word(&cursor);
        gain->gainMapGamma[c].d = common ? denominator : gain_word(&cursor);
        gain->baseOffset[c].n = (int32_t)gain_word(&cursor);
        gain->baseOffset[c].d = common ? denominator : gain_word(&cursor);
        gain->alternateOffset[c].n = (int32_t)gain_word(&cursor);
        gain->alternateOffset[c].d = common ? denominator : gain_word(&cursor);
        if (!gain->gainMapMin[c].d || !gain->gainMapMax[c].d || !gain->gainMapGamma[c].n ||
            !gain->gainMapGamma[c].d || !gain->baseOffset[c].d || !gain->alternateOffset[c].d) {
            return STATUS_INVALID;
        }
    }
    for (unsigned int c = channels; c < 3; c++) {
        gain->gainMapMin[c] = gain->gainMapMin[0];
        gain->gainMapMax[c] = gain->gainMapMax[0];
        gain->gainMapGamma[c] = gain->gainMapGamma[0];
        gain->baseOffset[c] = gain->baseOffset[0];
        gain->alternateOffset[c] = gain->alternateOffset[0];
    }
    return 0;
}

/** Locates a single ISO tone-map item using libheif's item inventory. */
static int
find_iso_gain_item(struct heif_context *context, heif_item_id *item)
{
    int count = heif_context_get_number_of_items(context);
    if (count <= 0 || count > 65536) {
        return STATUS_INVALID;
    }
    heif_item_id *ids = malloc((size_t)count * sizeof *ids);
    if (!ids) {
        return STATUS_LIMIT;
    }
    int status = 0;
    *item = 0;
    if (heif_context_get_list_of_item_IDs(context, ids, count) != count) {
        status = STATUS_INVALID;
    }
    for (int index = 0; status == 0 && index < count; index++) {
        if (heif_item_get_item_type(context, ids[index]) == heif_fourcc('t', 'm', 'a', 'p')) {
            if (*item) {
                status = STATUS_UNSUPPORTED;
            } else {
                *item = ids[index];
            }
        }
    }
    free(ids);
    return status;
}

/** Configures HEIF decoding for the worker's precision and single-task budget. */
static struct heif_decoding_options *
new_heif_decode_options(void)
{
    struct heif_decoding_options *options = heif_decoding_options_alloc();
    if (!options) {
        return NULL;
    }
    options->strict_decoding = 1;
    options->convert_hdr_to_8bit = 0;
#if LIBHEIF_HAVE_VERSION(1, 21, 0)
    if (options->version >= 8) {
        options->num_codec_threads = 1;
    }
#endif
#if LIBHEIF_HAVE_VERSION(1, 23, 0)
    if (options->version >= 10) {
        options->output_image_nclx_profile_passthrough = 1;
    }
#endif
    return options;
}

/** Decodes untransformed HEIF gain inputs at native precision, retaining straight alpha. */
static int
read_heif_gain_input(const struct heif_image_handle *handle, Image *image, int is_map)
{
    int depth = heif_image_handle_get_luma_bits_per_pixel(handle);
    int alpha = heif_image_handle_has_alpha_channel(handle) != 0;
    if (depth < 8 || depth > 16 || (is_map && alpha)) {
        return STATUS_UNSUPPORTED;
    }
    int status = check_dimensions(heif_image_handle_get_ispe_width(handle),
        heif_image_handle_get_ispe_height(handle));
    if (status != 0) {
        return status;
    }
    struct heif_decoding_options *options = new_heif_decode_options();
    if (!options) {
        return STATUS_LIMIT;
    }
    options->ignore_transformations = 1;
    unsigned int storage = depth > 8 ? 16 : 8;
    enum heif_chroma chroma = storage == 8 ? (alpha ? heif_chroma_interleaved_RGBA :
        heif_chroma_interleaved_RGB) : (alpha ? heif_chroma_interleaved_RRGGBBAA_LE :
        heif_chroma_interleaved_RRGGBB_LE);
    struct heif_image *decoded = NULL;
    struct heif_error error = heif_decode_image(handle, &decoded, heif_colorspace_RGB, chroma, options);
    heif_decoding_options_free(options);
    if (error.code != heif_error_Ok || !decoded) {
        if (decoded) {
            heif_image_release(decoded);
        }
        return STATUS_INVALID;
    }
    status = heif_unpack(decoded, image, depth, alpha, storage, 16);
    if (status == 0 && (image->width != (uint32_t)heif_image_handle_get_ispe_width(handle) ||
        image->height != (uint32_t)heif_image_handle_get_ispe_height(handle))) {
        status = STATUS_UNSUPPORTED;
    }
    if (status == 0 && !is_map) {
        struct heif_color_profile_nclx *profile = NULL;
        // The item describes encoded samples; decoded RGB may carry default NCLX.
        error = heif_image_handle_get_nclx_color_profile(handle, &profile);
        if (error.code == heif_error_Color_profile_does_not_exist) {
            error = heif_image_get_nclx_color_profile(decoded, &profile);
        }
        if (error.code != heif_error_Ok && error.code != heif_error_Color_profile_does_not_exist) {
            status = STATUS_INVALID;
        } else if (heif_image_handle_get_raw_color_profile_size(handle)) {
            image->primaries = profile ? profile->color_primaries : 2;
            image->transfer = profile ? profile->transfer_characteristics : 2;
        } else {
            status = set_color(image, profile ? profile->color_primaries : 1,
                profile ? profile->transfer_characteristics : 13);
        }
        if (profile) {
            heif_nclx_color_profile_free(profile);
        }
    }
    heif_image_release(decoded);
    return status;
}

/** Reconstructs ISO HEIF gain maps without reducing the base to RGBA8. */
static int
decode_heif_iso(struct heif_context *context, const struct heif_image_handle *handle,
                heif_item_id item, const uint8_t *data, size_t length, Image *image)
{
    avifGainMap *gain = avifGainMapCreate();
    if (!gain) {
        return STATUS_LIMIT;
    }
    uint8_t *metadata = NULL;
    size_t size = 0;
    int status = STATUS_INVALID;
    if (heif_item_get_item_data(context, item, NULL, &metadata, &size).code == heif_error_Ok) {
        status = read_iso_gain_metadata(metadata, size, gain);
    }
    heif_release_item_data(context, &metadata);
    if (status != 0) {
        avifGainMapDestroy(gain);
        return status;
    }
    unsigned int alternate_primaries = 0;
    const uint8_t *alternate_icc = NULL;
    size_t alternate_size = 0;
    if (!gain->useBaseColorSpace) {
        status = heif_gain_color(data, length, item, &alternate_primaries, &alternate_icc, &alternate_size);
        if (status != 0) {
            avifGainMapDestroy(gain);
            return status;
        }
    }
    // Require exactly one ordered base/map reference pair. No guessed auxiliary association.
    heif_item_id map_id = 0;
    for (int index = 0; index < 64; index++) {
        uint32_t type = 0;
        heif_item_id *refs = NULL;
        size_t count = heif_context_get_item_references(context, item, index, &type, &refs);
        if (!count) {
            heif_release_item_references(context, &refs);
            break;
        }
        if (type == heif_fourcc('d', 'i', 'm', 'g')) {
            if (map_id || count != 2 || refs[0] != heif_image_handle_get_item_id(handle) ||
                refs[0] == refs[1]) {
                status = STATUS_INVALID;
            } else {
                map_id = refs[1];
            }
        }
        heif_release_item_references(context, &refs);
        if (status != 0 || index == 63) {
            status = STATUS_INVALID;
            break;
        }
    }
    struct heif_image_handle *map = NULL;
    Image base = {0}, map_pixels = {0};
    uint8_t *icc = NULL;
    if (status != 0 || !map_id || heif_context_get_image_handle(context, map_id, &map).code != heif_error_Ok) {
        status = STATUS_INVALID;
        goto done;
    }
    int top_count = heif_context_get_number_of_top_level_images(context);
    heif_item_id top[3];
    if (top_count < 1 || top_count > 3 ||
        heif_context_get_list_of_top_level_image_IDs(context, top, top_count) != top_count) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    for (int index = 0; index < top_count; index++) {
        if (top[index] != heif_image_handle_get_item_id(handle) &&
            top[index] != map_id && top[index] != item) {
            status = STATUS_UNSUPPORTED;
            goto done;
        }
    }
    // Geometry must be applied after reconstruction; independent derived-item transforms
    // would require additional interpretation and cannot safely be guessed.
    if (heif_item_get_transformation_properties(context, item, NULL, 0) != 0) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    status = read_heif_gain_input(handle, &base, 0);
    if (status != 0) {
        goto done;
    }
    status = read_heif_gain_input(map, &map_pixels, 1);
    if (status != 0) {
        goto done;
    }
    int paired_geometry = heif_item_get_transformation_properties(context, map_id, NULL, 0) > 0;
    if (paired_geometry) {
        status = heif_gain_geometry(context, handle, map, &base, &map_pixels);
        if (status != 0) {
            goto done;
        }
    }
    unsigned int primaries = base.primaries;
    unsigned int transfer = base.transfer;
    size_t icc_size = heif_image_handle_get_raw_color_profile_size(handle);
    if (icc_size) {
        if (icc_size > MAX_ICC_BYTES) {
            status = STATUS_LIMIT;
            goto done;
        }
        icc = malloc(icc_size);
        if (!icc) {
            status = STATUS_LIMIT;
            goto done;
        }
        if (heif_image_handle_get_raw_color_profile(handle, icc).code != heif_error_Ok) {
            status = STATUS_INVALID;
            goto done;
        }
    }
    status = resolve_gain_encoding(icc, icc_size, &primaries, &transfer);
    if (status != 0) {
        goto done;
    }
    unsigned int alternate = gain->useBaseColorSpace ? primaries : alternate_primaries;
    status = reconstruct_gain_map(image, &base, &map_pixels, gain, primaries, transfer,
        icc, icc_size, alternate, alternate_icc, alternate_size);
    if (status == 0 && !paired_geometry) {
        status = heif_gain_geometry(context, handle, map, image, NULL);
    }
done:
    free(icc);
    free(base.pixels);
    free(map_pixels.pixels);
    if (map) {
        heif_image_handle_release(map);
    }
    avifGainMapDestroy(gain);
    return status;
}

/** Decodes one HEIF image with libheif's native transforms and full source precision. */
int
decode_heif(const unsigned char *data, size_t size, Image *image)
{
    // Reject timed-sequence brands rather than flatten a sequence to its primary item.
    uint32_t length = ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
    for (size_t offset = 8; offset < length; offset += 4) {
        if (offset != 12 && (!memcmp(data + offset, "msf1", 4) ||
            !memcmp(data + offset, "hevc", 4) || !memcmp(data + offset, "hevx", 4))) {
            return STATUS_UNSUPPORTED;
        }
    }
    struct heif_context *context = heif_context_alloc();
    if (!context) {
        return STATUS_LIMIT;
    }
    struct heif_image_handle *handle = NULL;
    struct heif_image_handle *gain = NULL;
    struct heif_image *decoded = NULL;
    struct heif_color_profile_nclx *profile = NULL;
    struct heif_decoding_options *options = NULL;
    unsigned char *icc = NULL;
    int status = STATUS_INVALID;
    heif_context_set_maximum_image_size_limit(context, MAX_DIMENSION);
    // libheif interprets a positive value as a tile thread pool size.
    heif_context_set_max_decoding_threads(context, 0);
    if (heif_context_read_from_memory_without_copy(context, data, size, NULL).code != heif_error_Ok) {
        goto done;
    }
    if (heif_context_get_primary_image_handle(context, &handle).code != heif_error_Ok) {
        goto done;
    }
    heif_item_id tone_map = 0;
    status = find_iso_gain_item(context, &tone_map);
    if (status != 0) {
        goto done;
    }
    if (tone_map) {
        status = decode_heif_iso(context, handle, tone_map, data, size, image);
        goto done;
    }
    int count = heif_context_get_number_of_top_level_images(context);
    if (count < 1 || count > (int)MAX_IMAGES) {
        status = count < 1 ? STATUS_INVALID : STATUS_LIMIT;
        goto done;
    }
    if (count > 1) {
        heif_item_id ids[MAX_IMAGES];
        if (heif_context_get_list_of_top_level_image_IDs(context, ids, count) != count) {
            status = STATUS_INVALID;
            goto done;
        }
        uint32_t primary = 0;
        while (primary < (uint32_t)count && ids[primary] != heif_image_handle_get_item_id(handle)) {
            primary++;
        }
        status = select_image(image, count, primary);
        if (status) {
            goto done;
        }
        if (image->selected != primary) {
            heif_image_handle_release(handle);
            handle = NULL;
            if (heif_context_get_image_handle(context, ids[image->selected], &handle).code !=
                heif_error_Ok) {
                status = STATUS_INVALID;
                goto done;
            }
        }
    }
    status = heif_check_renditions(handle, &gain);
    if (status != 0) {
        goto done;
    }
    size_t icc_size = heif_image_handle_get_raw_color_profile_size(handle);
    if (icc_size > MAX_ICC_BYTES) {
        status = STATUS_LIMIT;
        goto done;
    }
    if (icc_size) {
        icc = malloc(icc_size);
        if (!icc) {
            status = STATUS_LIMIT;
            goto done;
        }
        if (heif_image_handle_get_raw_color_profile(handle, icc).code != heif_error_Ok) {
            status = STATUS_INVALID;
            goto done;
        }
    }
    int direct_icc = icc_size && count == 1 && !gain &&
        ((uint64_t)heif_image_handle_get_width(handle) * heif_image_handle_get_height(handle) > MAX_PIXELS ||
         (uint64_t)heif_image_handle_get_ispe_width(handle) * heif_image_handle_get_ispe_height(handle) > MAX_PIXELS) &&
        icc_is_srgb(icc, icc_size);
    int large = count == 1 && (!icc_size || direct_icc) && !gain;
    status = check_raster_dimensions(heif_image_handle_get_width(handle),
        heif_image_handle_get_height(handle), large);
    if (status != 0) {
        goto done;
    }
    status = check_raster_dimensions(heif_image_handle_get_ispe_width(handle),
        heif_image_handle_get_ispe_height(handle), large);
    if (status != 0) {
        goto done;
    }
    // The encoded item takes precedence over default tags attached to decoded RGB.
    // Reject a conflicting reference profile before allocating codec output.
    struct heif_error profile_error = heif_image_handle_get_nclx_color_profile(handle, &profile);
    if (profile_error.code != heif_error_Ok &&
        profile_error.code != heif_error_Color_profile_does_not_exist) {
        status = STATUS_INVALID;
        goto done;
    }
    if (direct_icc && profile &&
        (profile->transfer_characteristics == 16 || profile->transfer_characteristics == 18)) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    int depth = heif_image_handle_get_luma_bits_per_pixel(handle);
    int alpha = heif_image_handle_has_alpha_channel(handle) != 0;
    if (depth < 8 || depth > 16) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    unsigned int storage = depth > 8 ? 16 : 8;
    enum heif_chroma chroma = storage == 8 ? (alpha ? heif_chroma_interleaved_RGBA :
        heif_chroma_interleaved_RGB) : (alpha ? heif_chroma_interleaved_RRGGBBAA_LE :
        heif_chroma_interleaved_RRGGBB_LE);
    options = new_heif_decode_options();
    if (!options) {
        status = STATUS_LIMIT;
        goto done;
    }
    options->ignore_transformations = gain != NULL;
    if (heif_decode_image(handle, &decoded, heif_colorspace_RGB, chroma, options).code != heif_error_Ok) {
        status = STATUS_INVALID;
        goto done;
    }
    if (profile_error.code == heif_error_Color_profile_does_not_exist) {
        profile_error = heif_image_get_nclx_color_profile(decoded, &profile);
        if (profile_error.code != heif_error_Ok &&
            profile_error.code != heif_error_Color_profile_does_not_exist) {
            status = STATUS_INVALID;
            goto done;
        }
        if (direct_icc && profile &&
            (profile->transfer_characteristics == 16 || profile->transfer_characteristics == 18)) {
            status = STATUS_UNSUPPORTED;
            goto done;
        }
    }
    if (direct_icc || !icc_size) {
        status = direct_icc ? set_color(image, 1, 13) :
            set_color(image, profile ? profile->color_primaries : 1,
                          profile ? profile->transfer_characteristics : 13);
        if (status != 0) {
            goto done;
        }
    } else {
        image->primaries = profile ? profile->color_primaries : 2;
        image->transfer = profile ? profile->transfer_characteristics : 2;
    }
    status = check_raster_dimensions(heif_image_get_width(decoded, heif_channel_interleaved),
        heif_image_get_height(decoded, heif_channel_interleaved), large);
    if (status != 0) {
        goto done;
    }
    status = heif_unpack(decoded, image, depth, alpha, storage, storage);
    if (status != 0) {
        goto done;
    }
    struct heif_content_light_level light = {0};
    if (heif_image_handle_get_content_light_level(handle, &light)) {
        image->max_cll = (uint32_t)light.max_content_light_level * 10000U;
        image->max_fall = (uint32_t)light.max_pic_average_light_level * 10000U;
    }
    struct heif_mastering_display_colour_volume mastering = {0};
    if (heif_image_handle_get_mastering_display_colour_volume(handle, &mastering)) {
        image->mastering_max = mastering.max_display_mastering_luminance;
        image->mastering_min = mastering.min_display_mastering_luminance;
    }
    if (status == 0 && icc_size && !direct_icc) {
        status = apply_icc(image, icc, icc_size, 3);
    }
    if (status == 0 && gain) {
        status = decode_apple_gain(handle, gain, image);
        if (status == 0) {
            status = heif_gain_geometry(context, handle, gain, image, NULL);
        }
    }
done:
    free(icc);
    if (gain) {
        heif_image_handle_release(gain);
    }
    if (profile) {
        heif_nclx_color_profile_free(profile);
    }
    if (options) {
        heif_decoding_options_free(options);
    }
    if (decoded) {
        heif_image_release(decoded);
    }
    if (handle) {
        heif_image_handle_release(handle);
    }
    heif_context_free(context);
    return status;
}
