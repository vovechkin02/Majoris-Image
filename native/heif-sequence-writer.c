#include "sequence-codecs.h"

#include "heif-hdr-metadata.h"
#include "heif-sequence-metadata.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <glib.h>

#include <libheif/heif.h>
#include <libheif/heif_security.h>
#include <libheif/heif_sequences.h>

#define HEIF_SEQUENCE_MAX_PIXELS 16777216u
#define HEIF_SEQUENCE_MAX_BYTES 268435456u
#define HEIF_SEQUENCE_MAX_EDGE 16383u

/** Owns a HEVC image-sequence track, encoder, and immutable color contract. */
struct HeifSequenceWriter {
    heif_context *context;
    heif_encoder *encoder;
    heif_track *track;
    heif_color_profile_nclx *profile;
    heif_sequence_encoding_options *options;
    unsigned width, height, depth, transfer, loops;
    uint32_t timescale;
    bool has_transparency;
};

/** Checks the actual HEVC codecs, rather than advertising a missing plugin. */
bool image_heif_sequence_available(void)
{
    return heif_have_encoder_for_format(heif_compression_HEVC) &&
           heif_have_decoder_for_format(heif_compression_HEVC);
}

/** Creates a pict track, never a vide track, with an exact negotiated timebase. */
HeifSequenceWriter *image_heif_sequence_create(unsigned width, unsigned height, unsigned depth,
                                               unsigned transfer, unsigned loops, int quality,
                                               uint32_t timescale)
{
    if (!timescale || !image_heif_sequence_available() || !width || !height ||
        width > HEIF_SEQUENCE_MAX_EDGE || height > HEIF_SEQUENCE_MAX_EDGE ||
        (uint64_t)width * height > HEIF_SEQUENCE_MAX_PIXELS ||
        (depth != 8 && depth != 10 && depth != 12) ||
        (transfer != 13 && transfer != 14 && transfer != 16 && transfer != 18) ||
        ((transfer == 16 || transfer == 18) && depth == 8) || loops > 65535 || quality < 1 || quality > 100) {
        return NULL;
    }
    HeifSequenceWriter *writer = g_try_malloc0_n(1, sizeof(*writer));
    if (!writer) {
        return NULL;
    }
    writer->width = width;
    writer->height = height;
    writer->depth = depth;
    writer->transfer = transfer;
    writer->loops = loops;
    writer->timescale = timescale;
    writer->context = heif_context_alloc();
    writer->profile = heif_nclx_color_profile_alloc();
    writer->options = heif_sequence_encoding_options_alloc();
    heif_track_options *track_options = heif_track_options_alloc();
    bool ok = writer->context && writer->profile && writer->options && track_options &&
        heif_context_get_encoder_for_format(writer->context, heif_compression_HEVC,
            &writer->encoder).code == heif_error_Ok &&
        heif_encoder_set_lossy_quality(writer->encoder, quality).code == heif_error_Ok &&
        heif_nclx_color_profile_set_color_primaries(writer->profile,
            transfer == 13 ? 1 : 9).code == heif_error_Ok &&
        heif_nclx_color_profile_set_transfer_characteristics(writer->profile,
            transfer).code == heif_error_Ok &&
        heif_nclx_color_profile_set_matrix_coefficients(writer->profile,
            transfer == 13 ? 1 : 9).code == heif_error_Ok;
    if (ok) {
        writer->profile->full_range_flag = 1;
        writer->options->output_nclx_profile = writer->profile;
        writer->options->save_alpha_channel = 1;
        writer->options->gop_structure = heif_sequence_gop_structure_intra_only;
        heif_context_set_sequence_timescale(writer->context, timescale);
        heif_context_set_number_of_sequence_repetitions(writer->context, loops);
        heif_track_options_set_timescale(track_options, timescale);
        ok = heif_context_add_visual_sequence_track(writer->context, width, height,
            heif_track_type_image_sequence, track_options, writer->options,
            &writer->track).code == heif_error_Ok;
    }
    if (track_options) {
        heif_track_options_release(track_options);
    }
    if (!ok) {
        image_heif_sequence_free(writer);
        return NULL;
    }
    return writer;
}

