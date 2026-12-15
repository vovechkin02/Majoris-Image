#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include <stdexcept>
#include <vector>

#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfChromaticitiesAttribute.h>
#include <OpenEXR/ImfFrameBuffer.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfInputFile.h>
#include <OpenEXR/ImfIO.h>
#include <OpenEXR/ImfVersion.h>

#include "decode-private.h"

/** Exposes only bounded input memory to OpenEXR's C++ stream interface. */
class MemoryStream final : public Imf::IStream {
public:
    /** Initializes a read-only stream over the worker's input buffer. */
    MemoryStream(const unsigned char *data, size_t size) : Imf::IStream("image"),
        data_(data), size_(size), position_(0)
    {
    }

    /** Reads the exact requested bytes or raises a truncation error. */
    bool read(char *destination, int count) override
    {
        if (count < 0 || (size_t)count > size_ - position_) {
            throw std::runtime_error("Truncated EXR stream");
        }
        std::memcpy(destination, data_ + position_, (size_t)count);
        position_ += (size_t)count;
        return position_ < size_;
    }

    /** Reports the current byte offset. */
    uint64_t tellg() override
    {
        return position_;
    }

    /** Rejects seeks outside the encoded stream. */
    void seekg(uint64_t position) override
    {
        if (position > size_) {
            throw std::runtime_error("Invalid EXR seek");
        }
        position_ = (size_t)position;
    }

private:
    /** Borrowed encoded input, valid for the entire decode operation. */
    const unsigned char *data_;
    /** Accessible byte count. */
    size_t size_;
    /** Current bounded stream position. */
    size_t position_;
};

/** Validates an EXR data or display window before any pixel allocation. */
static int
window_size(const Imath::Box2i &window, uint32_t *width, uint32_t *height)
{
    int64_t w = (int64_t)window.max.x - window.min.x + 1;
    int64_t h = (int64_t)window.max.y - window.min.y + 1;
    if (w <= 0 || h <= 0) {
        return STATUS_INVALID;
    }
    if (w > MAX_DIMENSION || h > MAX_DIMENSION ||
        window.min.x < -1000000 || window.min.y < -1000000 ||
        window.max.x > 1000000 || window.max.y > 1000000) {
        return STATUS_LIMIT;
    }
    *width = (uint32_t)w;
    *height = (uint32_t)h;
    return check_dimensions(*width, *height);
}

/** Matches standard D65 chromaticities without guessing custom profiles. */
static unsigned int
exr_primaries(const Imf::Header &header)
{
    const auto *attribute = header.findTypedAttribute<Imf::ChromaticitiesAttribute>("chromaticities");
    if (!attribute) {
        return 1;
    }
    const auto &color = attribute->value();
    const float values[] = {color.red.x, color.red.y, color.green.x, color.green.y,
                            color.blue.x, color.blue.y, color.white.x, color.white.y};
    const float candidates[][8] = {
        {0.64f, 0.33f, 0.30f, 0.60f, 0.15f, 0.06f, 0.3127f, 0.3290f},
        {0.708f, 0.292f, 0.170f, 0.797f, 0.131f, 0.046f, 0.3127f, 0.3290f},
        {0.680f, 0.320f, 0.265f, 0.690f, 0.150f, 0.060f, 0.3127f, 0.3290f}
    };
    const unsigned int codes[] = {1, 9, 12};
    for (unsigned int candidate = 0; candidate < 3; candidate++) {
        bool match = true;
        for (unsigned int index = 0; index < 8; index++) {
            if (!std::isfinite(values[index]) ||
                std::fabs(values[index] - candidates[candidate][index]) > 0.0002f) {
                match = false;
                break;
            }
        }
        if (match) {
            return codes[candidate];
        }
    }
    return 0;
}

