#include "decode-private.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <zlib.h>
#include <zstd.h>

/** Reads a bounded 16-bit texture field in the specified byte order. */
static uint16_t
word16(const uint8_t *p, int little)
{
    return little ? (uint16_t)(p[0] | p[1] << 8) : (uint16_t)(p[1] | p[0] << 8);
}

/** Reads a bounded 32-bit texture field in the specified byte order. */
static uint32_t
word32(const uint8_t *p, int little)
{
    return little ? (uint32_t)word16(p, 1) | (uint32_t)word16(p + 2, 1) << 16 :
        (uint32_t)word16(p, 0) << 16 | word16(p + 2, 0);
}

/** Reads a little-endian 64-bit KTX2 index field. */
static uint64_t
word64(const uint8_t *p)
{
    return word32(p, 1) | (uint64_t)word32(p + 4, 1) << 32;
}

/** Describes a qualified 2D surface; Vulkan format numbers are private mapping keys. */
typedef struct Surface {
    /** Pixel width. */
    uint32_t width;
    /** Pixel height. */
    uint32_t height;
    /** Vulkan storage format. */
    uint32_t format;
    /** Optional packed DDS masks in RGBA order. */
    uint32_t masks[4];
    /** Packed DDS pixel size in bytes, zero for ordinary formats. */
    unsigned int packed_bytes;
    /** Legacy luminance samples replicate to RGB; optional alpha remains independent. */
    int luminance;
    /** KTX1 linear ASTC permits HDR blocks under the same GL identifier. */
    int infer_astc_hdr;
    /** Source row alignment or explicit top-level pitch. */
    size_t pitch;
    /** Source byte order for multibyte samples. */
    int little;
    /** Associated alpha storage. */
    int associated;
    /** Explicit linear SDR interpretation, otherwise conventional sRGB. */
    int linear;
    /** Legacy DXT1 may contain one-bit alpha even without its optional flag. */
    int infer_bc1_alpha;
    /** DXGI opaque alpha mode overrides the stored alpha channel. */
    int opaque;
} Surface;

/** Returns a checked channel mask's width, or zero for a noncontiguous mask. */
static unsigned int
mask_width(uint32_t mask)
{
    if (!mask) {
        return 0;
    }
    while (!(mask & 1)) {
        mask >>= 1;
    }
    unsigned int width = 0;
    while (mask & 1) {
        mask >>= 1;
        width++;
    }
    return mask ? 0 : width;
}

/** Normalizes a contiguous packed channel to the selected integer precision. */
static uint32_t
mask_sample(uint32_t value, uint32_t mask, uint32_t maximum)
{
    if (!mask) {
        return maximum;
    }
    while (!(mask & 1)) {
        mask >>= 1;
        value >>= 1;
    }
    return (uint32_t)(((uint64_t)(value & mask) * maximum + mask / 2) / mask);
}

/** Returns the format's channel count, sample size, and floating-point classification. */
static int
surface_layout(uint32_t format, unsigned int *channels, unsigned int *bytes, int *floating,
               int *bgra)
{
    *floating = *bgra = 0;
    *bytes = 1;
    switch (format) {
    case 9: case 15: *channels = 1; break;
    case 16: case 22: *channels = 2; break;
    case 23: case 29: *channels = 3; break;
    case 30: case 36: *channels = 3; *bgra = 1; break;
    case 37: case 43: *channels = 4; break;
    case 44: case 50: *channels = 4; *bgra = 1; break;
    case 70: case 77: case 84: case 91:
        *channels = (format - 70) / 7 + 1; *bytes = 2; break;
    case 76: case 83: case 90: case 97:
        *channels = (format - 76) / 7 + 1; *bytes = 2; *floating = 1; break;
    case 122: case 123:
        *channels = 1; *bytes = 4; *floating = 1; break;
    case 100: case 103: case 106: case 109:
        *channels = (format - 100) / 3 + 1; *bytes = 4; *floating = 1; break;
    default: return STATUS_UNSUPPORTED;
    }
    return 0;
}

/** Resolves standard packed normalized formats without losing their channel precision. */
static void
packed_layout(Surface *surface)
{
    uint32_t red, green, blue, alpha = 0;
    unsigned int bytes = 2;
    switch (surface->format) {
    case 2: red = 0xf000; green = 0x0f00; blue = 0x00f0; alpha = 0x000f; break;
    case 3: red = 0x00f0; green = 0x0f00; blue = 0xf000; alpha = 0x000f; break;
    case 4: red = 0xf800; green = 0x07e0; blue = 0x001f; break;
    case 5: red = 0x001f; green = 0x07e0; blue = 0xf800; break;
    case 6: red = 0xf800; green = 0x07c0; blue = 0x003e; alpha = 1; break;
    case 7: red = 0x003e; green = 0x07c0; blue = 0xf800; alpha = 1; break;
    case 8: red = 0x7c00; green = 0x03e0; blue = 0x001f; alpha = 0x8000; break;
    case 58: bytes = 4; red = 0x3ff00000; green = 0x000ffc00; blue = 0x000003ff;
        alpha = 0xc0000000; break;
    case 64: bytes = 4; red = 0x000003ff; green = 0x000ffc00; blue = 0x3ff00000;
        alpha = 0xc0000000; break;
    default: return;
    }
    surface->packed_bytes = bytes;
    surface->masks[0] = red;
    surface->masks[1] = green;
    surface->masks[2] = blue;
    surface->masks[3] = alpha;
}

/** Returns the byte count of a qualified BC or ETC/EAC block. */
static unsigned int
texture_block_bytes(uint32_t format)
{
    return format <= 134 || (format >= 139 && format <= 140) ||
        (format >= 147 && format <= 150) || format == 153 || format == 154 ? 8 : 16;
}

/** Computes bounded surface storage, including partial edge blocks. */
static int
surface_size(const Surface *surface, size_t *size)
{
    int status = check_raster_dimensions(surface->width, surface->height, 1);
    if (status) {
        return status;
    }
    if (surface->format >= 131 && surface->format <= 156) {
        if (surface->format == 143 || surface->format == 144) {
            status = check_dimensions(surface->width, surface->height);
            if (status) {
                return status;
            }
        }
        *size = (size_t)((surface->width + 3) / 4) * ((surface->height + 3) / 4) *
            texture_block_bytes(surface->format);
        return 0;
    }
    unsigned int channels = 0, bytes = 0;
    int floating = 0, bgra;
    if (surface->packed_bytes) {
        channels = surface->packed_bytes;
        bytes = 1;
    } else if (surface_layout(surface->format, &channels, &bytes, &floating, &bgra)) {
        return STATUS_UNSUPPORTED;
    }
    if (floating) {
        status = check_dimensions(surface->width, surface->height);
        if (status) {
            return status;
        }
    }
    size_t row = (size_t)surface->width * channels * bytes;
    size_t pitch = surface->pitch ? surface->pitch : row;
    if (pitch < row || pitch > MAX_ENCODED_BYTES || pitch > SIZE_MAX / surface->height) {
        return STATUS_INVALID;
    }
    *size = pitch * surface->height;
    return 0;
}

