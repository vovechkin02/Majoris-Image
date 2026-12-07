#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <glib/gstdio.h>

#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfChromaticitiesAttribute.h>
#include <OpenEXR/ImfFloatAttribute.h>
#include <OpenEXR/ImfFrameBuffer.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfInputPart.h>
#include <OpenEXR/ImfMultiPartInputFile.h>
#include <OpenEXR/ImfMultiPartOutputFile.h>
#include <OpenEXR/ImfOutputPart.h>
#include <OpenEXR/ImfOutputFile.h>
#include <OpenEXR/ImfPartType.h>
#include <OpenEXR/ImfTileDescription.h>
#include <OpenEXR/ImfTiledInputPart.h>
#include <OpenEXR/ImfTiledOutputPart.h>

#include "bridge.h"
#include "collection-writer.h"

namespace Imf = OPENEXR_IMF_NAMESPACE;
namespace Imath = IMATH_NAMESPACE;
static void create_exr_fixture(const char *path, float white = 203)
{
    Imf::Header headers[] = {Imf::Header(32, 16), Imf::Header(32, 16)};
    for (int p = 0; p < 2; p++) {
        headers[p].setName(p == 0 ? "Scanline HDR" : "Tiled HDR");
        headers[p].setType(p == 0 ? Imf::SCANLINEIMAGE : Imf::TILEDIMAGE);
        for (const char *name : {"R", "G", "B", "A"}) {
            headers[p].channels().insert(name, Imf::Channel(Imf::FLOAT));
        }
        headers[p].insert("chromaticities",
                          Imf::ChromaticitiesAttribute(Imf::Chromaticities(
                              {.708f, .292f}, {.170f, .797f}, {.131f, .046f}, {.3127f, .3290f})));
        headers[p].insert("whiteLuminance", Imf::FloatAttribute(white));
    }
    headers[0].dataWindow() = Imath::Box2i({-4, -2}, {27, 13});
    headers[1].setTileDescription(Imf::TileDescription(8, 8));
    Imf::MultiPartOutputFile output(path, headers, 2);
    for (int p = 0; p < 2; p++) {
        std::vector<float> data(32 * 16 * 4);
        for (int y = 0; y < 16; y++) {
            for (int x = 0; x < 32; x++) {
                float *pixel = data.data() + (y * 32 + x) * 4;
                pixel[0] = (p == 0 ? 2 : 4.1234567f) + .01f * x + .001f * y;
                pixel[1] = .02f;
                pixel[2] = .01f;
                pixel[3] = .75f;
            }
        }
        Imf::FrameBuffer frame;
        const char *names[] = {"R", "G", "B", "A"};
        for (int c = 0; c < 4; c++) {
            frame.insert(names[c],
                         Imf::Slice::Make(Imf::FLOAT, data.data() + c, headers[p].dataWindow(),
                                          sizeof(float) * 4, sizeof(float) * 4 * 32));
        }
        if (p == 0) {
            Imf::OutputPart part(output, p);
            part.setFrameBuffer(frame);
            part.writePixels(16);
        } else {
            Imf::TiledOutputPart part(output, p);
            part.setFrameBuffer(frame);
            part.writeTiles(0, part.numXTiles() - 1, 0, part.numYTiles() - 1);
        }
    }
}

static double sample_pixel_channel(VipsImage *image, int x, int y, int channel)
{
    double *pixel = nullptr;
    int length = 0;
    g_assert_cmpint(vips_getpoint(image, &pixel, &length, x, y, nullptr), ==, 0);
    g_assert_cmpint(length, >, channel);
    double value = pixel[channel];
    g_free(pixel);
    return value;
}

