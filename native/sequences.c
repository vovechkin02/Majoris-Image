#include "bridge.h"
#include "hdr-icc-transform.h"
#include "hdr-image-metadata.h"
#include "heif-sequence-metadata.h"
#include "staged-input.h"

#include <math.h>

#ifdef IMAGE_CODEC_AVIF_SEQUENCE
#include <avif/avif.h>
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
#include <libheif/heif.h>
#include <libheif/heif_security.h>
#include <libheif/heif_sequences.h>
#endif

#include "sequence-timeline.h"
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
#include "heif-hdr-metadata.h"
#endif

#define PIXEL_LIMIT 16777216

#if defined(IMAGE_CODEC_AVIF_SEQUENCE) || defined(IMAGE_CODEC_HEIF_SEQUENCE)
/** Builds a libvips image from the selected sequence frame. */
static VipsImage *make_image(const guint8 *data, int width, int height, size_t stride, int depth,
                             int bands, GError **error)
{
    if (!data || width < 1 || height < 1 || (guint64)width * height > PIXEL_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Sequence frame exceeds pixel budget");
        return NULL;
    }
    gboolean wide = depth > 8;
    size_t row = (size_t)width * bands * (wide ? 2 : 1);
    if (stride < row) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid sequence frame stride");
        return NULL;
    }
    guint8 *pixels = g_try_malloc_n(row, height);
    if (!pixels) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Could not allocate sequence frame");
        return NULL;
    }
    for (int y = 0; y < height; y++) {
        memcpy(pixels + y * row, data + y * stride, row);
    }

    VipsImage *image = vips_image_new_from_memory(pixels, row * height, width, height, bands,
                                                  wide ? VIPS_FORMAT_USHORT : VIPS_FORMAT_UCHAR);
    if (!image) {
        g_free(pixels);
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, vips_error_buffer());
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(image), "sequence-pixels", pixels, g_free);
    image->Type = wide ? VIPS_INTERPRETATION_RGB16 : VIPS_INTERPRETATION_sRGB;
    vips_image_set_int(image, "majoris-image-bit-depth", depth);
    return image;
}

/** Reconciles explicit sample-description signaling with the selected codec output. */
static gboolean reconcile_color(const ImageHdrPngMetadata *metadata, int *primaries,
                                 int *transfer, GError **error)
{
    if (!metadata->has_cicp) {
        return TRUE;
    }
    if ((*primaries != 0 && *primaries != 2 && *primaries != metadata->cicp[0]) ||
        (*transfer != 0 && *transfer != 2 && *transfer != metadata->cicp[1])) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Sequence decoded and sample-description colors disagree");
        return FALSE;
    }
    *primaries = metadata->cicp[0];
    *transfer = metadata->cicp[1];
    return TRUE;
}

/** Attaches decoded HEIF/AVIF color attributes to the output image. */
static gboolean set_color(VipsImage *image, const void *profile, size_t size, int primaries,
                          int transfer, GError **error)
{
    gboolean hdr = transfer == 16 || transfer == 18;
    if (size > 4 * 1024 * 1024 || (size && !profile)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Sequence ICC profile exceeds size budget or is unavailable");
        return FALSE;
    }
    if (size) {
        int icc_primaries = 0, icc_transfer = 0;
        int status = image_codec_hdr_icc_signaling(profile, size, &icc_primaries, &icc_transfer);
        if (status < 0 || (hdr && status != 1) ||
            (status == 1 && ((transfer != 0 && transfer != 2 && transfer != icc_transfer) ||
                (primaries != 0 && primaries != 2 && icc_primaries != 2 && primaries != icc_primaries)))) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Sequence ICC and transfer declarations cannot be reconciled");
            return FALSE;
        }
        vips_image_set_blob_copy(image, VIPS_META_ICC_NAME, profile, size);
        if (status == 0) {
            vips_image_set_int(image, "majoris-image-hdr", 0);
            return TRUE;
        }
        int lut = image_hdr_icc_profile_lut(profile, size);
        if (lut < 0) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Unsupported sequence HDR ICC input transform");
            return FALSE;
        }
        if (lut == 1) {
            vips_image_set_int(image, "majoris-image-icc-lut", 1);
        }
        primaries = icc_primaries;
        transfer = icc_transfer;
        hdr = TRUE;
    } else if (primaries == 2 || primaries == 0) {
        if (hdr) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                                "Unspecified sequence HDR primaries require matching ICC signaling");
            return FALSE;
        }
        primaries = 1;
    }
    vips_image_set_int(image, "majoris-image-hdr", hdr);
    if (transfer == 2 || transfer == 0) {
        transfer = 13;
    }
    if ((primaries != 1 && primaries != 9 && primaries != 12 && !(hdr && primaries == 2)) ||
        (transfer != 1 && transfer != 6 && transfer != 8 && transfer != 13 && transfer != 14 &&
         transfer != 15 && !hdr)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Sequence color profile uses unsupported primaries or transfer");
        return FALSE;
    }
    vips_image_set_int(image, "majoris-image-primaries", primaries);
    vips_image_set_int(image, "majoris-image-transfer", transfer);
    return TRUE;
}

