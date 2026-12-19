#include "decode-private.h"

#include <stdlib.h>
#include <string.h>

#include <openjpeg.h>

/** Bounded read-only JPEG 2000 input for a standalone image or embedded icon. */
typedef struct Jp2Input {
    /** Borrowed encoded bytes. */
    const uint8_t *data;
    /** Accessible byte count. */
    size_t size;
    /** Current read position. */
    size_t offset;
} Jp2Input;

/** Reads from the bounded stream, reporting EOF according to OpenJPEG's contract. */
static OPJ_SIZE_T
jp2_read(void *destination, OPJ_SIZE_T length, void *user)
{
    Jp2Input *input = user;
    if (length > input->size - input->offset) {
        length = input->size - input->offset;
    }
    if (!length) {
        return (OPJ_SIZE_T)-1;
    }
    memcpy(destination, input->data + input->offset, length);
    input->offset += length;
    return length;
}

/** Seeks to an absolute in-range stream position. */
static OPJ_BOOL
jp2_seek(OPJ_OFF_T position, void *user)
{
    Jp2Input *input = user;
    if (position < 0 || (uint64_t)position > input->size) {
        return OPJ_FALSE;
    }
    input->offset = (size_t)position;
    return OPJ_TRUE;
}

/** Skips a signed number of bytes without overflowing the bounded stream. */
static OPJ_OFF_T
jp2_skip(OPJ_OFF_T length, void *user)
{
    Jp2Input *input = user;
    if (length < -(OPJ_OFF_T)input->offset || length > (OPJ_OFF_T)(input->size - input->offset)) {
        return -1;
    }
    input->offset = (size_t)((OPJ_OFF_T)input->offset + length);
    return length;
}

/** Validates component extents and precision before decoding or accessing samples. */
static int
jp2_layout(const opj_image_t *source, uint32_t *width, uint32_t *height, uint32_t *depth,
           int *profile_conversion)
{
    if (!source || source->x1 <= source->x0 || source->y1 <= source->y0) {
        return STATUS_INVALID;
    }
    *width = source->x1 - source->x0;
    *height = source->y1 - source->y0;
    *profile_conversion = source->icc_profile_len != 0;
    if (*profile_conversion && (uint64_t)*width * *height > MAX_PIXELS &&
        source->color_space != OPJ_CLRSPC_CMYK &&
        icc_is_srgb(source->icc_profile_buf, source->icc_profile_len)) {
        *profile_conversion = 0;
    }
    int status = check_raster_dimensions(*width, *height, !*profile_conversion);
    if (status) {
        return status;
    }
    if (!source->numcomps || source->numcomps > 4) {
        return STATUS_UNSUPPORTED;
    }
    *depth = 1;
    for (unsigned int c = 0; c < source->numcomps; c++) {
        const opj_image_comp_t *component = &source->comps[c];
        if (!component->prec || component->prec > 16 ||
            !component->dx || !component->dy || !component->w || !component->h ||
            component->w > *width || component->h > *height ||
            component->x0 != ((uint64_t)source->x0 + component->dx - 1) / component->dx ||
            component->y0 != ((uint64_t)source->y0 + component->dy - 1) / component->dy ||
            (uint64_t)component->x0 + component->w !=
                ((uint64_t)source->x1 + component->dx - 1) / component->dx ||
            (uint64_t)component->y0 + component->h !=
                ((uint64_t)source->y1 + component->dy - 1) / component->dy) {
            return STATUS_UNSUPPORTED;
        }
        if (component->prec > *depth) {
            *depth = component->prec;
        }
    }
    return 0;
}

/** Reads an aligned, validated component sample as an unsigned normalized integer. */
static int
jp2_sample(const opj_image_comp_t *component, uint32_t x, uint32_t y, uint32_t *sample)
{
    size_t index = (size_t)(y / component->dy) * component->w + x / component->dx;
    int32_t value = component->data[index];
    int32_t bias = component->sgnd ? 1 << (component->prec - 1) : 0;
    int64_t adjusted = (int64_t)value + bias;
    uint32_t limit = (1U << component->prec) - 1;
    if (adjusted < 0 || adjusted > limit) {
        return STATUS_INVALID;
    }
    *sample = (uint32_t)adjusted;
    return 0;
}

/** Rounds a normalized color sample into the common integer storage range. */
static uint32_t
jp2_quantize(double value, uint32_t maximum)
{
    return value <= 0 ? 0 : value >= 1 ? maximum : (uint32_t)(value * maximum + 0.5);
}