static void test_exr_region_decoding()
{
    GError *error = nullptr;
    char *dir = g_dir_make_tmp("majoris-image-exr-parts-XXXXXX", &error);
    g_assert_no_error(error);
    char *path = g_build_filename(dir, "multipart.exr", nullptr);
    create_exr_fixture(path);
    VipsImage *first = image_codec_exr_image(path, 0, &error);
    g_assert_no_error(error);
    g_assert_nonnull(first);
    int pages = 0;
    g_assert_cmpint(vips_image_get_int(first, "n-pages", &pages), ==, 0);
    g_assert_cmpint(pages, ==, 2);
    g_assert_cmpfloat_with_epsilon(sample_pixel_channel(first, 16, 8, 0), 2.21f, 1e-6);
    g_assert_cmpfloat(sample_pixel_channel(first, 31, 15, 3), ==, 0);
    VipsImage *linear = image_codec_to_linear(first, &error);
    g_assert_no_error(error);
    double expected = 1.660491 * 2.21 - .587641 * .02 - .07285 * .01;
    g_assert_cmpfloat_with_epsilon(sample_pixel_channel(linear, 16, 8, 0), expected, .005);
    g_assert_cmpfloat(sample_pixel_channel(linear, 16, 8, 1), <, 0);
    g_object_unref(linear);
    g_object_unref(first);
    VipsImage *second = image_codec_exr_image(path, 1, &error);
    g_assert_no_error(error);
    g_assert_nonnull(second);
    g_assert_cmpfloat_with_epsilon(sample_pixel_channel(second, 20, 10, 0), 4.3334567f, 1e-6);
    g_assert_cmpfloat_with_epsilon(sample_pixel_channel(second, 20, 10, 3), .75, 1e-6);
    g_object_unref(second);
    create_exr_fixture(path, 100);
    first = image_codec_exr_image(path, 0, &error);
    g_assert_no_error(error);
    linear = image_codec_to_linear(first, &error);
    g_assert_no_error(error);
    g_assert_cmpfloat_with_epsilon(sample_pixel_channel(linear, 16, 8, 0), expected * 100 / 203,
                                   .005);
    g_object_unref(linear);
    g_object_unref(first);
    g_unlink(path);
    g_rmdir(dir);
    g_free(path);
    g_free(dir);
}