/** Retains the selected native frame delay as a reduced fraction when representable. */
static void set_fraction(VipsImage *image, uint64_t numerator, uint64_t denominator)
{
    uint32_t top, bottom;
    if (image_timing_fraction(numerator, denominator, &top, &bottom)) {
        vips_image_set_int(image, "majoris-image-delay-numerator", (int)top);
        vips_image_set_int(image, "majoris-image-delay-denominator", (int)bottom);
    }
}

/** Attaches sequence presentation timestamps and frame duration metadata. */
static void set_timing(VipsImage *image, const char *loader, int count, int loops, double timestamp,
                       double duration)
{
    vips_image_set_string(image, "vips-loader", loader);
    vips_image_set_int(image, "n-pages", count);
    vips_image_set_int(image, "loop", loops);
    vips_image_set_double(image, "majoris-image-frame-pts", timestamp);
    vips_image_set_double(image, "majoris-image-frame-seconds", duration);
}
#endif

#ifdef IMAGE_CODEC_AVIF_SEQUENCE
/** Reads track timing through libavif without allocating decoded YUV or RGB frames. */
static unsigned read_avif_timing(const char *path, uint64_t *durations, unsigned capacity)
{
    avifDecoder *decoder = avifDecoderCreate();
    if (!decoder) {
        return 0;
    }
    decoder->maxThreads = 2;
    decoder->imageSizeLimit = PIXEL_LIMIT;
    decoder->imageDimensionLimit = 16384;
    decoder->imageCountLimit = SEQUENCE_FRAME_LIMIT;
    decoder->ignoreExif = AVIF_TRUE;
    decoder->ignoreXMP = AVIF_TRUE;
    unsigned count = 0;
    if (avifDecoderSetSource(decoder, AVIF_DECODER_SOURCE_TRACKS) == AVIF_RESULT_OK &&
        avifDecoderSetIOFile(decoder, path) == AVIF_RESULT_OK &&
        avifDecoderParse(decoder) == AVIF_RESULT_OK && decoder->imageCount >= 2 &&
        (unsigned)decoder->imageCount <= capacity) {
        count = (unsigned)decoder->imageCount;
        uint64_t elapsed = 0;
        for (unsigned i = 0; i < count; i++) {
            avifImageTiming timing;
            if (avifDecoderNthImageTiming(decoder, i, &timing) != AVIF_RESULT_OK ||
                !isfinite(timing.pts) || timing.pts < 0 || timing.pts > 86400000 ||
                !isfinite(timing.duration) || timing.duration <= 0 || timing.duration > 86400) {
                count = 0;
                break;
            }
            // Match the decoded manifest's rounding and its continuity tolerance.
            uint64_t delay = (uint64_t)llround(timing.duration * 1000000);
            if (!delay || fabs(timing.pts * 1000000 - (double)elapsed) > 1000) {
                count = 0;
                break;
            }
            durations[i] = delay;
            elapsed += delay;
        }
    }
    avifDecoderDestroy(decoder);
    return count;
}

