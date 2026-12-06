#include "hdr-icc-mpe.h"

#include <math.h>
#include <string.h>

#define MAX_PCS_MAGNITUDE 128.0
#define MAX_CURVE_ENTRIES 65536u
#define MAX_CALCULATOR_OPS 256u
#define MAX_CALCULATOR_STACK 256u
#define MAX_CALCULATOR_DEPTH 8u
#define MAX_CALCULATOR_ELEMENTS 16u
#define MAX_CALCULATOR_WORK 4096u

/** Reads a big-endian 16-bit field. */
static unsigned read_u16(const uint8_t *data)
{
    return ((unsigned)data[0] << 8) | data[1];
}

/** Reads a big-endian 32-bit field. */
static uint32_t read_u32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
        ((uint32_t)data[2] << 8) | data[3];
}

/** Reads an IEEE binary32 field without alignment assumptions. */
static float read_float(const uint8_t *data)
{
    uint32_t bits = read_u32(data);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/** Rejects nonfinite and excessive coefficients before backend evaluation. */
static bool finite_values(const uint8_t *data, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        float value = read_float(data + 4 * i);
        if (!isfinite(value) || fabs(value) > MAX_PCS_MAGNITUDE) {
            return false;
        }
    }
    return true;
}

/** Validates a bounded sampled curve including its endpoint extension policy. */
static bool sampled_curve(const uint8_t *data, size_t size)
{
    if (size < 24 || read_u16(data + 20) > 1 || !finite_values(data + 12, 2) ||
        read_float(data + 12) >= read_float(data + 16)) {
        return false;
    }
    size_t count = read_u32(data + 8);
    unsigned encoding = read_u16(data + 22);
    const unsigned widths[] = {4, 2, 2, 1};
    if (encoding >= sizeof(widths) / sizeof(widths[0]) || count < 2 ||
        count > MAX_CURVE_ENTRIES || size != 24 + count * widths[encoding]) {
        return false;
    }
    if (encoding == 0) {
        return finite_values(data + 24, count);
    }
    if (encoding == 1) {
        for (size_t i = 0; i < count; i++) {
            unsigned value = read_u16(data + 24 + 2 * i) & 0x7fff;
            if (value > 0x5800) {
                return false;
            }
        }
    }
    return true;
}

/** Validates the sequential formula and sampled segments of an ICC curve. */
static bool segmented_curve(const uint8_t *data, size_t size, bool extended)
{
    if (size < 12 || read_u16(data + 10)) {
        return false;
    }
    unsigned count = read_u16(data + 8);
    if (!count || count > 64 || size < 12 + 4 * (count - 1) ||
        !finite_values(data + 12, count - 1)) {
        return false;
    }
    for (unsigned i = 1; i + 1 < count; i++) {
        if (read_float(data + 12 + 4 * i) <= read_float(data + 8 + 4 * i)) {
            return false;
        }
    }
    size_t offset = 12 + 4 * (count - 1);
    for (unsigned i = 0; i < count; i++) {
        if (size - offset < 12 || read_u32(data + offset + 4)) {
            return false;
        }
        const uint8_t *segment = data + offset;
        size_t entries;
        if (!memcmp(segment, "parf", 4)) {
            const unsigned parameters[] = {4, 5, 5, 5, 5, 6};
            unsigned type = read_u16(segment + 8);
            if (read_u16(segment + 10) || type >= (extended ? 6u : 3u)) {
                return false;
            }
            entries = parameters[type];
        } else if (!memcmp(segment, "samf", 4) && i && i + 1 < count) {
            entries = read_u32(segment + 8);
            if (!entries || entries > MAX_CURVE_ENTRIES) {
                return false;
            }
        } else {
            return false;
        }
        if (entries > (size - offset - 12) / 4 || !finite_values(segment + 12, entries)) {
            return false;
        }
        offset += 12 + 4 * entries;
    }
    return offset == size;
}

