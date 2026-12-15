#include "decode-private.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

/** One APNG frame control in logical canvas coordinates. */
typedef struct Frame {
    /** Width of the encoded rectangle. */
    uint32_t width;
    /** Height of the encoded rectangle. */
    uint32_t height;
    /** Horizontal canvas offset. */
    uint32_t x;
    /** Vertical canvas offset. */
    uint32_t y;
    /** Delay in milliseconds, with zero delays represented as one millisecond. */
    uint32_t delay;
    /** APNG disposal operation. */
    uint8_t dispose;
    /** APNG source or over operation. */
    uint8_t blend;
} Frame;

/** Reads a bounded PNG network-order integer. */
static uint32_t
be32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Writes a network-order PNG integer. */
static void
put32(uint8_t *data, uint32_t value)
{
    for (unsigned int i = 0; i < 4; i++) {
        data[i] = (uint8_t)(value >> (24 - i * 8));
    }
}

/** Appends one checked ordinary PNG chunk to the temporary frame stream. */
static void
append_chunk(uint8_t *buffer, size_t *used, const char *type, const uint8_t *data,
             uint32_t length)
{
    uint8_t *chunk = buffer + *used;
    put32(chunk, length);
    memcpy(chunk + 4, type, 4);
    if (length) {
        memcpy(chunk + 8, data, length);
    }
    put32(chunk + 8 + length, crc32(0, chunk + 4, length + 4));
    *used += 12 + length;
}

/** Reads a straight sample in the existing worker storage representation. */
static double
sample(const uint8_t *pixel, uint32_t depth, unsigned int channel)
{
    if (depth == 32) {
        return ((const float *)pixel)[channel];
    }
    if (depth == 16) {
        return ((const uint16_t *)pixel)[channel] / 65535.0;
    }
    return pixel[channel] / 255.0;
}

/** Writes a blended sample without quantizing float color to integer storage. */
static void
store(uint8_t *pixel, uint32_t depth, unsigned int channel, double value)
{
    if (depth == 32) {
        ((float *)pixel)[channel] = (float)value;
    } else if (depth == 16) {
        ((uint16_t *)pixel)[channel] = (uint16_t)lround(value * 65535);
    } else {
        pixel[channel] = (uint8_t)lround(value * 255);
    }
}

/** Converts ordinary SDR samples into the canvas's linear RGB axes. */
static double
linear_sample(double value, const Image *image)
{
    if (image->gamma != 0) {
        return pow(value, 1.0 / image->gamma);
    }
    if (image->transfer == 8) {
        return value;
    }
    if (image->transfer == 1) {
        return value < 0.081 ? value / 4.5 : pow((value + 0.099) / 1.099, 1.0 / 0.45);
    }
    return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
}

/** Encodes an OVER result back into the original SDR canvas representation. */
static double
encoded_sample(double value, const Image *image)
{
    if (image->gamma != 0) {
        return pow(value, image->gamma);
    }
    if (image->transfer == 8) {
        return value;
    }
    if (image->transfer == 1) {
        return value < 0.018 ? value * 4.5 : 1.099 * pow(value, 0.45) - 0.099;
    }
    return value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}

/** Composites straight-alpha over, preserving the decoder's sample precision. */
static void
blend_pixel(uint8_t *destination, const uint8_t *source, const Image *image)
{
    uint32_t depth = image->storage_depth;
    double a = sample(source, depth, 3);
    if (a == 1) {
        memcpy(destination, source, depth / 2);
    } else if (a > 0) {
        double b = sample(destination, depth, 3) * (1 - a);
        for (unsigned int c = 0; c < 3; c++) {
            double foreground = linear_sample(sample(source, depth, c), image);
            double background = linear_sample(sample(destination, depth, c), image);
            double mixed = (foreground * a + background * b) / (a + b);
            store(destination, depth, c, encoded_sample(mixed, image));
        }
        store(destination, depth, 3, a + b);
    }
}

