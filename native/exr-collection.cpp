#include "collection-writer.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>

#include <glib.h>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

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
#include <OpenEXR/ImfTiledInputPart.h>
#include <OpenEXR/ImfTiledOutputPart.h>
#include <OpenEXR/ImfPartType.h>

#include "working-color.h"
namespace Exr = OPENEXR_IMF_NAMESPACE;

namespace
{
/** Owns the private files needed by the compressed scanline copy adapter. */
struct StagedParts {
    CollectionInput input{};
    std::vector<std::string> paths;

    /** Releases all staged files and the original IAS1 stream. */
    ~StagedParts()
    {
        image_collection_close(&input);
        for (const auto &path : paths) {
            unlink(path.c_str());
        }
    }

    /** Copies one bounded record to a private file in the worker output directory. */
    bool append(const std::string &target)
    {
        uint32_t length = 0;
        std::unique_ptr<unsigned char, decltype(&g_free)> data(
            image_collection_next(&input, &length), g_free);
        if (!data) {
            return false;
        }
        std::string path = target + ".part-XXXXXX";
        int fd = mkstemp(path.data());
        if (fd < 0) {
            return false;
        }
        paths.push_back(std::move(path));
        FILE *file = fdopen(fd, "wb");
        if (!file) {
            close(fd);
            return false;
        }
        bool ok = fwrite(data.get(), 1, length, file) == length;
        return fclose(file) == 0 && ok;
    }
};

/** Validates one normalized RGB(A) scanline part and its aggregate pixel budget. */
bool validate_header(const Exr::Header &header, int depth, uint64_t &total)
{
    const auto &window = header.dataWindow();
    int64_t width = (int64_t)window.max.x - window.min.x + 1;
    int64_t height = (int64_t)window.max.y - window.min.y + 1;
    const auto &display = header.displayWindow();
    if ((header.hasType() && header.type() != Exr::SCANLINEIMAGE &&
         header.type() != Exr::TILEDIMAGE) || window.min.x < display.min.x ||
        window.min.y < display.min.y || window.max.x > display.max.x ||
        window.max.y > display.max.y || width < 1 || height < 1 ||
        (header.hasTileDescription() && (header.tileDescription().xSize != 64 ||
            header.tileDescription().ySize != 64 ||
            (header.tileDescription().mode != Exr::ONE_LEVEL &&
                header.tileDescription().mode != Exr::MIPMAP_LEVELS &&
                header.tileDescription().mode != Exr::RIPMAP_LEVELS))) ||
        width > 16383 || height > 16383 || (uint64_t)width * height > 33554432 - total) {
        return false;
    }
    const auto *white = header.findTypedAttribute<Exr::FloatAttribute>("whiteLuminance");
    if (white && (!std::isfinite(white->value()) || white->value() < 1 || white->value() > 10000)) {
        return false;
    }
    auto type = depth == 16 ? Exr::HALF : Exr::FLOAT;
    const auto &channels = header.channels();
    bool gray = channels.findChannel("Y") != nullptr;
    if (gray ? (channels.findChannel("R") || channels.findChannel("G") || channels.findChannel("B")) :
        (!channels.findChannel("R") || !channels.findChannel("G") || !channels.findChannel("B"))) {
        return false;
    }
    for (auto channel = channels.begin(); channel != channels.end(); ++channel) {
        std::string name = channel.name();
        if ((name != "R" && name != "G" && name != "B" && name != "A" && name != "Y") ||
            channel.channel().type != type || channel.channel().xSampling != 1 ||
            channel.channel().ySampling != 1) {
            return false;
        }
    }
    uint64_t pixels = static_cast<uint64_t>(width) * height;
    // Account for every generated level, not just the display raster.
    if (header.hasTileDescription() && header.tileDescription().mode != Exr::ONE_LEVEL) {
        pixels *= header.tileDescription().mode == Exr::MIPMAP_LEVELS ? 2 : 4;
    }
    if (pixels > 33554432 - total) {
        return false;
    }
    total += pixels;
    return true;
}
}

/** Copies compressed scanlines into named multipart EXR without re-quantizing samples. */
bool image_exr_collection_write(const char *source, const char *target, int depth)
{
    StagedParts staged;
    try {
        if (!image_collection_open(&staged.input, source)) {
            return false;
        }
        staged.paths.reserve(staged.input.count);
        std::vector<Exr::Header> headers;
        headers.reserve(staged.input.count);
        uint64_t total = 0;
        for (uint32_t i = 0; i < staged.input.count; i++) {
            if (!staged.append(target)) {
                return false;
            }
            Exr::MultiPartInputFile part(staged.paths.back().c_str(), 2);
            const auto &header = part.header(0);
            if (part.parts() != 1 || !part.partComplete(0) || !validate_header(header, depth, total) ||
                (!headers.empty() && header.displayWindow() != headers[0].displayWindow())) {
                return false;
            }
            headers.push_back(header);
            headers.back().setName("Page " + std::to_string(i + 1));
            headers.back().setType(header.hasTileDescription() ? Exr::TILEDIMAGE : Exr::SCANLINEIMAGE);
        }
        if (!image_collection_complete(&staged.input)) {
            return false;
        }
        {
            Exr::MultiPartOutputFile output(target, headers.data(), (int)headers.size(), false, 2);
            for (size_t i = 0; i < headers.size(); i++) {
                Exr::MultiPartInputFile input(staged.paths[i].c_str(), 2);
                if (headers[i].hasTileDescription()) {
                    Exr::TiledInputPart source_part(input, 0);
                    Exr::TiledOutputPart part(output, (int)i);
                    part.copyPixels(source_part);
                } else {
                    Exr::InputPart source_part(input, 0);
                    Exr::OutputPart part(output, (int)i);
                    part.copyPixels(source_part);
                }
            }
        }
        struct stat status;
        if (stat(target, &status) || status.st_size <= 0 || status.st_size > 268435456) {
            return false;
        }
        Exr::MultiPartInputFile actual(target, 2);
        if (actual.parts() != (int)headers.size()) {
            return false;
        }
        total = 0;
        for (int i = 0; i < actual.parts(); i++) {
            const auto *expected = headers[i].findTypedAttribute<Exr::FloatAttribute>("whiteLuminance");
            const auto *white = actual.header(i).findTypedAttribute<Exr::FloatAttribute>("whiteLuminance");
            if ((expected == nullptr) != (white == nullptr) ||
                (expected && expected->value() != white->value()) || !actual.partComplete(i) || !validate_header(actual.header(i), depth, total) ||
                actual.header(i).name() != headers[i].name() ||
                actual.header(i).dataWindow() != headers[i].dataWindow()) {
                return false;
            }
        }
        return true;
    } catch (const std::exception &) {
        return false;
    }
}
