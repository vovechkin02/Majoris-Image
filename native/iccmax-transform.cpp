#include "iccmax-transform.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#include <glib.h>
#include <mutex>
#include <vector>

#include <IccCmm.h>

extern "C" {
#include "hdr-icc-mpe.h"
#include "hdr-icc-device.h"
}

/** Owns source bytes for lazy profile reads and serializes mutable CMM application. */
struct ImageIccMaxTransform {
    std::vector<icUInt8Number> profile;
    unsigned inputs;
    CIccCmm cmm;
    std::mutex mutex;

    /** Constructs the CMM with the exact original device space and XYZ destination. */
    ImageIccMaxTransform(icColorSpaceSignature space, unsigned channels)
        : inputs{channels}, cmm{space, icSigXYZData, true}
    {
    }
};

/** Reads a network-order profile directory field. */
static uint32_t read_u32(const icUInt8Number *data)
{
    return (static_cast<uint32_t>(data[0]) << 24) |
        (static_cast<uint32_t>(data[1]) << 16) |
        (static_cast<uint32_t>(data[2]) << 8) | data[3];
}

/** Writes a network-order profile directory field. */
static void write_u32(icUInt8Number *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        data[i] = static_cast<icUInt8Number>(value >> (24 - 8 * i));
    }
}

/** Holds an immutable tag payload from the validated source profile. */
struct ProfileTag {
    const icUInt8Number *data = nullptr;
    size_t size = 0;
};

/** Selects one exact directory entry without allowing duplicate signatures. */
static ProfileTag find_tag(const icUInt8Number *data, size_t size, const char *name)
{
    ProfileTag result;
    const auto count = read_u32(data + 128);
    if (count > 1024 || count > (size - 132) / 12) {
        return result;
    }
    for (uint32_t i = 0; i < count; i++) {
        const auto entry = data + 132 + 12 * i;
        if (std::memcmp(entry, name, 4)) {
            continue;
        }
        const size_t offset = read_u32(entry + 4), length = read_u32(entry + 8);
        if (result.data || offset % 4 || offset < 132 + 12 * count || offset > size ||
            length < 8 || length > size - offset) {
            return {};
        }
        result = {data + offset, length};
    }
    return result;
}

/** Identifies validated spectral CLUT elements that need the CMM's standard observer. */
static bool needs_standard_observer(const uint8_t *data, size_t size)
{
    if (!data || size < 16 || std::memcmp(data, "mpet", 4)) {
        return false;
    }
    unsigned count = read_u32(data + 12);
    if (count > (size - 16) / 8) {
        return false;
    }
    for (unsigned i = 0; i < count; i++) {
        size_t offset = read_u32(data + 16 + 8 * i);
        if (offset <= size - 4 && (!std::memcmp(data + offset, "eclt", 4) ||
            !std::memcmp(data + offset, "rclt", 4))) {
            return true;
        }
    }
    return false;
}

/** Encodes the standard D50 connection conditions using the CMM's built-in spectra. */
static bool standard_viewing_conditions(const uint8_t *header, uint8_t (&tag)[60])
{
    const double white[] = {.9642, 1, .8249};
    for (unsigned c = 0; c < 3; c++) {
        if (std::fabs(read_u32(header + 68 + 4 * c) / 65536.0 - white[c]) > .005) {
            return false;
        }
    }
    // No invented spectral samples: zero-length ranges select the registered
    // CIE 1931 observer and D50 illuminant in iccDEV. The original profile is
    // never modified. Custom connection conditions use the separate PCS adapter.
    std::memcpy(tag, "svcn", 4);
    write_u32(tag + 8, 1); // CIE 1931 two-degree standard observer.
    write_u32(tag + 20, 1); // Standard D50 illuminant.
    const float temperature = 5000;
    uint32_t bits;
    std::memcpy(&bits, &temperature, sizeof(bits));
    write_u32(tag + 24, bits);
    for (unsigned c = 0; c < 3; c++) {
        const float value = static_cast<float>(white[c]);
        std::memcpy(&bits, &value, sizeof(bits));
        write_u32(tag + 36 + 4 * c, bits);
    }
    return true;
}

