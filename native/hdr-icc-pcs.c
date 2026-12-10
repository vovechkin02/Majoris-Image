#include "binary-fields.h"
#include "hdr-icc-device.h"
#include "hdr-icc-pcs.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <glib.h>

#include "hdr-icc-mpe.h"

#define MAX_PROFILE_SIZE (16u * 1024u * 1024u)
#define MAX_SPECTRAL_SAMPLES 128u
#define MAX_SPECTRAL_GRID 17u

/** Holds a checked range in an immutable ICC profile. */
typedef struct {
    const uint8_t *data;
    size_t size;
} Tag;

/** Reads a binary32 sample. */
static float f32(const uint8_t *data)
{
    uint32_t bits = image_read_be32(data);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/** Stores a binary32 sample. */
static void put_float(uint8_t *data, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    image_write_be32(data, bits);
}

/** Reads a signed s15Fixed16 coordinate. */
static double fixed(const uint8_t *data)
{
    uint32_t bits = image_read_be32(data);
    return (bits > INT32_MAX ? (double)bits - 4294967296.0 : bits) / 65536.0;
}

/** Looks up a unique tag in a bounded profile directory. */
static Tag find_tag(const uint8_t *data, size_t size, const char *name)
{
    Tag result = {0};
    if (!data || size < 132 || size > MAX_PROFILE_SIZE || image_read_be32(data) != size) {
        return result;
    }
    unsigned count = image_read_be32(data + 128);
    if (count > 1024 || count > (size - 132) / 12) {
        return result;
    }
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *entry = data + 132 + 12 * i;
        if (memcmp(entry, name, 4)) {
            continue;
        }
        size_t offset = image_read_be32(entry + 4), length = image_read_be32(entry + 8);
        if (result.data || offset % 4 || offset < 132 + 12 * count ||
            offset > size || length < 8 || length > size - offset) {
            return (Tag){0};
        }
        result = (Tag){data + offset, length};
    }
    return result;
}

/** Detects a nonstandard connection without inferring it from the RGB primaries. */
bool image_hdr_icc_pcs_requires_projection(const uint8_t *profile, size_t size)
{
    return profile && size >= 132 && profile[8] == 5 &&
        (image_read_be32(profile + 100) || find_tag(profile, size, "svcn").data ||
         find_tag(profile, size, "c2sp").data || find_tag(profile, size, "s2cp").data);
}

/** Checks an explicit zero-offset, three-channel connection matrix. */
static bool matrix_tag(Tag tag, double matrix[3][3])
{
    if (!tag.data || tag.size != 84 || !image_hdr_icc_mpe_supported(tag.data, tag.size, true) ||
        image_read_be32(tag.data + 12) != 1 || image_read_be32(tag.data + 16) != 24 ||
        memcmp(tag.data + 24, "matf", 4)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        if (f32(tag.data + 72 + 4 * i) != 0) {
            return false;
        }
        for (unsigned j = 0; j < 3; j++) {
            matrix[i][j] = f32(tag.data + 36 + 4 * (3 * i + j));
        }
    }
    return true;
}

/** Checks the forward and reverse adaptation, including their declared white points. */
static bool connection(const uint8_t *profile, size_t size, double matrix[3][3])
{
    const double d50[] = {.9642, 1, .8249};
    Tag white = find_tag(profile, size, "wtpt");
    Tag forward = find_tag(profile, size, "c2sp"), reverse = find_tag(profile, size, "s2cp");
    double source[3], inverse[3][3];
    if (!white.data || white.size != 20 || memcmp(white.data, "XYZ \0\0\0\0", 8)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        source[i] = fixed(white.data + 8 + 4 * i);
        if (source[i] <= 0 || fabs(source[i] - fixed(profile + 68 + 4 * i)) > .005) {
            return false;
        }
    }
    if (fabs(source[1] - 1) > .005) {
        return false;
    }
    if (!forward.data && !reverse.data) {
        if (!image_read_be32(profile + 100)) {
            return false;
        }
        for (unsigned i = 0; i < 3; i++) {
            if (fabs(source[i] - d50[i]) > .005) {
                return false;
            }
            for (unsigned j = 0; j < 3; j++) {
                matrix[i][j] = i == j ? 1 : 0;
            }
        }
        return true;
    }
    if (!matrix_tag(forward, matrix) || !matrix_tag(reverse, inverse)) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        double mapped = 0;
        for (unsigned j = 0; j < 3; j++) {
            mapped += matrix[i][j] * source[j];
            double product = 0;
            for (unsigned k = 0; k < 3; k++) {
                product += matrix[i][k] * inverse[k][j];
            }
            if (fabs(product - (i == j ? 1 : 0)) > .005) {
                return false;
            }
        }
        if (fabs(mapped - d50[i]) > .005) {
            return false;
        }
    }
    return true;
}

/** Describes a finite uniformly sampled wavelength range in nanometers. */
typedef struct {
    double start_nm;
    double end_nm;
    unsigned count;
} SpectralRange;

/** Reads positive binary16 wavelengths without a platform-specific half type. */
static double wavelength(unsigned bits)
{
    unsigned exponent = (bits >> 10) & 31;
    if ((bits & 0x8000) || !exponent || exponent == 31) {
        return NAN;
    }
    return ldexp(1.0 + (bits & 1023) / 1024.0, (int)exponent - 15);
}