/** Expands the two standard packed unsigned floating-point RGB layouts. */
static int
unpack_float_rgb(const Surface *surface, const uint8_t *data, Image *image)
{
    unsigned int depth = surface->format == 122 ? 11 : 9;
    int status = allocate_image(image, surface->width, surface->height, depth, 32, 0);
    if (status) {
        return status;
    }
    size_t pitch = surface->pitch ? surface->pitch : (size_t)surface->width * 4;
    for (uint32_t y = 0; y < surface->height; y++) {
        for (uint32_t x = 0; x < surface->width; x++) {
            uint32_t value = word32(data + (size_t)y * pitch + x * 4, surface->little);
            float *pixel = (float *)image->pixels + ((size_t)y * surface->width + x) * 4;
            if (surface->format == 122) {
                // Five exponent bits and six/six/five fraction bits, with no sign.
                pixel[0] = half_to_float((uint16_t)((value & 0x7ffU) << 4));
                pixel[1] = half_to_float((uint16_t)(((value >> 11) & 0x7ffU) << 4));
                pixel[2] = half_to_float((uint16_t)((value >> 22) << 5));
            } else {
                // Three nine-bit significands share a five-bit biased exponent.
                float scale = ldexpf(1.0f, (int)(value >> 27) - 24);
                for (unsigned int c = 0; c < 3; c++) {
                    pixel[c] = (float)((value >> (c * 9)) & 0x1ffU) * scale;
                }
            }
            if (!isfinite(pixel[0]) || !isfinite(pixel[1]) || !isfinite(pixel[2])) {
                return STATUS_INVALID;
            }
            pixel[3] = 1.0f;
        }
    }
    image->hdr = 1;
    image->primaries = 1;
    image->transfer = 8;
    return 0;
}

/** Decodes a packed or component-wise uncompressed surface without reducing precision. */
static int
unpack_surface(const Surface *surface, const uint8_t *data, Image *image)
{
    unsigned int channels = 0, bytes = 0, depth = 8;
    int floating = 0, bgra = 0, alpha = 0;
    if (surface->packed_bytes) {
        uint32_t used = 0;
        for (unsigned int c = 0; c < 4; c++) {
            uint32_t mask = surface->masks[c];
            unsigned int bits = mask_width(mask);
            if ((!bits && (mask || c == 0 || (c < 3 && !surface->luminance))) ||
                (surface->luminance && (c == 1 || c == 2) && mask) ||
                (used & mask) || bits > 16 ||
                (surface->packed_bytes < 4 && mask >> (surface->packed_bytes * 8))) {
                return STATUS_INVALID;
            }
            used |= mask;
            if (bits > depth) {
                depth = bits;
            }
        }
        alpha = surface->masks[3] != 0;
        channels = surface->packed_bytes;
        bytes = 1;
    } else {
        int status = surface_layout(surface->format, &channels, &bytes, &floating, &bgra);
        if (status) {
            return status;
        }
        alpha = channels == 4 || (surface->luminance && channels == 2);
        depth = bytes * 8;
    }
    unsigned int storage = floating ? 32 : depth > 8 ? 16 : 8;
    int status = allocate_image(image, surface->width, surface->height, depth, storage, alpha);
    if (status) {
        return status;
    }
    size_t pitch = surface->pitch ? surface->pitch : (size_t)surface->width * channels * bytes;
    uint32_t maximum = storage == 16 ? 65535 : 255;
    for (uint32_t y = 0; y < surface->height; y++) {
        for (uint32_t x = 0; x < surface->width; x++) {
            const uint8_t *pixel = data + (size_t)y * pitch + (size_t)x * channels * bytes;
            size_t index = ((size_t)y * surface->width + x) * 4;
            uint32_t packed = 0;
            if (surface->packed_bytes) {
                for (unsigned int b = 0; b < surface->packed_bytes; b++) {
                    unsigned int shift = surface->little ? b : surface->packed_bytes - 1 - b;
                    packed |= (uint32_t)pixel[b] << (8 * shift);
                }
            }
            for (unsigned int c = 0; c < 4; c++) {
                unsigned int source = bgra && c < 3 ? 2 - c : c;
                if (surface->luminance) {
                    source = c < 3 ? 0 : channels == 2 ? 1 : channels;
                }
                if (floating) {
                    float value = c == 3 ? 1 : 0;
                    if (source < channels) {
                        if (bytes == 2) {
                            value = half_to_float(word16(pixel + source * 2, surface->little));
                        } else {
                            uint32_t bits = word32(pixel + source * 4, surface->little);
                            memcpy(&value, &bits, sizeof value);
                        }
                    }
                    if (!isfinite(value) || (c == 3 && (value < 0 || value > 1))) {
                        return STATUS_INVALID;
                    }
                    ((float *)image->pixels)[index + c] = value;
                } else {
                    uint32_t value = c == 3 ? maximum : 0;
                    if (surface->packed_bytes) {
                        value = mask_sample(packed,
                            surface->masks[surface->luminance && c < 3 ? 0 : c], maximum);
                    } else if (source < channels) {
                        value = bytes == 1 ? pixel[source] : word16(pixel + source * 2, surface->little);
                    }
                    if (storage == 16) {
                        ((uint16_t *)image->pixels)[index + c] = value;
                    } else {
                        image->pixels[index + c] = value;
                    }
                }
            }
        }
    }
    status = set_color(image, 1, floating || surface->linear ? 8 : 13);
    image->hdr = floating;
    return status;
}

/** Expands a BC color endpoint into eight-bit RGB. */
static void
bc_color(uint16_t word, uint8_t *rgb)
{
    rgb[0] = ((word >> 11) * 255 + 15) / 31;
    rgb[1] = (((word >> 5) & 63) * 255 + 31) / 63;
    rgb[2] = ((word & 31) * 255 + 15) / 31;
}

/** Decodes one BC1 color block, or the forced four-color portion of BC2/3. */
static void
bc_colors(const uint8_t *data, uint8_t pixels[64], int four, int alpha)
{
    uint16_t a = word16(data, 1), b = word16(data + 2, 1);
    uint8_t palette[4][4] = {{0, 0, 0, 255}, {0, 0, 0, 255},
        {0, 0, 0, 255}, {0, 0, 0, 255}};
    bc_color(a, palette[0]);
    bc_color(b, palette[1]);
    for (unsigned int c = 0; c < 3; c++) {
        palette[2][c] = (a > b || four) ? (2 * palette[0][c] + palette[1][c]) / 3 :
            (palette[0][c] + palette[1][c]) / 2;
        palette[3][c] = (a > b || four) ? (palette[0][c] + 2 * palette[1][c]) / 3 : 0;
    }
    if (a <= b && !four && alpha) {
        palette[3][3] = 0;
    }
    uint32_t selectors = word32(data + 4, 1);
    for (unsigned int p = 0; p < 16; p++) {
        memcpy(pixels + p * 4, palette[(selectors >> (p * 2)) & 3], 4);
    }
}

/** Decodes unsigned BC3/4/5 interpolated alpha or color samples. */
static void
bc_samples(const uint8_t *data, uint8_t values[16])
{
    uint8_t table[8] = {data[0], data[1]};
    unsigned int count = table[0] > table[1] ? 7 : 5;
    for (unsigned int i = 1; i < count; i++) {
        table[i + 1] = ((count - i) * table[0] + i * table[1]) / count;
    }
    if (count == 5) {
        table[6] = 0;
        table[7] = 255;
    }
    uint64_t selectors = 0;
    for (unsigned int i = 0; i < 6; i++) {
        selectors |= (uint64_t)data[2 + i] << (8 * i);
    }
    for (unsigned int i = 0; i < 16; i++) {
        values[i] = table[(selectors >> (3 * i)) & 7];
    }
}