/** Reads ordinary RGB/Y and alpha channels at full floating-point precision. */
int
decode_exr(const unsigned char *data, size_t size, Image *image)
{
    if (size < 8) {
        return STATUS_INVALID;
    }
    uint32_t version = (uint32_t)data[4] | ((uint32_t)data[5] << 8) |
        ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 24);
    if (Imf::isMultiPart(version) || Imf::isNonImage(version)) {
        return STATUS_UNSUPPORTED;
    }
    try {
        MemoryStream stream(data, size);
        // InputFile reads scanline files and level-zero tiled images.
        Imf::InputFile file(stream, 0);
        const auto &header = file.header();
        const auto &data_window = header.dataWindow();
        const auto &display_window = header.displayWindow();
        uint32_t data_width, data_height, width, height;
        int status = window_size(data_window, &data_width, &data_height);
        if (status != 0) {
            return status;
        }
        status = window_size(display_window, &width, &height);
        if (status != 0) {
            return status;
        }
        unsigned int primaries = exr_primaries(header);
        const auto &channels = header.channels();
        bool gray = !channels.findChannel("R") && !channels.findChannel("G") &&
            !channels.findChannel("B") && channels.findChannel("Y");
        bool alpha = channels.findChannel("A") != nullptr;
        unsigned int depth = 16;
        const char *names[] = {gray ? "Y" : "R", "G", "B", "A"};
        for (unsigned int channel = 0; channel < 4; channel++) {
            if ((gray && channel > 0 && channel < 3) || (channel == 3 && !alpha)) {
                continue;
            }
            const auto *entry = channels.findChannel(names[channel]);
            if (!entry || entry->xSampling != 1 || entry->ySampling != 1 ||
                (entry->type != Imf::HALF && entry->type != Imf::FLOAT)) {
                return STATUS_UNSUPPORTED;
            }
            if (entry->type == Imf::FLOAT) {
                depth = 32;
            }
        }
        bool same_window = data_window == display_window;
        bool padding = display_window.min.x < data_window.min.x || display_window.min.y < data_window.min.y ||
            display_window.max.x > data_window.max.x || display_window.max.y > data_window.max.y;
        status = allocate_image(image, width, height, depth, 32, alpha || padding);
        if (status != 0) {
            return status;
        }
        image->hdr = 1;
        image->primaries = primaries ? primaries : 1;
        image->transfer = 8;
        std::vector<float> temporary;
        float *samples = (float *)image->pixels;
        if (!same_window) {
            temporary.resize((size_t)data_width * data_height * 4);
            samples = temporary.data();
        }
        Imf::FrameBuffer frame;
        for (unsigned int channel = 0; channel < 4; channel++) {
            if ((gray && channel > 0 && channel < 3) || (channel == 3 && !alpha)) {
                continue;
            }
            frame.insert(names[channel], Imf::Slice::Make(Imf::FLOAT, samples + channel,
                data_window, sizeof(float) * 4, (size_t)data_width * sizeof(float) * 4));
        }
        file.setFrameBuffer(frame);
        file.readPixels(data_window.min.y, data_window.max.y);
        for (uint32_t y = 0; y < data_height; y++) {
            for (uint32_t x = 0; x < data_width; x++) {
                float *pixel = samples + ((size_t)y * data_width + x) * 4;
                if (gray) {
                    pixel[1] = pixel[2] = pixel[0];
                }
                if (!alpha) {
                    pixel[3] = 1;
                } else {
                    // Ordinary OpenEXR color channels use associated alpha.
                    for (unsigned int channel = 0; channel < 3; channel++) {
                        pixel[channel] = pixel[3] == 0 ? 0 : pixel[channel] / pixel[3];
                    }
                }
                if (!same_window) {
                    int64_t dx = (int64_t)data_window.min.x + x - display_window.min.x;
                    int64_t dy = (int64_t)data_window.min.y + y - display_window.min.y;
                    if (dx >= 0 && dy >= 0 && dx < width && dy < height) {
                        std::memcpy((float *)image->pixels + ((size_t)dy * width + dx) * 4,
                                    pixel, sizeof(float) * 4);
                    }
                }
            }
        }
        if (!primaries) {
            const auto &color = header.findTypedAttribute<Imf::ChromaticitiesAttribute>("chromaticities")->value();
            const double xy[] = {color.white.x, color.white.y, color.red.x, color.red.y,
                                 color.green.x, color.green.y, color.blue.x, color.blue.y};
            return apply_chromaticities(image, xy, 1.0);
        }
        return 0;
    } catch (const std::bad_alloc &) {
        return STATUS_LIMIT;
    } catch (const std::exception &) {
        return STATUS_INVALID;
    } catch (...) {
        return STATUS_INVALID;
    }
}