/** Decodes one frame with the existing PNG reader and applies its canvas operation. */
static int
render_frame(uint8_t *buffer, size_t used, const Frame *frame, Image *image,
             uint32_t width, uint32_t height, int selected)
{
    append_chunk(buffer, &used, "IEND", NULL, 0);
    put32(buffer + 16, frame->width);
    put32(buffer + 20, frame->height);
    put32(buffer + 29, crc32(0, buffer + 12, 17));
    Image decoded = {0};
    int status = decode_png(buffer, used, &decoded);
    // HDR transfer decoding must precede OVER. ICC conversion has already
    // produced linear samples; named PQ/HLG uses the same transform as HDR ICC.
    if (!status && decoded.hdr && (decoded.transfer == 16 || decoded.transfer == 18)) {
        status = prepare_gain_linear(&decoded, decoded.primaries, decoded.transfer,
                                     NULL, 0, 9, NULL, 0);
        if (!status) {
            status = finish_gain_linear(&decoded, 9, NULL, 0);
        }
    }
    if (status) {
        free(decoded.pixels);
        return status;
    }
    if (!image->pixels) {
        // Copy only color metadata, preserving the outer presentation selection.
        image->gamma = decoded.gamma;
        image->hdr = decoded.hdr;
        image->primaries = decoded.primaries;
        image->transfer = decoded.transfer;
        image->mastering_max = decoded.mastering_max;
        image->mastering_min = decoded.mastering_min;
        image->max_cll = decoded.max_cll;
        image->max_fall = decoded.max_fall;
        status = allocate_image(image, width, height, decoded.depth, decoded.storage_depth,
                                decoded.alpha);
    } else if (image->storage_depth != decoded.storage_depth || image->depth != decoded.depth ||
        image->transfer != decoded.transfer || image->primaries != decoded.primaries ||
        image->gamma != decoded.gamma || image->hdr != decoded.hdr) {
        status = STATUS_INVALID;
    }
    if (!status && decoded.width == frame->width && decoded.height == frame->height) {
        size_t tuple = image->storage_depth / 2;
        // Restore-previous needs no backup when the intermediate frame is not selected.
        if (selected || frame->dispose != 2) {
            for (uint32_t y = 0; y < frame->height; y++) {
                uint8_t *destination = image->pixels +
                    ((size_t)(frame->y + y) * width + frame->x) * tuple;
                const uint8_t *source = decoded.pixels + (size_t)y * frame->width * tuple;
                if (!frame->blend) {
                    memcpy(destination, source, (size_t)frame->width * tuple);
                } else {
                    for (uint32_t x = 0; x < frame->width; x++) {
                        blend_pixel(destination + x * tuple, source + x * tuple, image);
                    }
                }
            }
        }
        if (!selected && frame->dispose == 1) {
            for (uint32_t y = 0; y < frame->height; y++) {
                memset(image->pixels + ((size_t)(frame->y + y) * width + frame->x) * tuple,
                    0, (size_t)frame->width * tuple);
            }
        }
        if (selected) {
            image->duration = frame->delay;
            image->alpha |= decoded.alpha;
            for (size_t i = 0; i < (size_t)width * height; i++) {
                image->alpha |= sample(image->pixels + i * tuple, image->storage_depth, 3) != 1;
            }
        }
    } else if (!status) {
        status = STATUS_INVALID;
    }
    free(decoded.pixels);
    return status;
}

/** Finds the latest full SOURCE frame that makes earlier canvas pixels irrelevant.
 * The main parser still validates every chunk CRC, frame control and sequence number.
 */
static uint32_t
restart_frame(const uint8_t *data, size_t size, uint32_t width, uint32_t height,
              uint32_t target)
{
    uint32_t index = 0, restart = 0;
    for (size_t offset = 33; size - offset >= 12;) {
        uint32_t length = be32(data + offset);
        const uint8_t *type = data + offset + 4;
        const uint8_t *value = type + 4;
        if (length > size - offset - 12) {
            break;
        }
        if (!memcmp(type, "fcTL", 4)) {
            if (index > target) {
                break;
            }
            if (length == 26 && be32(value + 4) == width && be32(value + 8) == height &&
                !be32(value + 12) && !be32(value + 16) && !value[25] &&
                (value[24] != 2 || index == target)) {
                restart = index;
            }
            index++;
        }
        offset += length + 12;
    }
    return restart;
}