/** Validates an ICC spectral range and its bounded sampling count. */
static bool read_range_minimum(const uint8_t *data, SpectralRange *range, double minimum_nm)
{
    range->start_nm = wavelength(image_read_be16(data));
    range->end_nm = wavelength(image_read_be16(data + 2));
    range->count = image_read_be16(data + 4);
    return range->start_nm >= minimum_nm && range->end_nm <= 830 &&
        range->end_nm > range->start_nm && range->count >= 3 &&
        range->count <= MAX_SPECTRAL_SAMPLES;
}

/** Restricts ordinary spectral PCS and observer samples to the visible wavelength range. */
static bool read_range(const uint8_t *data, SpectralRange *range)
{
    return read_range_minimum(data, range, 360);
}

/** Validates a complete sampled observer or illuminant before interpolation. */
static bool valid_samples(const uint8_t *data, size_t count, double maximum)
{
    for (size_t i = 0; i < count; i++) {
        double value = f32(data + 4 * i);
        if (!isfinite(value) || value < 0 || value > maximum) {
            return false;
        }
    }
    return true;
}

/** Linearly samples a validated spectrum on its own grid without extrapolation. */
static double sample_spectrum(const uint8_t *data, SpectralRange range, double nm)
{
    double position = (nm - range.start_nm) * (range.count - 1) /
        (range.end_nm - range.start_nm);
    if (position >= range.count - 1) {
        return f32(data + 4 * (range.count - 1));
    }
    if (position <= 0) {
        return f32(data);
    }
    unsigned lower = (unsigned)position;
    double fraction = position - lower;
    return f32(data + 4 * lower) * (1 - fraction) +
        f32(data + 4 * (lower + 1)) * fraction;
}

/** Holds separable outgoing observer weights and incident illumination for a Donaldson matrix. */
typedef struct {
    unsigned rows;
    unsigned columns;
    double observer[3][MAX_SPECTRAL_SAMPLES];
    double illuminant[MAX_SPECTRAL_SAMPLES];
} FluorescenceProjection;

/** Reads a finite nonnegative float16, uint16 or float32 spectral array. */
static bool spectral_white(Tag white, unsigned count)
{
    if (!white.data || white.size < 8 || image_read_be32(white.data + 4)) {
        return false;
    }
    if (!memcmp(white.data, "fl32", 4)) {
        return white.size == 8 + 4 * count && valid_samples(white.data + 8, count, 1000000);
    }
    if (white.size != 8 + 2 * count) {
        return false;
    }
    if (!memcmp(white.data, "ui16", 4)) {
        return true;
    }
    if (memcmp(white.data, "fl16", 4)) {
        return false;
    }
    for (unsigned i = 0; i < count; i++) {
        unsigned bits = image_read_be16(white.data + 8 + 2 * i);
        if ((bits & 0x8000) || (bits & 0x7c00) == 0x7c00) {
            return false;
        }
    }
    return true;
}

/** Resolves the linear resampling weights at an in-range wavelength. */
static void interpolation(SpectralRange range, double nm, unsigned *lower, double *fraction)
{
    double position = (nm - range.start_nm) * (range.count - 1) /
        (range.end_nm - range.start_nm);
    position = fmax(0, fmin(range.count - 1, position));
    *lower = (unsigned)position;
    *fraction = position - *lower;
}

/** Samples a finite array on its own uniformly spaced grid. */
static double sample_values(const double *values, SpectralRange range, double nm)
{
    unsigned lower;
    double fraction;
    interpolation(range, nm, &lower, &fraction);
    return fraction == 0 ? values[lower] :
        values[lower] * (1 - fraction) + values[lower + 1] * fraction;
}

/** Constructs the ICC.2 fluorescence-to-XYZ projection without dense spectral storage.
 * The incident grid may extend into UV. Require full wavelength coverage rather
 * than inventing out-of-range illuminant or radiance values.
 */
