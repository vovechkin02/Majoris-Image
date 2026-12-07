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

/** Writes a standard APP1 marker. */
static void app1(FILE *file, const uint8_t *data, size_t size)
{
    uint8_t header[] = {255, 225, (size + 2) >> 8, size + 2};
    assert(fwrite(header, 1, 4, file) == 4);
    assert(fwrite(data, 1, size, file) == size);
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
    check_jxl();
    check_heif();
    const char *files[] = {"donor.png", "target.png", "donor.jpg", "target.jxl", "target.avif", "surrogate.png"};
    for (size_t index = 0; index < sizeof(files) / sizeof(files[0]); index++) {
        unlink(files[index]);
    }
    assert(!chdir("/") && !rmdir(directory));
    puts("Metadata carrier regressions passed");
    return 0;
}