/** Loads the requested AVIF sequence frame with validated timing. */
static VipsImage *load_avif(const char *path, int frame, GError **error)
{
    avifDecoder *decoder = avifDecoderCreate();
    if (!decoder) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Could not allocate AVIF decoder");
        return NULL;
    }
    VipsImage *image = NULL;
    avifRGBImage rgb = {0};
    decoder->maxThreads = 2;
    decoder->imageSizeLimit = PIXEL_LIMIT;
    decoder->imageDimensionLimit = 16384;
    decoder->imageCountLimit = SEQUENCE_FRAME_LIMIT;
    decoder->ignoreExif = AVIF_TRUE;
    decoder->ignoreXMP = AVIF_TRUE;
    avifResult result = avifDecoderSetSource(decoder, AVIF_DECODER_SOURCE_TRACKS);
    if (result == AVIF_RESULT_OK) {
        result = avifDecoderSetIOFile(decoder, path);
    }
    if (result == AVIF_RESULT_OK) {
        result = avifDecoderParse(decoder);
    }
    if (result != AVIF_RESULT_OK) {
        goto failed;
    }
    if (frame < 0 || frame >= decoder->imageCount) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "AVIF frame index is outside the sequence");
        goto done;
    }
    result = avifDecoderNthImage(decoder, (uint32_t)frame);
    if (result != AVIF_RESULT_OK) {
        goto failed;
    }
    avifImage *src = decoder->image;
    avifRGBImageSetDefaults(&rgb, src);
    gboolean alpha = src->alphaPlane != NULL;
    rgb.format = alpha ? AVIF_RGB_FORMAT_RGBA : AVIF_RGB_FORMAT_RGB;
    rgb.alphaPremultiplied = AVIF_FALSE;
    rgb.depth = src->depth > 8 ? 16 : 8;
    result = avifRGBImageAllocatePixels(&rgb);
    if (result == AVIF_RESULT_OK) {
        result = avifImageYUVToRGB(src, &rgb);
    }
    if (result != AVIF_RESULT_OK) {
        goto failed;
    }
    image = make_image(rgb.pixels, src->width, src->height, rgb.rowBytes, src->depth, alpha ? 4 : 3,
                       error);
    ImageHdrPngMetadata metadata = {0};
    bool described = image && (image_heif_sequence_source_metadata_read(path,
        decoder->imageCount, frame, &metadata) || image_heif_sequence_metadata_read(path,
        decoder->imageCount, frame, &metadata));
    int primaries = src->colorPrimaries;
    int transfer = src->transferCharacteristics;
    if (image && ((described && !reconcile_color(&metadata, &primaries, &transfer, error)) ||
        !set_color(image, src->icc.data, src->icc.size, primaries, transfer, error))) {
        g_clear_object(&image);
    }
    if (image) {
        int hdr = 0;
        if (!vips_image_get_int(image, "majoris-image-hdr", &hdr) && hdr) {
            if (described) {
                image_codec_annotate_static_metadata(image, &metadata);
            }
            if (!described) {
                image_codec_annotate_content_light(image, src->clli.maxCLL, src->clli.maxPALL);
            }
        }
        int repeats = decoder->repetitionCount;
        int loops = repeats == AVIF_REPETITION_COUNT_INFINITE ? 0
                    : repeats < 0                             ? 1
                                                              : MIN(repeats, G_MAXINT - 1) + 1;
        set_timing(image, "libavif-sequence", decoder->imageCount, loops, decoder->imageTiming.pts,
                   decoder->imageTiming.duration);
        set_fraction(image, decoder->imageTiming.durationInTimescales,
                     decoder->imageTiming.timescale);
    }
    goto done;

failed:
    g_set_error(error, G_IO_ERROR,
                result == AVIF_RESULT_NO_CODEC_AVAILABLE ? G_IO_ERROR_NOT_SUPPORTED
                                                         : G_IO_ERROR_INVALID_DATA,
                "AVIF sequence: %s", avifResultToString(result));
done:
    avifRGBImageFreePixels(&rgb);
    avifDecoderDestroy(decoder);
    return image;
}
#endif

#ifdef IMAGE_CODEC_HEIF_SEQUENCE
/** Selects the track supplying frames for timed HEIF presentation. */
static heif_track *presentation_track(heif_context *context)
{
    uint32_t ids[64];
    int count = heif_context_number_of_sequence_tracks(context);
    if (count < 1 || count > (int)G_N_ELEMENTS(ids)) {
        return NULL;
    }

    heif_context_get_track_ids(context, ids);
    heif_track *chosen = NULL;
    int priority = 0;
    for (int i = 0; i < count; i++) {
        heif_track *track = heif_context_get_track(context, ids[i]);
        if (!track) {
            continue;
        }
        heif_track_type handler = heif_track_get_track_handler_type(track);
        // Video tracks belong to Media even when the container is branded HEIF.
        int rank = handler == heif_track_type_image_sequence ? 1 : 0;
        uint32_t entry = heif_track_get_sample_entry_type_of_first_cluster(track);
        if ((entry == heif_fourcc('h', 'v', 'c', '1') ||
             entry == heif_fourcc('h', 'e', 'v', '1')) &&
            !heif_have_decoder_for_format(heif_compression_HEVC)) {
            rank = 0;
        }
        if (entry == heif_fourcc('a', 'v', '0', '1') &&
            !heif_have_decoder_for_format(heif_compression_AV1)) {
            rank = 0;
        }
        if (rank && (rank > priority || (rank == priority && ids[i] < heif_track_get_id(chosen)))) {
            heif_track_release(chosen);
            chosen = track;
            priority = rank;
        } else {
            heif_track_release(track);
        }
    }
    return chosen;
}