static bool fluorescence_projection(const uint8_t *profile, size_t size, unsigned channels,
    bool sparse, const double adapt[3][3], FluorescenceProjection *projection)
{
    SpectralRange outgoing, incident, observer, illuminant;
    Tag viewing = find_tag(profile, size, "svcn"), white = find_tag(profile, size, "swpt");
    if (!channels || !read_range(profile + 104, &outgoing) ||
        !read_range_minimum(profile + 110, &incident, 250) ||
        (!sparse && channels != outgoing.count * incident.count) ||
        !spectral_white(white, channels) || !viewing.data || viewing.size < 108 ||
        memcmp(viewing.data, "svcn\0\0\0\0", 8) ||
        !read_range(viewing.data + 12, &observer) || image_read_be16(viewing.data + 18)) {
        return false;
    }
    size_t offset = 28 + 12 * observer.count;
    if (offset + 8 > viewing.size ||
        !read_range_minimum(viewing.data + offset, &illuminant, 250) ||
        image_read_be16(viewing.data + offset + 6) ||
        viewing.size != 60 + 12 * observer.count + 4 * illuminant.count ||
        incident.start_nm > outgoing.start_nm || incident.end_nm < outgoing.end_nm ||
        illuminant.start_nm > incident.start_nm || illuminant.end_nm < incident.end_nm ||
        outgoing.start_nm > observer.start_nm || outgoing.end_nm < observer.end_nm ||
        (image_read_be32(viewing.data + 8) != 1 && !find_tag(profile, size, "c2sp").data)) {
        return false;
    }
    const uint8_t *cmf = viewing.data + 20;
    const uint8_t *power = viewing.data + offset + 8;
    if (!valid_samples(cmf, 3 * observer.count, 128) ||
        !valid_samples(power, illuminant.count, 1000000)) {
        return false;
    }
    memset(projection, 0, sizeof(*projection));
    projection->rows = outgoing.count;
    projection->columns = incident.count;
    for (unsigned i = 0; i < incident.count; i++) {
        double nm = incident.start_nm + (incident.end_nm - incident.start_nm) * i /
            (incident.count - 1);
        projection->illuminant[i] = sample_spectrum(power, illuminant, nm);
    }
    // A.3.22: resample incident illumination to outgoing, then to the observer.
    // Accumulate the transpose of the radiance-to-observer interpolation so
    // every sparse entry can be projected without constructing a dense matrix.
    double outgoing_power[MAX_SPECTRAL_SAMPLES];
    double source[3][MAX_SPECTRAL_SAMPLES] = {{0}}, absolute_white[3] = {0};
    for (unsigned i = 0; i < outgoing.count; i++) {
        double nm = outgoing.start_nm + (outgoing.end_nm - outgoing.start_nm) * i /
            (outgoing.count - 1);
        outgoing_power[i] = sample_values(projection->illuminant, incident, nm);
    }
    for (unsigned i = 0; i < observer.count; i++) {
        double nm = observer.start_nm + (observer.end_nm - observer.start_nm) * i /
            (observer.count - 1);
        double reference = sample_values(outgoing_power, outgoing, nm);
        unsigned lower;
        double fraction;
        interpolation(outgoing, nm, &lower, &fraction);
        for (unsigned c = 0; c < 3; c++) {
            double value = f32(cmf + 4 * (c * observer.count + i));
            absolute_white[c] += value * reference;
            source[c][lower] += value * (1 - fraction);
            if (fraction > 0) {
                source[c][lower + 1] += value * fraction;
            }
        }
    }
    if (absolute_white[1] <= 0) {
        return false;
    }
    for (unsigned c = 0; c < 3; c++) {
        if (fabs(absolute_white[c] / absolute_white[1] - fixed(profile + 68 + 4 * c)) > .005) {
            return false;
        }
        for (unsigned row = 0; row < outgoing.count; row++) {
            for (unsigned k = 0; k < 3; k++) {
                projection->observer[c][row] += adapt[c][k] * source[k][row] / absolute_white[1];
            }
            if (!isfinite(projection->observer[c][row])) {
                return false;
            }
        }
    }
    return true;
}

/** Builds a D50 projection after resampling observer and illuminant onto the PCS grid. */
static bool spectral_weights(const uint8_t *profile, size_t size, unsigned n,
    const double adapt[3][3], double weights[3][MAX_SPECTRAL_SAMPLES])
{
    Tag viewing = find_tag(profile, size, "svcn"), white = find_tag(profile, size, "swpt");
    bool emission = !memcmp(profile + 100, "es", 2);
    if (!memcmp(profile + 100, "bs", 2)) {
        FluorescenceProjection projection;
        if (n > MAX_SPECTRAL_SAMPLES || !fluorescence_projection(profile, size, n, false,
                adapt, &projection)) {
            return false;
        }
        for (unsigned c = 0; c < 3; c++) {
            for (unsigned row = 0; row < projection.rows; row++) {
                for (unsigned column = 0; column < projection.columns; column++) {
                    weights[c][row * projection.columns + column] =
                        projection.observer[c][row] * projection.illuminant[column];
                }
            }
        }
        return true;
    }
    SpectralRange pcs, observer_range, illuminant_range;
    if (!read_range(profile + 104, &pcs) || !n || n > MAX_SPECTRAL_SAMPLES ||
        n != pcs.count ||
        (!emission && memcmp(profile + 100, "rs", 2) &&
            memcmp(profile + 100, "ts", 2)) ||
        !viewing.data || viewing.size < 108 ||
        memcmp(viewing.data, "svcn\0\0\0\0", 8) ||
        !read_range(viewing.data + 12, &observer_range) || image_read_be16(viewing.data + 18) ||
        !white.data || white.size != 8 + 4 * n || memcmp(white.data, "fl32\0\0\0\0", 8)) {
        return false;
    }
    size_t illuminant_offset = 28 + 12 * observer_range.count;
    if (illuminant_offset + 8 > viewing.size ||
        !read_range(viewing.data + illuminant_offset, &illuminant_range) ||
        image_read_be16(viewing.data + illuminant_offset + 6) ||
        viewing.size != 60 + 12 * observer_range.count + 4 * illuminant_range.count ||
        observer_range.start_nm > pcs.start_nm || observer_range.end_nm < pcs.end_nm ||
        illuminant_range.start_nm > pcs.start_nm || illuminant_range.end_nm < pcs.end_nm) {
        return false;
    }
    // A custom observer requires an explicit standard-PCS conversion.
    if (image_read_be32(viewing.data + 8) != 1 && !find_tag(profile, size, "c2sp").data) {
        return false;
    }
    const uint8_t *observer = viewing.data + 20;
    const uint8_t *illuminant = viewing.data + illuminant_offset + 8;
    if (!valid_samples(observer, 3 * observer_range.count, 128) ||
        !valid_samples(illuminant, illuminant_range.count, 1000000)) {
        return false;
    }
    double absolute_white[3] = {0}, source_weights[3][MAX_SPECTRAL_SAMPLES];
    for (unsigned j = 0; j < pcs.count; j++) {
        double nm = pcs.start_nm + (pcs.end_nm - pcs.start_nm) * j / (pcs.count - 1);
        double power = sample_spectrum(illuminant, illuminant_range, nm);
        double relative = f32(white.data + 8 + 4 * j);
        if (!isfinite(relative) || relative <= 0 || relative > 1000000) {
            return false;
        }
        for (unsigned c = 0; c < 3; c++) {
            double cmf = sample_spectrum(observer + 4 * c * observer_range.count,
                observer_range, nm);
            absolute_white[c] += cmf * power;
            // Preserve the established equal-grid discrete integration contract.
            source_weights[c][j] = cmf * power / relative;
        }
    }
    if (absolute_white[1] <= 0) {
        return false;
    }
    for (unsigned c = 0; c < 3; c++) {
        if (fabs(absolute_white[c] / absolute_white[1] - fixed(profile + 68 + 4 * c)) > .005) {
            return false;
        }
        for (unsigned j = 0; j < n; j++) {
            double value = 0;
            for (unsigned k = 0; k < 3; k++) {
                value += adapt[c][k] * source_weights[k][j] / absolute_white[1];
            }
            weights[c][j] = value;
        }
    }
    return true;
}

