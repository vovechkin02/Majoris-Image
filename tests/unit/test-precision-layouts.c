#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>

#include <glib.h>
#include <openjpeg.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <tiffio.h>
#include <unistd.h>

#include "jp2-codestream.h"
#include "jp2-precision.h"

/** Reopens a reversible JPEG 2000 output and checks its exact selected component samples. */
static void verify_jp2(const char *path, unsigned depth, const char *layout, bool raw)
{
    bool gray = !strncmp(layout, "grayscale", 9);
    bool alpha = !strcmp(layout, "rgba") || !strcmp(layout, "grayscale-alpha");
    unsigned channels = (gray ? 1 : 3) + (alpha ? 1 : 0);
    uint16_t samples[3 * 5 * 4];
    for (unsigned index = 0; index < 15; index++) {
        samples[index * 4] = (uint16_t)(index * 4211);
        samples[index * 4 + 1] = gray ? samples[index * 4] : (uint16_t)(index * 1234);
        samples[index * 4 + 2] = gray ? samples[index * 4] : (uint16_t)(65535 - index * 2000);
        samples[index * 4 + 3] = alpha ? (uint16_t)(index * 4331) : 65535;
    }
    assert(image_jp2_write_samples(path, 3, 5, 4, 16, samples, depth, layout, raw));
    assert(image_jp2_sample_depth(path) == depth);
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    opj_codec_t *codec = opj_create_decompress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
    opj_image_t *image = NULL;
    assert(codec && stream && opj_setup_decoder(codec, &parameters));
    assert(opj_read_header(stream, codec, &image) && image->numcomps == channels);
    assert(opj_decode(codec, stream, image) && opj_end_decompress(codec, stream));
    assert(image->x1 == 3 && image->y1 == 5);
    unsigned maximum = (1U << depth) - 1;
    for (unsigned channel = 0; channel < channels; channel++) {
        assert(image->comps[channel].prec == depth && !image->comps[channel].sgnd);
        assert(image->comps[channel].w == 3 && image->comps[channel].h == 5);
        if (!raw) {
            assert(image->comps[channel].alpha == (alpha && channel == channels - 1));
        }
        for (unsigned index = 0; index < 15; index++) {
            unsigned source = alpha && channel == channels - 1 ? 3 : channel;
            unsigned expected = (samples[index * 4 + source] * maximum + 32767U) / 65535U;
            assert(image->comps[channel].data[index] == (int32_t)expected);
        }
    }
    opj_image_destroy(image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    assert(!unlink(path));
    if (gray) {
        samples[1] ^= 1;
        assert(!image_jp2_write_samples(path, 3, 5, 4, 16, samples, depth, layout, raw));
        assert(access(path, F_OK) != 0);
    }
    if (alpha) {
        assert(!image_jp2_write_samples(path, 3, 5, 4, 16, samples, depth, layout, true));
    }
}

/** Tests irreversible high-precision RGB/gray codestreams using the real decoder. */
static void verify_lossy_jp2(const char *path, unsigned depth, bool raw, bool gray)
{
    enum { WIDTH = 64, HEIGHT = 48 };
    uint16_t samples[WIDTH * HEIGHT * 3];
    unsigned channels = gray ? 1 : 3;
    unsigned maximum = (1U << depth) - 1;
    for (unsigned y = 0; y < HEIGHT; y++) {
        for (unsigned x = 0; x < WIDTH; x++) {
            size_t index = (y * WIDTH + x) * 3;
            samples[index] = (uint16_t)(x * 701U + y * 312U);
            samples[index + 1] = gray ? samples[index] : (uint16_t)(x * 221U + y * 823U);
            samples[index + 2] = gray ? samples[index] : (uint16_t)(65535U - samples[index]);
        }
    }
    const char *layout = gray ? "grayscale" : "rgb";
    assert(image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                          depth, layout, raw, false, 90));
    assert(image_jp2_sample_depth(path) == depth);
    opj_dparameters_t parameters;
    opj_set_default_decoder_parameters(&parameters);
    opj_codec_t *codec = opj_create_decompress(raw ? OPJ_CODEC_J2K : OPJ_CODEC_JP2);
    opj_stream_t *stream = opj_stream_create_default_file_stream(path, OPJ_TRUE);
    opj_image_t *image = NULL;
    assert(codec && stream && opj_setup_decoder(codec, &parameters));
    assert(opj_read_header(stream, codec, &image) && image->numcomps == channels);
    opj_codestream_info_v2_t *info = opj_get_cstr_info(codec);
    assert(info && info->m_default_tile_info.tccp_info);
    for (unsigned c = 0; c < channels; c++) {
        // JPEG 2000's 9/7 irreversible transform has qmfbid zero.
        assert(info->m_default_tile_info.tccp_info[c].qmfbid == 0);
    }
    opj_destroy_cstr_info(&info);
    assert(opj_decode(codec, stream, image) && opj_end_decompress(codec, stream));
    assert(image->x1 == WIDTH && image->y1 == HEIGHT);
    double squared_error = 0;
    for (unsigned c = 0; c < channels; c++) {
        assert(image->comps[c].prec == depth && !image->comps[c].sgnd);
        assert(image->comps[c].w == WIDTH && image->comps[c].h == HEIGHT);
        for (unsigned i = 0; i < WIDTH * HEIGHT; i++) {
            unsigned expected = (samples[i * 3 + c] * maximum + 32767U) / 65535U;
            double error = (image->comps[c].data[i] - (double)expected) / maximum;
            squared_error += error * error;
        }
    }
    // This smooth fixture must remain visually accurate at the selected quality.
    assert(squared_error / (WIDTH * HEIGHT * channels) < 0.0001);
    opj_image_destroy(image);
    opj_stream_destroy(stream);
    opj_destroy_codec(codec);
    assert(!unlink(path));
    assert(!image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                           depth, "rgba", raw, false, 90));
    assert(!image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                           depth, layout, raw, false, 0));
    assert(!image_jp2_write_samples_quality(path, WIDTH, HEIGHT, 3, 16, samples,
                                           depth, layout, raw, false, 101));
    assert(access(path, F_OK) != 0);
}

/** Runs exact JPEG 2000 precision round trips and rejects malformed source choices. */
int main(void)
{
    char path[] = "/tmp/imagekit-precision-layouts-XXXXXX";
    int descriptor = mkstemp(path);
    assert(descriptor >= 0 && !close(descriptor));
    const unsigned depths[] = {8, 10, 12, 16};
    for (unsigned index = 0; index < sizeof(depths) / sizeof(depths[0]); index++) {
        verify_jp2(path, depths[index], "rgb", false);
        verify_jp2(path, depths[index], "rgb", true);
        verify_jp2(path, depths[index], "grayscale", false);
        verify_jp2(path, depths[index], "grayscale", true);
        verify_jp2(path, depths[index], "rgba", false);
        verify_jp2(path, depths[index], "grayscale-alpha", false);
        verify_lossy_jp2(path, depths[index], false, false);
        verify_lossy_jp2(path, depths[index], false, true);
        verify_lossy_jp2(path, depths[index], true, false);
        verify_lossy_jp2(path, depths[index], true, true);
    }
    FILE *file = fopen(path, "wb");
    assert(file && fwrite("\xff\x4f\xff\x51", 1, 4, file) == 4 && !fclose(file));
    assert(image_jp2_sample_depth(path) == 0 && !unlink(path));
    return 0;
}