/** Reads the same selected HEIF image track's declared presentation intervals. */
static unsigned read_heif_timing(const char *path, uint64_t *durations, unsigned capacity)
{
    heif_context *context = heif_context_alloc();
    if (!context) {
        return 0;
    }
    heif_track *track = NULL;
    unsigned count = 0;
    g_autoptr(GArray) frames = g_array_new(FALSE, FALSE, sizeof(PresentationFrame));
    heif_security_limits limits = *heif_context_get_security_limits(context);
    limits.max_image_size_pixels = PIXEL_LIMIT;
    limits.max_color_profile_size = 4 * 1024 * 1024;
    limits.max_sequence_frames = SEQUENCE_FRAME_LIMIT;
    if (heif_context_set_security_limits(context, &limits).code != heif_error_Ok ||
        heif_context_read_from_file(context, path, NULL).code != heif_error_Ok) {
        goto done;
    }
    track = presentation_track(context);
    if (!track) {
        goto done;
    }
    uint32_t scale = heif_track_get_timescale(track);
    uint32_t movie_scale = heif_context_get_sequence_timescale(context);
    uint64_t movie_duration = heif_context_get_sequence_duration(context);
    gboolean uses_libheif = FALSE;
    if (!scale || !sequence_read_track_timing(path, heif_track_get_id(track), movie_scale,
        scale, movie_duration, frames, &uses_libheif) || frames->len < 2 || frames->len > capacity) {
        goto done;
    }
    uint64_t elapsed = 0;
    for (unsigned i = 0; i < frames->len; i++) {
        PresentationFrame frame = g_array_index(frames, PresentationFrame, i);
        double seconds = (double)frame.duration / scale;
        double start = (double)frame.start / scale;
        if (seconds <= 0 || seconds > 86400 || start > 86400000 ||
            fabs(start * 1000000 - (double)elapsed) > 1000) {
            goto done;
        }
        uint64_t delay = (uint64_t)llround(seconds * 1000000);
        if (!delay) {
            goto done;
        }
        durations[i] = delay;
        elapsed += delay;
    }
    count = frames->len;
done:
    if (track) {
        heif_track_release(track);
    }
    heif_context_free(context);
    return count;
}

#ifdef IMAGE_CODEC_HEIF_NCLX_PASSTHROUGH
/** Reads the selected sample's original NCLX when RGB conversion omits its tag. */
static heif_error read_heif_sequence_color(const char *path, uint32_t track_id, int sample_index,
    const heif_security_limits *limits, const heif_decoding_options *options,
    heif_color_profile_nclx **color)
{
    heif_context *context = heif_context_alloc();
    if (!context) {
        return (heif_error){heif_error_Memory_allocation_error, heif_suberror_Unspecified,
                            "Could not allocate HEIF color reader"};
    }
    heif_track *track = NULL;
    heif_error result = heif_context_set_security_limits(context, limits);
    if (result.code == heif_error_Ok) {
        result = heif_context_read_from_file(context, path, NULL);
    }
    if (result.code == heif_error_Ok) {
        track = heif_context_get_track(context, track_id);
        if (!track) {
            result = (heif_error){heif_error_Invalid_input, heif_suberror_Unspecified,
                                  "Could not reopen HEIF color track"};
        }
    }
    for (int index = 0; result.code == heif_error_Ok && index <= sample_index; index++) {
        heif_image *sample = NULL;
        result = heif_track_decode_next_image(track, &sample, heif_colorspace_undefined,
                                              heif_chroma_undefined, options);
        if (sample) {
            if (result.code == heif_error_Ok && index == sample_index) {
                heif_image_get_nclx_color_profile(sample, color);
            }
            heif_image_release(sample);
        }
    }
    heif_track_release(track);
    heif_context_free(context);
    if (result.code != heif_error_Ok) {
        result.message = "Could not decode original HEIF color information";
    }
    return result;
}
#endif