/** Holds the ordered, nonoverlapping element records of a spectral chain. */
typedef struct {
    Tag element[32];
    unsigned count;
    unsigned inputs;
} SpectralChain;

/** Checks the complete directory and the declared channel continuity. */
static bool spectral_chain(Tag input, unsigned inputs, unsigned n, SpectralChain *chain)
{
    if (!input.data || input.size < 36 || memcmp(input.data, "mpet\0\0\0\0", 8) ||
        image_read_be16(input.data + 8) != inputs || image_read_be16(input.data + 10) != n) {
        return false;
    }
    unsigned count = image_read_be32(input.data + 12);
    if (!count || count > 32 || count > (input.size - 16) / 8) {
        return false;
    }
    unsigned channels = inputs;
    for (unsigned i = 0; i < count; i++) {
        size_t offset = image_read_be32(input.data + 16 + 8 * i);
        size_t size = image_read_be32(input.data + 20 + 8 * i);
        if (offset % 4 || offset < 16 + 8 * count || offset > input.size ||
            size < 12 || size > input.size - offset) {
            return false;
        }
        const uint8_t *data = input.data + offset;
        for (unsigned j = 0; j < i; j++) {
            Tag previous = chain->element[j];
            if (data < previous.data + previous.size && previous.data < data + size &&
                (data != previous.data || size != previous.size)) {
                return false;
            }
        }
        unsigned output = image_read_be16(data + 10);
        if (image_read_be32(data + 4) || image_read_be16(data + 8) != channels || !output ||
            output > MAX_SPECTRAL_SAMPLES) {
            return false;
        }
        chain->element[i] = (Tag){data, size};
        channels = output;
    }
    chain->count = count;
    chain->inputs = inputs;
    return channels == n;
}

/** Folds a finite rectangular affine spectral matrix into three XYZ weight rows. */
static bool fold_matrix(Tag matrix, double weights[3][MAX_SPECTRAL_SAMPLES],
    double bias[3])
{
    unsigned inputs = image_read_be16(matrix.data + 8), outputs = image_read_be16(matrix.data + 10);
    if (memcmp(matrix.data, "matf", 4) || matrix.size != 12 + 4 * outputs * (inputs + 1)) {
        return false;
    }
    double next[3][MAX_SPECTRAL_SAMPLES] = {{0}};
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned row = 0; row < outputs; row++) {
            double offset = f32(matrix.data + 12 + 4 * (inputs * outputs + row));
            if (!isfinite(offset) || fabs(offset) > 128) {
                return false;
            }
            bias[c] += weights[c][row] * offset;
            for (unsigned column = 0; column < inputs; column++) {
                double value = f32(matrix.data + 12 + 4 * (row * inputs + column));
                if (!isfinite(value) || fabs(value) > 128) {
                    return false;
                }
                next[c][column] += weights[c][row] * value;
            }
        }
        if (!isfinite(bias[c]) || fabs(bias[c]) > 128) {
            return false;
        }
        for (unsigned column = 0; column < inputs; column++) {
            if (!isfinite(next[c][column]) || fabs(next[c][column]) > 128) {
                return false;
            }
        }
    }
    memcpy(weights, next, sizeof(next));
    return true;
}