/** Converts qualified gray, RGB, sYCC or CMYK components into straight RGBA. */
static int
jp2_pixels(const opj_image_t *source, Image *image)
{
    uint32_t width, height, depth;
    int profile_conversion;
    int status = jp2_layout(source, &width, &height, &depth, &profile_conversion);
    if (status) {
        return status;
    }
    int gray = source->numcomps <= 2;
    int ycc = source->color_space == OPJ_CLRSPC_SYCC;
    int cmyk = source->color_space == OPJ_CLRSPC_CMYK;
    int alpha = !cmyk && (source->numcomps == 2 || source->numcomps == 4);
    if ((cmyk && source->numcomps != 4) || (ycc && gray) ||
        (!cmyk && !ycc && source->color_space != OPJ_CLRSPC_UNSPECIFIED &&
         source->color_space != OPJ_CLRSPC_UNKNOWN &&
         source->color_space != (gray ? OPJ_CLRSPC_GRAY : OPJ_CLRSPC_SRGB))) {
        return STATUS_UNSUPPORTED;
    }
    for (unsigned int c = 0; c < source->numcomps; c++) {
        const opj_image_comp_t *component = &source->comps[c];
        int chroma = ycc && (c == 1 || c == 2);
        if (!component->data || (component->alpha && c != source->numcomps - 1) ||
            component->alpha > 2 || (component->alpha && !alpha) ||
            (!chroma && (component->dx != 1 || component->dy != 1)) ||
            (chroma && (component->dx > 2 || component->dy > 2 ||
                source->x0 % component->dx || source->y0 % component->dy))) {
            return STATUS_UNSUPPORTED;
        }
    }
    if (ycc && (source->comps[1].dx != source->comps[2].dx ||
                source->comps[1].dy != source->comps[2].dy)) {
        return STATUS_UNSUPPORTED;
    }
    uint32_t storage = depth > 8 ? 16 : 8;
    status = allocate_image(image, width, height, depth, storage, alpha);
    if (status) {
        return status;
    }
    uint32_t maximum = storage == 16 ? 65535 : 255;
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < width; x++) {
            double values[4] = {0, 0, 0, 1};
            for (unsigned int c = 0; c < source->numcomps; c++) {
                const opj_image_comp_t *component = &source->comps[c];
                uint32_t sample;
                status = jp2_sample(component, x, y, &sample);
                if (status) {
                    return status;
                }
                unsigned int channel = alpha && c == source->numcomps - 1 ? 3 : c;
                double value = sample;
                if (ycc && (c == 1 || c == 2)) {
                    value -= 1U << (component->prec - 1);
                }
                values[channel] = value / ((1U << component->prec) - 1);
            }
            if (gray) {
                values[1] = values[2] = values[0];
            } else if (ycc) {
                double luminance = values[0], cb = values[1], cr = values[2];
                values[0] = luminance + 1.402 * cr;
                values[1] = luminance - 0.344136 * cb - 0.714136 * cr;
                values[2] = luminance + 1.772 * cb;
            } else if (cmyk && !source->icc_profile_len) {
                for (unsigned int c = 0; c < 3; c++) {
                    values[c] = (1 - values[c]) * (1 - values[3]);
                }
                values[3] = 1;
            }
            if (alpha && source->comps[source->numcomps - 1].alpha == 2) {
                for (unsigned int c = 0; c < 3; c++) {
                    values[c] = values[3] ? values[c] / values[3] : 0;
                }
            }
            size_t index = ((size_t)y * width + x) * 4;
            for (unsigned int c = 0; c < 4; c++) {
                uint32_t value = jp2_quantize(values[c], maximum);
                if (storage == 16) {
                    ((uint16_t *)image->pixels)[index + c] = value;
                } else {
                    image->pixels[index + c] = value;
                }
            }
        }
    }
    if (profile_conversion) {
        return apply_icc(image, source->icc_profile_buf, source->icc_profile_len,
                         cmyk ? 4 : gray ? 1 : 3);
    }
    return 0;
}

/** Decodes a bounded JP2 container or raw J2K codestream using OpenJPEG. */
int
decode_jp2(const uint8_t *data, size_t size, Image *image, int codestream, int icon)
{
    Jp2Input input = {data, size, 0};
    opj_stream_t *stream = opj_stream_default_create(OPJ_TRUE);
    opj_codec_t *codec = opj_create_decompress(codestream ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    opj_image_t *source = NULL;
    int status = STATUS_LIMIT;
    if (!stream || !codec) {
        goto done;
    }
    opj_stream_set_user_data(stream, &input, NULL);
    opj_stream_set_user_data_length(stream, size);
    opj_stream_set_read_function(stream, jp2_read);
    opj_stream_set_skip_function(stream, jp2_skip);
    opj_stream_set_seek_function(stream, jp2_seek);
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    if (!opj_setup_decoder(codec, &parameters) || !opj_decoder_set_strict_mode(codec, OPJ_TRUE) ||
        !opj_read_header(stream, codec, &source)) {
        status = STATUS_INVALID;
        goto done;
    }
    uint32_t width, height, depth;
    int profile_conversion;
    status = jp2_layout(source, &width, &height, &depth, &profile_conversion);
    if (status) {
        goto done;
    }
    // ICNS contains square icon representations of at most 1024 physical pixels.
    if (icon && (width != height || width > 1024)) {
        status = STATUS_INVALID;
        goto done;
    }
    if (!opj_decode(codec, stream, source) || !opj_end_decompress(codec, stream)) {
        status = STATUS_INVALID;
        goto done;
    }
    status = jp2_pixels(source, image);
done:
    if (source) {
        opj_image_destroy(source);
    }
    if (codec) {
        opj_destroy_codec(codec);
    }
    if (stream) {
        opj_stream_destroy(stream);
    }
    return status;
}

/** Retains the stricter square-icon boundary while sharing the standalone decoder. */
int
decode_icon_jp2(const uint8_t *data, size_t size, Image *image)
{
    return decode_jp2(data, size, image, 0, 1);
}