/** Quantizes normalized RGBA samples to the selected HEVC bit depth without changing transfer. */
bool image_heif_sequence_add(HeifSequenceWriter *writer, const unsigned char *pixels,
                             uint32_t delay_ticks)
{
    heif_image *image = NULL;
    unsigned component = writer->depth == 8 ? 1 : 2;
    enum heif_chroma chroma = component == 1 ? heif_chroma_interleaved_RGBA :
        heif_chroma_interleaved_RRGGBBAA_BE;
    bool ok = delay_ticks && heif_image_create(writer->width, writer->height,
        heif_colorspace_RGB, chroma, &image).code == heif_error_Ok &&
        heif_image_add_plane(image, heif_channel_interleaved, writer->width, writer->height,
                            writer->depth).code == heif_error_Ok &&
        heif_image_set_nclx_color_profile(image, writer->profile).code == heif_error_Ok;
    if (ok) {
        int stride = 0;
        uint8_t *plane = heif_image_get_plane(image, heif_channel_interleaved, &stride);
        size_t row_size = (size_t)writer->width * 4 * component;
        unsigned maximum = (1u << writer->depth) - 1;
        ok = plane && stride >= 0 && (size_t)stride >= row_size;
        for (unsigned y = 0; ok && y < writer->height; y++) {
            const unsigned char *src = pixels + y * row_size;
            uint8_t *dst = plane + (size_t)y * stride;
            for (unsigned c = 0; c < writer->width * 4; c++) {
                unsigned value = component == 1 ? src[c] :
                    ((unsigned)src[2 * c] << 8) | src[2 * c + 1];
                if (c % 4 == 3 && value != (component == 1 ? 255u : 65535u)) {
                    writer->has_transparency = true;
                }
                if (component == 1) {
                    dst[c] = value;
                } else {
                    value = (value * maximum + 32767) / 65535;
                    dst[2 * c] = value >> 8;
                    dst[2 * c + 1] = value;
                }
            }
        }
        if (ok) {
            heif_image_set_duration(image, delay_ticks);
            ok = heif_track_encode_sequence_image(writer->track, image, writer->encoder,
                                                  writer->options).code == heif_error_Ok;
        }
    }
    if (image) {
        heif_image_release(image);
    }
    return ok;
}

/** Reopens a bounded HEIF result and selects only its image-sequence track. */
static heif_track *find_image_track(heif_context *context)
{
    int count = heif_context_number_of_sequence_tracks(context);
    uint32_t ids[64];
    if (count < 1 || count > 64) {
        return NULL;
    }
    heif_context_get_track_ids(context, ids);
    heif_track *chosen = NULL;
    for (int i = 0; i < count; i++) {
        heif_track *track = heif_context_get_track(context, ids[i]);
        if (!track) {
            heif_track_release(chosen);
            return NULL;
        }
        heif_track_type type = heif_track_get_track_handler_type(track);
        if (type == heif_track_type_video || (chosen && type == heif_track_type_image_sequence)) {
            heif_track_release(track);
            heif_track_release(chosen);
            return NULL;
        }
        if (type == heif_track_type_image_sequence) {
            chosen = track;
        } else {
            heif_track_release(track);
        }
    }
    return chosen;
}

