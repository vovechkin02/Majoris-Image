#include <openjpeg.h>
#include <stdio.h>
#include <string.h>

#include "jp2-codestream.h"
#include "jp2-precision.h"

#define JP2_SAMPLE_LIMIT (8ULL * 1024 * 1024)
#define JP2_EDGE_LIMIT 32768U

/** Reads one normalized unsigned sample without changing its source precision. */
static unsigned get_sample(const void *pixels, size_t index, unsigned input_depth)
{
    return input_depth == 8 ? ((const uint8_t *)pixels)[index] * 257U :
        ((const uint16_t *)pixels)[index];
}

/** Checks exact neutral color and alpha requirements before allocating codec buffers. */
static bool validate_samples(const void *pixels, size_t count, unsigned bands,
                             unsigned input_depth, bool gray, bool alpha)
{
    for (size_t index = 0; index < count; index++) {
        size_t offset = index * bands;
        unsigned red = get_sample(pixels, offset, input_depth);
        if ((gray && (red != get_sample(pixels, offset + 1, input_depth) ||
                      red != get_sample(pixels, offset + 2, input_depth))) ||
            (!alpha && bands == 4 && get_sample(pixels, offset + 3, input_depth) != 65535)) {
            return false;
        }
    }
    return true;
}

/** Writes one explicit JPEG 2000 profile with bounded precision and quality. */
bool image_jp2_write_samples_quality(const char *path, uint32_t width, uint32_t height,
                             unsigned bands, unsigned input_depth, const void *pixels,
                             unsigned depth, const char *layout, bool raw, bool lossless,
                                     unsigned quality)
{
    if (!path || !pixels || !layout || !width || !height || width > JP2_EDGE_LIMIT ||
        height > JP2_EDGE_LIMIT || (uint64_t)width * height > JP2_SAMPLE_LIMIT ||
        (bands != 3 && bands != 4) || (input_depth != 8 && input_depth != 16) ||
        (depth != 8 && depth != 10 && depth != 12 && depth != 16) || depth > input_depth ||
        quality < 1 || quality > 100) {
        return false;
    }
    bool gray = !strcmp(layout, "grayscale") || !strcmp(layout, "grayscale-alpha");
    bool alpha = !strcmp(layout, "rgba") || !strcmp(layout, "grayscale-alpha");
    if ((!gray && !alpha && strcmp(layout, "rgb")) || (raw && alpha) ||
        (!lossless && alpha) ||
        !validate_samples(pixels, (size_t)width * height, bands, input_depth, gray, alpha)) {
        return false;
    }
    unsigned channels = (gray ? 1 : 3) + (alpha ? 1 : 0);
    opj_image_cmptparm_t components[4] = {0};
    for (unsigned channel = 0; channel < channels; channel++) {
        components[channel].dx = components[channel].dy = 1;
        components[channel].w = width;
        components[channel].h = height;
        components[channel].prec = depth;
        components[channel].sgnd = 0;
    }
    opj_image_t *image = opj_image_create(channels, components,
        gray ? OPJ_CLRSPC_GRAY : OPJ_CLRSPC_SRGB);
    if (!image) {
        return false;
    }
    image->x1 = width;
    image->y1 = height;
    if (alpha) {
        image->comps[channels - 1].alpha = 1;
    }
    unsigned maximum = (1U << depth) - 1;
    for (size_t index = 0; index < (size_t)width * height; index++) {
        for (unsigned channel = 0; channel < channels; channel++) {
            bool opacity = alpha && channel == channels - 1;
            unsigned value = opacity && bands == 3 ? 65535 :
                get_sample(pixels, index * bands + (opacity ? 3 : channel), input_depth);
            image->comps[channel].data[index] = (int32_t)((value * maximum + 32767U) / 65535U);
        }
    }
    opj_cparameters_t parameters;
    opj_set_default_encoder_parameters(&parameters);
    parameters.tcp_numlayers = 1;
    if (lossless) {
        parameters.cp_disto_alloc = 1;
        parameters.tcp_rates[0] = 0;
    } else {
        // A quality of 1–100 maps to a 20–60 dB target, not a guaranteed error bound.
        parameters.cp_fixed_quality = 1;
        parameters.tcp_distoratio[0] = 20.0f + 40.0f * (quality - 1) / 99.0f;
        parameters.irreversible = 1;
    }
    parameters.tcp_mct = !gray;
    parameters.numresolution = 1;
    unsigned minimum_edge = width < height ? width : height;
    for (unsigned edge = minimum_edge;
         edge >= 2 && parameters.numresolution < 6; edge /= 2) {
        parameters.numresolution++;
    }
    opj_codec_t *codec = opj_create_compress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    bool valid = codec && opj_setup_encoder(codec, &parameters, image);
    opj_stream_t *stream = valid ? opj_stream_create_default_file_stream(path, OPJ_FALSE) : NULL;
    valid = stream && opj_start_compress(codec, image, stream) &&
        opj_encode(codec, stream) && opj_end_compress(codec, stream);
    if (stream) {
        opj_stream_destroy(stream);
    }
    if (codec) {
        opj_destroy_codec(codec);
    }
    opj_image_destroy(image);
    valid = valid && image_jp2_sample_depth(path) == depth;
    if (!valid) {
        remove(path);
    }
    return valid;
}

/** Preserves the reversible sample-layout entry point and its exact default. */
bool image_jp2_write_samples(const char *path, uint32_t width, uint32_t height,
                             unsigned bands, unsigned input_depth, const void *pixels,
                             unsigned depth, const char *layout, bool raw)
{
    return image_jp2_write_samples_quality(path, width, height, bands, input_depth, pixels,
                                            depth, layout, raw, true, 100);
}