/** Checks native channel and overscan preservation without RGBA normalization. */
static void test_exr_source_channels()
{
    GError *error = nullptr;
    g_autofree char *dir = g_dir_make_tmp("imagekit-exr-channel-copy-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "source.exr", nullptr);
    g_autofree char *target = g_build_filename(dir, "copied.exr", nullptr);
    Imf::Header header(4, 4);
    header.dataWindow() = Imath::Box2i({-1, -1}, {4, 4});
    header.setName("Source");
    header.setType(Imf::SCANLINEIMAGE);
    for (const char *name : {"R", "G", "B"}) {
        header.channels().insert(name, Imf::Channel(Imf::FLOAT));
    }
    header.channels().insert("depth.ID", Imf::Channel(Imf::UINT));
    std::vector<float> color(36, 2.5f);
    std::vector<uint32_t> identifiers(36);
    for (unsigned index = 0; index < identifiers.size(); index++) {
        identifiers[index] = 0xfedc0000U + index;
    }
    {
        Imf::MultiPartOutputFile output(path, &header, 1);
        Imf::OutputPart part(output, 0);
        Imf::FrameBuffer frame;
        for (const char *name : {"R", "G", "B"}) {
            frame.insert(name, Imf::Slice::Make(Imf::FLOAT, color.data(), header.dataWindow(),
                sizeof(float), 6 * sizeof(float)));
        }
        frame.insert("depth.ID", Imf::Slice::Make(Imf::UINT, identifiers.data(),
            header.dataWindow(), sizeof(uint32_t), 6 * sizeof(uint32_t)));
        part.setFrameBuffer(frame);
        part.writePixels(6);
    }
    g_assert_true(image_codec_exr_copy_part(path, target, 0, &error));
    g_assert_no_error(error);
    {
        Imf::MultiPartInputFile output(target);
        g_assert_cmpint(output.parts(), ==, 1);
        const auto &copied = output.header(0);
        g_assert_true(copied.dataWindow() == header.dataWindow());
        g_assert_true(copied.displayWindow() == header.displayWindow());
        g_assert_cmpint(copied.channels().findChannel("depth.ID")->type, ==, Imf::UINT);
        std::vector<uint32_t> decoded(36);
        Imf::InputPart part(output, 0);
        Imf::FrameBuffer frame;
        frame.insert("depth.ID", Imf::Slice::Make(Imf::UINT, decoded.data(),
            copied.dataWindow(), sizeof(uint32_t), 6 * sizeof(uint32_t)));
        part.setFrameBuffer(frame);
        part.readPixels(-1, 4);
        g_assert_true(decoded == identifiers);
    }
    g_assert_false(image_codec_exr_copy_part(path, path, 0, &error));
    g_assert_error(error, G_IO_ERROR, G_IO_ERROR_FAILED);
    g_clear_error(&error);
    g_assert_true(g_file_test(path, G_FILE_TEST_IS_REGULAR));
    g_unlink(path);
    g_unlink(target);
    g_rmdir(dir);
}

/** Verifies actual generated mipmap and ripmap directories and the final level samples. */
static void test_exr_resolution_levels()
{
    GError *error = nullptr;
    g_autofree char *dir = g_dir_make_tmp("imagekit-exr-levels-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "levels.exr", nullptr);
    std::vector<float> pixels(67 * 65 * 4, 2.0f);
    for (size_t index = 3; index < pixels.size(); index += 4) {
        pixels[index] = .5f;
    }
    VipsImage *source = vips_image_new_from_memory_copy(pixels.data(),
        pixels.size() * sizeof(float), 67, 65, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    for (const char *layout : {"tiled-mipmaps", "tiled-ripmaps"}) {
        g_assert_true(image_codec_exr_encode_layout(source, path, 32, layout, &error));
        g_assert_no_error(error);
        {
            Imf::MultiPartInputFile file(path);
            Imf::TiledInputPart part(file, 0);
            g_assert_cmpint(part.numXLevels(), ==, 7);
            g_assert_cmpint(part.numYLevels(), ==, 7);
            g_assert_cmpint(part.levelWidth(6), ==, 1);
            g_assert_cmpint(part.levelHeight(6), ==, 1);
            g_assert_cmpint(part.levelMode(), ==, !strcmp(layout, "tiled-mipmaps") ?
                Imf::MIPMAP_LEVELS : Imf::RIPMAP_LEVELS);
            float red = 0, alpha = 0;
            Imf::FrameBuffer frame;
            auto window = part.dataWindowForLevel(6, 6);
            frame.insert("R", Imf::Slice::Make(Imf::FLOAT, &red, window));
            frame.insert("A", Imf::Slice::Make(Imf::FLOAT, &alpha, window));
            part.setFrameBuffer(frame);
            part.readTile(0, 0, 6, 6);
            g_assert_cmpfloat_with_epsilon(red, 2.0f, .001f);
            g_assert_cmpfloat_with_epsilon(alpha, .5f, .001f);
        }
        g_unlink(path);
    }
    g_object_unref(source);
    g_rmdir(dir);
}

/** Writes a big-endian IAS1 field independent of the collection implementation. */
static void write_field(FILE *file, uint32_t number)
{
    uint8_t bytes[] = {static_cast<uint8_t>(number >> 24), static_cast<uint8_t>(number >> 16),
        static_cast<uint8_t>(number >> 8), static_cast<uint8_t>(number)};
    g_assert_cmpuint(fwrite(bytes, 1, sizeof(bytes), file), ==, sizeof(bytes));
}

/** Checks standard reference-white calibration in still and multipart output. */
static void test_exr_reference_white()
{
    GError *error = nullptr;
    g_autofree char *dir = g_dir_make_tmp("imagekit-exr-white-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *path = g_build_filename(dir, "white.exr", nullptr);
    g_autofree char *staging = g_build_filename(dir, "parts.ias", nullptr);
    g_autofree char *target = g_build_filename(dir, "parts.exr", nullptr);
    float pixels[] = {2.0f, .25f, -.1f, .5f};
    VipsImage *source = vips_image_new_from_memory_copy(pixels, sizeof(pixels),
        1, 1, 4, VIPS_FORMAT_FLOAT);
    g_assert_nonnull(source);
    source->Type = VIPS_INTERPRETATION_scRGB;
    vips_image_set_int(source, "majoris-image-working-linear", 1);
    FILE *stream = fopen(staging, "wb");
    g_assert_nonnull(stream);
    write_field(stream, 0x49415331);
    write_field(stream, 2);
    write_field(stream, 0);
    for (int i = 0; i < 2; i++) {
        double white = i ? 400 : 100;
        g_assert_true(image_codec_exr_encode_layout_white(source, path, 32,
            i ? "tiled" : "scanline", white, &error));
        g_assert_no_error(error);
        {
            Imf::MultiPartInputFile file(path);
            auto *attribute = file.header(0).findTypedAttribute<Imf::FloatAttribute>("whiteLuminance");
            g_assert_nonnull(attribute);
            g_assert_cmpfloat(attribute->value(), ==, white);
        }
        VipsImage *decoded = image_codec_exr_image(path, 0, &error);
        g_assert_no_error(error);
        g_assert_nonnull(decoded);
        VipsImage *linear = image_codec_to_linear(decoded, &error);
        g_assert_no_error(error);
        g_assert_nonnull(linear);
        g_assert_cmpfloat_with_epsilon(sample_pixel_channel(linear, 0, 0, 0),
            pixels[0] * white / 203, .002);
        g_assert_cmpfloat(sample_pixel_channel(linear, 0, 0, 3), ==, pixels[3]);
        g_object_unref(linear);
        g_object_unref(decoded);
        g_autofree gchar *data = nullptr;
        gsize length = 0;
        g_assert_true(g_file_get_contents(path, &data, &length, &error));
        g_assert_no_error(error);
        write_field(stream, 0);
        write_field(stream, static_cast<uint32_t>(length));
        g_assert_cmpuint(fwrite(data, 1, length, stream), ==, length);
        g_unlink(path);
    }
    g_assert_cmpint(fclose(stream), ==, 0);
    g_assert_true(image_collection_write(staging, target, "exr", 32, 13, 90, true));
    {
        Imf::MultiPartInputFile file(target);
        g_assert_cmpint(file.parts(), ==, 2);
        for (int i = 0; i < 2; i++) {
            auto *attribute = file.header(i).findTypedAttribute<Imf::FloatAttribute>("whiteLuminance");
            g_assert_nonnull(attribute);
            g_assert_cmpfloat(attribute->value(), ==, i ? 400 : 100);
        }
    }
    for (double invalid : {0.0, 10001.0, std::nan("")}) {
        g_assert_false(image_codec_exr_encode_layout_white(source, path, 32, "scanline",
            invalid, &error));
        g_assert_nonnull(error);
        g_clear_error(&error);
        g_assert_false(g_file_test(path, G_FILE_TEST_EXISTS));
    }
    g_object_unref(source);
    g_unlink(target);
    g_unlink(staging);
    g_rmdir(dir);
}

/** Stages independent grayscale FLOAT planes and checks new auxiliary sample authoring. */
static void test_exr_named_channels()
{
    GError *error = nullptr;
    g_autofree char *dir = g_dir_make_tmp("imagekit-exr-named-XXXXXX", &error);
    g_assert_no_error(error);
    g_autofree char *source = g_build_filename(dir, "planes.ias", nullptr);
    g_autofree char *scratch = g_build_filename(dir, "plane.exr", nullptr);
    g_autofree char *target = g_build_filename(dir, "channels.exr", nullptr);
    const char *names[] = {"R", "G", "B", "A", "depth.Z"};
    const float base[] = {2.0f, -0.25f, 0.5f, 0.75f, 42.25f};
    const char *selector = "exr-channels:R,G,B,A,depth.Z";
    FILE *stream = fopen(source, "wb");
    g_assert_nonnull(stream);
    write_field(stream, 0x49415331);
    write_field(stream, 5);
    write_field(stream, 0);
    for (unsigned index = 0; index < 5; index++) {
        Imf::Header header(3, 2);
        header.channels().insert("Y", Imf::Channel(Imf::FLOAT));
        float samples[6];
        for (unsigned pixel = 0; pixel < 6; pixel++) {
            samples[pixel] = base[index] + pixel * 0.03125f;
        }
        Imf::FrameBuffer frame;
        frame.insert("Y", Imf::Slice::Make(Imf::FLOAT, samples, header.dataWindow()));
        {
            Imf::OutputFile file(scratch, header);
            file.setFrameBuffer(frame);
            file.writePixels(2);
        }
        g_autofree gchar *data = nullptr;
        gsize length = 0;
        g_assert_true(g_file_get_contents(scratch, &data, &length, &error));
        g_assert_no_error(error);
        write_field(stream, 0);
        write_field(stream, static_cast<uint32_t>(length));
        g_assert_cmpuint(fwrite(data, 1, length, stream), ==, length);
    }
    g_assert_cmpint(fclose(stream), ==, 0);
    g_assert_true(image_collection_available(selector));
    g_assert_false(image_collection_available("exr-channels:R,G,B,R"));
    g_assert_false(image_collection_available("exr-channels:R,G,B,invalid/name"));
    g_assert_false(image_collection_available("exr-channels:R,G,B,Y"));
    g_assert_false(image_collection_write(source, target, "exr-channels:R,G,B", 32, 13, 90, true));
    g_assert_false(image_collection_write(source, target, selector, 16, 13, 90, true));
    g_assert_false(image_collection_write(source, target, selector, 32, 13, 90, false));
    g_assert_true(image_collection_write(source, target, selector, 32, 13, 90, true));
    {
        Imf::MultiPartInputFile file(target);
        g_assert_cmpint(file.parts(), ==, 1);
        Imf::InputPart part(file, 0);
        float actual[5][6] = {{0}};
        Imf::FrameBuffer frame;
        for (unsigned index = 0; index < 5; index++) {
            auto channel = file.header(0).channels().findChannel(names[index]);
            g_assert_nonnull(channel);
            g_assert_cmpint(channel->type, ==, Imf::FLOAT);
            frame.insert(names[index], Imf::Slice::Make(Imf::FLOAT, actual[index],
                file.header(0).dataWindow()));
        }
        part.setFrameBuffer(frame);
        part.readPixels(0, 1);
        for (unsigned index = 0; index < 5; index++) {
            for (unsigned pixel = 0; pixel < 6; pixel++) {
                g_assert_cmpfloat(actual[index][pixel], ==, base[index] + pixel * 0.03125f);
            }
        }
    }
    g_unlink(target);
    g_unlink(scratch);
    g_unlink(source);
    g_rmdir(dir);
}

/** Runs the OpenEXR region and export regression cases or creates a fixture. */
int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--fixture")) {
        create_exr_fixture(argv[2]);
        return 0;
    }
    g_test_init(&argc, &argv, nullptr);
    VIPS_INIT("majoris-image-exr-parts-tests");
    vips_cache_set_max(0);
    g_test_add_func("/exr/regions/multipart-float-color", test_exr_region_decoding);
    g_test_add_func("/exr/export/source-channels", test_exr_source_channels);
    g_test_add_func("/exr/export/resolution-levels", test_exr_resolution_levels);
    g_test_add_func("/exr/export/named-channels", test_exr_named_channels);
    g_test_add_func("/exr/export/reference-white", test_exr_reference_white);
    return g_test_run();
}