/** Parses APNG controls and feeds only ordinary PNG frame data to the existing decoder. */
int
decode_apng(const uint8_t *data, size_t size, Image *image)
{
    if (size < 33 || be32(data + 8) != 13 || memcmp(data + 12, "IHDR", 4)) {
        return STATUS_INVALID;
    }
    uint32_t width = be32(data + 16), height = be32(data + 20);
    int status = check_dimensions(width, height);
    if (status) {
        return status;
    }
    uint8_t *buffer = malloc(size + 32);
    if (!buffer) {
        return STATUS_LIMIT;
    }
    memcpy(buffer, data, 33);
    size_t prefix = 33, used = 33;
    uint32_t count = 0, frames = 0, sequence = 0;
    uint32_t restart = restart_frame(data, size, width, height,
        image->requested == DEFAULT_IMAGE ? 0 : image->requested);
    unsigned int orientation = 1;
    int seen_idat = 0, ended_idat = 0, frame_data = 0, ended = 0;
    int default_frame = 0;
    Frame frame = {0};
    status = STATUS_INVALID;
    if (crc32(0, data + 12, 17) != be32(data + 29)) {
        goto done;
    }
    for (size_t offset = 33; size - offset >= 12;) {
        uint32_t length = be32(data + offset);
        const uint8_t *type = data + offset + 4;
        const uint8_t *value = type + 4;
        if (length > size - offset - 12 ||
            crc32(0, type, length + 4) != be32(value + length)) {
            goto done;
        }
        offset += length + 12;
        int control = !memcmp(type, "fcTL", 4), end = !memcmp(type, "IEND", 4);
        if (seen_idat && memcmp(type, "IDAT", 4)) {
            ended_idat = 1;
        }
        if ((control || end) && frames) {
            if (!frame_data) {
                goto done;
            }
            if (frames - 1 >= restart && frames - 1 <= image->selected) {
                int result = render_frame(buffer, used, &frame, image, width, height,
                                          frames - 1 == image->selected);
                if (result) {
                    status = result;
                    goto done;
                }
            }
            used = prefix;
            frame_data = 0;
        }
        if (!memcmp(type, "acTL", 4)) {
            if (count || seen_idat || frames || length != 8) {
                goto done;
            }
            count = be32(value);
            int result = select_image(image, count, 0);
            if (result) {
                status = result;
                goto done;
            }
            image->plays = be32(value + 4);
        } else if (control) {
            if (!count || frames == count || length != 26 || be32(value) != sequence++) {
                goto done;
            }
            frame.width = be32(value + 4);
            frame.height = be32(value + 8);
            frame.x = be32(value + 12);
            frame.y = be32(value + 16);
            uint32_t numerator = (value[20] << 8) | value[21];
            uint32_t denominator = (value[22] << 8) | value[23];
            frame.delay = (uint32_t)lround(numerator * 1000.0 / (denominator ? denominator : 100));
            frame.delay = frame.delay ? frame.delay : 1;
            frame.dispose = value[24];
            frame.blend = value[25];
            if (!frame.width || !frame.height || frame.x > width || frame.y > height ||
                frame.width > width - frame.x || frame.height > height - frame.y ||
                frame.dispose > 2 || frame.blend > 1 || frame.delay > MAX_FRAME_MS) {
                goto done;
            }
            if (!seen_idat) {
                if (frames || frame.x || frame.y || frame.width != width || frame.height != height) {
                    goto done;
                }
                default_frame = 1;
            }
            frames++;
        } else if (!memcmp(type, "IDAT", 4)) {
            if (!count || ended_idat || frames > 1 || (frames && !default_frame)) {
                goto done;
            }
            seen_idat = 1;
            if (default_frame) {
                if (!restart) {
                    append_chunk(buffer, &used, "IDAT", value, length);
                }
                frame_data = 1;
            }
        } else if (!memcmp(type, "fdAT", 4)) {
            if (!seen_idat || !frames || (default_frame && frames == 1) || length < 4 ||
                be32(value) != sequence++) {
                goto done;
            }
            if (frames - 1 >= restart && frames - 1 <= image->selected) {
                append_chunk(buffer, &used, "IDAT", value + 4, length - 4);
            }
            frame_data = 1;
        } else if (end) {
            if (length || !seen_idat || frames != count || offset != size || !image->pixels) {
                goto done;
            }
            ended = 1;
            break;
        } else if (!memcmp(type, "eXIf", 4)) {
            orientation = exif_orientation(value, length);
            if (orientation < 1 || orientation > 8) {
                goto done;
            }
        } else if (!seen_idat) {
            if (!memcmp(type, "IHDR", 4)) {
                goto done;
            }
            append_chunk(buffer, &prefix, (const char *)type, value, length);
            used = prefix;
        } else if (!(type[0] & 32) || !memcmp(type, "iCCP", 4) ||
            !memcmp(type, "sRGB", 4) || !memcmp(type, "gAMA", 4) ||
            !memcmp(type, "cHRM", 4) || !memcmp(type, "cICP", 4) ||
            !memcmp(type, "mDCv", 4) || !memcmp(type, "cLLi", 4) ||
            !memcmp(type, "tRNS", 4)) {
            // These image-wide properties must precede the image data.
            goto done;
        }
    }
    if (ended) {
        status = orient_image(image, orientation);
    }
done:
    free(buffer);
    return status;
}