/** Verifies actual decoded samples' precision, geometry, transfer and exact timeline. */
static bool verify_output(const HeifSequenceWriter *writer, const char *path, unsigned count,
                          const uint32_t *delays, const ImageHdrPngMetadata *frames)
{
    struct stat status;
    if (stat(path, &status) || status.st_size <= 0 ||
        (uint64_t)status.st_size > HEIF_SEQUENCE_MAX_BYTES) {
        return false;
    }
    heif_context *context = heif_context_alloc();
    heif_track *track = NULL;
    heif_decoding_options *options = heif_decoding_options_alloc();
    bool ok = false;
    if (!context || !options) {
        goto done;
    }
    heif_security_limits limits = *heif_context_get_security_limits(context);
    limits.max_image_size_pixels = HEIF_SEQUENCE_MAX_PIXELS;
    limits.max_sequence_frames = count;
    if (heif_context_set_security_limits(context, &limits).code != heif_error_Ok ||
        heif_context_read_from_file(context, path, NULL).code != heif_error_Ok) {
        goto done;
    }
    track = find_image_track(context);
    if (!track) {
        goto done;
    }
    uint32_t repetitions = heif_track_get_number_of_repetitions(track);
    uint32_t timescale = heif_track_get_timescale(track);
    if (!timescale || repetitions != (writer->loops ? writer->loops :
        heif_sequence_track_number_of_repetitions_infinite) ||
        (writer->has_transparency && !heif_track_has_alpha_channel(track))) {
        goto done;
    }
    options->ignore_sequence_editlist = 1;
    enum heif_colorspace colorspace = heif_colorspace_RGB;
    enum heif_chroma chroma = heif_chroma_444;
    enum heif_channel channel = heif_channel_R;
#ifdef IMAGE_CODEC_HEIF_NCLX_PASSTHROUGH
    if (options->version >= 10) {
        // Verify the original NCLX before libheif's RGB conversion removes it.
        options->output_image_nclx_profile_passthrough = 1;
        colorspace = heif_colorspace_undefined;
        chroma = heif_chroma_undefined;
        channel = heif_channel_Y;
    }
#endif
    for (unsigned i = 0; i <= count; i++) {
        heif_image *image = NULL;
        heif_error result = heif_track_decode_next_image(track, &image, colorspace, chroma,
                                                        options);
        if (i == count) {
            ok = result.code == heif_error_End_of_sequence && !image;
        } else if (result.code == heif_error_Ok && image) {
            heif_color_profile_nclx *profile = NULL;
            enum heif_channel sample_channel = channel;
            if (heif_image_has_channel(image, heif_channel_R)) {
                sample_channel = heif_channel_R;
            } else if (heif_image_has_channel(image, heif_channel_Y)) {
                sample_channel = heif_channel_Y;
            } else if (heif_image_has_channel(image, heif_channel_interleaved)) {
                sample_channel = heif_channel_interleaved;
            }
            int width = heif_image_get_width(image, sample_channel);
            int height = heif_image_get_height(image, sample_channel);
            int depth = heif_image_get_bits_per_pixel_range(image, sample_channel);
            uint64_t duration = heif_image_get_duration(image);
            bool alpha = heif_image_has_channel(image, heif_channel_Alpha);
            enum heif_chroma layout = heif_image_get_chroma_format(image);
            alpha = alpha || layout == heif_chroma_interleaved_RGBA ||
                layout == heif_chroma_interleaved_RRGGBBAA_BE ||
                layout == heif_chroma_interleaved_RRGGBBAA_LE;
            heif_image_get_nclx_color_profile(image, &profile);
            ImageHdrPngMetadata actual = {0};
            bool description = frames && image_heif_sequence_metadata_read(path, count, i, &actual);
            unsigned primaries = writer->transfer == 13 ? 1 : 9;
            // A canonical sample description remains authoritative when libheif
            // omits NCLX after decoding. Reject contradictory declared color codes.
            bool container_color = description && actual.has_cicp &&
                actual.cicp[0] == primaries && actual.cicp[1] == writer->transfer;
            bool decoded_color = profile && profile->color_primaries == primaries &&
                profile->transfer_characteristics == writer->transfer;
            bool unspecified = !profile || (profile->color_primaries == 2 &&
                profile->transfer_characteristics == 2);
            bool color_ok = (decoded_color || (container_color && unspecified)) &&
                (!description || !actual.has_cicp || container_color);
            ok = width == (int)writer->width && height == (int)writer->height &&
                depth == (int)writer->depth &&
                duration <= UINT64_MAX / writer->timescale &&
                duration * writer->timescale == (uint64_t)delays[i] * timescale && color_ok &&
                (!writer->has_transparency || alpha);
            if (!ok) {
                fprintf(stderr, "HEIF sample %u: %dx%d depth %d duration %llu/%u "
                    "alpha %d primaries %d transfer %d container color %d; "
                    "expected %ux%u depth %u duration %u ticks alpha %d primaries %u transfer %u\n",
                    i, width, height, depth, (unsigned long long)duration, timescale, alpha,
                    profile ? (int)profile->color_primaries : -1,
                    profile ? (int)profile->transfer_characteristics : -1, container_color,
                    writer->width, writer->height, writer->depth, delays[i],
                    writer->has_transparency, primaries, writer->transfer);
            }
            if (ok && frames) {
                // Verify the canonical sample description even if a decoder does
                // not expose all of the container's static metadata on its image.
                const ImageHdrPngMetadata *expected = &frames[i];
                ok = description && actual.has_mdcv == expected->has_mdcv &&
                    actual.has_clli == expected->has_clli &&
                    (!actual.has_mdcv || !memcmp(actual.mdcv, expected->mdcv, sizeof(actual.mdcv))) &&
                    (!actual.has_clli || !memcmp(actual.clli, expected->clli, sizeof(actual.clli)));
                struct heif_mastering_display_colour_volume volume = {0};
                struct heif_content_light_level light = {0};
                uint8_t mastering[24];
                heif_image_get_mastering_display_colour_volume(image, &volume);
                heif_image_get_content_light_level(image, &light);
                bool has_mastering = image_codec_heif_unpack_mastering(&volume, mastering);
                ok = ok && (!has_mastering || (expected->has_mdcv &&
                    !memcmp(mastering, expected->mdcv, sizeof(mastering)))) &&
                    ((!light.max_content_light_level && !light.max_pic_average_light_level) ||
                        (expected->has_clli &&
                        (uint32_t)light.max_content_light_level * 10000 ==
                            ((uint32_t)expected->clli[0] << 24 |
                             (uint32_t)expected->clli[1] << 16 |
                             (uint32_t)expected->clli[2] << 8 | expected->clli[3]) &&
                        (uint32_t)light.max_pic_average_light_level * 10000 ==
                            ((uint32_t)expected->clli[4] << 24 |
                             (uint32_t)expected->clli[5] << 16 |
                             (uint32_t)expected->clli[6] << 8 | expected->clli[7])));
            }

            if (profile) {
                heif_nclx_color_profile_free(profile);
            }
        } else {
            ok = false;
        }
        if (image) {
            heif_image_release(image);
        }
        if (!ok) {
            fprintf(stderr, "HEIF sequence verification failed at sample %u: %s\n", i,
                result.code == heif_error_Ok ? "decoded sample contract mismatch" : result.message);
            break;
        }
    }
done:
    if (options) {
        heif_decoding_options_free(options);
    }
    if (track) {
        heif_track_release(track);
    }
    if (context) {
        heif_context_free(context);
    }
    return ok;
}

