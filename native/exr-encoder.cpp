#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <vector>

#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfChromaticitiesAttribute.h>
#include <OpenEXR/ImfFloatAttribute.h>
#include <OpenEXR/ImfFrameBuffer.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfOutputFile.h>
#include <OpenEXR/ImfTileDescription.h>
#include <OpenEXR/ImfTiledOutputFile.h>

#include "working-color.h"
#include "bridge.h"

namespace Exr = OPENEXR_IMF_NAMESPACE;
namespace ExrMath = IMATH_NAMESPACE;

namespace
{
/** Reads a bounded source window written by the native OpenEXR reader. */
ExrMath::Box2i read_window(VipsImage *image, const char *field)
{
    const char *value = nullptr;
    int x0, y0, x1, y1, consumed = 0;
    if (vips_image_get_string(image, field, &value) ||
        std::sscanf(value, "%d, %d — %d, %d%n", &x0, &y0, &x1, &y1, &consumed) != 4 ||
        value[consumed] || x0 < -1000000 || y0 < -1000000 || x1 > 1000000 ||
        y1 > 1000000 || x1 < x0 || y1 < y0) {
        throw std::runtime_error("Invalid or missing OpenEXR source window");
    }
    return ExrMath::Box2i(ExrMath::V2i(x0, y0), ExrMath::V2i(x1, y1));
}

/** Holds bounded sample buffers shared by scanline and tile output. */
struct Samples {
    std::vector<float> values;
    std::vector<IMATH_NAMESPACE::half> half;
    int bands;
    int depth;
    /** Selects the exact neutral-gray channel tuple. */
    bool gray;

    /** Allocates a single row or tile and selects the exact output channel tuple. */
    Samples(size_t pixels, int precision, bool grayscale, bool alpha)
    {
        bands = (grayscale ? 1 : 3) + (alpha ? 1 : 0);
        depth = precision;
        gray = grayscale;
        values.resize(pixels * bands);
        if (depth == 16) {
            half.resize(values.size());
        }
    }

    /** Copies the source rectangle without color conversion or hidden sample loss. */
    void load(VipsRegion *region, VipsRect rect, int stride, bool alpha)
    {
        if (vips_region_prepare(region, &rect)) {
            throw std::runtime_error(vips_error_buffer());
        }
        int input_bands = region->im->Bands;
        for (int y = 0; y < rect.height; y++) {
            const auto *source = reinterpret_cast<const float *>(
                VIPS_REGION_ADDR(region, rect.left, rect.top + y));
            for (int x = 0; x < rect.width; x++, source += input_bands) {
                if (gray && (source[0] != source[1] || source[0] != source[2])) {
                    throw std::runtime_error("OpenEXR grayscale requires exact neutral RGB");
                }
                size_t offset = (static_cast<size_t>(y) * stride + x) * bands;
                for (int c = 0; c < bands; c++) {
                    bool opacity = alpha && c == bands - 1;
                    float value = opacity ? (input_bands == 4 ? source[3] : 1.0f) : source[c];
                    if (!std::isfinite(value) || (opacity && (value < 0 || value > 1)) ||
                        (depth == 16 && std::fabs(value) > 65504)) {
                        throw std::runtime_error("OpenEXR sample outside selected precision");
                    }
                    values[offset + c] = value;
                    if (depth == 16) {
                        half[offset + c] = value;
                    }
                }
                if (!alpha && input_bands == 4 && source[3] != 1) {
                    throw std::runtime_error("OpenEXR layout cannot discard alpha");
                }
            }
        }
    }

    /** Creates a frame buffer relative to the current row or tile. */
    Exr::FrameBuffer frame(int stride, bool tiled, const char *const *names)
    {
        Exr::FrameBuffer result;
        for (int c = 0; c < bands; c++) {
            size_t bytes = depth == 16 ? sizeof(IMATH_NAMESPACE::half) : sizeof(float);
            char *base = depth == 16 ? reinterpret_cast<char *>(half.data() + c) :
                reinterpret_cast<char *>(values.data() + c);
            result.insert(names[c], Exr::Slice(depth == 16 ? Exr::HALF : Exr::FLOAT,
                base, bytes * bands, tiled ? bytes * bands * stride : 0,
                1, 1, 0.0, tiled, tiled));
        }
        return result;
    }
};
}

namespace
{
/** Streams the original resolution to the OpenEXR tiled writer. */
void write_level(Exr::TiledOutputFile &output, VipsRegion *region, Samples &samples,
                 const Exr::Header &header, bool alpha)
{
    for (int y = 0; y < output.numYTiles(0); y++) {
        for (int x = 0; x < output.numXTiles(0); x++) {
            auto area = output.dataWindowForTile(x, y, 0, 0);
            auto origin = header.displayWindow().min;
            VipsRect rect = {area.min.x - origin.x, area.min.y - origin.y,
                area.max.x - area.min.x + 1, area.max.y - area.min.y + 1};
            samples.load(region, rect, 64, alpha);
            output.writeTile(x, y, 0, 0);
        }
    }
}
}