/** Decodes qualified BC1–BC5 and delegates complex BC6H/BC7 blocks to the codec adapter. */
static int
unpack_bc(const Surface *surface, const uint8_t *data, Image *image)
{
    uint32_t format = surface->format;
    if (format >= 143 || format == 140 || format == 142) {
        return decode_extended_bc(data, surface->width, surface->height, format, image);
    }
    int alpha = (format >= 133 && format <= 138);
    int status = allocate_image(image, surface->width, surface->height, 8, 8, alpha);
    if (status) {
        return status;
    }
    unsigned int block_bytes = texture_block_bytes(format);
    for (uint32_t y = 0; y < surface->height; y += 4) {
        for (uint32_t x = 0; x < surface->width; x += 4, data += block_bytes) {
            uint8_t pixels[64], first[16], second[16];
            if (format <= 138) {
                bc_colors(data + (format >= 135 ? 8 : 0), pixels, format >= 135,
                    alpha || surface->infer_bc1_alpha);
                if (surface->infer_bc1_alpha) {
                    // Only actual transparent selectors establish legacy BC1 alpha.
                    for (unsigned int row = 0; row < 4 && y + row < surface->height; row++) {
                        for (unsigned int col = 0; col < 4 && x + col < surface->width; col++) {
                            if (!pixels[(row * 4 + col) * 4 + 3]) {
                                image->alpha = 1;
                            }
                        }
                    }
                }
                if (format >= 137) {
                    bc_samples(data, first);
                }
                for (unsigned int p = 0; p < 16; p++) {
                    if (format == 135 || format == 136) {
                        pixels[p * 4 + 3] = ((data[p / 2] >> (4 * (p % 2))) & 15) * 17;
                    } else if (format >= 137) {
                        pixels[p * 4 + 3] = first[p];
                    }
                }
            } else {
                bc_samples(data, first);
                if (format == 141) {
                    bc_samples(data + 8, second);
                }
                for (unsigned int p = 0; p < 16; p++) {
                    pixels[p * 4] = first[p];
                    pixels[p * 4 + 1] = format == 141 ? second[p] : 0;
                    pixels[p * 4 + 2] = 0;
                    pixels[p * 4 + 3] = 255;
                }
            }
            for (unsigned int row = 0; row < 4 && y + row < surface->height; row++) {
                unsigned int count = surface->width - x < 4 ? surface->width - x : 4;
                memcpy(image->pixels + ((size_t)(y + row) * surface->width + x) * 4,
                    pixels + row * 16, count * 4);
            }
        }
    }
    return set_color(image, 1, surface->linear ? 8 : 13);
}

/** Converts associated source alpha to the common straight-alpha contract. */
static void
straight_surface(Image *image)
{
    size_t count = (size_t)image->width * image->height;
    for (size_t i = 0; i < count; i++) {
        for (unsigned int c = 0; c < 3; c++) {
            size_t index = i * 4 + c;
            if (image->storage_depth == 32) {
                float *p = (float *)image->pixels + i * 4;
                p[c] = p[3] > 0 ? p[c] / p[3] : 0;
            } else if (image->storage_depth == 16) {
                uint16_t *p = (uint16_t *)image->pixels;
                uint32_t alpha = p[i * 4 + 3];
                p[index] = alpha ? fmin(65535, ((uint64_t)p[index] * 65535 + alpha / 2) / alpha) : 0;
            } else {
                uint8_t *p = image->pixels + i * 4;
                p[c] = p[3] ? fmin(255, (p[c] * 255U + p[3] / 2) / p[3]) : 0;
            }
        }
    }
}

/** Dispatches a complete bounded 2D surface to the shared pixel decoder. */
static int
read_surface(const Surface *surface, const uint8_t *data, size_t size, Image *image)
{
    size_t needed;
    int status = surface_size(surface, &needed);
    if (status || needed != size) {
        return status ? status : STATUS_INVALID;
    }
    if (surface->format >= 147 && surface->format <= 156) {
        status = decode_etc_surface(data, surface->width, surface->height, surface->format, image);
    } else if (surface->format >= 131 && surface->format <= 146) {
        status = unpack_bc(surface, data, image);
    } else if (surface->format == 122 || surface->format == 123) {
        status = unpack_float_rgb(surface, data, image);
    } else {
        status = unpack_surface(surface, data, image);
    }
    if (!status) {
        if (!image->hdr) {
            image->transfer = surface->linear ? 8 : 13;
        }
        if (surface->opaque && image->alpha) {
            for (size_t i = 0; i < (size_t)image->width * image->height; i++) {
                size_t alpha = i * 4 + 3;
                if (image->storage_depth == 32) {
                    ((float *)image->pixels)[alpha] = 1;
                } else if (image->storage_depth == 16) {
                    ((uint16_t *)image->pixels)[alpha] = 65535;
                } else {
                    image->pixels[alpha] = 255;
                }
            }
            image->alpha = 0;
        } else if (surface->associated && image->alpha) {
            straight_surface(image);
        }
    }
    return status;
}

/** Maps common DXGI storage formats to the common surface keys. */
static uint32_t
dxgi_format(uint32_t format)
{
    switch (format) {
    case 2: return 109;
    case 6: return 106;
    case 10: return 97;
    case 11: return 91;
    case 16: return 103;
    case 24: return 64;
    case 26: return 122;
    case 28: return 37;
    case 29: return 43;
    case 34: return 83;
    case 35: return 77;
    case 41: return 100;
    case 49: return 16;
    case 54: return 76;
    case 56: return 70;
    case 61: return 9;
    case 67: return 123;
    case 71: return 133;
    case 72: return 134;
    case 74: return 135;
    case 75: return 136;
    case 77: return 137;
    case 78: return 138;
    case 80: return 139;
    case 81: return 140;
    case 83: return 141;
    case 84: return 142;
    case 85: return 4;
    case 86: return 8;
    case 87: case 88: return 44;
    case 91: case 93: return 50;
    case 95: return 143;
    case 96: return 144;
    case 98: return 145;
    case 99: return 146;
    default: return 0;
    }
}

