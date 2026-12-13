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

#include "working-color.h"
#include "bridge.h"

namespace Exr = OPENEXR_IMF_NAMESPACE;

namespace
{
/** Holds one bounded scanline of normalized output samples. */
struct Samples {
    std::vector<float> values;
    std::vector<IMATH_NAMESPACE::half> half;
    int bands;
    int depth;
    /** Allocates a scanline using the source alpha presence. */
    Samples(size_t pixels, int precision, bool alpha)
    {
        bands = alpha ? 4 : 3;
        depth = precision;
        values.resize(pixels * bands);
        if (depth == 16) {
            half.resize(values.size());
        }
    }

    /** Copies the source rectangle without color conversion or hidden sample loss. */
    void load(VipsRegion *region, VipsRect rect, bool alpha)
    {
        if (vips_region_prepare(region, &rect)) {
            throw std::runtime_error(vips_error_buffer());
        }
        int input_bands = region->im->Bands;
        for (int y = 0; y < rect.height; y++) {
            const auto *source = reinterpret_cast<const float *>(
                VIPS_REGION_ADDR(region, rect.left, rect.top + y));
            for (int x = 0; x < rect.width; x++, source += input_bands) {
                size_t offset = (static_cast<size_t>(y) * rect.width + x) * bands;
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
            }
        }
    }

    /** Creates a frame buffer relative to the current scanline. */
    Exr::FrameBuffer frame(const char *const *names)
    {
        Exr::FrameBuffer result;
        for (int c = 0; c < bands; c++) {
            size_t bytes = depth == 16 ? sizeof(IMATH_NAMESPACE::half) : sizeof(float);
            char *base = depth == 16 ? reinterpret_cast<char *>(half.data() + c) :
                reinterpret_cast<char *>(values.data() + c);
            result.insert(names[c], Exr::Slice(depth == 16 ? Exr::HALF : Exr::FLOAT,
                base, bytes * bands, 0,
                1, 1, 0.0, false, false));
        }
        return result;
    }
};
}

/** Writes normalized OpenEXR scanlines using the fixed working reference white. */
gboolean image_codec_exr_encode_layout(VipsImage *image, const char *path, int depth,
    const char *layout, GError **error)
{
    Exr::Compression compression = Exr::ZIP_COMPRESSION;
    if (!strcmp(layout, "scanline-none")) {
        compression = Exr::NO_COMPRESSION;
    } else if (!strcmp(layout, "scanline-rle")) {
        compression = Exr::RLE_COMPRESSION;
    } else if (!strcmp(layout, "scanline-piz")) {
        compression = Exr::PIZ_COMPRESSION;
    } else if (strcmp(layout, "scanline-zip") && strcmp(layout, "scanline")) {
        g_set_error_literal(error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "Invalid OpenEXR compression");
        return FALSE;
    }
    if (depth != 16 && depth != 32) {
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
        const bool alpha = linear->Bands == 4;
        const char *names[] = {"R", "G", "B", "A"};
        int channels = alpha ? 4 : 3;
        for (int c = 0; c < channels; c++) {
            header.channels().insert(names[c], Exr::Channel(depth == 16 ? Exr::HALF : Exr::FLOAT));
        }
        header.insert("chromaticities", Exr::ChromaticitiesAttribute(Exr::Chromaticities()));
        header.insert("whiteLuminance", Exr::FloatAttribute(static_cast<float>(IMAGE_WORKING_WHITE_NITS)));
        Exr::OutputFile output(path, header);
        Samples samples(linear->Xsize, depth, alpha);
        output.setFrameBuffer(samples.frame(names));
        for (int y = 0; y < linear->Ysize; y++) {
            VipsRect rect = {0, y, linear->Xsize, 1};
            samples.load(region, rect, alpha);
            output.writePixels(1);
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