/** Projects a three-input spectral matrix or CLUT and the folded affine suffix. */
static uint8_t *project_element(Tag input, const double weights[3][MAX_SPECTRAL_SAMPLES],
    const double bias[3], size_t *length)
{
    const uint8_t *element = input.data;
    unsigned n = image_read_be16(element + 10);
    bool matrix = !memcmp(element, "matf", 4);
    size_t points = 1, header = matrix ? 12 : 28;
    if (!matrix) {
        if (input.size < 28 || memcmp(element, "clut", 4)) {
            return NULL;
        }
        for (unsigned c = 0; c < 3; c++) {
            if (element[12 + c] < 2 || element[12 + c] > MAX_SPECTRAL_GRID) {
                return NULL;
            }
            points *= element[12 + c];
        }
        for (unsigned i = 15; i < 28; i++) {
            if (element[i]) {
                return NULL;
            }
        }
    } else {
        points = 4;
    }
    if (image_read_be16(element + 8) != 3 || input.size != header + 4 * points * n) {
        return NULL;
    }
    *length = header + 12 * points;
    uint8_t *result = g_try_malloc0_n(1, *length);
    if (!result) {
        return NULL;
    }
    memcpy(result, element, header);
    result[10] = 0;
    result[11] = 3;
    for (size_t p = 0; p < points; p++) {
        for (unsigned c = 0; c < 3; c++) {
            double value = !matrix || p == 3 ? bias[c] : 0;
            for (unsigned j = 0; j < n; j++) {
                size_t index = matrix && p < 3 ? 3 * j + p : p * n + j;
                double sample = f32(element + header + 4 * index);
                if (!isfinite(sample) || fabs(sample) > 128) {
                    g_free(result);
                    return NULL;
                }
                value += sample * weights[c][j];
            }
            if (!isfinite(value) || fabs(value) > 128) {
                g_free(result);
                return NULL;
            }
            size_t index = matrix && p < 3 ? 3 * c + p : 3 * p + c;
            put_float(result + header + 4 * index, (float)value);
        }
    }
    return result;
}

/** Appends a spectral projection after a bounded nonlinear channel-continuous chain. */
static uint8_t *append_spectral_projection(const SpectralChain *chain, unsigned n,
    const double weights[3][MAX_SPECTRAL_SAMPLES], size_t *length)
{
    if (chain->count >= 32 || !n || n > MAX_SPECTRAL_SAMPLES) {
        return NULL;
    }
    size_t matrix_size = 12 + 12 * (n + 1);
    size_t bytes = 16 + 8 * (chain->count + 1) + matrix_size;
    for (unsigned i = 0; i < chain->count; i++) {
        bytes += (chain->element[i].size + 3) & ~(size_t)3;
        if (bytes > MAX_PROFILE_SIZE - 236) {
            return NULL;
        }
    }
    uint8_t *result = g_try_malloc0_n(1, bytes);
    if (!result) {
        return NULL;
    }
    memcpy(result, "mpet", 4);
    image_write_be32(result + 8, (chain->inputs << 16) | 3);
    image_write_be32(result + 12, chain->count + 1);
    size_t cursor = 16 + 8 * (chain->count + 1);
    for (unsigned i = 0; i < chain->count; i++) {
        Tag record = chain->element[i];
        image_write_be32(result + 16 + 8 * i, (uint32_t)cursor);
        image_write_be32(result + 20 + 8 * i, (uint32_t)record.size);
        memcpy(result + cursor, record.data, record.size);
        cursor += (record.size + 3) & ~(size_t)3;
    }
    image_write_be32(result + 16 + 8 * chain->count, (uint32_t)cursor);
    image_write_be32(result + 20 + 8 * chain->count, (uint32_t)matrix_size);
    memcpy(result + cursor, "matf", 4);
    image_write_be32(result + cursor + 8, (n << 16) | 3);
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned j = 0; j < n; j++) {
            put_float(result + cursor + 12 + 4 * (c * n + j), (float)weights[c][j]);
        }
    }
    if (!image_hdr_icc_mpe_supported_device(result, bytes, chain->inputs)) {
        g_free(result);
        return NULL;
    }
    *length = bytes;
    return result;
}

/** Preserves a validated three-channel prefix and projects the spectral suffix to XYZ. */
static uint8_t *spectral_mpe(Tag input, unsigned inputs, unsigned n,
    const double weights[3][MAX_SPECTRAL_SAMPLES], size_t *length)
{
    SpectralChain chain = {0};
    if (!spectral_chain(input, inputs, n, &chain)) {
        return NULL;
    }
    // Preserve arbitrary device samples through the existing bounded CMM chain.
    // The optimized three-channel prefix fold is only applicable to RGB sources.
    if (inputs != 3) {
        return append_spectral_projection(&chain, n, weights, length);
    }
    unsigned first = 0;
    while (first + 1 < chain.count && image_read_be16(chain.element[first].data + 10) == 3) {
        first++;
    }
    double folded[3][MAX_SPECTRAL_SAMPLES], bias[3] = {0};
    memcpy(folded, weights, sizeof(folded));
    for (unsigned i = chain.count - 1; i > first; i--) {
        if (!fold_matrix(chain.element[i], folded, bias)) {
            return append_spectral_projection(&chain, n, weights, length);
        }
    }
    size_t projected_size;
    uint8_t *projected = project_element(chain.element[first], folded, bias, &projected_size);
    if (!projected) {
        return append_spectral_projection(&chain, n, weights, length);
    }
    size_t bytes = 16 + 8 * (first + 1) + projected_size;
    for (unsigned i = 0; i < first; i++) {
        bytes += (chain.element[i].size + 3) & ~(size_t)3;
        if (bytes > MAX_PROFILE_SIZE - 236) {
            g_free(projected);
            return NULL;
        }
    }
    uint8_t *result = g_try_malloc0_n(1, bytes);
    if (!result) {
        g_free(projected);
        return NULL;
    }
    memcpy(result, "mpet\0\0\0\0\0\3\0\3", 12);
    image_write_be32(result + 12, first + 1);
    size_t cursor = 16 + 8 * (first + 1);
    for (unsigned i = 0; i <= first; i++) {
        Tag record = i == first ? (Tag){projected, projected_size} : chain.element[i];
        image_write_be32(result + 16 + 8 * i, (uint32_t)cursor);
        image_write_be32(result + 20 + 8 * i, (uint32_t)record.size);
        memcpy(result + cursor, record.data, record.size);
        cursor += (record.size + 3) & ~(size_t)3;
    }
    g_free(projected);
    *length = bytes;
    // Validate the complete projected program, including calculator resource bounds.
    if (!image_hdr_icc_mpe_supported(result, bytes, true)) {
        g_free(result);
        return NULL;
    }
    return result;
}