/** Decodes the largest level of an ordinary DDS 2D texture. */
int
decode_dds(const uint8_t *data, size_t size, Image *image)
{
    if (size < 128 || word32(data + 4, 1) != 124 || word32(data + 76, 1) != 32) {
        return STATUS_INVALID;
    }
    Surface surface = {.width = word32(data + 16, 1), .height = word32(data + 12, 1),
        .little = 1};
    uint32_t flags = word32(data + 8, 1), pixel_flags = word32(data + 80, 1);
    uint32_t levels = word32(data + 28, 1), caps = word32(data + 112, 1);
    uint32_t depth = word32(data + 24, 1);
    uint32_t layers = 1;
    unsigned int faces = 1;
    if (caps & 0x200U) {
        faces = 0;
        for (uint32_t bit = 0x400U; bit <= 0x8000U; bit <<= 1) {
            if (caps & bit) {
                faces++;
            }
        }
        if (!faces || depth > 1 || surface.width != surface.height) {
            return STATUS_INVALID;
        }
    } else if (caps & 0xfc00U) {
        return STATUS_INVALID;
    }
    if (!(caps & 0x200000U) && depth > 1) {
        return STATUS_INVALID;
    }
    depth = depth ? depth : 1;
    if (depth > MAX_DIMENSION) {
        return STATUS_LIMIT;
    }
    if (!levels) {
        levels = 1;
    }
    if (levels > 14) {
        return STATUS_INVALID;
    }
    size_t offset = 128;
    if (pixel_flags & 4) {
        const uint8_t *code = data + 84;
        if (!memcmp(code, "DX10", 4)) {
            if (size < 148) {
                return STATUS_INVALID;
            }
            uint32_t dimension = word32(data + 132, 1);
            uint32_t misc = word32(data + 136, 1);
            layers = word32(data + 140, 1);
            if (!layers || layers > MAX_DIMENSION || dimension < 2 || dimension > 4) {
                return STATUS_INVALID;
            }
            faces = misc & 4 ? 6 : 1;
            if ((dimension == 2 && surface.height != 1) ||
                (dimension != 4 && depth > 1) || (dimension == 4 && (layers != 1 || faces != 1)) ||
                (faces == 6 && (dimension != 3 || surface.width != surface.height))) {
                return STATUS_INVALID;
            }
            uint32_t mode = word32(data + 144, 1);
            if (mode > 3) {
                return STATUS_UNSUPPORTED;
            }
            surface.associated = mode == 2;
            surface.opaque = mode == 3;
            uint32_t dxgi = word32(data + 128, 1);
            surface.format = dxgi_format(dxgi);
            packed_layout(&surface);
            if (dxgi == 88 || dxgi == 93) {
                surface.opaque = 1;
            }
            surface.linear = dxgi != 29 && dxgi != 72 && dxgi != 75 && dxgi != 78 &&
                dxgi != 91 && dxgi != 93 && dxgi != 99;
            if ((surface.format == 133 || surface.format == 134) && mode == 3) {
                surface.format -= 2;
            }
            offset = 148;
        } else if (!memcmp(code, "DXT1", 4)) {
            surface.format = pixel_flags & 1 ? 133 : 131;
            surface.infer_bc1_alpha = !(pixel_flags & 1);
        } else if (!memcmp(code, "DXT2", 4) || !memcmp(code, "DXT3", 4)) {
            surface.format = 135;
            surface.associated = code[3] == '2';
        } else if (!memcmp(code, "DXT4", 4) || !memcmp(code, "DXT5", 4)) {
            surface.format = 137;
            surface.associated = code[3] == '4';
        } else if (!memcmp(code, "ATI1", 4) || !memcmp(code, "BC4U", 4)) {
            surface.format = 139;
        } else if (!memcmp(code, "ATI2", 4) || !memcmp(code, "BC5U", 4)) {
            surface.format = 141;
        } else if (!memcmp(code, "BC4S", 4)) {
            surface.format = 140;
        } else if (!memcmp(code, "BC5S", 4)) {
            surface.format = 142;
        } else if (word32(code, 1) == 113) {
            surface.format = 97;
        } else if (word32(code, 1) == 116) {
            surface.format = 109;
        }
        if (!surface.format) {
            return STATUS_UNSUPPORTED;
        }
    } else if (pixel_flags & (0x40U | 0x20000U)) {
        uint32_t bits = word32(data + 88, 1);
        if (bits != 8 && bits != 16 && bits != 24 && bits != 32) {
            return STATUS_UNSUPPORTED;
        }
        surface.luminance = (pixel_flags & 0x20000U) != 0;
        if (surface.luminance && (pixel_flags & 0x40U)) {
            return STATUS_INVALID;
        }
        surface.packed_bytes = bits / 8;
        for (unsigned int c = 0; c < 4; c++) {
            surface.masks[c] = word32(data + 92 + 4 * c, 1);
        }
        if (!(pixel_flags & 1)) {
            surface.masks[3] = 0;
        }
    } else {
        return STATUS_UNSUPPORTED;
    }
    if ((flags & 8) && !(surface.format >= 131 && surface.format <= 146)) {
        surface.pitch = word32(data + 20, 1);
    }
    int status = check_raster_dimensions(surface.width, surface.height,
        levels == 1 && layers == 1 && faces == 1 && depth == 1);
    if (status) {
        return status;
    }
    size_t first_size;
    status = surface_size(&surface, &first_size);
    if (status || first_size > size - offset) {
        return status ? status : STATUS_INVALID;
    }
    Surface level = surface;
    size_t chain = 0;
    uint32_t slices = depth, chain_count = 0;
    Surface mip[14];
    size_t mip_offset[14], mip_size[14];
    uint32_t mip_slices[14];
    for (uint32_t i = 0; i < levels; i++) {
        size_t length;
        status = surface_size(&level, &length);
        if (status || length > (size - offset - chain) / slices) {
            return status ? status : STATUS_INVALID;
        }
        mip[i] = level;
        mip_offset[i] = chain;
        mip_size[i] = length;
        mip_slices[i] = slices;
        chain_count += slices;
        chain += length * slices;
        if (i + 1 < levels && level.width == 1 && level.height == 1 && slices == 1) {
            return STATUS_INVALID;
        }
        level.width = level.width > 1 ? level.width / 2 : 1;
        level.height = level.height > 1 ? level.height / 2 : 1;
        slices = slices > 1 ? slices / 2 : 1;
        level.pitch = 0;
    }
    // DDS stores a complete mip chain for each array element or cube face.
    uint64_t images = (uint64_t)layers * faces;
    if (!chain || images > (size - offset) / chain || chain * images != size - offset) {
        return STATUS_INVALID;
    }
    if (images * chain_count > MAX_IMAGES) {
        return STATUS_LIMIT;
    }
    status = select_image(image, (uint32_t)(images * chain_count), 0);
    if (status) {
        return status;
    }
    offset += image->selected / chain_count * chain;
    uint32_t index = image->selected % chain_count;
    for (uint32_t i = 0; i < levels; i++) {
        if (index < mip_slices[i]) {
            return read_surface(&mip[i], data + offset + mip_offset[i] + index * mip_size[i],
                                mip_size[i], image);
        }
        index -= mip_slices[i];
    }
    return STATUS_INVALID;
}

/** Maps qualified KTX1 GL storage formats to the shared surface representation. */
static uint32_t
gl_format(uint32_t internal, uint32_t format, uint32_t type, uint32_t type_size)
{
    if (!format && !type && type_size == 1) {
        switch (internal) {
        case 0x83f0: return 131;
        case 0x83f1: return 133;
        case 0x83f2: return 135;
        case 0x83f3: return 137;
        case 0x8c4c: return 132;
        case 0x8c4d: return 134;
        case 0x8c4e: return 136;
        case 0x8c4f: return 138;
        case 0x8dbb: return 139;
        case 0x8dbc: return 140;
        case 0x8dbd: return 141;
        case 0x8dbe: return 142;
        case 0x8e8c: return 145;
        case 0x8e8d: return 146;
        case 0x8e8e: return 144;
        case 0x8e8f: return 143;
        case 0x8d64: return 147; // ETC1 is a subset of ETC2 RGB.
        case 0x9274: return 147;
        case 0x9275: return 148;
        case 0x9276: return 149;
        case 0x9277: return 150;
        case 0x9278: return 151;
        case 0x9279: return 152;
        case 0x9270: return 153;
        case 0x9271: return 154;
        case 0x9272: return 155;
        case 0x9273: return 156;
        default: break;
        }
        if (internal >= 0x93b0 && internal <= 0x93bd) {
            return 157 + (internal - 0x93b0) * 2;
        }
        if (internal >= 0x93d0 && internal <= 0x93dd) {
            return 158 + (internal - 0x93d0) * 2;
        }
        return 0;
    }
    if (format == 0x1909 || format == 0x190a) {
        int alpha = format == 0x190a;
        if (type_size == 1 && type == 0x1401 &&
            (internal == format || internal == (alpha ? 0x8045 : 0x8040))) {
            return alpha ? 16 : 9;
        }
        if (type_size == 2 && type == 0x1403 &&
            (internal == format || internal == (alpha ? 0x8048 : 0x8042))) {
            return alpha ? 77 : 70;
        }
        return 0;
    }
    if (type_size == 2 && format == 0x1908) {
        if (type == 0x8033 && (internal == 0x8056 || internal == format)) {
            return 2;
        }
        if (type == 0x8034 && (internal == 0x8057 || internal == format)) {
            return 6;
        }
    }
    if (type_size == 2 && format == 0x1907 && (internal == 0x8d62 || internal == format)) {
        if (type == 0x8363) {
            return 4;
        }
        if (type == 0x8364) {
            return 5;
        }
    }
    if (type_size == 4 && format == 0x1908 && internal == 0x8059 && type == 0x8368) {
        return 64;
    }
    if (type_size == 4 && format == 0x1907) {
        if (internal == 0x8c3a && type == 0x8c3b) {
            return 122;
        }
        if (internal == 0x8c3d && type == 0x8c3e) {
            return 123;
        }
    }
    unsigned int channels;
    switch (format) {
    case 0x1903: channels = 1; break;
    case 0x8227: channels = 2; break;
    case 0x1907: case 0x80e0: channels = 3; break;
    case 0x1908: case 0x80e1: channels = 4; break;
    default: return 0;
    }
    if (type == 0x1401 && type_size == 1) {
        const uint32_t normalized[] = {9, 16, 23, 37};
        const uint32_t sized[] = {0x8229, 0x822b, 0x8051, 0x8058};
        uint32_t result = normalized[channels - 1];
        if ((channels == 3 && internal == 0x8c41) || (channels == 4 && internal == 0x8c43)) {
            result += 6;
        } else if (internal != sized[channels - 1] && internal != format) {
            return 0;
        }
        return format == 0x80e0 || format == 0x80e1 ? result + 7 : result;
    }
    if (format == 0x80e0 || format == 0x80e1) {
        return 0;
    }
    const uint32_t unorm16[] = {0x822a, 0x822c, 0x8054, 0x805b};
    const uint32_t float16[] = {0x822d, 0x822f, 0x881b, 0x881a};
    const uint32_t float32[] = {0x822e, 0x8230, 0x8815, 0x8814};
    if (type == 0x1403 && type_size == 2 && internal == unorm16[channels - 1]) {
        return 70 + (channels - 1) * 7;
    }
    if (type == 0x140b && type_size == 2 && internal == float16[channels - 1]) {
        return 76 + (channels - 1) * 7;
    }
    if (type == 0x1406 && type_size == 4 && internal == float32[channels - 1]) {
        return 100 + (channels - 1) * 3;
    }
    return 0;
}