/** Loads the requested HEIF sequence frame and its color information. */
static VipsImage *load_heif(const char *path, int frame, int known_count, GError **error)
{
    g_autoptr(GArray) frames = g_array_new(FALSE, FALSE, sizeof(PresentationFrame));
    heif_context *context = heif_context_alloc();
    heif_track *decode_track = NULL;
    heif_decoding_options *options = NULL;
    heif_image *decoded = NULL;
    VipsImage *image = NULL;
    gpointer profile = NULL;
    heif_color_profile_nclx *color = NULL;
    if (!context) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Could not allocate HEIF decoder");
        goto done;
    }
    heif_security_limits limits = *heif_context_get_security_limits(context);
    limits.max_image_size_pixels = PIXEL_LIMIT;
    limits.max_color_profile_size = 4 * 1024 * 1024;
    limits.max_sequence_frames = SEQUENCE_FRAME_LIMIT;
    struct heif_error result = heif_context_set_security_limits(context, &limits);
    if (result.code != heif_error_Ok) {
        goto failed;
    }
    result = heif_context_read_from_file(context, path, NULL);
    if (result.code != heif_error_Ok) {
        goto failed;
    }
    decode_track = presentation_track(context);
    if (!decode_track) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                            "HEIF container has no image-sequence track");
        goto done;
    }
    uint32_t timescale = heif_track_get_timescale(decode_track);
    uint16_t width, height;
    result = heif_track_get_image_resolution(decode_track, &width, &height);
    if (result.code != heif_error_Ok) {
        goto failed;
    }
    if (!timescale || !width || !height || (guint64)width * height > PIXEL_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "HEIF track exceeds geometry or timing budget");
        goto done;
    }

    options = heif_decoding_options_alloc();
    if (!options) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Could not allocate HEIF options");
        goto done;
    }
    uint32_t repetitions = heif_track_get_number_of_repetitions(decode_track);
    uint64_t movie_duration = heif_context_get_sequence_duration(context);
    uint32_t movie_timescale = heif_context_get_sequence_timescale(context);
    gboolean uses_libheif = FALSE;
    if (!sequence_verify_track_timing(path, heif_track_get_id(decode_track), movie_timescale, timescale,
                             movie_duration, frames, &uses_libheif) ||
        (repetitions == 0 && !frames->len)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Unsupported HEIF presentation edit list or composition timing");
        goto done;
    }
    PresentationFrame edited = {0};
    if (frames->len) {
        if (frame < 0 || (unsigned)frame >= frames->len) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                                "HEIF frame index is outside the sequence");
            goto done;
        }
        edited = g_array_index(frames, PresentationFrame, frame);
        repetitions = 1;
    }
    int sample_index = frames->len ? MAX(0, edited.sample) : frame;
    gboolean infinite = repetitions == heif_sequence_track_number_of_repetitions_infinite &&
                        (movie_duration == G_MAXUINT32 || movie_duration == G_MAXUINT64);
    if (!infinite && repetitions > G_MAXINT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Invalid HEIF repetition count");
        goto done;
    }
    // Only factor out whole-track repetition explicitly recognized by libheif.
    options->ignore_sequence_editlist = frames->len || (uses_libheif && repetitions > 1);
#ifdef IMAGE_CODEC_HEIF_NCLX_PASSTHROUGH
    if (options->version >= 10) {
        options->output_image_nclx_profile_passthrough = 1;
    }
