#include "hdr-icc-mpe.h"

#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PCS_MAGNITUDE 128.0
#define MAX_CURVE_ENTRIES 65536u
#define MAX_CALCULATOR_OPS 256u
#define MAX_CALCULATOR_STACK 256u
#define MAX_CALCULATOR_DEPTH 8u
#define MAX_CALCULATOR_ELEMENTS 16u
#define MAX_CALCULATOR_WORK 4096u
#define MAX_MPE_CHANNELS 128u
#define MAX_MPE_BYTES (16u * 1024u * 1024u)
#define MAX_CLUT_POINTS 274625u
#define MAX_CLUT_DIMENSIONS 8u


/** One immutable signature/value pair supplied by the application, not the OS. */
typedef struct {
    uint32_t signature;
    float value;
} EnvironmentValue;

/** Holds the complete configuration for the isolated worker's single request. */
typedef struct {
    unsigned count;
    EnvironmentValue values[32];
} CalculatorEnvironment;

static _Atomic(CalculatorEnvironment *) request_environment;

/** Parses a hexadecimal digit without depending on the process locale. */
static int hex_digit(char value)
{
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

/** Parses one bounded decimal without accessing the locale or floating-point environment. */
static bool parse_environment_value(const char **cursor, float *value)
{
    const char *text = *cursor;
    bool negative = *text == '-';
    if (negative || *text == '+') {
        text++;
    }
    unsigned digits = 0, whole = 0;
    while (*text >= '0' && *text <= '9') {
        if (++digits > 3) {
            return false;
        }
        whole = whole * 10 + (unsigned)(*text++ - '0');
    }
    if (!digits || whole > MAX_PCS_MAGNITUDE) {
        return false;
    }
    double fraction = 0, place = .1;
    if (*text == '.') {
        text++;
        digits = 0;
        while (*text >= '0' && *text <= '9') {
            if (++digits > 9) {
                return false;
            }
            fraction += (*text++ - '0') * place;
            place *= .1;
        }
        if (!digits) {
            return false;
        }
    }
    double magnitude = whole + fraction;
    if (magnitude > MAX_PCS_MAGNITUDE || (*text && *text != ';')) {
        return false;
    }
    *value = (float)(negative ? -magnitude : magnitude);
    *cursor = text;
    return true;
}

/** Installs one bounded, immutable environment for this worker process. */
bool image_hdr_icc_environment_configure(const char *specification)
{
    if (!specification || !*specification || strlen(specification) > 1024) {
        return false;
    }
    CalculatorEnvironment parsed = {0};
    const char *cursor = specification;
    while (*cursor) {
        if (parsed.count == 32) {
            return false;
        }
        uint32_t signature = 0;
        for (unsigned i = 0; i < 8; i++) {
            int digit = hex_digit(*cursor);
            if (digit < 0) {
                return false;
            }
            signature = (signature << 4) | (unsigned)digit;
            cursor++;
        }
        if (*cursor++ != '=' || !signature || signature == 0x74727565u ||
            signature == 0x6e646566u) {
            return false;
        }
        for (unsigned i = 0; i < parsed.count; i++) {
            if (parsed.values[i].signature == signature) {
                return false;
            }
        }
        EnvironmentValue *entry = &parsed.values[parsed.count++];
        entry->signature = signature;
        if (!parse_environment_value(&cursor, &entry->value)) {
            return false;
        }
        if (*cursor && !*++cursor) {
            return false;
        }
    }
    CalculatorEnvironment *configuration = malloc(sizeof(*configuration));
    if (!configuration) {
        return false;
    }
    *configuration = parsed;
    CalculatorEnvironment *expected = NULL;
    if (!atomic_compare_exchange_strong(&request_environment, &expected, configuration)) {
        free(configuration);
        return false;
    }
    // Configuration is intentionally retained for this single-request process.
    return true;
}

/** Resolves a calculator variable without consulting operating-system state. */
static bool environment_value(uint32_t signature, float *value, float *defined)
{
    *value = *defined = 0;
    if (signature == 0x74727565u) {
        *value = *defined = 1;
        return true;
    }
    if (signature == 0x6e646566u) {
        return true;
    }
    const CalculatorEnvironment *configuration = atomic_load(&request_environment);
    if (!configuration) {
        // Preserve the legacy fail-closed behavior for requests without a policy.
        return false;
    }
    for (unsigned i = 0; i < configuration->count; i++) {
        if (configuration->values[i].signature == signature) {
            *value = configuration->values[i].value;
            *defined = 1;
            break;
        }
    }
    // Under an explicit environment policy, unprovided signatures are undefined.
    return true;
}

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
    unsigned channels = read_u16(data + 8);
    size_t table_end = 12 + 8 * channels;
    if (!channels || channels > MAX_MPE_CHANNELS || channels != read_u16(data + 10) ||
        size < table_end) {
        return false;
    }
    for (unsigned i = 0; i < channels; i++) {
        size_t offset = read_u32(data + 12 + 8 * i);
        size_t length = read_u32(data + 16 + 8 * i);
        if (offset < table_end || offset % 4 || offset > size || length < 12 ||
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
    bool outputs[MAX_MPE_CHANNELS];
    uint64_t temporaries;
    unsigned work;
} CalculatorState;

/** References validated sub-elements and their maximum evaluation cost. */
typedef struct {
    const uint8_t *element[MAX_CALCULATOR_ELEMENTS];
    unsigned work[MAX_CALCULATOR_ELEMENTS];
    unsigned count;
    unsigned inputs;
    unsigned outputs;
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
    for (unsigned channel = 0; channel < MAX_MPE_CHANNELS; channel++) {
        result->outputs[channel] = result->outputs[channel] && other->outputs[channel];
    }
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
            bool input = !memcmp(op, "in  ", 4);
            unsigned channels = input ? elements->inputs : elements->outputs;
            if (first >= channels || length > channels - first) {
                return false;
            }
            if (input) {
                produce = length;
            } else {
                consume = length;
                for (unsigned channel = first; channel < first + length; channel++) {
                    state->outputs[channel] = true;
                }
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
            consume = read_u16(element + 8);
            produce = read_u16(element + 10);
        } else if (!memcmp(op, "env ", 4)) {
            float value, defined;
            if (!environment_value(read_u32(op + 4), &value, &defined)) {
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
    elements.inputs = read_u16(data + 8);
    elements.outputs = read_u16(data + 10);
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
        state.stack) {
        return false;
    }
    for (unsigned channel = 0; channel < elements.outputs; channel++) {
        if (!state.outputs[channel]) {
            return false;
        }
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
    // Both ICC.2 spectral CLUT elements include a 32-bit flags field before
    // the spectral range. The ordinary extended CLUT has no spectral range.
    size_t start = spectral ? 40 : 32;
    if (size < start || (spectral && read_u32(data + 12))) {
        return false;
    }
    unsigned encoding = spectral ? read_u16(data + start - 18) : read_u32(data + 12);
    const unsigned widths[] = {4, 2, 2, 1};
    if (encoding >= sizeof(widths) / sizeof(widths[0])) {
        return false;
    }
    unsigned inputs = read_u16(data + 8);
    if (inputs > MAX_CLUT_DIMENSIONS) {
        return false;
    }
    size_t points = 1;
    for (unsigned i = 0; i < 16; i++) {
        unsigned grid = data[start - 16 + i];
        if (i < inputs) {
            if (grid < 2 || grid > (spectral ? 17u : 65u) ||
                points > MAX_CLUT_POINTS / grid) {
                return false;
            }
            points *= grid;
        } else if (grid) {
            return false;
        }
    }
    unsigned channels = read_u16(data + 10);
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

/** Validates a finite bounded matrix, curve set, calculator or CLUT. */
static bool bounded_element(const uint8_t *element, size_t size, bool extended,
    unsigned depth, unsigned *budget, unsigned *work)
{
    if (!*budget || depth > MAX_CALCULATOR_DEPTH) {
        return false;
    }
    (*budget)--;
    *work = 1;
    if (size < 12 || read_u32(element + 4)) {
        return false;
    }
    unsigned inputs = read_u16(element + 8), outputs = read_u16(element + 10);
    if (!inputs || !outputs || inputs > MAX_MPE_CHANNELS || outputs > MAX_MPE_CHANNELS ||
        (!extended && (inputs != 3 || outputs != 3))) {
        return false;
    }
    if (!memcmp(element, "cvst", 4)) {
        *work += inputs > 3 ? inputs : 0;
        return curve_set(element, size, extended);
    }
    if (extended && !memcmp(element, "calc", 4)) {
        return calculator(element, size, depth, budget, work);
    }
    if (extended && (!memcmp(element, "xclt", 4) || !memcmp(element, "eclt", 4) ||
        !memcmp(element, "rclt", 4))) {
        bool spectral = memcmp(element, "xclt", 4) != 0;
        if ((spectral && (inputs != 3 || outputs != 3)) || inputs > MAX_CLUT_DIMENSIONS) {
            return false;
        }
        *work += inputs > 3 || outputs > 3 ? ((1u << inputs) * outputs + 15) / 16 : 0;
        return extended_clut(element, size, !memcmp(element, "eclt", 4),
            !memcmp(element, "rclt", 4));
    }
    size_t first;
    if (!memcmp(element, "matf", 4) && size == 12 + 4 * outputs * (inputs + 1)) {
        // Budget rectangular work in blocks of 256 multiply-adds.
        *work += inputs > 3 || outputs > 3 ? (inputs * outputs + 255) / 256 : 0;
        first = 12;
    } else if (!memcmp(element, "clut", 4) && size >= 28) {
        size_t points = 1;
        if (inputs > MAX_CLUT_DIMENSIONS) {
            return false;
        }
        for (unsigned i = 0; i < inputs; i++) {
            unsigned grid = element[12 + i];
            if (grid < 2 || grid > 65 || points > MAX_CLUT_POINTS / grid) {
                return false;
            }
            points *= grid;
        }
        for (unsigned i = 12 + inputs; i < 28; i++) {
            if (element[i]) {
                return false;
            }
        }
        if (size != 28 + 4 * outputs * points) {
            return false;
        }
        // Bound the worst-case multilinear interpolation cost as well as storage.
        *work += inputs > 3 || outputs > 3 ? ((1u << inputs) * outputs + 15) / 16 : 0;
        first = 28;
    } else {
        return false;
    }
    return finite_values(element + first, (size - first) / 4);
}

/** Validates the complete bounded MPE against an explicit device-to-XYZ contract. */
static bool supported(const uint8_t *data, size_t size, bool extended, unsigned inputs)
{
    if (!data || size < 24 || size > MAX_MPE_BYTES || memcmp(data, "mpet\0\0\0\0", 8) ||
        !inputs || inputs > MAX_MPE_CHANNELS || (!extended && inputs != 3) ||
        read_u16(data + 8) != inputs || read_u16(data + 10) != 3) {
        return false;
    }
    unsigned count = read_u32(data + 12);
    if (!count || count > 32 || count > (size - 16) / 8) {
        return false;
    }
    size_t table_end = 16 + 8 * count;
    unsigned budget = 128, total_work = 0, channels = inputs;
    for (unsigned i = 0; i < count; i++) {
        size_t offset = read_u32(data + 16 + 8 * i);
        size_t length = read_u32(data + 20 + 8 * i);
        unsigned work = 0;
        if (offset < table_end || offset % 4 || offset > size || length > size - offset ||
            length < 12 || read_u16(data + offset + 8) != channels ||
            !bounded_element(data + offset, length, extended, 0, &budget, &work) ||
            work > MAX_CALCULATOR_WORK - total_work) {
            return false;
        }
        total_work += work;
        channels = read_u16(data + offset + 10);
        for (unsigned j = 0; j < i; j++) {
            size_t other = read_u32(data + 16 + 8 * j);
            size_t other_length = read_u32(data + 20 + 8 * j);
            if (offset < other + other_length && other < offset + length &&
                (offset != other || length != other_length)) {
                return false;
            }
        }
    }
    return channels == 3;
}

/** Validates the original RGB-to-XYZ contract without accepting other source widths. */
bool image_hdr_icc_mpe_supported(const uint8_t *data, size_t size, bool extended)
{
    return supported(data, size, extended, 3);
}

/** Validates a bounded extended device-to-XYZ processing chain. */
bool image_hdr_icc_mpe_supported_device(const uint8_t *data, size_t size, unsigned inputs)
{
    return supported(data, size, true, inputs);
}

/** Writes a network-order integer in a private processing element. */
static void write_u32(uint8_t *target, uint32_t value)
{
    for (unsigned i = 0; i < 4; i++) {
        target[i] = (uint8_t)(value >> (24 - 8 * i));
    }
}

/** Appends a constant calculator instruction to the bounded output stream. */
static bool append_constant(uint8_t *target, unsigned *count, float value)
{
    if (*count == MAX_CALCULATOR_OPS) {
        return false;
    }
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    memcpy(target + 8 * *count, "data", 4);
    write_u32(target + 8 * *count + 4, bits);
    (*count)++;
    return true;
}

/** Expands validated environment operations and rewrites all branch extents. */
static bool bind_stream(const uint8_t *source, unsigned count, uint8_t *target,
    unsigned *written, unsigned depth)
{
    if (depth > MAX_CALCULATOR_DEPTH) {
        return false;
    }
    for (unsigned i = 0; i < count;) {
        const uint8_t *operation = source + 8 * i++;
        if (!memcmp(operation, "env ", 4)) {
            float value, defined;
            if (!environment_value(read_u32(operation + 4), &value, &defined) ||
                !append_constant(target, written, value) ||
                !append_constant(target, written, defined)) {
                return false;
            }
            continue;
        }
        if (*written == MAX_CALCULATOR_OPS) {
            return false;
        }
        unsigned position = (*written)++;
        memcpy(target + 8 * position, operation, 8);
        bool conditional = !memcmp(operation, "if  ", 4);
        if (!conditional && memcmp(operation, "sel ", 4)) {
            continue;
        }
        unsigned branch_sizes[MAX_CALCULATOR_OPS], branch_positions[MAX_CALCULATOR_OPS];
        unsigned branches = 0;
        if (conditional) {
            branch_positions[branches] = position;
            branch_sizes[branches++] = read_u32(operation + 4);
        }
        while (i < count && (conditional ? !memcmp(source + 8 * i, "else", 4) :
                !memcmp(source + 8 * i, "case", 4) || !memcmp(source + 8 * i, "dflt", 4))) {
            if (*written == MAX_CALCULATOR_OPS || branches == MAX_CALCULATOR_OPS) {
                return false;
            }
            const uint8_t *marker = source + 8 * i++;
            branch_positions[branches] = *written;
            branch_sizes[branches++] = read_u32(marker + 4);
            memcpy(target + 8 * (*written)++, marker, 8);
            if (conditional || !memcmp(marker, "dflt", 4)) {
                break;
            }
        }
        for (unsigned branch = 0; branch < branches; branch++) {
            unsigned before = *written;
            if (branch_sizes[branch] > count - i ||
                !bind_stream(source + 8 * i, branch_sizes[branch], target, written, depth + 1)) {
                return false;
            }
            i += branch_sizes[branch];
            write_u32(target + 8 * branch_positions[branch] + 4, *written - before);
        }
    }
    return true;
}

/** Rebuilds a validated function with its expanded instruction count. */
static uint8_t *bind_function(const uint8_t *source, size_t *length)
{
    uint8_t operations[8 * MAX_CALCULATOR_OPS];
    unsigned count = 0;
    if (!bind_stream(source + 12, read_u32(source + 8), operations, &count, 0)) {
        return NULL;
    }
    *length = 12 + 8 * count;
    uint8_t *result = malloc(*length);
    if (result) {
        memcpy(result, source, 8);
        write_u32(result + 8, count);
        memcpy(result + 12, operations, 8 * count);
    }
    return result;
}

/** Rebuilds a checked calculator or MPE directory with private, bound records. */
static uint8_t *bind_directory(const uint8_t *source, bool calculator, size_t *length)
{
    unsigned count = read_u32(source + 12) + (calculator ? 1 : 0);
    uint8_t *records[32] = {0};
    size_t sizes[32] = {0};
    size_t bytes = 16 + 8 * count;
    uint8_t *result = NULL;
    for (unsigned i = 0; i < count; i++) {
        const uint8_t *record = source + read_u32(source + 16 + 8 * i);
        size_t extent = read_u32(source + 20 + 8 * i);
        if (calculator && i == 0) {
            records[i] = bind_function(record, &sizes[i]);
        } else if (!memcmp(record, "calc", 4)) {
            records[i] = bind_directory(record, true, &sizes[i]);
        } else {
            sizes[i] = extent;
            records[i] = malloc(extent);
            if (records[i]) {
                memcpy(records[i], record, extent);
            }
        }
        if (!records[i] || sizes[i] > MAX_MPE_BYTES - bytes) {
            goto done;
        }
        bytes += i + 1 == count ? sizes[i] : (sizes[i] + 3) & ~(size_t)3;
        if (bytes > MAX_MPE_BYTES) {
            goto done;
        }
    }
    result = calloc(1, bytes);
    if (result) {
        memcpy(result, source, 16);
        size_t cursor = 16 + 8 * count;
        for (unsigned i = 0; i < count; i++) {
            write_u32(result + 16 + 8 * i, (uint32_t)cursor);
            write_u32(result + 20 + 8 * i, (uint32_t)sizes[i]);
            memcpy(result + cursor, records[i], sizes[i]);
            cursor += (sizes[i] + 3) & ~(size_t)3;
        }
        *length = bytes;
    }
done:
    for (unsigned i = 0; i < count; i++) {
        free(records[i]);
    }
    return result;
}

/** Binds environment constants without changing the declared device channel geometry. */
uint8_t *image_hdr_icc_mpe_bind_device(const uint8_t *data, size_t size, unsigned inputs,
    size_t *length)
{
    if (!length || !image_hdr_icc_mpe_supported_device(data, size, inputs)) {
        return NULL;
    }
    uint8_t *result = bind_directory(data, false, length);
    if (result && !image_hdr_icc_mpe_supported_device(result, *length, inputs)) {
        free(result);
        return NULL;
    }
    return result;
}

/** Binds the original RGB-to-XYZ request environment. */
uint8_t *image_hdr_icc_mpe_bind_environment(const uint8_t *data, size_t size, size_t *length)
{
    return image_hdr_icc_mpe_bind_device(data, size, 3, length);
}
