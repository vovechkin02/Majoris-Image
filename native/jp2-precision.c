#include <math.h>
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
    bool signed_samples = !strcmp(layout, "signed-rgb") || !strcmp(layout, "signed-gray");
    bool subsampled = !strcmp(layout, "ycbcr422") || !strcmp(layout, "ycbcr420");
    bool gray = !strcmp(layout, "grayscale") || !strcmp(layout, "grayscale-alpha") ||
        !strcmp(layout, "signed-gray");
    bool alpha = !strcmp(layout, "rgba") || !strcmp(layout, "grayscale-alpha");
    if ((!gray && !alpha && !signed_samples && !subsampled && strcmp(layout, "rgb")) ||
        (raw && (alpha || subsampled)) || (subsampled && lossless) ||
        (!lossless && alpha) ||
        !validate_samples(pixels, (size_t)width * height, bands, input_depth, gray, alpha)) {
        return false;
    }
    unsigned channels = (gray ? 1 : 3) + (alpha ? 1 : 0);
    unsigned chroma_y = !strcmp(layout, "ycbcr420") ? 2 : 1;
    opj_image_cmptparm_t components[4] = {0};
    for (unsigned channel = 0; channel < channels; channel++) {
        components[channel].dx = components[channel].dy = 1;
        components[channel].w = width;
        components[channel].h = height;
        components[channel].prec = depth;
        components[channel].sgnd = signed_samples;
        if (subsampled && channel) {
            components[channel].dx = 2;
            components[channel].dy = chroma_y;
            components[channel].w = (width + 1) / 2;
            components[channel].h = (height + chroma_y - 1) / chroma_y;
        }
    }
    opj_image_t *image = opj_image_create(channels, components,
        gray ? OPJ_CLRSPC_GRAY : subsampled ? OPJ_CLRSPC_SYCC : OPJ_CLRSPC_SRGB);
    if (!image) {
        return false;
    }
    image->x1 = width;
    image->y1 = height;
    if (alpha) {
        image->comps[channels - 1].alpha = 1;
    }
    unsigned maximum = (1U << depth) - 1;
    if (subsampled) {
        // JP2 enumerated sYCC uses full-range BT.601 luma/chroma coefficients.
        for (unsigned channel = 0; channel < 3; channel++) {
            unsigned dx = components[channel].dx, dy = components[channel].dy;
            for (unsigned y = 0; y < components[channel].h; y++) {
                for (unsigned x = 0; x < components[channel].w; x++) {
                    double sum = 0;
                    unsigned count = 0;
                    for (unsigned sy = y * dy; sy < height && sy < (y + 1) * dy; sy++) {
                        for (unsigned sx = x * dx; sx < width && sx < (x + 1) * dx; sx++) {
                            size_t offset = ((size_t)sy * width + sx) * bands;
                            double red = get_sample(pixels, offset, input_depth) / 65535.0;
                            double green = get_sample(pixels, offset + 1, input_depth) / 65535.0;
                            double blue = get_sample(pixels, offset + 2, input_depth) / 65535.0;
                            double luma = 0.299 * red + 0.587 * green + 0.114 * blue;
                            sum += channel == 0 ? luma : channel == 1 ?
                                (blue - luma) / 1.772 : (red - luma) / 1.402;
                            count++;
                        }
                    }
                    double value = sum / count * maximum + (channel ? (1U << (depth - 1)) : 0);
                    image->comps[channel].data[(size_t)y * components[channel].w + x] =
                        (int32_t)lround(fmin(maximum, fmax(0, value)));
                }
            }
        }
    } else {
        for (size_t index = 0; index < (size_t)width * height; index++) {
            for (unsigned channel = 0; channel < channels; channel++) {
                bool opacity = alpha && channel == channels - 1;
                unsigned value = opacity && bands == 3 ? 65535 :
                    get_sample(pixels, index * bands + (opacity ? 3 : channel), input_depth);
                int32_t quantized = (int32_t)((value * maximum + 32767U) / 65535U);
                image->comps[channel].data[index] = quantized -
                    (signed_samples ? (int32_t)(1U << (depth - 1)) : 0);
            }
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
    parameters.tcp_mct = !gray && !subsampled && !signed_samples;
    parameters.numresolution = 1;
    unsigned minimum_edge = width < height ? width : height;
    if (subsampled) {
        unsigned cw = components[1].w, ch = components[1].h;
        minimum_edge = cw < ch ? cw : ch;
    }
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