#endif
    gboolean alpha = heif_track_has_alpha_channel(decode_track);
    int count = 0;
    uint64_t elapsed = 0, timestamp = 0;
    // Consume frames in the order emitted by libheif, with one timeline per playback cycle.
    for (;;) {
        heif_image *next = NULL;
        result = heif_track_decode_next_image(decode_track, &next, heif_colorspace_RGB,
                                              heif_chroma_444, options);
        if (result.code == heif_error_End_of_sequence) {
            break;
        }
        if (result.code != heif_error_Ok) {
            goto failed;
        }
        uint32_t duration = heif_image_get_duration(next);
        if (duration == 0 || (double)duration / timescale > 86400 ||
            (double)(elapsed + duration) / timescale > 86400000) {
            heif_image_release(next);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Invalid HEIF frame timing");
            goto done;
        }
        if (count == sample_index) {
            decoded = next;
            timestamp = elapsed;
        } else {
            heif_image_release(next);
        }
        elapsed += duration;
        count++;
        if (frames->len && decoded) {
            count = frames->len;
            break;
        }
        if (known_count > frame && decoded) {
            count = known_count;
            break;
        }
        if (count > SEQUENCE_FRAME_LIMIT) {
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                                "HEIF track exceeds frame budget");
            goto done;
        }
    }
    if (!known_count && !infinite && repetitions > 1 &&
        (timescale != movie_timescale || elapsed > G_MAXUINT64 / repetitions ||
         elapsed * repetitions != movie_duration)) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_FAILED,
                            "Unsupported partial HEIF presentation repetition");
        goto done;
    }
    if (!decoded) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
                            "HEIF frame index is outside the sequence");
        goto done;
    }
    const enum heif_channel channels[] = {heif_channel_R, heif_channel_G, heif_channel_B,
                                          heif_channel_Alpha};
    int depth = heif_image_get_bits_per_pixel_range(decoded, heif_channel_R);
    int w = heif_image_get_width(decoded, heif_channel_R),
        h = heif_image_get_height(decoded, heif_channel_R);
    if (depth < 8 || depth > 16 || w < 1 || h < 1 || (guint64)w * h > PIXEL_LIMIT) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "Unsupported HEIF frame layout");
        goto done;
    }
    gboolean blank = frames->len && edited.sample < 0;
    int bands = alpha || blank ? 4 : 3;
    int component = depth > 8 ? 2 : 1;
    size_t row = (size_t)w * bands * component;
    guint8 *packed = g_try_malloc_n(row, h);
    if (!packed) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_NO_SPACE,
                            "Could not allocate HEIF plane buffer");
        goto done;
    }
    if (blank) {
        memset(packed, 0, row * h);
    }
    for (int c = 0; !blank && c < bands; c++) {
        int stride = 0;
        int plane_depth = heif_image_get_bits_per_pixel_range(decoded, channels[c]);
        const guint8 *plane = heif_image_get_plane_readonly(decoded, channels[c], &stride);
        int plane_component = plane_depth > 8 ? 2 : 1;
        if (!plane || plane_depth < 8 || plane_depth > 16 || stride < w * plane_component ||
            heif_image_get_width(decoded, channels[c]) != w ||
            heif_image_get_height(decoded, channels[c]) != h) {
            g_free(packed);
            g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                                "Missing or invalid HEIF color plane");
            goto done;
        }
        unsigned max = (1u << plane_depth) - 1;
        unsigned output_max = component == 1 ? 255 : 65535;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                const guint8 *src = plane + (size_t)y * stride + x * plane_component;
                guint8 *dst = packed + (size_t)y * row + (x * bands + c) * component;
                guint16 value = *src;
                if (plane_component == 2) {
                    memcpy(&value, src, 2);
                }
                value = (guint16)((MIN(value, max) * output_max + max / 2) / max);
                if (component == 1) {
                    *dst = (guint8)value;
                } else {
                    memcpy(dst, &value, 2);
                }
            }
        }
    }
    if (alpha && heif_image_is_premultiplied_alpha(decoded)) {
        unsigned max = component == 1 ? 255 : 65535;
        for (guint64 p = 0; p < (guint64)w * h; p++) {
            guint8 *pixel = packed + p * 4 * component;
            guint16 opacity = pixel[3 * component];
            if (component == 2) {
                memcpy(&opacity, pixel + 3 * component, 2);
            }
            for (int c = 0; c < 3; c++) {
                guint8 *sample = pixel + c * component;
                guint16 value = *sample;
                if (component == 2) {
                    memcpy(&value, sample, 2);
                }
                value = opacity ? (guint16)MIN(max, (value * max + opacity / 2) / opacity) : 0;
                if (component == 1) {
                    *sample = (guint8)value;
                } else {
                    memcpy(sample, &value, 2);
                }
            }
        }
    }
    image = make_image(packed, w, h, row, depth, bands, error);
    g_free(packed);
    if (!image) {
        goto done;
    }
    size_t size = heif_image_get_raw_color_profile_size(decoded);
    if (size > 4 * 1024 * 1024) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA,
                            "HEIF sequence ICC exceeds size budget");
        g_clear_object(&image);
        goto done;
    }
    if (size) {
        profile = g_malloc(size);
        result = heif_image_get_raw_color_profile(decoded, profile);
        if (result.code != heif_error_Ok) {
            g_clear_object(&image);
            goto failed;
        }
    }
    heif_image_get_nclx_color_profile(decoded, &color);