/** Maps Vulkan ASTC LDR/sRGB and HDR block-size identifiers. */
static int
astc_dimensions(uint32_t format, unsigned int *x, unsigned int *y, int *profile)
{
    static const uint8_t dimensions[][2] = {{4,4}, {5,4}, {5,5}, {6,5}, {6,6},
        {8,5}, {8,6}, {8,8}, {10,5}, {10,6}, {10,8}, {10,10}, {12,10}, {12,12}};
    unsigned int index;
    if (format >= 157 && format <= 184) {
        index = (format - 157) / 2;
        *profile = format % 2 ? 0 : 1;
    } else if (format >= 1000066000U && format <= 1000066013U) {
        index = format - 1000066000U;
        *profile = 2;
    } else {
        return 0;
    }
    *x = dimensions[index][0];
    *y = dimensions[index][1];
    return 1;
}

/** Computes KTX level storage with GL row padding where applicable. */
static int
ktx_level_size(Surface *surface, int version, size_t *length)
{
    int status = check_raster_dimensions(surface->width, surface->height, 1);
    if (status) {
        return status;
    }
    unsigned int x, y;
    int profile;
    if (astc_dimensions(surface->format, &x, &y, &profile)) {
        if (profile == 2) {
            status = check_dimensions(surface->width, surface->height);
            if (status) {
                return status;
            }
        }
        *length = (size_t)((surface->width + x - 1) / x) * ((surface->height + y - 1) / y) * 16;
        return 0;
    }
    unsigned int channels, bytes;
    int floating, bgra;
    surface->pitch = 0;
    if (version == 1 && surface->packed_bytes) {
        surface->pitch = ((size_t)surface->width * surface->packed_bytes + 3) & ~(size_t)3;
    } else if (version == 1 && !surface_layout(surface->format, &channels, &bytes, &floating, &bgra)) {
        surface->pitch = ((size_t)surface->width * channels * bytes + 3) & ~(size_t)3;
    }
    return surface_size(surface, length);
}

/** Reads the standardized orientation property without interpreting arbitrary metadata. */
static int
ktx_orientation(const uint8_t *data, size_t size, int little, int version,
                unsigned int *orientation, char swizzle[4])
{
    int seen = 0, swizzle_seen = 0;
    memcpy(swizzle, "rgba", 4);
    // Preserve the established top-down convention for untagged frozen KTX2 inputs.
    *orientation = version == 1 ? 4 : 1;
    while (size) {
        if (size < 4) {
            return STATUS_INVALID;
        }
        uint32_t length = word32(data, little);
        data += 4;
        size -= 4;
        uint64_t padded = ((uint64_t)length + 3) & ~(uint64_t)3;
        if (!length || padded > size) {
            return STATUS_INVALID;
        }
        const uint8_t *separator = memchr(data, 0, length);
        if (!separator || separator == data) {
            return STATUS_INVALID;
        }
        size_t key_length = separator - data;
        const uint8_t *value = separator + 1;
        size_t value_length = length - key_length - 1;
        if (value_length && !value[value_length - 1]) {
            value_length--;
        }
        if (key_length == 14 && !memcmp(data, "KTXorientation", 14)) {
            if (seen++) {
                return STATUS_INVALID;
            }
            uint8_t horizontal, vertical;
            if (version == 1 && (value_length == 7 || (value_length == 11 &&
                !memcmp(value + 7, ",R=", 3) && (value[10] == 'i' || value[10] == 'o'))) &&
                !memcmp(value, "S=", 2) && !memcmp(value + 3, ",T=", 3)) {
                horizontal = value[2];
                vertical = value[6];
            } else if (version == 1 && value_length == 3 && !memcmp(value, "S=", 2)) {
                horizontal = value[2];
                vertical = 'd';
            } else if (version == 2 && value_length == 1) {
                horizontal = value[0];
                vertical = 'd';
            } else if (version == 2 && (value_length == 2 || (value_length == 3 &&
                (value[2] == 'i' || value[2] == 'o')))) {
                horizontal = value[0];
                vertical = value[1];
            } else {
                return STATUS_UNSUPPORTED;
            }
            if ((horizontal != 'r' && horizontal != 'l') || (vertical != 'u' && vertical != 'd')) {
                return STATUS_INVALID;
            }
            *orientation = vertical == 'u' ? (horizontal == 'l' ? 3 : 4) :
                (horizontal == 'l' ? 2 : 1);
        } else if (key_length == 10 && !memcmp(data, "KTXswizzle", 10)) {
            if (swizzle_seen++ || value_length != 4) {
                return STATUS_INVALID;
            }
            for (unsigned int c = 0; c < 4; c++) {
                if (!value[c] || !strchr("rgba01", value[c])) {
                    return STATUS_INVALID;
                }
            }
            memcpy(swizzle, value, 4);
        }
        data += padded;
        size -= padded;
    }
    return 0;
}

