#include <glib.h>
#include <string.h>
#include "binary-fields.h"
#include "raster-variants.h"
#include "texture-fixtures.h"
#include "dds-fixtures.h"

/** Returns the legacy FourCC for one supported BC format. */
static const char *dds_fourcc(const char *compression)
{
    if (!strcmp(compression, "dxt1")) {
        return "DXT1";
    }
    if (!strcmp(compression, "dxt3")) {
        return "DXT3";
    }
    if (!strcmp(compression, "dxt5")) {
        return "DXT5";
    }
    return NULL;
}

/** Validates the exact legacy header and the single-level block payload size. */
static bool verify_dds(const uint8_t *header, size_t length, uint32_t width, uint32_t height,
                       const char *compression)
{
    const char *fourcc = dds_fourcc(compression);
    if (!fourcc || length < 128 || !width || !height ||
        (uint64_t)width * height > 32ULL * 1024 * 1024) {
        return false;
    }
    uint64_t payload = ((uint64_t)width + 3) / 4 * (((uint64_t)height + 3) / 4) *
        (!strcmp(compression, "dxt1") ? 8 : 16);
    return length == 128 + payload && !memcmp(header, "DDS ", 4) &&
        image_read_le32(header + 4) == 124 && image_read_le32(header + 12) == height &&
        image_read_le32(header + 16) == width && image_read_le32(header + 28) <= 1 &&
        image_read_le32(header + 76) == 32 && (image_read_le32(header + 80) & 4) &&
        !memcmp(header + 84, fourcc, 4) && !image_read_le32(header + 112);
}

/** Verifies compressed output before it can be published by the host. */
bool image_raster_verify_dds(const char *path, uint32_t width, uint32_t height,
                             const char *compression)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        return false;
    }
    uint8_t header[128];
    bool valid = fread(header, 1, sizeof(header), file) == sizeof(header) &&
        !fseek(file, 0, SEEK_END);
    long length = valid ? ftell(file) : -1;
    fclose(file);
    return length >= 128 && verify_dds(header, (size_t)length, width, height, compression);
}

/** Substitutes exact four-bit explicit alpha while retaining compatible BC3 color blocks. */
static bool convert_bc2_alpha(MagickWand *wand, uint8_t *blob, size_t width, size_t height)
{
    uint8_t *rows = g_try_malloc(width * 4);
    if (!rows) {
        return false;
    }
    bool valid = true;
    size_t blocks_wide = (width + 3) / 4;
    for (size_t y = 0; valid && y < height; y += 4) {
        size_t row_count = height - y < 4 ? height - y : 4;
        valid = MagickExportImagePixels(wand, 0, (ssize_t)y, width, row_count,
                                        "A", CharPixel, rows) != MagickFalse;
        for (size_t block = 0; valid && block < blocks_wide; block++) {
            uint8_t *alpha = blob + 128 + ((y / 4) * blocks_wide + block) * 16;
            memset(alpha, 0, 8);
            for (size_t row = 0; row < 4; row++) {
                size_t source_row = row < row_count ? row : row_count - 1;
                for (size_t column = 0; column < 4; column++) {
                    size_t x = block * 4 + column;
                    size_t source_x = x < width ? x : width - 1;
                    unsigned value = (rows[source_row * width + source_x] * 15U + 127) / 255;
                    size_t sample = row * 4 + column;
                    alpha[sample / 2] |= (uint8_t)(value << (4 * (sample % 2)));
                }
            }
        }
    }
    g_free(rows);
    if (valid) {
        memcpy(blob + 84, "DXT3", 4);
    }
    return valid;
}