/** Decodes the four compact sparse-matrix value types. */
static double sparse_value(const uint8_t *data, unsigned encoding)
{
    if (encoding == 1) {
        return data[0] / 255.0;
    }
    if (encoding == 2) {
        return image_read_be16(data) / 65535.0;
    }
    if (encoding == 3) {
        unsigned bits = image_read_be16(data), exponent = (bits >> 10) & 31, mantissa = bits & 1023;
        double value = exponent == 31 ? NAN : exponent == 0 ? ldexp(mantissa, -24) :
            ldexp(1 + mantissa / 1024.0, (int)exponent - 15);
        return bits & 0x8000 ? -value : value;
    }
    return f32(data);
}

/** Validates zero alignment padding in an already bounded record. */
static bool zero_padding(const uint8_t *data, size_t start, size_t end)
{
    for (size_t i = start; i < end; i++) {
        if (data[i]) {
            return false;
        }
    }
    return true;
}

/** Projects one compact CSR matrix; returns its exact aligned byte extent. */
static size_t project_sparse_matrix(const uint8_t *data, size_t size, unsigned encoding,
    unsigned equivalent, const FluorescenceProjection *projection, double xyz[3])
{
    const unsigned widths[] = {0, 1, 2, 2, 4};
    unsigned rows = projection->rows, columns = projection->columns;
    size_t header = 6 + 2 * rows;
    if (encoding < 1 || encoding > 4 || size < header || image_read_be16(data) != rows ||
        image_read_be16(data + 2) != columns || image_read_be16(data + 4)) {
        return 0;
    }
    unsigned entries = image_read_be16(data + 4 + 2 * rows), width = widths[encoding];
    size_t indices_end = header + 2 * entries;
    size_t values_start = (indices_end + 3) & ~(size_t)3;
    size_t values_end = values_start + entries * width;
    size_t extent = (values_end + 3) & ~(size_t)3;
    // The CMM's equivalent channel count reserves fixed float32 CSR storage.
    if (entries > rows * columns || extent > size || 4 * equivalent < 8 + 2 * rows + 3 ||
        entries > (4 * equivalent - 8 - 2 * rows - 3) / 6 ||
        !zero_padding(data, indices_end, values_start) || !zero_padding(data, values_end, extent)) {
        return 0;
    }
    memset(xyz, 0, 3 * sizeof(*xyz));
    for (unsigned row = 0; row < rows; row++) {
        unsigned first = image_read_be16(data + 4 + 2 * row), last = image_read_be16(data + 6 + 2 * row);
        if (first > last || last > entries) {
            return 0;
        }
        unsigned previous = 0;
        for (unsigned i = first; i < last; i++) {
            unsigned column = image_read_be16(data + header + 2 * i);
            double sample = sparse_value(data + values_start + i * width, encoding);
            if (column >= columns || (i > first && column <= previous) ||
                !isfinite(sample) || sample < 0 || sample > 128) {
                return 0;
            }
            previous = column;
            for (unsigned c = 0; c < 3; c++) {
                xyz[c] += sample * projection->observer[c][row] * projection->illuminant[column];
            }
        }
    }
    for (unsigned c = 0; c < 3; c++) {
        if (!isfinite(xyz[c]) || fabs(xyz[c]) > 128) {
            return 0;
        }
    }
    return extent;
}

