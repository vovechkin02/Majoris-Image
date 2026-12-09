#include "binary-fields.h"
#include "metadata-carrier.h"
#include "metadata-heif.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

/** Writes a big-endian integer to a fixture stream. */
static void number(FILE *file, uint32_t value)
{
    uint8_t bytes[] = {value >> 24, value >> 16, value >> 8, value};
    assert(fwrite(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
}

/** Writes a CRC-checked fixture chunk. */
static void chunk(FILE *file, const char *type, const uint8_t *data, size_t size)
{
    number(file, size);
    assert(fwrite(type, 1, 4, file) == 4);
    assert(fwrite(data, 1, size, file) == size);
    uLong crc = crc32(0, (const Bytef *)type, 4);
    number(file, crc32(crc, data, size));
}

/** Creates donor and target chunk streams with intentionally distinct color data. */
static void png(const char *path, bool donor)
{
    const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    const uint8_t ihdr[] = {0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0};
    const uint8_t cicp[] = {9, 16, 0, 1};
    const uint8_t exif[] = {'I', 'I', 42, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t text[] = "XML:com.adobe.xmp\0\0\0\0\0<xmp/>";
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fwrite(signature, 1, 8, file) == 8);
    chunk(file, "IHDR", ihdr, sizeof(ihdr));
    if (donor) {
        chunk(file, "eXIf", exif, sizeof(exif));
        chunk(file, "iTXt", text, sizeof(text) - 1);
        chunk(file, "tEXt", (const uint8_t *)"private\0secret", 14);
    } else {
        chunk(file, "cICP", cicp, sizeof(cicp));
        chunk(file, "mDCV", (const uint8_t *)"mastering", 9);
        chunk(file, "cLLI", (const uint8_t *)"light", 5);
    }
    chunk(file, "IDAT", (const uint8_t *)"raster", 6);
    chunk(file, "IEND", (const uint8_t *)"", 0);
    assert(!fclose(file));
}

/** Reads a small fixture without depending on an image decoder. */
static size_t read_file(const char *path, uint8_t bytes[4096])
{
    FILE *file = fopen(path, "rb");
    assert(file);
    size_t size = fread(bytes, 1, 4096, file);
    assert(feof(file) && !ferror(file));
    assert(!fclose(file));
    return size;
}

/** Verifies exact original PNG preservation and failed-donor transaction safety. */
static void check_png(void)
{
    uint8_t original[4096], result[4096], donor[4096];
    png("donor.png", true);
    png("target.png", false);
    size_t old_size = read_file("target.png", original);
    size_t donor_size = read_file("donor.png", donor);
    assert(image_metadata_png_copy("donor.png", "target.png", "temporary"));
    size_t new_size = read_file("target.png", result);
    size_t inserted = new_size - old_size;
    assert(inserted > 26 && inserted < donor_size - 33);
    assert(!memcmp(original, result, 33));
    assert(!memcmp(original + 33, result + 33 + inserted, old_size - 33));
    assert(!memcmp(donor + 33, result + 33, inserted));
    FILE *file = fopen("donor.png", "r+b");
    assert(file && !fseek(file, 42, SEEK_SET) && fputc(255, file) == 255 && !fclose(file));
    assert(!image_metadata_png_copy("donor.png", "target.png", "temporary"));
    assert(read_file("target.png", original) == new_size);
    assert(!memcmp(original, result, new_size));
    assert(access("temporary", F_OK) != 0);
}

/** Checks canonical per-item metadata, absent tags, and malformed chunk rejection. */
static void check_item_png(void)
{
    uint8_t bytes[4096];
    ImageMetadataPayload payload = {0};
    png("donor.png", true);
    png("target.png", false);
    assert(image_metadata_png_copy("donor.png", "target.png", "temporary"));
    size_t size = read_file("target.png", bytes);
    assert(image_metadata_png_item_read(bytes, size, &payload));
    assert(payload.exif_size == 20 && !memcmp(payload.exif, "Exif\0", 6));
    assert(payload.xmp_size == 6 && !memcmp(payload.xmp, "<xmp/>", 6));
    image_metadata_payload_clear(&payload);
    assert(!image_metadata_png_item_read(bytes, size - 1, &payload));
    assert(!payload.exif && !payload.xmp);
    bytes[42] ^= 1;
    assert(!image_metadata_png_item_read(bytes, size, &payload));
    assert(!payload.exif && !payload.xmp);
    png("target.png", false);
    size = read_file("target.png", bytes);
    assert(image_metadata_png_item_read(bytes, size, &payload));
    assert(!payload.exif && !payload.xmp);
    image_metadata_payload_clear(&payload);
}

/** Replaces existing item tags without changing encoded color or raster chunks. */
static void check_item_replacement(void)
{
    uint8_t original[4096], existing[4096], result[4096], bytes[4096];
    png("target.png", false);
    size_t original_size = read_file("target.png", original);
    png("donor.png", true);
    assert(image_metadata_png_item_copy("donor.png", "target.png", "temporary"));
    size_t existing_size = read_file("target.png", existing);
    assert(existing_size > original_size);
    size_t inserted = existing_size - original_size;
    ImageMetadataPayload replacement = {0};
    uint8_t text[] = "<new/>";
    replacement.xmp = text;
    replacement.xmp_size = sizeof(text) - 1;
    assert(image_metadata_png_surrogate(&replacement, "replacement.png"));
    assert(image_metadata_png_item_copy("replacement.png", "target.png", "temporary"));
    size_t result_size = read_file("target.png", result);
    size_t retained = result_size - original_size;
    assert(retained < inserted);
    assert(!memcmp(original, result, 33));
    assert(!memcmp(original + 33, result + 33 + retained, original_size - 33));
    ImageMetadataPayload actual = {0};
    assert(image_metadata_png_item_read(result, result_size, &actual));
    assert(!actual.exif && actual.xmp_size == sizeof(text) - 1 &&
        !memcmp(actual.xmp, text, sizeof(text) - 1));
    image_metadata_payload_clear(&actual);
    // Idempotent replacement must not duplicate the new metadata.
    assert(image_metadata_png_item_copy("replacement.png", "target.png", "temporary"));
    assert(read_file("target.png", bytes) == result_size && !memcmp(bytes, result, result_size));
    // Corrupt the raster checksum, then ensure the transaction fails without replacing it.
    FILE *file = fopen("target.png", "r+b");
    assert(file && !fseek(file, -13, SEEK_END));
    int previous = fgetc(file);
    assert(previous != EOF && !fseek(file, -1, SEEK_CUR));
    assert(fputc(previous ^ 1, file) != EOF && !fclose(file));
    assert(read_file("target.png", result) == result_size);
    assert(!image_metadata_png_item_copy("replacement.png", "target.png", "temporary"));
    assert(read_file("target.png", bytes) == result_size && !memcmp(bytes, result, result_size));
    assert(access("temporary", F_OK) != 0);
    assert(!unlink("replacement.png"));
}

/** Writes a standard APP1 marker. */
static void app1(FILE *file, const uint8_t *data, size_t size)
{
    uint8_t header[] = {255, 225, (size + 2) >> 8, size + 2};
    assert(fwrite(header, 1, 4, file) == 4);
    assert(fwrite(data, 1, size, file) == size);
}

/** Encodes one scalar in the selected TIFF byte order. */
static void tiff_value(uint8_t *data, unsigned width, bool little, uint32_t value)
{
    for (unsigned i = 0; i < width; i++) {
        data[little ? i : width - 1 - i] = (uint8_t)(value >> (8 * i));
    }
}

/** Builds a scalar TIFF entry without external profile writers. */
static void tiff_entry(uint8_t *data, bool little, unsigned tag, unsigned type,
                       uint32_t value)
{
    tiff_value(data, 2, little, tag);
    tiff_value(data + 2, 2, little, type);
    tiff_value(data + 4, 4, little, 1);
    tiff_value(data + 8, type == 3 ? 2 : 4, little, value);
}

/** Checks generated geometry removal, preserved descriptive offsets and rejection of stale values. */
static void check_generated_geometry(void)
{
    for (unsigned order = 0; order < 2; order++) {
        bool little = order != 0;
        uint8_t exif[80] = {'E', 'x', 'i', 'f', 0, 0};
        uint8_t *tiff = exif + 6;
        tiff[0] = tiff[1] = little ? 'I' : 'M';
        tiff_value(tiff + 2, 2, little, 42);
        tiff_value(tiff + 4, 4, little, 8);
        tiff_value(tiff + 8, 2, little, 2);
        tiff_entry(tiff + 10, little, 0x0112, 3, 1);
        tiff_entry(tiff + 22, little, 0x8769, 4, 38);
        tiff_value(tiff + 38, 2, little, 2);
        tiff_entry(tiff + 40, little, 0xa002, 4, 1);
        tiff_entry(tiff + 52, little, 0xa403, 3, 2);
        for (unsigned invalid = 0; invalid < 2; invalid++) {
            tiff_value(tiff + 48, 4, little, invalid ? 17 : 1);
            FILE *file = fopen("donor.jpg", "wb");
            assert(file && fputc(255, file) == 255 && fputc(216, file) == 216);
            app1(file, exif, sizeof(exif));
            assert(fputc(255, file) == 255 && fputc(218, file) == 218 && !fclose(file));
            ImageMetadataPayload payload = {0};
            assert(image_metadata_payload_read("donor.jpg", &payload) == !invalid);
            if (!invalid) {
                const uint8_t *clean = payload.exif + 6;
                assert(payload.exif_size == sizeof(exif));
                uint8_t expected[12] = {0};
                tiff_entry(expected, little, 0x8769, 4, 38);
                assert(clean[8 + (little ? 0 : 1)] == 1);
                assert(!memcmp(clean + 10, expected, 12));
                memset(expected, 0, sizeof(expected));
                tiff_entry(expected, little, 0xa403, 3, 2);
                assert(clean[38 + (little ? 0 : 1)] == 1);
                assert(!memcmp(clean + 40, expected, 12));
            } else {
                assert(!payload.exif && !payload.xmp);
            }
            image_metadata_payload_clear(&payload);
        }
    }
}

/** Checks standard and legacy PNG EXIF donors with generated one-pixel geometry. */
static void check_png_geometry(void)
{
    const uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
    const uint8_t ihdr[] = {0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0};
    const uint8_t exif[] = {'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0,
        0, 1, 4, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0};
    for (unsigned mode = 0; mode < 3; mode++) {
        FILE *file = fopen("donor.png", "wb");
        assert(file && fwrite(signature, 1, 8, file) == 8);
        chunk(file, "IHDR", ihdr, sizeof(ihdr));
        if (!mode) {
            chunk(file, "eXIf", exif, sizeof(exif));
        } else {
            const char key[] = "Raw profile type exif";
            char text[128];
            int length = snprintf(text, sizeof(text), "\nexif\n%zu\n", sizeof(exif));
            for (unsigned i = 0; i < sizeof(exif); i++) {
                length += snprintf(text + length, sizeof(text) - length, "%02x", exif[i]);
            }
            uint8_t raw[256] = {0};
            memcpy(raw, key, sizeof(key));
            if (mode == 1) {
                memcpy(raw + sizeof(key), text, length);
                chunk(file, "tEXt", raw, sizeof(key) + length);
            } else {
                uLongf compressed = sizeof(raw) - sizeof(key) - 1;
                assert(compress(raw + sizeof(key) + 1, &compressed,
                    (const uint8_t *)text, length) == Z_OK);
                chunk(file, "zTXt", raw, sizeof(key) + 1 + compressed);
            }
        }
        chunk(file, "IDAT", (const uint8_t *)"raster", 6);
        chunk(file, "IEND", (const uint8_t *)"", 0);
        assert(!fclose(file));
        png("target.png", false);
        uint8_t original[4096], result[4096];
        size_t original_size = read_file("target.png", original);
        assert(image_metadata_png_copy("donor.png", "target.png", "temporary"));
        size_t result_size = read_file("target.png", result);
        assert(result_size == original_size + sizeof(exif) + 12);
        assert(!memcmp(result + 37, "eXIf", 4));
        assert(!memcmp(result + 41, exif, 8));
        for (unsigned i = 8; i < sizeof(exif); i++) {
            assert(!result[41 + i]);
        }
        assert(!memcmp(result + 33 + sizeof(exif) + 12, original + 33, original_size - 33));
    }
}

/** Checks JPEG donor extraction, raw/boxed JXL insertion and duplicate rejection. */
static void check_jxl(void)
{
    const uint8_t exif[] = {'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t xmp[] = "http://ns.adobe.com/xap/1.0/\0<xmp/>";
    const uint8_t raw[] = {255, 10, 1, 2, 3, 4};
    FILE *file = fopen("donor.jpg", "wb");
    assert(file && fputc(255, file) == 255 && fputc(216, file) == 216);
    app1(file, exif, sizeof(exif));
    app1(file, xmp, sizeof(xmp) - 1);
    assert(fputc(255, file) == 255 && fputc(218, file) == 218 && !fclose(file));
    ImageMetadataPayload payload = {0};
    assert(image_metadata_payload_read("donor.jpg", &payload));
    assert(payload.exif_size == sizeof(exif) && !memcmp(payload.exif, exif, sizeof(exif)));
    assert(payload.xmp_size == 6 && !memcmp(payload.xmp, "<xmp/>", 6));
    file = fopen("target.jxl", "wb");
    assert(file && fwrite(raw, 1, sizeof(raw), file) == sizeof(raw) && !fclose(file));
    assert(image_metadata_jxl_copy(&payload, "target.jxl", "temporary"));
    uint8_t result[4096], original[4096];
    size_t size = read_file("target.jxl", result);
    assert(!memcmp(result + size - sizeof(raw), raw, sizeof(raw)));
    assert(!memcmp(result + 36, "Exif", 4));
    assert(!memcmp(result + 44, exif + 6, sizeof(exif) - 6));
    ImageMetadataPayload extracted = {0};
    assert(image_metadata_jxl_read("target.jxl", &extracted));
    assert(extracted.exif_size == payload.exif_size &&
        !memcmp(extracted.exif, payload.exif, payload.exif_size));
    assert(extracted.xmp_size == payload.xmp_size &&
        !memcmp(extracted.xmp, payload.xmp, payload.xmp_size));
    assert(image_metadata_png_surrogate(&extracted, "surrogate.png"));
    image_metadata_payload_clear(&extracted);
    assert(image_metadata_jxl_copy(&payload, "target.jxl", "temporary"));
    size_t second = read_file("target.jxl", original);
    assert(second > size && !memcmp(result, original, 32));
    assert(!memcmp(result + 32, original + 32 + second - size, size - 32));
    assert(!image_metadata_jxl_read("target.jxl", &extracted));
    image_metadata_payload_clear(&payload);
    file = fopen("donor.jpg", "wb");
    assert(file && fputc(255, file) == 255 && fputc(216, file) == 216);
    app1(file, exif, sizeof(exif));
    app1(file, exif, sizeof(exif));
    assert(fputc(255, file) == 255 && fputc(218, file) == 218 && !fclose(file));
    assert(!image_metadata_payload_read("donor.jpg", &payload));
    assert(!payload.exif && !payload.xmp);
}

/** Checks WebP metadata round trips, exact frame preservation, and invalid RIFF rejection. */
static void check_webp_animation(void)
{
    // Two lossless 2x2 encoded frames; sentinel ICC tests byte-preserving transport.
    const uint8_t original[] = {
        0x52, 0x49, 0x46, 0x46, 0x90, 0x00, 0x00, 0x00, 0x57, 0x45, 0x42, 0x50,
        0x56, 0x50, 0x38, 0x58, 0x0a, 0x00, 0x00, 0x00, 0x32, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x49, 0x43, 0x43, 0x50, 0x03, 0x00,
        0x00, 0x00, 0x69, 0x63, 0x63, 0x00, 0x41, 0x4e, 0x49, 0x4d, 0x06, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x41, 0x4e, 0x4d, 0x46,
        0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x00, 0x01, 0x00, 0x00, 0x32, 0x00, 0x00, 0x02, 0x56, 0x50, 0x38, 0x4c,
        0x0f, 0x00, 0x00, 0x00, 0x2f, 0x01, 0x40, 0x00, 0x10, 0x07, 0x10, 0xfd,
        0x8f, 0x02, 0x06, 0x22, 0xa2, 0xff, 0x01, 0x00, 0x41, 0x4e, 0x4d, 0x46,
        0x28, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x00, 0x01, 0x00, 0x00, 0x50, 0x00, 0x00, 0x00, 0x56, 0x50, 0x38, 0x4c,
        0x0f, 0x00, 0x00, 0x00, 0x2f, 0x01, 0x40, 0x00, 0x00, 0x07, 0xd0, 0xff,
        0x88, 0xfe, 0x07, 0x22, 0xa2, 0xff, 0x01, 0x00,
    };
    const uint8_t exif[] = {'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t xmp[] = "<xmp />";
    ImageMetadataPayload payload = {(uint8_t *)exif, sizeof(exif), (uint8_t *)xmp, sizeof(xmp) - 1};
    FILE *file = fopen("target.webp", "wb");
    assert(file && fwrite(original, 1, sizeof(original), file) == sizeof(original) && !fclose(file));
    ImageMetadataPayload extracted = {0};
    assert(image_metadata_webp_animation_read("target.webp", &extracted));
    assert(!extracted.exif && !extracted.xmp);
    assert(image_metadata_webp_animation_copy(&payload, "target.webp", "temporary"));
    uint8_t result[4096], unchanged[4096];
    size_t size = read_file("target.webp", result);
    assert(size == sizeof(original) + 8 + sizeof(exif) - 6 + 8 + sizeof(xmp));
    assert(image_read_le32(result + 4) == size - 8);
    assert(result[20] == (original[20] | 0x0c));
    assert(!memcmp(result, original, 4) && !memcmp(result + 8, original + 8, 12));
    assert(!memcmp(result + 21, original + 21, sizeof(original) - 21));
    assert(image_metadata_webp_animation_read("target.webp", &extracted));
    assert(extracted.exif_size == sizeof(exif) && !memcmp(extracted.exif, exif, sizeof(exif)));
    assert(extracted.xmp_size == sizeof(xmp) - 1 && !memcmp(extracted.xmp, xmp, sizeof(xmp) - 1));
    image_metadata_payload_clear(&extracted);
    assert(!image_metadata_webp_animation_copy(&payload, "target.webp", "temporary"));
    assert(read_file("target.webp", unchanged) == size && !memcmp(unchanged, result, size));
    assert(access("temporary", F_OK) != 0);

    // A flag/payload mismatch must not be accepted as a privacy-verified source.
    file = fopen("target.webp", "r+b");
    assert(file && !fseek(file, 20, SEEK_SET) && fputc(original[20], file) >= 0 && !fclose(file));
    assert(!image_metadata_webp_animation_read("target.webp", &extracted));
    assert(!extracted.exif && !extracted.xmp);
    assert(!image_metadata_webp_animation_copy(&payload, "target.webp", "temporary"));
    assert(access("temporary", F_OK) != 0);

    // Truncation and forged chunk sizes fail without replacing the target.
    file = fopen("target.webp", "wb");
    assert(file && fwrite(original, 1, sizeof(original) - 1, file) == sizeof(original) - 1 && !fclose(file));
    assert(!image_metadata_webp_animation_read("target.webp", &extracted));
    assert(!image_metadata_webp_animation_copy(&payload, "target.webp", "temporary"));
    assert(read_file("target.webp", unchanged) == sizeof(original) - 1);
    assert(!memcmp(unchanged, original, sizeof(original) - 1));
    memcpy(unchanged, original, sizeof(original));
    image_write_le32(unchanged + 34, UINT32_MAX);
    file = fopen("target.webp", "wb");
    assert(file && fwrite(unchanged, 1, sizeof(original), file) == sizeof(original) && !fclose(file));
    assert(!image_metadata_webp_animation_read("target.webp", &extracted));
    assert(!image_metadata_webp_animation_copy(&payload, "target.webp", "temporary"));
    assert(read_file("target.webp", result) == sizeof(original) && !memcmp(result, unchanged, sizeof(original)));
    assert(access("temporary", F_OK) != 0);
}

/** Tests real libheif EXIF and XMP item serialization without modifying the encoded image. */
static void check_heif(void)
{
    uint8_t exif[] = {'E', 'x', 'i', 'f', 0, 0, 'I', 'I', 42, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    uint8_t xmp[] = "<x:xmpmeta xmlns:x='adobe:ns:meta/'/>";
    ImageMetadataPayload payload = {exif, sizeof(exif), xmp, sizeof(xmp) - 1};
    struct heif_context *context = heif_context_alloc();
    struct heif_encoder *encoder = NULL;
    assert(context);
    if (heif_context_get_encoder_for_format(context, heif_compression_AV1, &encoder).code != heif_error_Ok) {
        heif_context_free(context);
        puts("HEIF item regression skipped: no AV1 encoder");
        return;
    }
    struct heif_image *image = NULL;
    struct heif_image_handle *handle = NULL;
    assert(heif_image_create(16, 16, heif_colorspace_RGB, heif_chroma_interleaved_RGB, &image).code == heif_error_Ok);
    assert(heif_image_add_plane(image, heif_channel_interleaved, 16, 16, 8).code == heif_error_Ok);
    int stride = 0;
    uint8_t *plane = heif_image_get_plane(image, heif_channel_interleaved, &stride);
    assert(plane && stride >= 48);
    for (int row = 0; row < 16; row++) {
        memset(plane + row * stride, 128, 48);
    }
    assert(heif_context_encode_image(context, image, encoder, NULL, &handle).code == heif_error_Ok);
    assert(image_metadata_heif_add(context, handle, &payload));
    assert(heif_context_write_to_file(context, "target.avif").code == heif_error_Ok);
    heif_image_handle_release(handle);
    heif_image_release(image);
    heif_encoder_release(encoder);
    heif_context_free(context);
    context = heif_context_alloc();
    assert(context && heif_context_read_from_file(context, "target.avif", NULL).code == heif_error_Ok);
    assert(heif_context_get_primary_image_handle(context, &handle).code == heif_error_Ok);
    assert(image_metadata_heif_verify(handle, &payload));
    ImageMetadataPayload extracted = {0};
    assert(image_metadata_heif_read(handle, &extracted));
    assert(extracted.exif_size == payload.exif_size &&
        !memcmp(extracted.exif, payload.exif, payload.exif_size));
    assert(extracted.xmp_size == payload.xmp_size &&
        !memcmp(extracted.xmp, payload.xmp, payload.xmp_size));
    image_metadata_payload_clear(&extracted);
    xmp[0] = 'X';
    assert(!image_metadata_heif_verify(handle, &payload));
    heif_image_handle_release(handle);
    heif_context_free(context);
}

/** Runs isolated carrier regressions with no persistent fixture mutations. */
int main(void)
{
    char directory[] = "/tmp/imagekit-metadata-XXXXXX";
    assert(mkdtemp(directory) && !chdir(directory));
    check_png();
    check_item_png();
    check_item_replacement();
    check_jxl();
    check_generated_geometry();
    check_png_geometry();
    check_webp_animation();
    check_heif();
    const char *files[] = {"donor.png", "target.png", "donor.jpg", "target.jxl", "target.avif", "surrogate.png", "target.webp"};
    for (size_t index = 0; index < sizeof(files) / sizeof(files[0]); index++) {
        unlink(files[index]);
    }
    assert(!chdir("/") && !rmdir(directory));
    puts("Metadata carrier regressions passed");
    return 0;
}