/** Applies the declared KTX channel mapping to complete native sample tuples. */
static int
swizzle_surface(Image *image, const char swizzle[4])
{
    if (!memcmp(swizzle, "rgba", 4)) {
        return 0;
    }
    unsigned int bytes = image->storage_depth / 8;
    int has_alpha = swizzle[3] != '1' && (swizzle[3] != 'a' || image->alpha);
    for (size_t i = 0; i < (size_t)image->width * image->height; i++) {
        uint8_t *pixel = image->pixels + i * 4 * bytes;
        uint8_t source[16];
        memcpy(source, pixel, 4 * bytes);
        for (unsigned int c = 0; c < 4; c++) {
            uint8_t *target = pixel + c * bytes;
            if (swizzle[c] == '0') {
                memset(target, 0, bytes);
            } else if (swizzle[c] == '1') {
                if (bytes == 4) {
                    float one = 1;
                    memcpy(target, &one, 4);
                } else {
                    memset(target, 255, bytes);
                }
            } else {
                const char *channels = "rgba";
                unsigned int channel = (unsigned int)(strchr(channels, swizzle[c]) - channels);
                memcpy(target, source + channel * bytes, bytes);
            }
        }
    }
    image->alpha = has_alpha;
    if (bytes == 4 && has_alpha) {
        const float *pixels = (const float *)image->pixels;
        for (size_t i = 0; i < (size_t)image->width * image->height; i++) {
            float alpha = pixels[i * 4 + 3];
            if (!isfinite(alpha) || alpha < 0 || alpha > 1) {
                return STATUS_INVALID;
            }
        }
    }
    return 0;
}

/** Decodes a KTX level using the common surface and ASTC codec paths. */
static int
read_ktx_surface(const Surface *surface, const uint8_t *data, size_t size, Image *image)
{
    unsigned int x, y;
    int profile;
    if (astc_dimensions(surface->format, &x, &y, &profile)) {
        int status = decode_astc_surface(data, size, surface->width, surface->height, x, y,
            surface->infer_astc_hdr ? ASTC_PROFILE_INFER_LINEAR : profile, image);
        if (!status && surface->associated) {
            straight_surface(image);
        }
        return status;
    }
    return read_surface(surface, data, size, image);
}

/** Decodes the first resolution of a bounded single-surface KTX1 container. */
int
decode_ktx(const uint8_t *data, size_t size, Image *image)
{
    if (size < 64) {
        return STATUS_INVALID;
    }
    uint32_t endian = word32(data + 12, 1);
    if (endian != 0x04030201 && endian != 0x01020304) {
        return STATUS_INVALID;
    }
    int little = endian == 0x04030201;
    Surface surface = {.width = word32(data + 36, little), .height = word32(data + 40, little),
        .little = little};
    uint32_t depth = word32(data + 44, little), layers = word32(data + 48, little);
    uint32_t faces = word32(data + 52, little);
    if ((depth && !surface.height) || (faces != 1 && faces != 6) || (faces == 6 &&
        (depth || surface.width != surface.height)) || (depth && layers)) {
        return STATUS_INVALID;
    }
    if (depth > MAX_DIMENSION || layers > MAX_DIMENSION) {
        return STATUS_LIMIT;
    }
    int separate_faces = faces == 6 && !layers;
    depth = depth ? depth : 1;
    layers = layers ? layers : 1;
    surface.height = surface.height ? surface.height : 1;
    uint32_t internal = word32(data + 28, little);
    uint32_t external = word32(data + 24, little);
    surface.format = gl_format(internal, external, word32(data + 16, little),
        word32(data + 20, little));
    packed_layout(&surface);
    surface.luminance = external == 0x1909 || external == 0x190a;
    surface.infer_astc_hdr = internal >= 0x93b0 && internal <= 0x93bd;
    surface.linear = internal != external && internal != 0x8c41 && internal != 0x8c43 &&
        !(internal >= 0x8c4c && internal <= 0x8c4f) && internal != 0x8e8d &&
        !(internal >= 0x93d0 && internal <= 0x93dd) &&
        internal != 0x9275 && internal != 0x9277 && internal != 0x9279;
    if (!surface.format) {
        return STATUS_UNSUPPORTED;
    }
    uint32_t levels = word32(data + 56, little), metadata = word32(data + 60, little);
    if (metadata > size - 64 || levels > 14) {
        return STATUS_INVALID;
    }
    unsigned int orientation;
    char swizzle[4];
    int status = check_raster_dimensions(surface.width, surface.height,
        levels <= 1 && layers == 1 && faces == 1 && depth == 1);
    if (status) {
        return status;
    }
    status = ktx_orientation(data + 64, metadata, little, 1, &orientation, swizzle);
    if (status) {
        return status;
    }
    size_t offset = 64 + metadata, selected_offset = 0, selected_size = 0;
    uint32_t target = image->requested == DEFAULT_IMAGE ? 0 : image->requested;
    uint32_t count = 0;
    Surface level = surface;
    for (uint32_t i = 0; i < (levels ? levels : 1); i++) {
        size_t length;
        status = ktx_level_size(&level, 1, &length);
        if (status || size - offset < 4) {
            return status ? status : STATUS_INVALID;
        }
        uint32_t declared = word32(data + offset, little);
        offset += 4;
        uint64_t surfaces = (uint64_t)layers * faces * depth;
        if (!length || surfaces > (size - offset) / length) {
            return STATUS_INVALID;
        }
        uint64_t expected = separate_faces ? length : length * surfaces;
        uint64_t padded = (expected + 3) & ~(uint64_t)3;
        if (separate_faces) {
            padded *= faces;
        }
        if (declared != expected || padded > size - offset) {
            return STATUS_INVALID;
        }
        if (surfaces > MAX_IMAGES - count) {
            return STATUS_LIMIT;
        }
        if (target >= count && target - count < surfaces) {
            size_t stride = separate_faces ? (length + 3) & ~(size_t)3 : length;
            selected_offset = offset + (target - count) * stride;
            selected_size = length;
            surface = level;
        }
        count += (uint32_t)surfaces;
        offset += padded;
        if (i + 1 < levels && level.width == 1 && level.height == 1 && depth == 1) {
            return STATUS_INVALID;
        }
        level.width = level.width > 1 ? level.width / 2 : 1;
        level.height = level.height > 1 ? level.height / 2 : 1;
        depth = depth > 1 ? depth / 2 : 1;
    }
    if (offset != size) {
        return STATUS_INVALID;
    }
    status = select_image(image, count, 0);
    if (status) {
        return status;
    }
    status = read_ktx_surface(&surface, data + selected_offset, selected_size, image);
    if (!status) {
        status = swizzle_surface(image, swizzle);
    }
    return status ? status : orient_image(image, orientation);
}

/** Validates a byte interval within the encoded container. */
static int
inside(uint64_t offset, uint64_t length, size_t size)
{
    return offset <= size && length <= size - offset;
}

/** Inflates one bounded level, requiring exact input consumption and output length. */
static int
inflate_level(uint32_t scheme, const uint8_t *source, size_t size, uint8_t *output, size_t length)
{
    if (scheme == 2) {
        size_t frame = ZSTD_findFrameCompressedSize(source, size);
        if (ZSTD_isError(frame) || frame != size) {
            return STATUS_INVALID;
        }
        size_t result = ZSTD_decompress(output, length, source, size);
        return !ZSTD_isError(result) && result == length ? 0 : STATUS_INVALID;
    }
    uLongf produced = length;
    uLong consumed = size;
    int status = uncompress2(output, &produced, source, &consumed);
    return status == Z_OK && produced == length && consumed == size ? 0 : STATUS_INVALID;
}

/** Identifies storage formats that require an explicit sRGB transfer declaration. */
static int
ktx2_srgb(uint32_t format)
{
    return format == 15 || format == 22 || format == 29 || format == 36 ||
        format == 43 || format == 50 || format == 148 || format == 150 ||
        format == 152 || (format >= 132 && format <= 138 && !(format & 1)) ||
        format == 146 || (format >= 158 && format <= 184 && !(format & 1));
}