/** Encodes one bounded legacy DDS blob, owned by Magick's allocation API. */
static uint8_t *encode_dds_blob(MagickWand *wand, const char *compression, size_t *length)
{
    size_t width = MagickGetImageWidth(wand);
    size_t height = MagickGetImageHeight(wand);
    *length = 0;
    if (!width || !height || width > UINT32_MAX || height > UINT32_MAX ||
        (uint64_t)width * height > 32ULL * 1024 * 1024 || !dds_fourcc(compression)) {
        return NULL;
    }
    bool bc2 = !strcmp(compression, "dxt3");
    const char *backend = bc2 ? "dxt5" : compression;
    bool valid = MagickSetImageFormat(wand, "DDS") != MagickFalse &&
        image_raster_configure_dds(wand, backend);
    if (valid && strcmp(compression, "dxt1")) {
        valid = MagickSetImageAlphaChannel(wand, ActivateAlphaChannel) != MagickFalse;
    }
    uint8_t *blob = valid ? MagickGetImageBlob(wand, length) : NULL;
    valid = blob && verify_dds(blob, *length, (uint32_t)width, (uint32_t)height, backend);
    if (valid && bc2) {
        // ImageMagick can select DXT5 when asked for DXT3. Their four-color
        // blocks are identical; generate BC2's explicit alpha ourselves.
        valid = convert_bc2_alpha(wand, blob, width, height);
    }
    if (!valid || !verify_dds(blob, *length, (uint32_t)width, (uint32_t)height, compression)) {
        if (blob) {
            MagickRelinquishMemory(blob);
        }
        *length = 0;
        return NULL;
    }
    return blob;
}

/** Writes a single BC2 still with validated four-bit alpha and exact block framing. */
bool image_raster_write_dds_bc2(MagickWand *wand, const char *path)
{
    size_t length;
    uint8_t *blob = encode_dds_blob(wand, "dxt3", &length);
    if (!blob) {
        return false;
    }
    FILE *file = fopen(path, "wb");
    bool valid = file && fwrite(blob, 1, length, file) == length;
    if (file && fclose(file)) {
        valid = false;
    }
    MagickRelinquishMemory(blob);
    if (!valid) {
        remove(path);
    }
    return valid;
}

/** Streams validated BC payload bytes into an existing DDS or KTX level. */
bool image_raster_write_dds_layer(FILE *file, uint32_t width, uint32_t height,
                                  const uint8_t *rgba, const char *format)
{
    const char *compression = (!strcmp(format, "dds-bc1") || !strcmp(format, "ktx-bc1") ||
        !strcmp(format, "ktx2-bc1")) ?
        "dxt1" : (!strcmp(format, "dds-bc2") || !strcmp(format, "ktx-bc2") ||
        !strcmp(format, "ktx2-bc2")) ? "dxt3" :
        (!strcmp(format, "dds-bc3") || !strcmp(format, "ktx-bc3") ||
        !strcmp(format, "ktx2-bc3")) ? "dxt5" : NULL;
    if (!file || !rgba || !compression || !width || !height ||
        (uint64_t)width * height > 32ULL * 1024 * 1024 || !IsMagickWandInstantiated()) {
        return false;
    }
    bool opaque = !strcmp(compression, "dxt1");
    if (opaque) {
        for (size_t index = 0; index < (size_t)width * height; index++) {
            if (rgba[4 * index + 3] != 255) {
                return false;
            }
        }
    }
    MagickWand *wand = NewMagickWand();
    bool valid = wand && MagickConstituteImage(wand, width, height, "RGBA", CharPixel, rgba) &&
        MagickSetImageColorspace(wand, sRGBColorspace) && MagickSetImageDepth(wand, 8);
    if (valid && opaque) {
        valid = MagickSetImageType(wand, TrueColorType) != MagickFalse;
    }
    size_t length = 0;
    uint8_t *blob = valid ? encode_dds_blob(wand, compression, &length) : NULL;
    valid = blob && fwrite(blob + 128, 1, length - 128, file) == length - 128;
    if (blob) {
        MagickRelinquishMemory(blob);
    }
    if (wand) {
        DestroyMagickWand(wand);
    }
    return valid;
}