/** Projects a terminal sparse-matrix LUT into an ordinary floating-point XYZ CLUT. */
static uint8_t *project_sparse_lut(Tag tag, unsigned equivalent,
    const FluorescenceProjection *projection, size_t *length)
{
    if (!tag.data || tag.size < 32 || memcmp(tag.data, "smet\0\0\0\0", 8) ||
        image_read_be16(tag.data + 10) != equivalent || image_read_be16(tag.data + 14)) {
        return NULL;
    }
    unsigned inputs = image_read_be16(tag.data + 8), encoding = image_read_be16(tag.data + 12);
    if (!inputs || inputs > 8 || encoding < 1 || encoding > 4) {
        return NULL;
    }
    size_t points = 1;
    for (unsigned i = 0; i < 16; i++) {
        unsigned grid = tag.data[16 + i];
        if (i < inputs) {
            if (grid < 2 || grid > MAX_SPECTRAL_GRID || points > 4913u / grid) {
                return NULL;
            }
            points *= grid;
        } else if (grid) {
            return NULL;
        }
    }
    *length = 28 + 12 * points;
    uint8_t *result = g_try_malloc0_n(1, *length);
    if (!result) {
        return NULL;
    }
    memcpy(result, "clut", 4);
    result[9] = (uint8_t)inputs;
    result[11] = 3;
    memcpy(result + 12, tag.data + 16, 16);
    size_t cursor = 32;
    for (size_t point = 0; point < points; point++) {
        double xyz[3];
        size_t extent = project_sparse_matrix(tag.data + cursor, tag.size - cursor, encoding,
            equivalent, projection, xyz);
        if (!extent) {
            g_free(result);
            return NULL;
        }
        cursor += extent;
        for (unsigned c = 0; c < 3; c++) {
            put_float(result + 28 + 12 * point + 4 * c, (float)xyz[c]);
        }
    }
    if (cursor != tag.size) {
        g_free(result);
        return NULL;
    }
    return result;
}

/** Keeps a bounded MPE prefix and replaces only a terminal sparse-matrix LUT. */
static uint8_t *sparse_mpe(Tag input, unsigned inputs, unsigned equivalent,
    const FluorescenceProjection *projection, size_t *length)
{
    if (!input.data || input.size < 56 || memcmp(input.data, "mpet\0\0\0\0", 8) ||
        image_read_be16(input.data + 8) != inputs || image_read_be16(input.data + 10) != equivalent) {
        return NULL;
    }
    unsigned count = image_read_be32(input.data + 12);
    if (!count || count > 32 || count > (input.size - 16) / 8) {
        return NULL;
    }
    Tag records[32];
    size_t bytes = 16 + 8 * count;
    unsigned channels = inputs;
    for (unsigned i = 0; i < count; i++) {
        size_t offset = image_read_be32(input.data + 16 + 8 * i), extent = image_read_be32(input.data + 20 + 8 * i);
        if (offset < 16 + 8 * count || offset % 4 || offset > input.size ||
            extent < 12 || extent > input.size - offset ||
            image_read_be16(input.data + offset + 8) != channels) {
            return NULL;
        }
        records[i] = (Tag){input.data + offset, extent};
        for (unsigned j = 0; j < i; j++) {
            Tag other = records[j];
            if (records[i].data < other.data + other.size && other.data < records[i].data + extent &&
                (other.data != records[i].data || other.size != extent)) {
                return NULL;
            }
        }
        channels = image_read_be16(records[i].data + 10);
        if (i + 1 < count) {
            if (!channels || channels > MAX_SPECTRAL_SAMPLES) {
                return NULL;
            }
            bytes += (extent + 3) & ~(size_t)3;
            if (bytes > MAX_PROFILE_SIZE - 236) {
                return NULL;
            }
        }
    }
    size_t projected_size;
    uint8_t *projected = project_sparse_lut(records[count - 1], equivalent, projection,
        &projected_size);
    if (!projected || channels != equivalent || projected_size > MAX_PROFILE_SIZE - 236 - bytes) {
        g_free(projected);
        return NULL;
    }
    bytes += projected_size;
    uint8_t *result = g_try_malloc0_n(1, bytes);
    if (!result) {
        g_free(projected);
        return NULL;
    }
    memcpy(result, "mpet", 4);
    image_write_be32(result + 8, (inputs << 16) | 3);
    image_write_be32(result + 12, count);
    size_t cursor = 16 + 8 * count;
    records[count - 1] = (Tag){projected, projected_size};
    for (unsigned i = 0; i < count; i++) {
        image_write_be32(result + 16 + 8 * i, (uint32_t)cursor);
        image_write_be32(result + 20 + 8 * i, (uint32_t)records[i].size);
        memcpy(result + cursor, records[i].data, records[i].size);
        cursor += (records[i].size + 3) & ~(size_t)3;
    }
    g_free(projected);
    *length = bytes;
    if (!image_hdr_icc_mpe_supported_device(result, bytes, inputs)) {
        g_free(result);
        return NULL;
    }
    return result;
}

/** Appends an explicit colorimetric connection matrix to a bounded colorimetric MPE. */
static uint8_t *colorimetric_mpe(Tag input, unsigned inputs, const double matrix[3][3],
    size_t *length)
{
    if (!image_hdr_icc_mpe_supported_device(input.data, input.size, inputs)) {
        return NULL;
    }
    unsigned count = image_read_be32(input.data + 12);
    if (count >= 32) {
        return NULL;
    }
    size_t bytes = 16 + 8 * (count + 1) + 60;
    for (unsigned i = 0; i < count; i++) {
        size_t offset = image_read_be32(input.data + 16 + 8 * i);
        size_t len = image_read_be32(input.data + 20 + 8 * i);
        const uint8_t *element = input.data + offset;
        if (memcmp(element, "matf", 4) && memcmp(element, "clut", 4) &&
            memcmp(element, "xclt", 4) && memcmp(element, "cvst", 4) &&
            memcmp(element, "calc", 4)) {
            return NULL;
        }
        bytes += (len + 3) & ~(size_t)3;
        if (bytes > MAX_PROFILE_SIZE - 236) {
            return NULL;
        }
    }
    uint8_t *result = g_try_malloc0_n(1, bytes);
    if (!result) {
        return NULL;
    }
    memcpy(result, input.data, 12);
    image_write_be32(result + 12, count + 1);
    size_t cursor = 16 + 8 * (count + 1);
    for (unsigned i = 0; i < count; i++) {
        size_t offset = image_read_be32(input.data + 16 + 8 * i);
        size_t len = image_read_be32(input.data + 20 + 8 * i);
        image_write_be32(result + 16 + 8 * i, (uint32_t)cursor);
        image_write_be32(result + 20 + 8 * i, (uint32_t)len);
        memcpy(result + cursor, input.data + offset, len);
        cursor += (len + 3) & ~(size_t)3;
    }
    image_write_be32(result + 16 + 8 * count, (uint32_t)cursor);
    image_write_be32(result + 20 + 8 * count, 60);
    memcpy(result + cursor, "matf\0\0\0\0\0\3\0\3", 12);
    for (unsigned c = 0; c < 3; c++) {
        for (unsigned j = 0; j < 3; j++) {
            put_float(result + cursor + 12 + 4 * (3 * c + j), (float)matrix[c][j]);
        }
    }
    *length = bytes;
    return result;
}