/** Checks independent channel curves, allowing exact shared storage only. */
static bool curve_set(const uint8_t *data, size_t size, bool extended)
{
    if (size < 36) {
        return false;
    }
    for (unsigned i = 0; i < 3; i++) {
        size_t offset = read_u32(data + 12 + 8 * i);
        size_t length = read_u32(data + 16 + 8 * i);
        if (offset < 36 || offset % 4 || offset > size || length < 12 ||
            length > size - offset || read_u32(data + offset + 4)) {
            return false;
        }
        const uint8_t *curve = data + offset;
        if (!memcmp(curve, "curf", 4)) {
            if (!segmented_curve(curve, length, extended)) {
                return false;
            }
        } else if (!extended || memcmp(curve, "sngf", 4) || !sampled_curve(curve, length)) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            size_t other = read_u32(data + 12 + 8 * j);
            size_t other_size = read_u32(data + 16 + 8 * j);
            if (offset < other + other_size && other < offset + length &&
                (offset != other || length != other_size)) {
                return false;
            }
        }
    }
    return true;
}

/** Checks membership in a fixed list of four-byte calculator instructions. */
static bool operation_in(const uint8_t *operation, const char *list, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (!memcmp(operation, list + 4 * i, 4)) {
            return true;
        }
    }
    return false;
}

/** Tracks definite assignments and stack height on every possible execution path. */
typedef struct {
    unsigned stack;
    unsigned outputs;
    uint64_t temporaries;
    unsigned work;
} CalculatorState;

/** References validated sub-elements and their maximum evaluation cost. */
typedef struct {
    const uint8_t *element[MAX_CALCULATOR_ELEMENTS];
    unsigned work[MAX_CALCULATOR_ELEMENTS];
    unsigned count;
} CalculatorElements;

/** Validates a supported processing element, including bounded nested calculators. */
static bool bounded_element(const uint8_t *element, size_t size, bool extended,
    unsigned depth, unsigned *budget, unsigned *work);

/** Joins alternative branches without assuming assignments made on only one path. */
static bool merge_state(CalculatorState *result, const CalculatorState *other)
{
    if (result->stack != other->stack) {
        return false;
    }
    result->outputs &= other->outputs;
    result->temporaries &= other->temporaries;
    if (other->work > result->work) {
        result->work = other->work;
    }
    return true;
}