#ifdef IMAGE_CODEC_HEIF_NCLX_PASSTHROUGH
    if (!color && !blank && options->version >= 10) {
        result = read_heif_sequence_color(path, heif_track_get_id(decode_track), sample_index,
                                          &limits, options, &color);
        if (result.code != heif_error_Ok) {
            g_clear_object(&image);
            goto failed;
        }
    }
#endif
    ImageHdrPngMetadata metadata = {0};
    bool described = !blank && !frames->len &&
        (image_heif_sequence_source_metadata_read(path, count, sample_index, &metadata) ||
         image_heif_sequence_metadata_read(path, count, sample_index, &metadata));
    int primaries = color ? color->color_primaries : 2;
    int transfer = color ? color->transfer_characteristics : 2;
    if (described && !reconcile_color(&metadata, &primaries, &transfer, error)) {
        g_clear_object(&image);
        goto done;
    }
    if (!set_color(image, profile, size, primaries, transfer, error)) {
        g_clear_object(&image);
        goto done;
    }
    int hdr = 0;
    if (!vips_image_get_int(image, "majoris-image-hdr", &hdr) && hdr) {
        // Validated source sample descriptions are authoritative for unedited tracks.
        // Other layouts use the codec's reported metadata.
        if (!described) {
            struct heif_mastering_display_colour_volume volume = {0};
            heif_image_get_mastering_display_colour_volume(decoded, &volume);
            metadata.has_mdcv = image_codec_heif_unpack_mastering(&volume, metadata.mdcv);
        }
        image_codec_annotate_static_metadata(image, &metadata);
        if (!described) {
            struct heif_content_light_level light = {0};
            heif_image_get_content_light_level(decoded, &light);
            image_codec_annotate_content_light(image, light.max_content_light_level,
                                               light.max_pic_average_light_level);
        }
    }
    int loops = infinite ? 0 : (int)repetitions;
    set_timing(image, "libheif-sequence", count, loops,
               (double)(frames->len ? edited.start : timestamp) / timescale,
               (double)(frames->len ? edited.duration : heif_image_get_duration(decoded)) /
                   timescale);
    set_fraction(image, frames->len ? edited.duration : heif_image_get_duration(decoded),
                 timescale);
    goto done;

failed:
    g_set_error(error, G_IO_ERROR,
                result.code == heif_error_Unsupported_feature ? G_IO_ERROR_NOT_SUPPORTED
                                                              : G_IO_ERROR_INVALID_DATA,
                "HEIF sequence: %s", result.message);
done:
    g_free(profile);
    if (color) {
        heif_nclx_color_profile_free(color);
    }
    if (decoded) {
        heif_image_release(decoded);
    }
    if (options) {
        heif_decoding_options_free(options);
    }
    if (decode_track) {
        heif_track_release(decode_track);
    }
    if (context) {
        heif_context_free(context);
    }
    return image;
}
#endif

/** Exposes exact AVIF timing when the native sequence decoder is installed. */
unsigned image_codec_avif_timing(const char *path, uint64_t *durations, unsigned capacity)
{
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    return read_avif_timing(path, durations, capacity);
#else
    (void)path;
    (void)durations;
    (void)capacity;
    return 0;
#endif
}

/** Exposes the checked HEIF image-track timing without materializing frames. */
unsigned image_codec_heif_timing(const char *path, uint64_t *durations, unsigned capacity)
{
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    return read_heif_timing(path, durations, capacity);
#else
    (void)path;
    (void)durations;
    (void)capacity;
    return 0;
#endif
}

/** Opens the specified HEIF/AVIF animation frame with sequence timing metadata. */
VipsImage *image_codec_sequence(const char *path, int frame, gboolean avif, int known_count,
                                GError **error)
{
#ifdef IMAGE_CODEC_AVIF_SEQUENCE
    if (avif) {
        return load_avif(path, frame, error);
    }
#endif
#ifdef IMAGE_CODEC_HEIF_SEQUENCE
    return load_heif(path, frame, known_count, error);
#else
    (void)path;
    (void)frame;
    (void)avif;
    (void)known_count;
    (void)error;
    return NULL;
#endif
}