/** Validates the basic descriptor against the selected, already-supported storage layout. */
static int
validate_ktx2_layout(const Surface *surface, const uint8_t *dfd, uint32_t scheme,
                     uint32_t type_size)
{
    uint32_t format = surface->format;
    unsigned int block_x = 1, block_y = 1, block_bytes = 0, model = 1;
    unsigned int channels = 0, bytes = 0, expected_type_size = 1;
    int floating = 0, bgra = 0, profile = 0;
    if (!format) {
        // libktx owns the universal texture descriptor and transcoding contract.
        return type_size == 1 ? 0 : STATUS_INVALID;
    }
    if (astc_dimensions(format, &block_x, &block_y, &profile)) {
        model = dfd[12] == 167 ? 167 : 162;
        block_bytes = 16;
    } else if (format >= 131 && format <= 156) {
        block_x = block_y = 4;
        block_bytes = texture_block_bytes(format);
        model = format <= 134 ? 128 : format <= 146 ? 129 + (format - 135) / 2 : 161;
    } else if (surface->packed_bytes) {
        block_bytes = surface->packed_bytes;
        expected_type_size = block_bytes;
    } else {
        int status = surface_layout(format, &channels, &bytes, &floating, &bgra);
        if (status) {
            return status;
        }
        block_bytes = channels * bytes;
        expected_type_size = bytes;
    }
    // Older supercompressed KTX2 descriptors may omit the first plane byte count.
    if (type_size != expected_type_size || dfd[12] != model ||
        dfd[16] != block_x - 1 || dfd[17] != block_y - 1 || dfd[18] || dfd[19] ||
        (dfd[20] != block_bytes &&
        (dfd[20] || (scheme != 2 && scheme != 3)))) {
        return STATUS_INVALID;
    }
    for (unsigned int plane = 21; plane < 28; plane++) {
        if (dfd[plane]) {
            return STATUS_INVALID;
        }
    }
    unsigned int sample_count = (word16(dfd + 10, 1) - 24) / 16;
    // Descriptors describe the stored block, not another independently decoded layout.
    // Shared-exponent RGB legitimately repeats exponent bits across color samples.
    uint32_t seen = 0;
    for (unsigned int i = 0; i < sample_count; i++) {
        const uint8_t *sample = dfd + 28 + i * 16;
        unsigned int offset = word16(sample, 1), length = sample[2] + 1U;
        if (offset + length > block_bytes * 8 || sample[4] >= block_x ||
            sample[5] >= block_y || sample[6] || sample[7]) {
            return STATUS_INVALID;
        }
        unsigned int channel = sample[3] & 15U;
        unsigned int qualifiers = sample[3] & 0xe0U;
        uint32_t lower = word32(sample + 8, 1), upper = word32(sample + 12, 1);
        if (format == 123) {
            // RGB9E5 has a mantissa and shared exponent descriptor for each color.
            int exponent = qualifiers == 0x20;
            if (channel > 2 || (qualifiers && !exponent) ||
                offset != (exponent ? 27 : channel * 9) || length != (exponent ? 5 : 9) ||
                lower != (exponent ? 15U : 0U) || upper != (exponent ? 31U : 8448U)) {
                return STATUS_INVALID;
            }
            unsigned int bit = 1U << (channel + (exponent ? 3 : 0));
            if (seen & bit) {
                return STATUS_INVALID;
            }
            seen |= bit;
            continue;
        }
        // DFD reference bounds describe the datatype, not the image's peak sample values.
        unsigned int expected_qualifiers = 0;
        uint32_t expected_lower = 0, expected_upper = UINT32_MAX;
        if (floating || format == 143 || format == 144 || profile == 2) {
            int is_unsigned = format == 122 || format == 143 || model == 167;
            expected_qualifiers = is_unsigned ? 0x80 : 0xc0;
            expected_lower = is_unsigned ? 0 : 0xbf800000U;
            expected_upper = 0x3f800000U;
        } else if (format == 140 || format == 142 || format == 154 || format == 156) {
            expected_qualifiers = 0x40;
            expected_lower = 0x80000000U;
            expected_upper = 0x7fffffffU;
        } else if (model == 1 && length < 32) {
            expected_upper = (1U << length) - 1;
        }
        if (qualifiers != expected_qualifiers || lower != expected_lower ||
            upper != expected_upper) {
            return STATUS_INVALID;
        }
        if (model != 1) {
            continue;
        }
        if (ktx2_srgb(format) && !!(sample[3] & 0x10) != (channel == 15)) {
            return STATUS_INVALID;
        }
        if (format == 122) {
            // R11G11B10 uses unsigned float samples at fixed packed offsets.
            if (channel > 2 || offset != channel * 11 || length != (channel == 2 ? 10 : 11) ||
                (seen & (1U << channel))) {
                return STATUS_INVALID;
            }
            seen |= 1U << channel;
            continue;
        }
        if (channel == 15) {
            channel = 3;
        } else if (channel > 2) {
            return STATUS_INVALID;
        }
        if (seen & (1U << channel)) {
            return STATUS_INVALID;
        }
        seen |= 1U << channel;
        if (surface->packed_bytes) {
            uint32_t mask = surface->masks[channel];
            if (!mask || length != mask_width(mask) ||
                (((UINT64_C(1) << length) - 1) << offset) != mask) {
                return STATUS_INVALID;
            }
        } else {
            unsigned int source = bgra && channel < 3 ? 2 - channel : channel;
            if (channel >= channels || length != bytes * 8 || offset != source * bytes * 8) {
                return STATUS_INVALID;
            }
        }
    }
    if (model == 1) {
        unsigned int expected = format == 123 ? 63 : format == 122 ? 7 :
            surface->packed_bytes ? (surface->masks[3] ? 15 : 7) : (1U << channels) - 1;
        if (seen != expected) {
            return STATUS_INVALID;
        }
    }
    return 0;
}