/** Writes normalized OpenEXR layouts using the fixed working reference white. */
gboolean image_codec_exr_encode_layout(VipsImage *image, const char *path, int depth,
    const char *layout, GError **error)
{
    Exr::Compression compression = Exr::ZIP_COMPRESSION;
    bool ordinary = true;
    if (!strcmp(layout, "scanline-none")) {
        compression = Exr::NO_COMPRESSION;
    } else if (!strcmp(layout, "scanline-rle")) {
        compression = Exr::RLE_COMPRESSION;
    } else if (!strcmp(layout, "scanline-piz")) {
        compression = Exr::PIZ_COMPRESSION;
    } else if (strcmp(layout, "scanline-zip")) {
        ordinary = false;
    }
    if (ordinary) {
        layout = "scanline";
    }
    bool tiled = !strcmp(layout, "tiled") || !strcmp(layout, "tiled-grayscale") ||
        !strcmp(layout, "tiled-grayscale-alpha") || !strcmp(layout, "tiled-source-window");
    bool gray = !strcmp(layout, "grayscale") || !strcmp(layout, "grayscale-alpha") ||
        !strcmp(layout, "tiled-grayscale") || !strcmp(layout, "tiled-grayscale-alpha");
    bool window = !strcmp(layout, "tiled-source-window");
    if ((depth != 16 && depth != 32) || (!tiled && !gray && strcmp(layout, "scanline"))) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid OpenEXR layout");
        return FALSE;
    }
    VipsImage *linear = image_codec_to_linear(image, error);
    if (!linear) {
        return FALSE;
    }
    VipsRegion *region = vips_region_new(linear);
    gboolean result = FALSE;
    try {
        if (!region || (linear->Bands != 3 && linear->Bands != 4) ||
            linear->BandFmt != VIPS_FORMAT_FLOAT || linear->Xsize < 1 || linear->Ysize < 1 ||
            linear->Xsize > 16383 || linear->Ysize > 16383) {
            throw std::runtime_error("Invalid normalized OpenEXR raster");
        }
        Exr::Header header(linear->Xsize, linear->Ysize);
        header.compression() = compression;
        if (window) {
            auto display = read_window(image, "exr-display-window");
            auto data = read_window(image, "exr-data-window");
            if (display.max.x - display.min.x + 1 != linear->Xsize ||
                display.max.y - display.min.y + 1 != linear->Ysize ||
                data.min.x < display.min.x || data.min.y < display.min.y ||
                data.max.x > display.max.x || data.max.y > display.max.y) {
                throw std::runtime_error("Source window is outside the unchanged display raster");
            }
            header.displayWindow() = display;
            header.dataWindow() = data;
        }
        const bool alpha = gray ? strstr(layout, "-alpha") != nullptr : linear->Bands == 4;
        const char *rgb_names[] = {"R", "G", "B", "A"};
        const char *gray_names[] = {"Y", "A"};
        const char *const *names = gray ? gray_names : rgb_names;
        int channels = (gray ? 1 : 3) + (alpha ? 1 : 0);
        for (int c = 0; c < channels; c++) {
            header.channels().insert(names[c], Exr::Channel(depth == 16 ? Exr::HALF : Exr::FLOAT));
        }
        header.insert("chromaticities", Exr::ChromaticitiesAttribute(Exr::Chromaticities()));
        header.insert("whiteLuminance", Exr::FloatAttribute(static_cast<float>(IMAGE_WORKING_WHITE_NITS)));
        if (tiled) {
            const int tile = 64;
            header.setTileDescription(Exr::TileDescription(tile, tile, Exr::ONE_LEVEL, Exr::ROUND_DOWN));
            Exr::TiledOutputFile output(path, header);
            Samples samples(tile * tile, depth, gray, alpha);
            output.setFrameBuffer(samples.frame(tile, true, names));
            write_level(output, region, samples, header, alpha);
        } else {
            Exr::OutputFile output(path, header);
            Samples samples(linear->Xsize, depth, gray, alpha);
            output.setFrameBuffer(samples.frame(linear->Xsize, false, names));
            for (int y = 0; y < linear->Ysize; y++) {
                VipsRect rect = {0, y, linear->Xsize, 1};
                samples.load(region, rect, linear->Xsize, alpha);
                output.writePixels(1);
            }
        }
        result = TRUE;
    } catch (const std::exception &e) {
        remove(path);
        g_set_error(error, G_IO_ERROR, G_IO_ERROR_FAILED, "OpenEXR: %s", e.what());
    }
    g_clear_object(&region);
    g_object_unref(linear);
    return result;
}

/** Preserves the existing scanline encoder entry point and default behavior. */
gboolean image_codec_exr_encode(VipsImage *image, const char *path, int depth, GError **error)
{
    return image_codec_exr_encode_layout(image, path, depth, "scanline", error);
}
