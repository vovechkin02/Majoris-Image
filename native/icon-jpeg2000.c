#include <openjpeg.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "icon-jpeg2000.h"

#define JP2_ICON_EDGE_LIMIT 1024U
#define JP2_ICON_BYTE_LIMIT (64U * 1024 * 1024)
#define JP2_ICON_TILE_LIMIT 1024U
#define JP2_ICON_ICC_LIMIT (16U * 1024 * 1024)

/** Owns or borrows a bounded, seekable memory stream for OpenJPEG. */
typedef struct {
    const uint8_t *input;
    size_t length;
    size_t position;
} IconJp2Buffer;

/** Checks the JPEG 2000 file signature without trusting a filename extension. */
bool image_icon_jp2_signature(const uint8_t *data, size_t length)
{
    static const uint8_t signature[] = {0, 0, 0, 12, 'j', 'P', ' ', ' ', 13, 10, 135, 10};
    return data && ((length >= sizeof(signature) && !memcmp(data, signature, sizeof(signature))) ||
        (length >= 4 && !memcmp(data, "\xff\x4f\xff\x51", 4)));
}

/** Returns bytes from the input without crossing the enclosing ICNS element. */
static OPJ_SIZE_T read_buffer(void *target, OPJ_SIZE_T length, void *user_data)
{
    IconJp2Buffer *buffer = user_data;
    size_t remaining = buffer->length - buffer->position;
    size_t count = length < remaining ? length : remaining;
    if (!count) {
        return (OPJ_SIZE_T)-1;
    }
    memcpy(target, buffer->input + buffer->position, count);
    buffer->position += count;
    return count;
}

/** Moves to an absolute stream position within the input or output budget. */
static OPJ_BOOL seek_buffer(OPJ_OFF_T offset, void *user_data)
{
    IconJp2Buffer *buffer = user_data;
    if (offset < 0 || (uint64_t)offset > JP2_ICON_BYTE_LIMIT ||
        (size_t)offset > buffer->length) {
        return OPJ_FALSE;
    }
    buffer->position = (size_t)offset;
    return OPJ_TRUE;
}

/** Moves relative to the current stream position using checked arithmetic. */
static OPJ_OFF_T skip_buffer(OPJ_OFF_T offset, void *user_data)
{
    IconJp2Buffer *buffer = user_data;
    if (offset < -(OPJ_OFF_T)buffer->position ||
        offset > (OPJ_OFF_T)(JP2_ICON_BYTE_LIMIT - buffer->position) ||
        !seek_buffer((OPJ_OFF_T)buffer->position + offset, buffer)) {
        return -1;
    }
    return offset;
}

/** Creates a borrowed bounded stream for one encode or decode transaction. */
static opj_stream_t *create_stream(IconJp2Buffer *buffer)
{
    opj_stream_t *stream = opj_stream_create(32768, OPJ_TRUE);
    if (!stream) {
        return NULL;
    }
    opj_stream_set_user_data(stream, buffer, NULL);
    opj_stream_set_user_data_length(stream, buffer->length);
    opj_stream_set_seek_function(stream, seek_buffer);
    opj_stream_set_skip_function(stream, skip_buffer);
    opj_stream_set_read_function(stream, read_buffer);
    return stream;
}

/** Accepts only bounded, full-resolution, co-sited integer color and alpha components. */
static bool valid_geometry(const opj_image_t *image, unsigned edge)
{
    if (!image || image->x0 || image->y0 || image->x1 != edge || image->y1 != edge ||
        !image->numcomps || image->numcomps > 4 || image->icc_profile_len > JP2_ICON_ICC_LIMIT) {
        return false;
    }
    for (unsigned channel = 0; channel < image->numcomps; channel++) {
        const opj_image_comp_t *component = &image->comps[channel];
        if (component->x0 || component->y0 || component->dx != 1 || component->dy != 1 ||
            component->w != edge || component->h != edge || component->sgnd ||
            !component->prec || component->prec > 16) {
            return false;
        }
    }
    return true;
}

