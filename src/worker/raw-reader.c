#include "decode-private.h"

#include <libraw/libraw.h>
#include <string.h>

/** Maps LibRaw's unsupported recognition separately from a recognized decoding failure. */
static int
raw_status(int result)
{
    if (result == LIBRAW_FILE_UNSUPPORTED) {
        return STATUS_UNSUPPORTED;
    }
    if (result == LIBRAW_UNSUFFICIENT_MEMORY || result == LIBRAW_TOO_BIG) {
        return STATUS_LIMIT;
    }
    return STATUS_INVALID;
}

/** Preserves the ordinary dimension limit while allowing larger camera sensors. */
int
check_raw_dimensions(uint32_t width, uint32_t height)
{
    if (!width || !height) {
        return STATUS_INVALID;
    }
    return width > MAX_DIMENSION || height > MAX_DIMENSION ||
        (uint64_t)width * height > MAX_RAW_PIXELS ? STATUS_LIMIT : 0;
}

/** Develops one camera image with fixed, bounded SDR viewing defaults. */
int
decode_raw(const uint8_t *data, size_t size, Image *image)
{
    libraw_data_t *raw = libraw_init(0);
    if (!raw) {
        return STATUS_LIMIT;
    }
    int result = libraw_open_buffer(raw, (void *)data, size);
    if (result != LIBRAW_SUCCESS) {
        libraw_close(raw);
        // Generic TIFF/unknown input can proceed to its own decoder when not recognized.
        return result == LIBRAW_UNSUFFICIENT_MEMORY || result == LIBRAW_TOO_BIG ?
            STATUS_LIMIT : STATUS_UNSUPPORTED;
    }
    image->format = FORMAT_RAW;
    int status = check_raw_dimensions(libraw_get_raw_width(raw), libraw_get_raw_height(raw));
    if (!status) {
        status = check_raw_dimensions(libraw_get_iwidth(raw), libraw_get_iheight(raw));
    }
    if (status) {
        libraw_close(raw);
        return status;
    }
    // Match the frozen independent bilinear/no-auto-bright reference policy at 16-bit output.
    libraw_set_demosaic(raw, 0);
    libraw_set_no_auto_bright(raw, 1);
    libraw_set_output_bps(raw, 16);
    libraw_set_output_color(raw, 1);
    result = libraw_unpack(raw);
    if (!result) {
        result = libraw_dcraw_process(raw);
    }
    if (result) {
        libraw_close(raw);
        return raw_status(result);
    }
    int error = 0;
    libraw_processed_image_t *developed = libraw_dcraw_make_mem_image(raw, &error);
    if (!developed) {
        libraw_close(raw);
        return raw_status(error);
    }
    // The processed buffer is independently owned by the caller. Release the sensor
    // and demosaic allocations before allocating the four-channel response.
    libraw_close(raw);
    status = check_raw_dimensions(developed->width, developed->height);
    if (!status && (developed->type != LIBRAW_IMAGE_BITMAP || developed->colors != 3 ||
        developed->bits != 16 || developed->data_size !=
        (size_t)developed->width * developed->height * 6)) {
        status = STATUS_UNSUPPORTED;
    }
    if (!status) {
        status = allocate_image(image, developed->width, developed->height, 16, 16, 0);
    }
    if (!status) {
        uint16_t *pixels = (uint16_t *)image->pixels;
        for (size_t i = 0; i < (size_t)image->width * image->height; i++) {
            memcpy(pixels + i * 4, developed->data + i * 6, 6);
            pixels[i * 4 + 3] = 65535;
        }
        // Default dcraw transfer is the BT.709-like power/toe curve; do not tag as sRGB.
        image->transfer = 1;
    }
    libraw_dcraw_clear_mem(developed);
    return status;
}