/** Proves all conditional paths, stack effects, channel access and invocation costs. */
static bool calculator_stream(const uint8_t *ops, unsigned count, unsigned depth,
    const CalculatorElements *elements, CalculatorState *state)
{
    if (depth > MAX_CALCULATOR_DEPTH || count > MAX_CALCULATOR_OPS) {
        return false;
    }
    for (unsigned i = 0; i < count;) {
        const uint8_t *op = ops + 8 * i++;
        unsigned first = read_u16(op + 4), length = read_u16(op + 6) + 1;
        unsigned consume = 0, produce = 0;
        if (++state->work > MAX_CALCULATOR_WORK) {
            return false;
        }
        if (!memcmp(op, "if  ", 4) || !memcmp(op, "sel ", 4)) {
            if (!state->stack) {
                return false;
            }
            state->stack--;
            unsigned sizes[MAX_CALCULATOR_OPS];
            unsigned branches = 0;
            bool has_default = false;
            if (!memcmp(op, "if  ", 4)) {
                sizes[branches++] = read_u32(op + 4);
                if (i < count && !memcmp(ops + 8 * i, "else", 4)) {
                    sizes[branches++] = read_u32(ops + 8 * i + 4);
                    i++;
                    has_default = true;
                }
            } else {
                if (read_u32(op + 4)) {
                    return false;
                }
                while (i < count && !memcmp(ops + 8 * i, "case", 4)) {
                    sizes[branches++] = read_u32(ops + 8 * i + 4);
                    i++;
                }
                if (!branches) {
                    return false;
                }
                if (i < count && !memcmp(ops + 8 * i, "dflt", 4)) {
                    sizes[branches++] = read_u32(ops + 8 * i + 4);
                    i++;
                    has_default = true;
                }
            }
            CalculatorState initial = *state, merged = initial;
            for (unsigned branch = 0; branch < branches; branch++) {
                if (sizes[branch] > count - i) {
                    return false;
                }
                CalculatorState next = initial;
                if (!calculator_stream(ops + 8 * i, sizes[branch], depth + 1, elements,
                        &next)) {
                    return false;
                }
                i += sizes[branch];
                if (!branch && has_default) {
                    merged = next;
                } else if (!merge_state(&merged, &next)) {
                    return false;
                }
            }
            *state = merged;
            continue;
        }
        if (!memcmp(op, "data", 4)) {
            if (!finite_values(op + 4, 1)) {
                return false;
            }
            produce = 1;
        } else if (!memcmp(op, "in  ", 4) || !memcmp(op, "out ", 4)) {
            if (first >= 3 || length > 3 - first) {
                return false;
            }
            if (!memcmp(op, "in  ", 4)) {
                produce = length;
            } else {
                consume = length;
                state->outputs |= ((1u << length) - 1) << first;
            }
        } else if (operation_in(op, "tgettputtsav", 3)) {
            if (first >= 64 || length > 64 - first) {
                return false;
            }
            uint64_t mask = (UINT64_MAX >> (64 - length)) << first;
            if (!memcmp(op, "tget", 4)) {
                if ((state->temporaries & mask) != mask) {
                    return false;
                }
                produce = length;
            } else {
                state->temporaries |= mask;
                consume = length;
                produce = !memcmp(op, "tsav", 4) ? length : 0;
            }
        } else if (operation_in(op, "curvmtx clutcalcelem", 5)) {
            if (length != 1 || first >= elements->count) {
                return false;
            }
            const uint8_t *element = elements->element[first];
            if ((!memcmp(op, "curv", 4) && memcmp(element, "cvst", 4)) ||
                (!memcmp(op, "mtx ", 4) && memcmp(element, "matf", 4)) ||
                (!memcmp(op, "clut", 4) && memcmp(element, "clut", 4) &&
                    memcmp(element, "xclt", 4)) ||
                (!memcmp(op, "calc", 4) && memcmp(element, "calc", 4)) ||
                elements->work[first] > MAX_CALCULATOR_WORK - state->work) {
                return false;
            }
            state->work += elements->work[first];
            consume = produce = 3;
        } else if (!memcmp(op, "env ", 4)) {
            // Only the two standardized deterministic environment sentinels.
            if (memcmp(op + 4, "true", 4) && memcmp(op + 4, "ndef", 4)) {
                return false;
            }
            produce = 2;
        } else if (operation_in(op, "copyrotlrotrposdflippop ", 6)) {
            if (first >= MAX_CALCULATOR_STACK || length > MAX_CALCULATOR_STACK) {
                return false;
            }
            consume = first + 1;
            if (!memcmp(op, "copy", 4)) {
                produce = consume * (length + 1);
            } else if (!memcmp(op, "posd", 4)) {
                produce = consume + length;
            } else if (!memcmp(op, "flip", 4) || !memcmp(op, "pop ", 4)) {
                if (length != 1) {
                    return false;
                }
                if (!memcmp(op, "flip", 4)) {
                    consume++;
                    produce = consume;
                }
            } else {
                produce = consume;
            }
        } else {
            if (length != 1 || first >= 32) {
                return false;
            }
            produce = first + 1;
            if (operation_in(op, "add sub mul div pow ", 5)) {
                consume = 2 * produce;
            } else if (operation_in(op, "gamasaddssubsmulsdiv", 5)) {
                consume = produce + 1;
            } else if (operation_in(op, "sq  sqrtcb  cbrtabs ", 5)) {
                consume = produce;
            } else {
                return false;
            }
        }
        if (consume > state->stack ||
            produce > MAX_CALCULATOR_STACK - (state->stack - consume)) {
            return false;
        }
        state->stack = state->stack - consume + produce;
    }
    return true;
}

