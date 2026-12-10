#define _POSIX_C_SOURCE 200809L
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

#include <glib.h>

#include <tiffio.h>

#include "hdr-icc-device.h"
#include "hdr-icc-multiplex.h"
#include "material-tiff.h"
#include "hdr-icc-mpe.h"
#ifdef IMAGE_TEST_MCS_CMM
#include "bridge.h"
#include "hdr-icc-transform.h"
#endif

/** Owns an independent bounded profile fixture. */
typedef struct {
    uint8_t data[4096];
    size_t size;
    unsigned tags;
} Fixture;

/** Writes a big-endian ICC value. */
static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        p[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

/** Reads a big-endian ICC value. */
static uint32_t read32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
        ((uint32_t)p[2] << 8) | p[3];
}

/** Writes a binary32 ICC value. */
static void put_float(uint8_t *p, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    put32(p, bits);
}

/** Reads a binary32 ICC value. */
static float read_float(const uint8_t *p)
{
    uint32_t bits = read32(p);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/** Adds one aligned tag and updates the complete profile size. */
static uint8_t *tag(Fixture *f, const char *name, size_t size)
{
    uint8_t *entry = f->data + 132 + 12 * f->tags++;
    memcpy(entry, name, 4);
    put32(entry + 4, f->size);
    put32(entry + 8, size);
    uint8_t *data = f->data + f->size;
    f->size += (size + 3) & ~(size_t)3;
    assert(f->size <= sizeof(f->data));
    put32(f->data, f->size);
    put32(f->data + 128, f->tags);
    return data;
}

/** Finds a tag in a fixture or a composed profile. */
static uint8_t *find(uint8_t *profile, const char *name)
{
    for (unsigned i = 0; i < read32(profile + 128); i++) {
        uint8_t *entry = profile + 132 + 12 * i;
        if (!memcmp(entry, name, 4)) {
            return profile + read32(entry + 4);
        }
    }
    return NULL;
}

/** Initializes a material identification or visualization header. */
static void header(Fixture *f, bool source)
{
    memset(f, 0, sizeof(*f));
    f->size = 256;
    f->data[8] = 5;
    memcpy(f->data + 12, source ? "mid RGB     " : "mvis    XYZ ", 12);
    memcpy(f->data + 36, "acsp", 4);
    memcpy(f->data + 116, "mc\0\4", 4);
    put32(f->data + 68, 0xf6d6);
    put32(f->data + 72, 0x10000);
    put32(f->data + 76, 0xd32d);
}

/** Creates a UTF-8 material channel identifier array. */
static void names(Fixture *f, const char *labels[4])
{
    uint8_t *array = tag(f, "mcta", 96);
    memcpy(array, "tary\0\0\0\0mcta", 12);
    put32(array + 12, 4);
    for (unsigned i = 0; i < 4; i++) {
        size_t offset = 48 + 12 * i;
        put32(array + 16 + i * 8, offset);
        put32(array + 20 + i * 8, 8 + strlen(labels[i]));
        memcpy(array + offset, "utf8", 4);
        memcpy(array + offset + 8, labels[i], strlen(labels[i]));
    }
}

/** Writes a single rectangular matrix MPE with zero offsets. */
static void matrix(Fixture *f, const char *name, unsigned inputs, unsigned outputs,
    const float *values)
{
    size_t size = 12 + 4 * outputs * (inputs + 1);
    uint8_t *mpe = tag(f, name, 24 + size);
    memcpy(mpe, "mpet", 4);
    put32(mpe + 8, (inputs << 16) | outputs);
    put32(mpe + 12, 1);
    put32(mpe + 16, 24);
    put32(mpe + 20, size);
    memcpy(mpe + 24, "matf", 4);
    put32(mpe + 32, (inputs << 16) | outputs);
    for (unsigned i = 0; i < inputs * outputs; i++) {
        put_float(mpe + 36 + 4 * i, values[i]);
    }
}

/** Builds two independent profiles with reordering and one unmatched channel each. */
static void fixtures(Fixture *source, Fixture *target, unsigned encoding)
{
    header(source, true);
    header(target, false);
    const char *input[] = {"R", "G", "B", "drop"};
    const char *output[] = {"B", "R", "G", "bias"};
    names(source, input);
    names(target, output);
    uint8_t *cicp = tag(source, "cicp", 12);
    memcpy(cicp, "cicp", 4);
    cicp[8] = 2;
    cicp[9] = 16;
    cicp[11] = 1;
    uint8_t *white = tag(target, "wtpt", 20);
    memcpy(white, "XYZ ", 4);
    memcpy(white + 8, target->data + 68, 12);
    uint8_t *lumi = tag(target, "lumi", 20);
    memcpy(lumi, "XYZ ", 4);
    put32(lumi + 12, 1000 * 65536);
    const float from[] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
    const float to[] = {.14307f, .43607f, .38506f, .9642f,
        .06062f, .22249f, .71689f, 1, .71390f, .01392f, .09708f, .8249f};
    matrix(source, "A2M0", 3, 4, from);
    matrix(target, "M2B1", 4, 3, to);
    if (encoding < 4) {
        unsigned width = encoding == 0 ? 1 : encoding == 3 ? 4 : 2;
        const char *types[] = {"ui08", "ui16", "fl16", "fl32"};
        uint8_t *defaults = tag(target, "mdv ", 8 + 4 * width);
        memcpy(defaults, types[encoding], 4);
        uint8_t *last = defaults + 8 + 3 * width;
        if (encoding == 0) {
            last[0] = 32;
        } else if (encoding == 1) {
            last[0] = 32;
        } else if (encoding == 2) {
            last[0] = 0x30;
        } else {
            put_float(last, .125f);
        }
    }
}

/** Checks exact routing coefficients, defaults and independent rejection boundaries. */
static void check_composition(void)
{
    Fixture source, target;
    size_t size;
    for (unsigned encoding = 0; encoding < 5; encoding++) {
        fixtures(&source, &target, encoding);
        uint8_t *profile = image_hdr_icc_multiplex_compose(source.data, source.size,
            target.data, target.size, &size);
        assert(profile && read32(profile) == size);
        uint8_t *mpe = find(profile, "D2B1");
        assert(mpe && read32(mpe + 12) == 3);
        uint8_t *route = mpe + read32(mpe + 24);
        assert(!memcmp(route, "matf", 4));
        const float expected[] = {0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
        for (unsigned i = 0; i < 16; i++) {
            assert(read_float(route + 12 + 4 * i) == expected[i]);
        }
        double bias = encoding == 0 ? 32.0 / 255 : encoding == 1 ? 8192.0 / 65535 :
            encoding == 4 ? 0 : .125;
        assert(fabs(read_float(route + 12 + 4 * 19) - bias) < 1e-6);
        g_free(profile);
    }
    fixtures(&source, &target, 3);
    put32(source.data + 44, 4);
    assert(!image_hdr_icc_multiplex_compose(source.data, source.size, target.data, target.size, &size));
    put32(source.data + 44, 0);
    put32(target.data + 44, 4);
    assert(!image_hdr_icc_multiplex_compose(source.data, source.size, target.data, target.size, &size));
    put32(target.data + 44, 0);
    uint8_t *array = find(target.data, "mcta");
    array[68] = 'B';
    assert(!image_hdr_icc_multiplex_compose(source.data, source.size, target.data, target.size, &size));
    fixtures(&source, &target, 3);
    put_float(find(target.data, "mdv ") + 20, INFINITY);
    assert(!image_hdr_icc_multiplex_compose(source.data, source.size, target.data, target.size, &size));
    fixtures(&source, &target, 3);
    put32(find(target.data, "M2B1") + 8, (3u << 16) | 3);
    assert(!image_hdr_icc_multiplex_compose(source.data, source.size, target.data, target.size, &size));
    fixtures(&source, &target, 3);
    put32(find(target.data, "wtpt") + 8, 65536);
    assert(!image_hdr_icc_multiplex_compose(source.data, source.size, target.data, target.size, &size));
    fixtures(&source, &target, 3);
    assert(!image_hdr_icc_multiplex_resolve(source.data, source.size, &size));
    assert(image_hdr_icc_multiplex_configure(target.data, target.size));
    assert(!image_hdr_icc_multiplex_configure(target.data, target.size));
    memset(target.data, 0, target.size);
    uint8_t *linked = image_hdr_icc_multiplex_resolve(source.data, source.size, &size);
    assert(linked);
    g_free(linked);
#ifdef IMAGE_TEST_MCS_CMM
    ImageHdrIccTransform *transform = image_hdr_icc_transform_new(source.data, source.size, 16);
    assert(transform);
    const float pixel[] = {.25f, .25f, .25f, .5f};
    float output[4];
    assert(image_hdr_icc_transform_apply(transform, pixel, output, 1, 4, 1, 1));
    for (unsigned i = 0; i < 3; i++) {
        assert(fabs(output[i] - .375 * 1000 / 203) < .015);
    }
    assert(output[3] == .5f);
    image_hdr_icc_transform_free(transform);
#endif
}

/** Builds a material identification profile whose device samples are not RGB codes. */
static void device_fixture(Fixture *source, unsigned inputs)
{
    header(source, true);
    memcpy(source->data + 16, inputs == 1 ? "GRAY" : "CMYK", 4);
    const char *labels[] = {"R", "G", "B", "drop"};
    names(source, labels);
    const float gray[] = {1, 1, 1, 0};
    const float cmyk[] = {.5f, 0, 0, .25f, 0, .5f, 0, .25f,
        0, 0, .5f, .25f, 0, 0, 0, 0};
    matrix(source, "A2M0", inputs, 4, inputs == 1 ? gray : cmyk);
}

#ifdef IMAGE_TEST_MCS_CMM
/** Writes and reopens original 8-bit CMYK or 16-bit gray device samples via libtiff. */
static void check_device_raster(const Fixture *source, unsigned inputs, bool alpha)
{
    char path[] = "/tmp/image-material-raster-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0 && !close(fd));
    TIFF *file = TIFFOpen(path, "w");
    assert(file);
    unsigned depth = inputs == 1 ? 16 : 8;
    unsigned bands = inputs + alpha;
    assert(TIFFSetField(file, TIFFTAG_IMAGEWIDTH, 2));
    assert(TIFFSetField(file, TIFFTAG_IMAGELENGTH, 1));
    assert(TIFFSetField(file, TIFFTAG_SAMPLESPERPIXEL, bands));
    assert(TIFFSetField(file, TIFFTAG_BITSPERSAMPLE, depth));
    assert(TIFFSetField(file, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG));
    assert(TIFFSetField(file, TIFFTAG_PHOTOMETRIC,
        inputs == 1 ? PHOTOMETRIC_MINISBLACK : PHOTOMETRIC_SEPARATED));
    if (inputs == 4) {
        assert(TIFFSetField(file, TIFFTAG_INKSET, INKSET_CMYK));
    }
    if (alpha) {
        uint16_t extra = EXTRASAMPLE_UNASSALPHA;
        assert(TIFFSetField(file, TIFFTAG_EXTRASAMPLES, 1, &extra));
    }
    assert(TIFFSetField(file, TIFFTAG_ICCPROFILE, (uint32_t)source->size, source->data));
    uint16_t gray[] = {16384, 32768, 49152, 65535};
    uint8_t cmyk[] = {64, 64, 64, 128, 32, 192, 192, 192, 0, 255};
    if (!alpha) {
        gray[1] = gray[2];
        memmove(cmyk + 4, cmyk + 5, 4);
    }
    assert(TIFFWriteScanline(file, inputs == 1 ? (void *)gray : (void *)cmyk, 0, 0) >= 0);
    TIFFClose(file);
    VipsImage *image = vips_image_new_from_file(path, NULL);
    assert(image && image->Bands == (int)bands);
    assert(!vips_image_get_typeof(image, "majoris-image-transfer"));
    GError *error = NULL;
    assert(image_codec_annotate_tiff_hdr(image, &error) && !error);
    assert(vips_image_get_typeof(image, "majoris-image-icc-material-channels"));
    assert(!vips_image_get_typeof(image, "majoris-image-transfer"));
    VipsImage *linear = image_codec_to_linear(image, &error);
    assert(linear && !error && linear->Bands == (alpha ? 4 : 3));
    assert(linear->Type == VIPS_INTERPRETATION_scRGB);
    size_t bytes;
    float *pixels = vips_image_write_to_memory(linear, &bytes);
    unsigned result_bands = 3 + alpha;
    assert(pixels && bytes == 2 * result_bands * sizeof(float));
    for (unsigned p = 0; p < 2; p++) {
        double code = inputs == 1 ? gray[p * bands] / 65535.0 :
            .5 * cmyk[p * bands] / 255.0 + .25 * cmyk[p * bands + 3] / 255.0;
        double expected = (code + .125) * 1000 / 203;
        for (unsigned c = 0; c < 3; c++) {
            assert(fabs(pixels[p * result_bands + c] - expected) < .02);
        }
        if (alpha) {
            double expected_alpha = inputs == 1 ? gray[p * bands + 1] / 65535.0 :
                cmyk[p * bands + 4] / 255.0;
            assert(fabs(pixels[p * result_bands + 3] - expected_alpha) < 1e-6);
        }
    }
    g_free(pixels);
    g_object_unref(linear);
    g_object_unref(image);
    assert(!unlink(path));
}
#endif

/** Checks channel-aware composition, strict RGB separation and original device raster handling. */
static void check_material_devices(void)
{
    Fixture source, target;
    for (unsigned inputs = 1; inputs <= 4; inputs += 3) {
        fixtures(&source, &target, 3);
        device_fixture(&source, inputs);
        assert(image_hdr_icc_material_channels(source.data, source.size) == inputs);
        assert(!image_hdr_icc_multiplex_source(source.data, source.size));
        size_t size;
        uint8_t *profile = image_hdr_icc_multiplex_compose(source.data, source.size,
            target.data, target.size, &size);
        assert(profile && read32(profile) == size && !find(profile, "cicp"));
        assert(!memcmp(profile + 12, inputs == 1 ? "scnrGRAYXYZ " : "scnrCMYKXYZ ", 12));
        uint8_t *mpe = find(profile, "D2B1");
        assert(mpe && read32(mpe + 8) == ((inputs << 16) | 3));
        size_t length = size - (size_t)(mpe - profile);
        assert(image_hdr_icc_mpe_supported_device(mpe, length, inputs));
        assert(!image_hdr_icc_mpe_supported(mpe, length, true));
        assert(!image_hdr_icc_mpe_supported_device(mpe, length, inputs == 1 ? 4 : 1));
        size_t bound_size;
        uint8_t *bound = image_hdr_icc_mpe_bind_device(mpe, length, inputs, &bound_size);
        assert(bound && image_hdr_icc_mpe_supported_device(bound, bound_size, inputs));
        g_free(bound);
        g_free(profile);
        put32(find(source.data, "A2M0") + 8, 0x00030004);
        assert(!image_hdr_icc_multiplex_compose(source.data, source.size,
            target.data, target.size, &size));
        device_fixture(&source, inputs);
        uint8_t *cicp = tag(&source, "cicp", 12);
        memcpy(cicp, "cicp", 4);
        assert(!image_hdr_icc_multiplex_compose(source.data, source.size,
            target.data, target.size, &size));
        device_fixture(&source, inputs);
#ifdef IMAGE_TEST_MCS_CMM
        unsigned actual;
        double reference;
        ImageHdrIccTransform *transform = image_hdr_icc_transform_new_material(source.data,
            source.size, &actual, &reference);
        assert(transform && actual == inputs && reference == 1000);
        const float gray[] = {.25f, .5f};
        const float cmyk[] = {.25f, .25f, .25f, .5f, .5f};
        const float *pixel = inputs == 1 ? gray : cmyk;
        float output[4];
        assert(image_hdr_icc_transform_apply_device(transform, pixel, output, 1, inputs,
            true, 1, 1));
        for (unsigned c = 0; c < 3; c++) {
            assert(fabs(output[c] - .375 * 1000 / 203) < .02);
        }
        assert(output[3] == .5f);
        assert(!image_hdr_icc_transform_apply(transform, pixel, output, 1, 4, 1, 1));
        image_hdr_icc_transform_free(transform);
        check_device_raster(&source, inputs, false);
        check_device_raster(&source, inputs, true);
#endif
    }
}

/** Builds one named-ink device whose final colorant contributes to every visible channel. */
static void multiink_fixture(Fixture *source, const uint8_t signature[4], unsigned channels)
{
    header(source, true);
    memcpy(source->data + 16, signature, 4);
    const char *labels[] = {"R", "G", "B", "drop"};
    names(source, labels);
    float coefficients[4 * IMAGE_HDR_MAX_DEVICE_CHANNELS] = {0};
    for (unsigned c = 0; c < 3; c++) {
        coefficients[c * channels] = .5f;
        coefficients[c * channels + channels - 1] += .25f;
    }
    matrix(source, "A2M0", channels, 4, coefficients);
}

/** Returns a deterministic host-endian device value that depends on every channel and page. */
static uint16_t device_sample(unsigned depth, unsigned x, unsigned y, unsigned channel,
    unsigned page)
{
    unsigned value = 3 + (x * 7 + y * 11 + channel * 13 + page * 19) % 241;
    return (uint16_t)(depth == 16 ? value * 257 : value);
}

/** Stores one device code using the original TIFF sample width. */
static void store_sample(uint8_t *target, unsigned depth, uint16_t value)
{
    if (depth == 16) {
        memcpy(target, &value, sizeof(value));
    } else {
        *target = (uint8_t)value;
    }
}

/** Creates an actual libtiff page, including incomplete right-edge tiles and a separate alpha. */
static void write_multiink_page(TIFF *file, const Fixture *source, unsigned channels,
    unsigned depth, bool alpha, bool separate, bool tiled, unsigned page, bool invalid_alpha)
{
    enum { WIDTH = 17, HEIGHT = 3, TILE = 16 };
    unsigned bands = channels + alpha;
    unsigned sample_bytes = depth / 8;
    unsigned row_bands = separate ? 1 : bands;
    assert(TIFFSetField(file, TIFFTAG_IMAGEWIDTH, WIDTH));
    assert(TIFFSetField(file, TIFFTAG_IMAGELENGTH, HEIGHT));
    assert(TIFFSetField(file, TIFFTAG_SAMPLESPERPIXEL, bands));
    assert(TIFFSetField(file, TIFFTAG_BITSPERSAMPLE, depth));
    assert(TIFFSetField(file, TIFFTAG_SAMPLEFORMAT, SAMPLEFORMAT_UINT));
    assert(TIFFSetField(file, TIFFTAG_PLANARCONFIG,
        separate ? PLANARCONFIG_SEPARATE : PLANARCONFIG_CONTIG));
    assert(TIFFSetField(file, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_SEPARATED));
    assert(TIFFSetField(file, TIFFTAG_INKSET, INKSET_MULTIINK));
    if (alpha) {
        uint16_t extra = invalid_alpha ? EXTRASAMPLE_ASSOCALPHA : EXTRASAMPLE_UNASSALPHA;
        assert(TIFFSetField(file, TIFFTAG_EXTRASAMPLES, 1, &extra));
    }
    char ink_names[IMAGE_HDR_MAX_DEVICE_CHANNELS * 8];
    unsigned name_bytes = 0;
    for (unsigned i = 0; i < channels; i++) {
        int length = snprintf(ink_names + name_bytes, sizeof(ink_names) - name_bytes,
            "Ink %u", i + 1);
        assert(length > 0 && (unsigned)length < sizeof(ink_names) - name_bytes);
        name_bytes += (unsigned)length + 1;
    }
    assert(TIFFSetField(file, TIFFTAG_INKNAMES, name_bytes, ink_names));
    assert(TIFFSetField(file, TIFFTAG_NUMBEROFINKS, channels));
    assert(TIFFSetField(file, TIFFTAG_ORIENTATION, page ? ORIENTATION_RIGHTTOP : ORIENTATION_TOPLEFT));
    assert(TIFFSetField(file, TIFFTAG_COMPRESSION, COMPRESSION_ADOBE_DEFLATE));
    assert(TIFFSetField(file, TIFFTAG_ICCPROFILE, (uint32_t)source->size, source->data));
    if (tiled) {
        assert(TIFFSetField(file, TIFFTAG_TILEWIDTH, TILE));
        assert(TIFFSetField(file, TIFFTAG_TILELENGTH, TILE));
    } else {
        assert(TIFFSetField(file, TIFFTAG_ROWSPERSTRIP, 2));
    }
    uint8_t buffer[TILE * TILE * (IMAGE_HDR_MAX_DEVICE_CHANNELS + 1) * 2];
    for (unsigned plane = 0; plane < (separate ? bands : 1); plane++) {
        if (tiled) {
            for (unsigned x = 0; x < WIDTH; x += TILE) {
                memset(buffer, 0, sizeof(buffer));
                for (unsigned y = 0; y < HEIGHT; y++) {
                    for (unsigned column = 0; column < TILE && x + column < WIDTH; column++) {
                        for (unsigned c = 0; c < row_bands; c++) {
                            size_t index = ((size_t)y * TILE + column) * row_bands + c;
                            store_sample(buffer + index * sample_bytes, depth,
                                device_sample(depth, x + column, y, separate ? plane : c, page));
                        }
                    }
                }
                assert(TIFFWriteTile(file, buffer, x, 0, 0, (uint16_t)plane) > 0);
            }
        } else {
            for (unsigned y = 0; y < HEIGHT; y++) {
                for (unsigned x = 0; x < WIDTH; x++) {
                    for (unsigned c = 0; c < row_bands; c++) {
                        size_t index = (size_t)x * row_bands + c;
                        store_sample(buffer + index * sample_bytes, depth,
                            device_sample(depth, x, y, separate ? plane : c, page));
                    }
                }
                assert(TIFFWriteScanline(file, buffer, y, (uint16_t)plane) >= 0);
            }
        }
    }
    assert(TIFFWriteDirectory(file));
}

/** Compares the original multi-ink raster and optional CMM output with independent samples. */
static void check_multiink_page(const char *path, const Fixture *source, unsigned channels,
    unsigned depth, bool alpha, unsigned page)
{
    ImageMaterialTiff raster = {0};
    assert(image_material_tiff_read(path, page, &raster) == 1);
    assert(raster.width == 17 && raster.height == 3 && raster.pages == 2);
    assert(raster.channels == channels && raster.depth == depth && raster.alpha == alpha);
    assert(raster.orientation == (page ? ORIENTATION_RIGHTTOP : ORIENTATION_TOPLEFT));
    assert(raster.profile_size == source->size && !memcmp(raster.profile, source->data, source->size));
    unsigned bands = channels + alpha;
    assert(raster.bytes == (size_t)raster.width * raster.height * bands * (depth / 8));
    for (unsigned y = 0; y < raster.height; y++) {
        for (unsigned x = 0; x < raster.width; x++) {
            for (unsigned c = 0; c < bands; c++) {
                size_t index = ((size_t)y * raster.width + x) * bands + c;
                uint16_t value = raster.pixels[index];
                if (depth == 16) {
                    memcpy(&value, raster.pixels + index * 2, sizeof(value));
                }
                assert(value == device_sample(depth, x, y, c, page));
            }
        }
    }
    image_material_tiff_clear(&raster);
#ifdef IMAGE_TEST_MCS_CMM
    GError *error = NULL;
    VipsImage *linear = image_codec_material_tiff_read(path, (int)page, &error);
    assert(linear && !error && linear->Bands == 3 + alpha);
    assert(linear->Type == VIPS_INTERPRETATION_scRGB);
    assert(vips_image_hasalpha(linear) == alpha);
    size_t bytes;
    float *pixels = vips_image_write_to_memory(linear, &bytes);
    unsigned output_bands = 3 + alpha;
    double maximum = depth == 16 ? 65535 : 255;
    assert(pixels && bytes == (size_t)17 * 3 * output_bands * sizeof(float));
    for (unsigned y = 0; y < 3; y++) {
        for (unsigned x = 0; x < 17; x++) {
            size_t index = ((size_t)y * 17 + x) * output_bands;
            double first = device_sample(depth, x, y, 0, page) / maximum;
            double last = device_sample(depth, x, y, channels - 1, page) / maximum;
            double expected = (.5 * first + .25 * last + .125) * 1000 / 203;
            for (unsigned c = 0; c < 3; c++) {
                assert(fabs(pixels[index + c] - expected) < .02);
            }
            if (alpha) {
                assert(fabs(pixels[index + 3] -
                    device_sample(depth, x, y, channels, page) / maximum) < 1e-6);
            }
        }
    }
    g_free(pixels);
    g_object_unref(linear);
#endif
}

/** Checks standardized device signatures and actual planar, tiled and stripped TIFF samples. */
static void check_multiink_devices(void)
{
    const uint8_t signatures[][4] = {{'1','C','L','R'}, {'3','C','L','R'}, {'5','C','L','R'},
        {'C','M','Y',' '}, {'n','c',0,6}, {'n','c',0,32}};
    const unsigned widths[] = {1, 3, 5, 3, 6, 32};
    for (unsigned i = 0; i < sizeof(widths) / sizeof(widths[0]); i++) {
        Fixture source, target;
        fixtures(&source, &target, 3);
        unsigned channels = widths[i];
        multiink_fixture(&source, signatures[i], channels);
        assert(image_hdr_icc_material_channels(source.data, source.size) == channels);
        assert(!image_hdr_icc_multiplex_source(source.data, source.size));
        size_t size;
        uint8_t *profile = image_hdr_icc_multiplex_compose(source.data, source.size,
            target.data, target.size, &size);
        assert(profile && !find(profile, "cicp") && !memcmp(profile + 16, signatures[i], 4));
        uint8_t *mpe = find(profile, "D2B1");
        assert(mpe && image_hdr_icc_mpe_supported_device(mpe, size - (size_t)(mpe - profile),
            channels));
        g_free(profile);
        char path[] = "/tmp/image-multiink-tiff-XXXXXX";
        int fd = mkstemp(path);
        assert(fd >= 0 && !close(fd));
        TIFF *file = TIFFOpen(path, i % 2 ? "w8b" : "w");
        assert(file);
        bool alpha = i % 2 != 0;
        unsigned depth = i % 2 ? 16 : 8;
        write_multiink_page(file, &source, channels, depth, alpha, false, i % 2 == 0, 0, false);
        write_multiink_page(file, &source, channels, depth, alpha, true, i % 2 != 0, 1, false);
        TIFFClose(file);
        check_multiink_page(path, &source, channels, depth, alpha, 0);
        check_multiink_page(path, &source, channels, depth, alpha, 1);
        assert(!unlink(path));
    }
    // Too many device channels or a legacy signature outside the standardized range.
    const uint8_t invalid[][4] = {{'n','c',0,33}, {'n','c',0,0}, {'G','C','L','R'}};
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++) {
        assert(!image_hdr_icc_device_channels(invalid[i]));
    }
    // Reject associated alpha, which cannot be reinterpreted as straight device codes.
    Fixture source;
    multiink_fixture(&source, signatures[2], 5);
    char path[] = "/tmp/image-multiink-invalid-XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0 && !close(fd));
    TIFF *file = TIFFOpen(path, "w");
    assert(file);
    write_multiink_page(file, &source, 5, 8, true, false, false, 0, true);
    TIFFClose(file);
    ImageMaterialTiff raster = {0};
    assert(image_material_tiff_read(path, 0, &raster) == -1 && !raster.pixels);
    assert(!unlink(path));
}

/** Runs the standalone material connection and optional full CMM contracts. */
int main(void)
{
#ifdef IMAGE_TEST_MCS_CMM
    assert(!VIPS_INIT("test-hdr-icc-multiplex"));
#endif
    check_composition();
    check_material_devices();
    check_multiink_devices();
#ifdef IMAGE_TEST_MCS_CMM
    vips_shutdown();
#endif
    return 0;
}