/** Constructs a private standard-PCS profile; never rewrites the source ICC bytes. */
uint8_t *image_hdr_icc_pcs_project(const uint8_t *profile, size_t size, size_t *result_size)
{
    if (!result_size || !image_hdr_icc_pcs_requires_projection(profile, size) ||
        memcmp(profile + 20, "XYZ ", 4) || memcmp(profile + 36, "acsp", 4)) {
        return NULL;
    }
    bool rgb = image_hdr_icc_device_is_rgb(profile + 16);
    unsigned inputs = image_hdr_icc_device_channels(profile + 16);
    if (!inputs || memcmp(profile + 12, rgb ? "mntr" : "scnr", 4)) {
        return NULL;
    }
    const uint8_t zeros[18] = {0};
    bool sparse = !memcmp(profile + 100, "sm", 2);
    bool fluorescence = sparse || !memcmp(profile + 100, "bs", 2);
    if (memcmp(profile + 116, zeros, 12) ||
        (!fluorescence && memcmp(profile + 110, zeros, 6))) {
        return NULL;
    }
    Tag cicp = find_tag(profile, size, "cicp"), lumi = find_tag(profile, size, "lumi");
    double adapt[3][3];
    if ((rgb ? cicp.size != 12 : cicp.data != NULL) || !lumi.data || lumi.size != 20 ||
        !connection(profile, size, adapt)) {
        return NULL;
    }
    size_t length = 0;
    uint8_t *mpe;
    Tag input = find_tag(profile, size, "D2B1");
    if (sparse) {
        unsigned equivalent = image_read_be16(profile + 102);
        FluorescenceProjection projection;
        if (!fluorescence_projection(profile, size, equivalent, true, adapt, &projection)) {
            return NULL;
        }
        mpe = sparse_mpe(input, inputs, equivalent, &projection, &length);
    } else if (image_read_be32(profile + 100)) {
        unsigned n = image_read_be16(profile + 102);
        double weights[3][MAX_SPECTRAL_SAMPLES];
        if (!spectral_weights(profile, size, n, adapt, weights)) {
            return NULL;
        }
        mpe = spectral_mpe(input, inputs, n, weights, &length);
    } else {
        Tag colorimetric = find_tag(profile, size, "A2B1");
        if (colorimetric.data) {
            input = colorimetric;
        }
        mpe = colorimetric_mpe(input, inputs, adapt, &length);
    }
    if (!mpe || length > MAX_PROFILE_SIZE - 236 ||
        !image_hdr_icc_mpe_supported_device(mpe, length, inputs)) {
        g_free(mpe);
        return NULL;
    }
    size_t header_size = rgb ? 236 : 212;
    *result_size = header_size + length;
    uint8_t *result = g_try_malloc0_n(1, *result_size);
    if (!result) {
        g_free(mpe);
        return NULL;
    }
    memcpy(result, profile, 128);
    image_write_be32(result, (uint32_t)*result_size);
    memset(result + 84, 0, 44);
    image_write_be32(result + 68, 0xf6d6);
    image_write_be32(result + 72, 0x10000);
    image_write_be32(result + 76, 0xd32d);
    unsigned first = rgb ? 0 : 1;
    unsigned count = 4 - first;
    image_write_be32(result + 128, count);
    const char *names[] = {"cicp", "wtpt", "lumi", "D2B1"};
    const size_t lengths[] = {12, 20, 20, length};
    uint8_t white[20] = {0};
    memcpy(white, "XYZ ", 4);
    memcpy(white + 8, result + 68, 12);
    const uint8_t *payloads[] = {cicp.data, white, lumi.data, mpe};
    size_t cursor = 132 + 12 * count;
    for (unsigned i = first; i < 4; i++) {
        if (i == 3) {
            cursor = header_size;
        }
        uint8_t *entry = result + 132 + 12 * (i - first);
        memcpy(entry, names[i], 4);
        image_write_be32(entry + 4, (uint32_t)cursor);
        image_write_be32(entry + 8, (uint32_t)lengths[i]);
        memcpy(result + cursor, payloads[i], lengths[i]);
        cursor += lengths[i];
    }
    g_free(mpe);
    return result;
}