/** Checks a calculator's bounded, non-overlapping function and sub-element directory. */
static bool calculator(const uint8_t *data, size_t size, unsigned depth, unsigned *budget,
    unsigned *work)
{
    if (size < 36 || depth > MAX_CALCULATOR_DEPTH) {
        return false;
    }
    CalculatorElements elements = {0};
    elements.count = read_u32(data + 12);
    if (elements.count > MAX_CALCULATOR_ELEMENTS || elements.count > (size - 24) / 8) {
        return false;
    }
    size_t table_end = 24 + 8 * elements.count;
    size_t offsets[MAX_CALCULATOR_ELEMENTS + 1], lengths[MAX_CALCULATOR_ELEMENTS + 1];
    for (unsigned i = 0; i <= elements.count; i++) {
        size_t offset = read_u32(data + 16 + 8 * i);
        size_t length = read_u32(data + 20 + 8 * i);
        if (offset < table_end || offset % 4 || offset > size || length < 12 ||
            length > size - offset) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            if (offset < offsets[j] + lengths[j] && offsets[j] < offset + length) {
                return false;
            }
        }
        offsets[i] = offset;
        lengths[i] = length;
        if (i) {
            elements.element[i - 1] = data + offset;
            if (!bounded_element(data + offset, length, true, depth + 1, budget,
                    &elements.work[i - 1])) {
                return false;
            }
        }
    }
    // No unvalidated extension data or gaps are passed to the CMM.
    size_t cursor = table_end;
    for (unsigned i = 0; i <= elements.count; i++) {
        unsigned index = 0;
        while (index <= elements.count && offsets[index] != cursor) {
            index++;
        }
        if (index > elements.count) {
            return false;
        }
        cursor += lengths[index];
        if (cursor < size) {
            while (cursor % 4 && cursor < size) {
                if (data[cursor++]) {
                    return false;
                }
            }
        }
    }
    const uint8_t *function = data + offsets[0];
    unsigned count = read_u32(function + 8);
    if (cursor != size || memcmp(function, "func\0\0\0\0", 8) || !count ||
        count > MAX_CALCULATOR_OPS || lengths[0] != 12 + 8 * count) {
        return false;
    }
    CalculatorState state = {0};
    if (!calculator_stream(function + 12, count, depth, &elements, &state) ||
        state.stack || state.outputs != 7) {
        return false;
    }
    *work = state.work;
    return true;
}

/** Decodes the four standardized sampled-value storage encodings. */
static double encoded_value(const uint8_t *data, unsigned encoding)
{
    if (encoding == 0) {
        return read_float(data);
    }
    if (encoding == 1) {
        unsigned bits = read_u16(data), exponent = (bits >> 10) & 31;
        unsigned mantissa = bits & 1023;
        double value = exponent == 31 ? NAN : exponent == 0 ?
            ldexp((double)mantissa, -24) : ldexp(1.0 + mantissa / 1024.0, (int)exponent - 15);
        return bits & 0x8000 ? -value : value;
    }
    return encoding == 2 ? read_u16(data) / 65535.0 : data[0] / 255.0;
}

/** Validates extended or spectral CLUT storage before the upstream CMM integrates it. */
static bool extended_clut(const uint8_t *data, size_t size, bool emission, bool reflectance)
{
    bool spectral = emission || reflectance;
    size_t start = emission ? 36 : reflectance ? 40 : 32;
    if (size < start || (reflectance && read_u32(data + 12))) {
        return false;
    }
    unsigned encoding = spectral ? read_u16(data + start - 18) : read_u32(data + 12);
    const unsigned widths[] = {4, 2, 2, 1};
    if (encoding >= sizeof(widths) / sizeof(widths[0])) {
        return false;
    }
    size_t points = 1;
    for (unsigned i = 0; i < 16; i++) {
        unsigned grid = data[start - 16 + i];
        if (i < 3) {
            if (grid < 2 || grid > (spectral ? 17u : 65u)) {
                return false;
            }
            points *= grid;
        } else if (grid) {
            return false;
        }
    }
    unsigned channels = 3;
    if (spectral) {
        const uint8_t *range = data + start - 24;
        double first = encoded_value(range, 1), last = encoded_value(range + 2, 1);
        channels = read_u16(range + 4);
        if (!isfinite(first) || !isfinite(last) || first < 360 || first > 400 ||
            last < 700 || last > 830 || channels < 31 || channels > 128) {
            return false;
        }
        points++; // Reference white spectrum follows the grid.
    }
    size_t count = points * channels;
    if (size - start != count * widths[encoding]) {
        return false;
    }
    double white = 0;
    for (size_t i = 0; i < count; i++) {
        double value = encoded_value(data + start + i * widths[encoding], encoding);
        if (!isfinite(value) || fabs(value) > MAX_PCS_MAGNITUDE || (spectral && value < 0)) {
            return false;
        }
        if (spectral && i >= count - channels && i - (count - channels) >= channels / 3 &&
            i - (count - channels) <= 2 * channels / 3) {
            white += value;
        }
    }
    return !spectral || white > 0.001;
}