/** Transfers decoded unsigned integer samples and an optional RGB/gray ICC to Magick. */
static bool import_image(MagickWand *wand, const opj_image_t *image, unsigned edge)
{
    unsigned channels = image->numcomps;
    bool gray = channels <= 2;
    bool alpha = channels == 2 || channels == 4;
    if ((alpha && image->comps[channels - 1].alpha != 1) ||
        (gray && image->color_space != OPJ_CLRSPC_GRAY &&
         image->color_space != OPJ_CLRSPC_UNSPECIFIED && image->color_space != OPJ_CLRSPC_UNKNOWN) ||
        (!gray && image->color_space != OPJ_CLRSPC_SRGB &&
         image->color_space != OPJ_CLRSPC_UNSPECIFIED && image->color_space != OPJ_CLRSPC_UNKNOWN)) {
        return false;
    }
    unsigned depth = 8;
    for (unsigned channel = 0; channel < channels; channel++) {
        if (!image->comps[channel].data ||
            (channel < channels - (alpha ? 1U : 0U) && image->comps[channel].alpha)) {
            return false;
        }
        if (image->comps[channel].prec > 8) {
            depth = 16;
        }
    }
    size_t pixels = (size_t)edge * edge;
    unsigned output_channels = gray ? (alpha ? 2 : 1) : channels;
    uint16_t *samples = g_try_malloc(pixels * output_channels * sizeof(*samples));
    if (!samples) {
        return false;
    }
    bool valid = true;
    for (size_t pixel = 0; valid && pixel < pixels; pixel++) {
        for (unsigned channel = 0; channel < channels; channel++) {
            const opj_image_comp_t *component = &image->comps[channel];
            int32_t value = component->data[pixel];
            uint32_t maximum = (1U << component->prec) - 1;
            if (value < 0 || (uint32_t)value > maximum) {
                valid = false;
                break;
            }
            samples[pixel * output_channels + channel] =
                (uint16_t)(((uint64_t)value * 65535U + maximum / 2) / maximum);
        }
    }
    const char *map = gray ? (alpha ? "IA" : "I") : (alpha ? "RGBA" : "RGB");
    valid = valid && MagickConstituteImage(wand, edge, edge, map, ShortPixel, samples) != MagickFalse &&
        MagickSetImageColorspace(wand, gray ? GRAYColorspace : sRGBColorspace) != MagickFalse &&
        MagickSetImageDepth(wand, depth) != MagickFalse;
    if (valid && image->icc_profile_len) {
        valid = image->icc_profile_buf && MagickSetImageProfile(wand, "icc", image->icc_profile_buf,
            image->icc_profile_len) != MagickFalse;
    }
    g_free(samples);
    return valid;
}

/** Probes or decodes a JPEG 2000 element with identical geometry and tile restrictions. */
static bool read_icon(MagickWand *wand, const uint8_t *data, size_t length, unsigned edge)
{
    if (!edge || edge > JP2_ICON_EDGE_LIMIT || length > JP2_ICON_BYTE_LIMIT ||
        !image_icon_jp2_signature(data, length)) {
        return false;
    }
    IconJp2Buffer buffer = {.input = data, .length = length};
    opj_codec_t *codec = opj_create_decompress(data[0] == 0xff ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    opj_stream_t *stream = create_stream(&buffer);
    opj_image_t *image = NULL;
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    bool valid = codec && stream && opj_setup_decoder(codec, &parameters) &&
        opj_decoder_set_strict_mode(codec, OPJ_TRUE) &&
        opj_read_header(stream, codec, &image) && valid_geometry(image, edge);
    opj_codestream_info_v2_t *info = valid ? opj_get_cstr_info(codec) : NULL;
    valid = valid && info && info->tdx && info->tdy &&
        info->tdx <= JP2_ICON_EDGE_LIMIT && info->tdy <= JP2_ICON_EDGE_LIMIT &&
        (uint64_t)info->tw * info->th <= JP2_ICON_TILE_LIMIT;
    if (info) {
        opj_destroy_cstr_info(&info);
    }
    if (valid && wand) {
        valid = opj_decode(codec, stream, image) && opj_end_decompress(codec, stream) &&
            valid_geometry(image, edge) && import_image(wand, image, edge);
    }
    if (image) {
        opj_image_destroy(image);
    }
    if (stream) {
        opj_stream_destroy(stream);
    }
    if (codec) {
        opj_destroy_codec(codec);
    }
    return valid;
}

/** Validates the header without materializing the image. */
bool image_icon_jp2_probe(const uint8_t *data, size_t length, unsigned edge)
{
    return read_icon(NULL, data, length, edge);
}

/** Reads the selected bounded JPEG 2000 icon into the existing raster adapter. */
bool image_icon_jp2_decode(MagickWand *wand, const uint8_t *data, size_t length, unsigned edge)
{
    return wand && read_icon(wand, data, length, edge);
}
