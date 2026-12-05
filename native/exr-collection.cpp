#include "collection-writer.h"

#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfInputFile.h>
#include <OpenEXR/ImfMultiPartInputFile.h>
#include <OpenEXR/ImfMultiPartOutputFile.h>
#include <OpenEXR/ImfOutputPart.h>
#include <OpenEXR/ImfPartType.h>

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
        std::unique_ptr<unsigned char, decltype(&free)> data(
            image_collection_next(&input, &length), free);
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
    if (header.hasTileDescription() || (header.hasType() &&
        header.type() != Exr::SCANLINEIMAGE) || window != header.displayWindow() ||
        window.min.x || window.min.y || width < 1 || height < 1 ||
        width > 16383 || height > 16383 || (uint64_t)width * height > 33554432 - total) {
        return false;
    }
    auto type = depth == 16 ? Exr::HALF : Exr::FLOAT;
    const auto &channels = header.channels();
    for (const char *name : {"R", "G", "B"}) {
        const auto *channel = channels.findChannel(name);
        if (!channel || channel->type != type || channel->xSampling != 1 ||
            channel->ySampling != 1) {
            return false;
        }
    }
    for (auto channel = channels.begin(); channel != channels.end(); ++channel) {
        std::string name = channel.name();
        if ((name != "R" && name != "G" && name != "B" && name != "A") ||
            channel.channel().type != type || channel.channel().xSampling != 1 ||
            channel.channel().ySampling != 1) {
            return false;
        }
    }
    total += (uint64_t)width * height;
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
            Exr::InputFile part(staged.paths.back().c_str(), 2);
            const auto &header = part.header();
            if (!part.isComplete() || !validate_header(header, depth, total) ||
                (!headers.empty() && header.displayWindow() != headers[0].displayWindow())) {
                return false;
            }
            headers.push_back(header);
            headers.back().setName("Page " + std::to_string(i + 1));
            headers.back().setType(Exr::SCANLINEIMAGE);
        }
        if (!image_collection_complete(&staged.input)) {
            return false;
        }
        {
            Exr::MultiPartOutputFile output(target, headers.data(), (int)headers.size(), false, 2);
            for (size_t i = 0; i < headers.size(); i++) {
                Exr::InputFile input(staged.paths[i].c_str(), 2);
                Exr::OutputPart part(output, (int)i);
                part.copyPixels(input);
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
            if (!actual.partComplete(i) || !validate_header(actual.header(i), depth, total) ||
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