/** Validates a packed finite matrix or three-dimensional floating-point CLUT. */
static bool bounded_element(const uint8_t *element, size_t size, bool extended,
    unsigned depth, unsigned *budget, unsigned *work)
{
    if (!*budget || depth > MAX_CALCULATOR_DEPTH) {
        return false;
    }
    (*budget)--;
    *work = 1;
    if (size < 12 || memcmp(element + 4, "\0\0\0\0\0\3\0\3", 8)) {
        return false;
    }
    if (!memcmp(element, "cvst", 4)) {
        return curve_set(element, size, extended);
    }
    if (extended && !memcmp(element, "calc", 4)) {
        return calculator(element, size, depth, budget, work);
    }
    if (extended && (!memcmp(element, "xclt", 4) || !memcmp(element, "eclt", 4) ||
        !memcmp(element, "rclt", 4))) {
        return extended_clut(element, size, !memcmp(element, "eclt", 4),
            !memcmp(element, "rclt", 4));
    }
    size_t first;
    if (!memcmp(element, "matf", 4) && size == 60) {
        first = 12;
    } else if (!memcmp(element, "clut", 4) && size >= 28) {
        size_t points = 1;
        for (unsigned i = 0; i < 3; i++) {
            unsigned grid = element[12 + i];
            if (grid < 2 || grid > 65) {
                return false;
            }
            points *= grid;
        }
        for (unsigned i = 15; i < 28; i++) {
            if (element[i]) {
                return false;
            }
        }
        if (size != 28 + 12 * points) {
            return false;
        }
        first = 28;
    } else {
        return false;
    }
    return finite_values(element + first, (size - first) / 4);
}

/** Validates an entire bounded MPE directory and its supported elements. */
bool image_hdr_icc_mpe_supported(const uint8_t *data, size_t size, bool extended)
{
    if (!data || size < 24 || memcmp(data, "mpet\0\0\0\0", 8) ||
        memcmp(data + 8, "\0\3\0\3", 4)) {
        return false;
    }
    unsigned count = read_u32(data + 12);
    if (!count || count > 32 || count > (size - 16) / 8) {
        return false;
    }
    size_t table_end = 16 + 8 * count;
    unsigned budget = 128, total_work = 0;
    for (unsigned i = 0; i < count; i++) {
        size_t offset = read_u32(data + 16 + 8 * i);
        size_t length = read_u32(data + 20 + 8 * i);
        unsigned work = 0;
        if (offset < table_end || offset % 4 || offset > size || length > size - offset ||
            !bounded_element(data + offset, length, extended, 0, &budget, &work) ||
            work > MAX_CALCULATOR_WORK - total_work) {
            return false;
        }
        total_work += work;
        for (unsigned j = 0; j < i; j++) {
            size_t other = read_u32(data + 16 + 8 * j);
            size_t other_length = read_u32(data + 20 + 8 * j);
            if (offset < other + other_length && other < offset + length &&
                (offset != other || length != other_length)) {
                return false;
            }
        }
    }
    return true;
}