/** Retains only the selected relative-colorimetric MPE and its validated color tags. */
static bool select_profile(const icUInt8Number *data, size_t size,
    std::vector<icUInt8Number> &profile, bool &use_d2b, unsigned inputs)
{
    const icUInt8Number standard_pcs[28] = {};
    bool rgb = image_hdr_icc_device_is_rgb(data + 16);
    if (read_u32(data) != size || data[8] != 5 ||
        image_hdr_icc_device_channels(data + 16) != inputs ||
        std::memcmp(data + 12, rgb ? "mntr" : "scnr", 4) ||
        std::memcmp(data + 20, "XYZ ", 4) ||
        std::memcmp(data + 36, "acsp", 4) ||
        std::memcmp(data + 100, standard_pcs, sizeof(standard_pcs))) {
        return false;
    }
    // ICC.2 colorimetric A2B1 has precedence if explicitly present. A projected
    // spectral transform has already been normalized to XYZ by the PCS adapter.
    auto selected = find_tag(data, size, "A2B1");
    use_d2b = !selected.data;
    if (use_d2b) {
        selected = find_tag(data, size, "D2B1");
    }
    size_t bound_size = 0;
    std::unique_ptr<uint8_t, decltype(&g_free)> bound(
        image_hdr_icc_mpe_bind_device(selected.data, selected.size, inputs, &bound_size), &g_free);
    uint8_t viewing[60] = {};
    bool needs_viewing = needs_standard_observer(bound.get(), bound_size);
    if (needs_viewing && (find_tag(data, size, "svcn").data ||
        find_tag(data, size, "c2sp").data || find_tag(data, size, "s2cp").data ||
        !standard_viewing_conditions(data, viewing))) {
        return false;
    }
    const ProfileTag tags[] = {find_tag(data, size, "cicp"), find_tag(data, size, "wtpt"),
        find_tag(data, size, "lumi"), {bound.get(), bound_size}, {viewing, sizeof(viewing)}};
    if ((rgb ? tags[0].size != 12 : tags[0].data != nullptr) ||
        tags[1].size != 20 || tags[2].size != 20 || !bound) {
        return false;
    }
    unsigned first = rgb ? 0 : 1;
    unsigned end = needs_viewing ? 5 : 4;
    unsigned count = end - first;
    size_t bytes = 132 + 12 * count;
    for (unsigned i = first; i < end; i++) {
        bytes += (tags[i].size + 3) & ~static_cast<size_t>(3);
    }
    if (bytes > 16u * 1024u * 1024u) {
        return false;
    }
    profile.assign(bytes, 0);
    std::memcpy(profile.data(), data, 128);
    write_u32(profile.data(), static_cast<uint32_t>(bytes));
    // The private profile has a different directory and a standard XYZ PCS.
    std::memset(profile.data() + 84, 0, 44);
    write_u32(profile.data() + 128, count);
    const char *names[] = {"cicp", "wtpt", "lumi", use_d2b ? "D2B1" : "A2B1", "svcn"};
    size_t cursor = 132 + 12 * count;
    for (unsigned i = first; i < end; i++) {
        auto entry = profile.data() + 132 + 12 * (i - first);
        std::memcpy(entry, names[i], 4);
        write_u32(entry + 4, static_cast<uint32_t>(cursor));
        write_u32(entry + 8, static_cast<uint32_t>(tags[i].size));
        std::memcpy(profile.data() + cursor, tags[i].data, tags[i].size);
        cursor += (tags[i].size + 3) & ~static_cast<size_t>(3);
    }
    return true;
}

/** Reports a backend initialization failure without printing profile-provided strings. */
static bool check_status(const char *stage, icStatusCMM status)
{
    if (status != icCmmStatOk) {
        std::fprintf(stderr, "ICC.2 CMM %s failed (status %d)\n", stage,
            static_cast<int>(status));
        return false;
    }
    return true;
}

/** Constructs a bounded CMM for original device samples without a display transform. */
ImageIccMaxTransform *image_iccmax_transform_new_device(const void *data, size_t size,
    unsigned inputs)
{
    if (!data || size < 132 || size > 16u * 1024u * 1024u ||
        (!inputs || inputs > IMAGE_HDR_MAX_DEVICE_CHANNELS)) {
        return nullptr;
    }
    try {
        auto bytes = static_cast<const icUInt8Number *>(data);
        if (image_hdr_icc_device_channels(bytes + 16) != inputs) {
            return nullptr;
        }
        auto space = static_cast<icColorSpaceSignature>(read_u32(bytes + 16));
        auto transform = std::make_unique<ImageIccMaxTransform>(space, inputs);
        bool use_d2b = false;
        if (!select_profile(bytes, size, transform->profile, use_d2b, inputs)) {
            return nullptr;
        }
        // icXformLutColorimetric deliberately skips D2B tags in ICC.2. Use the
        // general selector with an isolated, validated relative-colorimetric tag.
        auto status = transform->cmm.AddXform(transform->profile.data(),
            static_cast<icUInt32Number>(transform->profile.size()), icRelativeColorimetric,
            icInterpTetrahedral, nullptr, icXformLutColor, use_d2b);
        if (!check_status("registration", status)) {
            return nullptr;
        }
        if (!transform->cmm.HasXformsOfType(icXformTypeMpe)) {
            std::fprintf(stderr, "ICC.2 CMM did not select the required MPE\n");
            return nullptr;
        }
        if (!check_status("initialization", transform->cmm.Begin())) {
            return nullptr;
        }
        if (transform->cmm.GetSourceSamples() != inputs || transform->cmm.GetDestSamples() != 3 ||
            transform->cmm.GetLastXformDest() != icSigXYZData) {
            std::fprintf(stderr, "ICC.2 CMM unexpected device/XYZ channel contract\n");
            return nullptr;
        }
        return transform.release();
    } catch (...) {
        return nullptr;
    }
}

/** Constructs the original RGB input CMM. */
ImageIccMaxTransform *image_iccmax_transform_new(const void *data, size_t size)
{
    return image_iccmax_transform_new_device(data, size, 3);
}

/** Converts the CMM's internal PCS encoding into floating-point XYZ without clipping. */
bool image_iccmax_transform_apply(ImageIccMaxTransform *transform, const float *source,
    float *target, size_t count)
{
    if (!transform || !source || !target || count > 128) {
        return false;
    }
    try {
        std::lock_guard<std::mutex> lock(transform->mutex);
        for (size_t i = 0; i < count; i++) {
            icFloatNumber xyz[3];
            if (transform->cmm.Apply(xyz, source + i * transform->inputs) != icCmmStatOk) {
                return false;
            }
            icXyzFromPcs(xyz);
            for (unsigned c = 0; c < 3; c++) {
                if (!std::isfinite(xyz[c])) {
                    return false;
                }
                target[i * 3 + c] = xyz[c];
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

/** Disposes the CMM before its retained source buffer is destroyed. */
void image_iccmax_transform_free(ImageIccMaxTransform *transform)
{
    delete transform;
}