/** Decodes the primary KTX2 level, including bounded zlib/Zstandard or Basis transcoding. */
int
decode_ktx2(const uint8_t *data, size_t size, Image *image)
{
    if (size < 104) {
        return STATUS_INVALID;
    }
    Surface surface = {.width = word32(data + 20, 1), .height = word32(data + 24, 1),
        .format = word32(data + 12, 1), .little = 1};
    uint32_t depth = word32(data + 28, 1), layers = word32(data + 32, 1);
    uint32_t faces = word32(data + 36, 1);
    if ((depth && !surface.height) || (faces != 1 && faces != 6) || (faces == 6 &&
        (depth || surface.width != surface.height)) || (depth && layers)) {
        return STATUS_INVALID;
    }
    if (depth > MAX_DIMENSION || layers > MAX_DIMENSION) {
        return STATUS_LIMIT;
    }
    depth = depth ? depth : 1;
    layers = layers ? layers : 1;
    surface.height = surface.height ? surface.height : 1;
    uint32_t levels = word32(data + 40, 1), scheme = word32(data + 44, 1);
    if (!levels) {
        levels = 1;
    }
    if (levels > 14 || size < 80 + levels * 24) {
        return STATUS_INVALID;
    }
    int status = check_raster_dimensions(surface.width, surface.height,
        levels == 1 && layers == 1 && faces == 1 && depth == 1);
    if (status) {
        return status;
    }
    uint32_t dfd = word32(data + 48, 1), dfd_size = word32(data + 52, 1);
    uint32_t kv = word32(data + 56, 1), kv_size = word32(data + 60, 1);
    uint64_t sgd = word64(data + 64), sgd_size = word64(data + 72);
    size_t header_end = 80 + levels * 24;
    if (dfd < header_end || dfd_size < 28 || !inside(dfd, dfd_size, size) ||
        word32(data + dfd, 1) != dfd_size || !inside(kv, kv_size, size) ||
        !inside(sgd, sgd_size, size) || (kv_size && kv < dfd + dfd_size) ||
        (sgd_size && sgd < (kv_size ? (uint64_t)kv + kv_size : (uint64_t)dfd + dfd_size))) {
        return STATUS_INVALID;
    }
    unsigned int orientation;
    char swizzle[4];
    status = ktx_orientation(data + kv, kv_size, 1, 2, &orientation, swizzle);
    if (status) {
        return status;
    }
    if (word32(data + dfd + 4, 1) != 0 || word16(data + dfd + 8, 1) != 2 ||
        word16(data + dfd + 10, 1) < 40 || word16(data + dfd + 10, 1) > dfd_size - 4 ||
        (word16(data + dfd + 10, 1) - 24) % 16 ||
        (data[dfd + 15] & ~1U)) {
        return STATUS_INVALID;
    }
    // UASTC HDR 4x4 already stores native ASTC HDR blocks, not BasisLZ data.
    // The separate HDR 6x6 intermediate codec still needs a newer transcoder.
    int uastc_hdr = data[dfd + 12] == 167;
    if (uastc_hdr && (surface.format != 1000066000U ||
        (scheme != 0 && scheme != 2) || sgd_size || data[dfd + 14] != 1 ||
        data[dfd + 15] || data[dfd + 16] != 3 || data[dfd + 17] != 3 ||
        data[dfd + 18] || data[dfd + 19] ||
        (data[dfd + 20] != 16 && (scheme == 0 || data[dfd + 20] != 0)))) {
        return STATUS_INVALID;
    }
    uint8_t primaries = data[dfd + 13], transfer = data[dfd + 14];
    if (primaries != 0 && primaries != 1 && primaries != 4 && primaries != 10) {
        return STATUS_UNSUPPORTED;
    }
    // Explicit sRGB storage requires the corresponding transfer, even when unspecified.
    if (ktx2_srgb(surface.format) && transfer != 2) {
        return STATUS_INVALID;
    }
    unsigned int color_transfer;
    switch (transfer) {
    case 0: color_transfer = 0; break;
    case 1: color_transfer = 8; break;
    case 2: color_transfer = 13; break;
    case 3: color_transfer = 1; break;
    case 8: case 9: color_transfer = 18; break;
    case 10: case 11: color_transfer = 16; break;
    default: return STATUS_UNSUPPORTED;
    }
    surface.associated = (data[dfd + 15] & 1) != 0;
    surface.linear = transfer == 1;
    packed_layout(&surface);
    status = validate_ktx2_layout(&surface, data + dfd, scheme, word32(data + 16, 1));
    if (status) {
        return status;
    }
    uint64_t metadata_end = sgd_size ? sgd + sgd_size : kv_size ? (uint64_t)kv + kv_size :
        (uint64_t)dfd + dfd_size;
    uint64_t previous_offset = size;
    Surface level = surface;
    size_t selected_size = 0;
    uint32_t target = image->requested == DEFAULT_IMAGE ? 0 : image->requested;
    uint32_t count = 0, selected_level = 0, selected_slice = 0;
    for (uint32_t i = 0; i < levels; i++) {
        const uint8_t *entry = data + 80 + i * 24;
        uint64_t offset = word64(entry), length = word64(entry + 8), unpacked = word64(entry + 16);
        if (!length || offset < metadata_end || !inside(offset, length, size) ||
            offset + length > previous_offset || unpacked > (uint64_t)MAX_PIXELS * 16) {
            return STATUS_INVALID;
        }
        previous_offset = offset;
        uint64_t surfaces = (uint64_t)layers * faces * depth;
        if (surfaces > MAX_IMAGES - count) {
            return STATUS_LIMIT;
        }
        int selected = target >= count && target - count < surfaces;
        if (selected) {
            selected_level = i;
            selected_slice = target - count;
        }
        count += (uint32_t)surfaces;
        if (surface.format) {
            size_t required;
            status = ktx_level_size(&level, 2, &required);
            if (status || !required || surfaces > unpacked / required ||
                required * surfaces != unpacked || (!scheme && length != unpacked)) {
                return status ? status : STATUS_INVALID;
            }
            if (selected) {
                selected_size = required;
                surface = level;
            }
        }
        if (i + 1 < levels && level.width == 1 && level.height == 1 && depth == 1) {
            return STATUS_INVALID;
        }
        level.width = level.width > 1 ? level.width / 2 : 1;
        level.height = level.height > 1 ? level.height / 2 : 1;
        depth = depth > 1 ? depth / 2 : 1;
    }
    status = select_image(image, count, 0);
    if (status) {
        return status;
    }
    if (!surface.format) {
        // The stable libktx RGBA32 transcoder only covers LDR ETC1S and UASTC.
        if (data[dfd + 12] != 163 && data[dfd + 12] != 166) {
            return STATUS_UNSUPPORTED;
        }
        status = decode_basis_ktx2(data, size, selected_level, selected_slice, image);
        if (!status && surface.associated && image->alpha) {
            straight_surface(image);
        }
    } else if (scheme == 0 || scheme == 2 || scheme == 3) {
        const uint8_t *entry = data + 80 + selected_level * 24;
        size_t offset = (size_t)word64(entry), length = (size_t)word64(entry + 8);
        size_t unpacked = (size_t)word64(entry + 16);
        uint8_t *buffer = NULL;
        if (scheme) {
            buffer = malloc(unpacked);
            if (!buffer) {
                return STATUS_LIMIT;
            }
            status = inflate_level(scheme, data + offset, length, buffer, unpacked);
        }
        if (!status) {
            status = read_ktx_surface(&surface,
                (buffer ? buffer : data + offset) + selected_slice * selected_size,
                selected_size, image);
        }
        free(buffer);
    } else {
        return STATUS_UNSUPPORTED;
    }
    if (!status) {
        if (uastc_hdr) {
            const float *samples = (const float *)image->pixels;
            if (!image->hdr || image->storage_depth != 32) {
                return STATUS_INVALID;
            }
            for (size_t i = 0; i < (size_t)image->width * image->height; i++) {
                if (samples[i * 4 + 3] != 1.0f) {
                    return STATUS_INVALID;
                }
            }
            image->alpha = 0;
        }
        unsigned int color_primaries = primaries == 4 ? 9 : primaries == 10 ? 12 : 1;
        if (image->hdr && color_transfer && color_transfer != 8) {
            // HDR float surfaces already contain linear samples, not coded PQ/HLG.
            return STATUS_UNSUPPORTED;
        }
        if (!image->hdr && color_transfer) {
            status = set_color(image, color_primaries, color_transfer);
        } else {
            image->primaries = color_primaries;
        }
        if (!status) {
            status = swizzle_surface(image, swizzle);
        }
        if (!status) {
            status = orient_image(image, orientation);
        }
    }
    return status;
}

/** Parses the raw ASTC container and delegates block decoding and profile inference. */
int
decode_astc(const uint8_t *data, size_t size, Image *image)
{
    if (size < 16) {
        return STATUS_INVALID;
    }
    uint32_t width = data[7] | (uint32_t)data[8] << 8 | (uint32_t)data[9] << 16;
    uint32_t height = data[10] | (uint32_t)data[11] << 8 | (uint32_t)data[12] << 16;
    if (data[6] != 1 || data[13] != 1 || data[14] || data[15]) {
        return STATUS_UNSUPPORTED;
    }
    return decode_astc_surface(data + 16, size - 16, width, height, data[4], data[5], ASTC_PROFILE_INFER_SRGB, image);
}