/** Closes the image sequence and verifies its completed container before publication. */
bool image_heif_sequence_finish(HeifSequenceWriter *writer, const char *path, unsigned count,
                                const uint32_t *delays, const ImageHdrPngMetadata *frames)
{
    heif_error result = heif_track_encode_end_of_sequence(writer->track, writer->encoder);
    if (result.code == heif_error_Ok) {
        result = heif_context_write_to_file(writer->context, path);
    }
    if (result.code != heif_error_Ok) {
        fprintf(stderr, "HEIF sequence encoding failed: %s\n", result.message);
        return false;
    }
    // Repeat the encoder's NCLX in the sample entry for decoders that omit HLG from the VUI.
    const uint8_t nclx[7] = {
        0, writer->profile->color_primaries, 0, writer->profile->transfer_characteristics,
        0, writer->profile->matrix_coefficients, 0x80,
    };
    if (frames && !image_heif_sequence_metadata_write(path, count, frames, nclx)) {
        fprintf(stderr, "HEIF sequence sample-description rewrite failed\n");
        return false;
    }
    return verify_output(writer, path, count, delays, frames);
}

/** Releases the track and context before destroying the encoder and profile. */
void image_heif_sequence_free(HeifSequenceWriter *writer)
{
    if (!writer) {
        return;
    }
    if (writer->track) {
        heif_track_release(writer->track);
    }
    if (writer->context) {
        heif_context_free(writer->context);
    }
    if (writer->encoder) {
        heif_encoder_release(writer->encoder);
    }
    if (writer->options) {
        heif_sequence_encoding_options_release(writer->options);
    }
    if (writer->profile) {
        heif_nclx_color_profile_free(writer->profile);
    }
    g_free(writer);
}
