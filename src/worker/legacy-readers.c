#include "decode-private.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/** Bounded cursor for the legacy bitmap readers. */
typedef struct LegacyInput {
    /** Next unread byte. */
    const uint8_t *data;
    /** Remaining input length. */
    size_t size;
} LegacyInput;

/** Returns and consumes a checked byte span. */
static const uint8_t *
legacy_take(LegacyInput *input, size_t count)
{
    if (count > input->size) {
        return NULL;
    }
    const uint8_t *result = input->data;
    input->data += count;
    input->size -= count;
    return result;
}

/** Reads a big-endian integer of up to four bytes. */
static uint32_t
legacy_be(const uint8_t *data, unsigned int count)
{
    uint32_t value = 0;
    for (unsigned int index = 0; index < count; index++) {
        value = (value << 8) | data[index];
    }
    return value;
}

/** Skips whitespace and Netpbm comments, never used on binary raster bytes. */
static void
pnm_space(LegacyInput *input)
{
    while (input->size) {
        if (isspace(*input->data)) {
            legacy_take(input, 1);
        } else if (*input->data == '#') {
            while (input->size && *input->data != '\n' && *input->data != '\r') {
                legacy_take(input, 1);
            }
        } else {
            break;
        }
    }
}

/** Parses a bounded unsigned decimal token. */
static int
pnm_number(LegacyInput *input, uint32_t *value)
{
    pnm_space(input);
    if (!input->size || !isdigit(*input->data)) {
        return 0;
    }
    uint32_t number = 0;
    while (input->size && isdigit(*input->data)) {
        unsigned int digit = *legacy_take(input, 1) - '0';
        if (number > (UINT32_MAX - digit) / 10) {
            return 0;
        }
        number = number * 10 + digit;
    }
    if (input->size && !isspace(*input->data) && *input->data != '#') {
        return 0;
    }
    *value = number;
    return 1;
}

/** Recognizes the complete Netpbm magic token at a candidate image boundary. */
static int
pnm_magic(const uint8_t *data, size_t size)
{
    return size >= 3 && data[0] == 'P' && data[1] >= '1' && data[1] <= '7' &&
        isspace(data[2]);
}

/** Consumes the single binary raster delimiter, including a CRLF line ending. */
static int
pnm_raster_start(LegacyInput *input, uint64_t raster_size)
{
    if (input->size && *input->data == '#') {
        while (input->size && *input->data != '\r' && *input->data != '\n') {
            legacy_take(input, 1);
        }
    }
    if (!input->size || !isspace(*input->data)) {
        return 0;
    }
    if (*legacy_take(input, 1) == '\r' && input->size && *input->data == '\n' &&
        input->size != raster_size) {
        // A complete adjacent magic at the CR-only raster end disambiguates LF
        // as its first sample. Otherwise retain the existing CRLF preference.
        // PAM's initial magic has no known raster length yet.
        if (!raster_size || raster_size > input->size ||
            !pnm_magic(input->data + (size_t)raster_size, input->size - (size_t)raster_size)) {
            legacy_take(input, 1);
        }
    }
    return 1;
}

/** Returns the minimum bits needed to encode the declared maximum sample. */
static unsigned int
sample_depth(uint32_t maximum)
{
    unsigned int depth = 0;
    while (maximum) {
        depth++;
        maximum >>= 1;
    }
    return depth;
}

/** Stores one normalized straight RGBA tuple without reducing high precision. */
static void
store_sample(Image *image, size_t index, const uint32_t rgba[4], uint32_t maximum)
{
    uint32_t target = image->storage_depth == 16 ? 65535 : 255;
    for (unsigned int channel = 0; channel < 4; channel++) {
        uint32_t value = (uint32_t)(((uint64_t)rgba[channel] * target + maximum / 2) / maximum);
        if (image->storage_depth == 16) {
            ((uint16_t *)image->pixels)[index * 4 + channel] = (uint16_t)value;
        } else {
            image->pixels[index * 4 + channel] = (uint8_t)value;
        }
    }
}

/** Validates a packed monochrome raster, optionally expanding its bit order and polarity. */
static int
packed_mono(LegacyInput *input, Image *image, uint32_t width, uint32_t height,
            size_t stride, int low_bit_first, int one_is_white, int materialize)
{
    int status = check_raster_dimensions(width, height,
        image->format == FORMAT_XBM || image->format == FORMAT_WBMP ||
        (image->format == FORMAT_PBM && image->count == 1));
    if (status != 0) {
        return status;
    }
    if (stride < (width + 7U) / 8U || stride > input->size / height) {
        return STATUS_INVALID;
    }
    if (!materialize) {
        // Every possible packed bit is valid, including unused row padding.
        image->width = width;
        image->height = height;
        legacy_take(input, stride * height);
        return 0;
    }
    status = allocate_image(image, width, height, 1, 8, 0);
    if (status != 0) {
        return status;
    }
    for (uint32_t y = 0; y < height; y++) {
        const uint8_t *row = legacy_take(input, stride);
        for (uint32_t x = 0; x < width; x++) {
            unsigned int bit = (row[x / 8] >> (low_bit_first ? x % 8 : 7 - x % 8)) & 1;
            uint32_t value = bit == (unsigned int)one_is_white;
            uint32_t rgba[] = {value, value, value, 1};
            store_sample(image, (size_t)y * width + x, rgba, 1);
        }
    }
    return 0;
}

/** Reads one PAM header line, dropping comments and trailing whitespace. */
static int
pam_line(LegacyInput *input, char line[256])
{
    size_t length = 0;
    int comment = 0;
    while (input->size) {
        uint8_t byte = *legacy_take(input, 1);
        if (byte == '\n') {
            while (length && isspace((unsigned char)line[length - 1])) {
                length--;
            }
            line[length] = 0;
            return 1;
        }
        if (byte == '#') {
            comment = 1;
        }
        if (!comment) {
            if (!byte || length == 255) {
                return 0;
            }
            line[length++] = (char)byte;
        }
    }
    return 0;
}

/** Parses ordinary PAM visual tuples and required header fields exactly once. */
static int
pam_header(LegacyInput *input, uint32_t *width, uint32_t *height,
           uint32_t *maximum, uint32_t *channels, int *alpha)
{
    if (!pnm_raster_start(input, 0)) {
        return STATUS_INVALID;
    }
    char line[256], tuple[32] = {0};
    unsigned int fields = 0;
    int ended = 0;
    while (pam_line(input, line)) {
        char *key = line;
        while (isspace((unsigned char)*key)) {
            key++;
        }
        if (!*key) {
            continue;
        }
        char *value = key;
        while (*value && !isspace((unsigned char)*value)) {
            value++;
        }
        if (*value) {
            *value++ = 0;
            while (isspace((unsigned char)*value)) {
                value++;
            }
        }
        if (!strcmp(key, "ENDHDR") && !*value) {
            ended = 1;
            break;
        }
        if (!strcmp(key, "TUPLTYPE")) {
            if (fields & 16 || !*value || strlen(value) >= sizeof tuple) {
                return STATUS_UNSUPPORTED;
            }
            strcpy(tuple, value);
            fields |= 16;
            continue;
        }
        uint32_t *target;
        unsigned int flag;
        if (!strcmp(key, "WIDTH")) {
            target = width; flag = 1;
        } else if (!strcmp(key, "HEIGHT")) {
            target = height; flag = 2;
        } else if (!strcmp(key, "MAXVAL")) {
            target = maximum; flag = 4;
        } else if (!strcmp(key, "DEPTH")) {
            target = channels; flag = 8;
        } else {
            return STATUS_UNSUPPORTED;
        }
        LegacyInput number = {(const uint8_t *)value, strlen(value)};
        if (fields & flag || !pnm_number(&number, target) || number.size) {
            return STATUS_INVALID;
        }
        fields |= flag;
    }
    if (!ended || (fields & 15) != 15 || !*maximum || *maximum > 65535 || !*channels) {
        return STATUS_INVALID;
    }
    if (!tuple[0]) {
        // Untyped PAM tuples do not define a visual color model. Accept only ordinary layouts.
        if (*channels > 4) {
            return STATUS_UNSUPPORTED;
        }
        *alpha = *channels == 2 || *channels == 4;
        return 0;
    }
    unsigned int expected;
    if (!strcmp(tuple, "BLACKANDWHITE") || !strcmp(tuple, "BLACKANDWHITE_ALPHA")) {
        if (*maximum != 1) {
            return STATUS_INVALID;
        }
        expected = !strcmp(tuple, "BLACKANDWHITE") ? 1 : 2;
    } else if (!strcmp(tuple, "GRAYSCALE")) {
        expected = 1;
    } else if (!strcmp(tuple, "GRAYSCALE_ALPHA")) {
        expected = 2;
    } else if (!strcmp(tuple, "RGB")) {
        expected = 3;
    } else if (!strcmp(tuple, "RGB_ALPHA")) {
        expected = 4;
    } else {
        return STATUS_UNSUPPORTED;
    }
    if (*channels != expected) {
        return STATUS_INVALID;
    }
    *alpha = expected == 2 || expected == 4;
    return 0;
}

/** Validates one Netpbm raster, materializing pixels only for the requested presentation. */
static int
pnm_frame(LegacyInput *stream, Image *image, int materialize)
{
    const uint8_t *data = stream->data;
    size_t size = stream->size;
    if (!pnm_magic(data, size)) {
        return STATUS_INVALID;
    }
    unsigned int kind = data[1] - '0';
    LegacyInput input = {data + 2, size - 2};
    uint32_t width = 0, height = 0, maximum = 1, channels = 1;
    int alpha = 0;
    int plain = kind <= 3;
    int mono = kind == 1 || kind == 4;
    int status;
    if (kind == 7) {
        image->format = FORMAT_PAM;
        status = pam_header(&input, &width, &height, &maximum, &channels, &alpha);
        if (status != 0) {
            return status;
        }
    } else {
        image->format = mono ? FORMAT_PBM : kind == 2 || kind == 5 ? FORMAT_PGM : FORMAT_PPM;
        channels = image->format == FORMAT_PPM ? 3 : 1;
        if (!pnm_number(&input, &width) || !pnm_number(&input, &height) ||
            (!mono && !pnm_number(&input, &maximum)) || !maximum || maximum > 65535) {
            return STATUS_INVALID;
        }
        uint64_t raster_size = mono ? ((uint64_t)width + 7) / 8 * height :
            (uint64_t)width * height;
        if (!mono && raster_size <= UINT64_MAX / (channels * (maximum > 255 ? 2U : 1U))) {
            raster_size *= channels * (maximum > 255 ? 2U : 1U);
        }
        if (!plain && !pnm_raster_start(&input, raster_size)) {
            return STATUS_INVALID;
        }
    }
    if (kind == 4) {
        status = packed_mono(&input, image, width, height, (width + 7ULL) / 8, 0, 0, materialize);
        *stream = input;
        return status;
    }
    status = check_raster_dimensions(width, height,
        image->count == 1 && image->format != FORMAT_PPM);
    if (status != 0) {
        return status;
    }
    unsigned int depth = sample_depth(maximum);
    unsigned int bytes = maximum > 255 ? 2 : 1;
    size_t raster_size = (size_t)width * height * channels * bytes;
    if (!plain && raster_size > input.size) {
        return STATUS_INVALID;
    }
    if (materialize) {
        status = allocate_image(image, width, height, depth, bytes * 8, alpha);
        if (status != 0) {
            return status;
        }
    } else {
        // The existing raster geometry cap also bounds both 8- and 16-bit RGBA.
        // Retain dimensions for the post-raster collection limit check.
        image->width = width;
        image->height = height;
        if (!plain && (maximum == 255 || maximum == 65535)) {
            // All encoded sample values are legal at the full storage maximum.
            legacy_take(&input, raster_size);
            *stream = input;
            return 0;
        }
    }
    for (size_t index = 0; index < (size_t)width * height; index++) {
        uint32_t samples[4] = {0, 0, 0, maximum};
        for (unsigned int channel = 0; channel < channels; channel++) {
            if (plain && mono) {
                pnm_space(&input);
                const uint8_t *bit = legacy_take(&input, 1);
                if (!bit || (*bit != '0' && *bit != '1')) {
                    return STATUS_INVALID;
                }
                samples[channel] = *bit - '0';
            } else if (plain) {
                if (!pnm_number(&input, &samples[channel])) {
                    return STATUS_INVALID;
                }
            } else {
                samples[channel] = legacy_be(legacy_take(&input, bytes), bytes);
            }
            if (samples[channel] > maximum) {
                return STATUS_INVALID;
            }
        }
        if (!materialize) {
            continue;
        }
        if (mono) {
            samples[0] = 1 - samples[0];
        }
        if (channels <= 2) {
            samples[3] = alpha ? samples[1] : maximum;
            samples[2] = samples[1] = samples[0];
        }
        store_sample(image, index, samples, maximum);
    }
    *stream = input;
    return 0;
}

/** Selects an image from a bounded concatenated Netpbm stream. */
int
decode_pnm(const uint8_t *data, size_t size, Image *image)
{
    LegacyInput input = {data, size};
    uint32_t target = image->requested == DEFAULT_IMAGE ? 0 : image->requested;
    uint32_t count = 0;
    while (input.size) {
        if (count == MAX_IMAGES) {
            return STATUS_LIMIT;
        }
        // Only the first raster is a candidate for a larger single-image stream.
        Image frame = {.requested = image->requested, .count = count ? 2 : 1, .plays = 1};
        int status = pnm_frame(&input, &frame, count == target);
        if (!status) {
            pnm_space(&input);
            if (input.size && (uint64_t)frame.width * frame.height > MAX_PIXELS) {
                status = STATUS_LIMIT;
            }
        }
        if (!status && count == target) {
            *image = frame;
        } else {
            free(frame.pixels);
        }
        if (status) {
            return status;
        }
        count++;
    }
    return select_image(image, count, 0);
}

/** Reads a canonical, at most five-byte WBMP multibyte integer. */
static int
wbmp_number(LegacyInput *input, uint32_t *result)
{
    uint32_t value = 0;
    for (unsigned int index = 0; index < 5; index++) {
        const uint8_t *byte = legacy_take(input, 1);
        if (!byte || (!index && *byte == 0x80) || value > UINT32_MAX >> 7) {
            return 0;
        }
        value = (value << 7) | (*byte & 127);
        if (!(*byte & 128)) {
            *result = value;
            return 1;
        }
    }
    return 0;
}

/** Recognizes a complete type-zero WBMP before considering weaker TGA signatures. */
int
is_wbmp(const uint8_t *data, size_t size)
{
    if (size < 4 || data[0] || data[1]) {
        return 0;
    }
    LegacyInput input = {data + 2, size - 2};
    uint32_t width, height;
    return wbmp_number(&input, &width) && wbmp_number(&input, &height) && width && height &&
        ((uint64_t)width + 7) / 8 * height == input.size;
}

/** Decodes the standard type-zero wireless bitmap representation. */
int
decode_wbmp(const uint8_t *data, size_t size, Image *image)
{
    if (size < 2 || data[0] || data[1]) {
        return STATUS_UNSUPPORTED;
    }
    LegacyInput input = {data + 2, size - 2};
    uint32_t width, height;
    if (!wbmp_number(&input, &width) || !wbmp_number(&input, &height)) {
        return STATUS_INVALID;
    }
    int status = check_raster_dimensions(width, height, 1);
    if (status != 0) {
        return status;
    }
    size_t stride = (width + 7U) / 8;
    if (input.size != stride * height) {
        return STATUS_INVALID;
    }
    return packed_mono(&input, image, width, height, stride, 0, 1, 1);
}

/** Decodes Farbfeld big-endian straight RGBA16, including transparent RGB. */
int
decode_farbfeld(const uint8_t *data, size_t size, Image *image)
{
    if (size < 16) {
        return STATUS_INVALID;
    }
    uint32_t width = legacy_be(data + 8, 4), height = legacy_be(data + 12, 4);
    int status = check_dimensions(width, height);
    if (status != 0) {
        return status;
    }
    size_t count = (size_t)width * height * 4;
    if (size - 16 != count * 2) {
        return STATUS_INVALID;
    }
    status = allocate_image(image, width, height, 16, 16, 1);
    if (status == 0) {
        uint16_t *pixels = (uint16_t *)image->pixels;
        for (size_t index = 0; index < count; index++) {
            pixels[index] = (uint16_t)legacy_be(data + 16 + index * 2, 2);
        }
    }
    return status;
}

/** Reads a little-endian PCX header field. */
static unsigned int
pcx_word(const uint8_t *data)
{
    return data[0] | ((unsigned int)data[1] << 8);
}

/** Unpacks one complete PCX scanline, rejecting zero and overflowing runs. */
static int
pcx_row(LegacyInput *input, uint8_t *row, size_t length, int encoded)
{
    size_t offset = 0;
    while (offset < length) {
        const uint8_t *byte = legacy_take(input, 1);
        if (!byte) {
            return 0;
        }
        unsigned int count = 1;
        if (encoded && (*byte & 0xc0) == 0xc0) {
            count = *byte & 63;
            byte = legacy_take(input, 1);
        }
        if (!byte || !count || count > length - offset) {
            return 0;
        }
        memset(row + offset, *byte, count);
        offset += count;
    }
    return 1;
}

/** Decodes indexed, packed, planar and RGB PCX scanlines with embedded palettes. */
int
decode_pcx(const uint8_t *data, size_t size, Image *image)
{
    if (size < 128) {
        return STATUS_INVALID;
    }
    unsigned int version = data[1], encoding = data[2], bits = data[3], planes = data[65];
    if ((version != 0 && version != 2 && version != 3 && version != 4 && version != 5) ||
        encoding > 1 || (bits != 1 && bits != 2 && bits != 4 && bits != 8)) {
        return STATUS_UNSUPPORTED;
    }
    int rgb = bits == 8 && planes == 3;
    if (!planes || (!rgb && (planes > 4 || (bits * planes > 4 && !(bits == 8 && planes == 1))))) {
        return STATUS_UNSUPPORTED;
    }
    unsigned int xmin = pcx_word(data + 4), ymin = pcx_word(data + 6);
    unsigned int xmax = pcx_word(data + 8), ymax = pcx_word(data + 10);
    if (xmax < xmin || ymax < ymin) {
        return STATUS_INVALID;
    }
    uint32_t width = xmax - xmin + 1, height = ymax - ymin + 1;
    int status = check_raster_dimensions(width, height, 1);
    if (status != 0) {
        return status;
    }
    unsigned int stride = pcx_word(data + 66);
    if (stride < (width * bits + 7) / 8) {
        return STATUS_INVALID;
    }
    // Do not let gratuitous per-row padding create an unbounded expansion.
    size_t row_size = (size_t)stride * planes;
    uint64_t row_limit = (uint64_t)width * height * 4;
    if (row_limit < (uint64_t)MAX_PIXELS * 4) {
        row_limit = (uint64_t)MAX_PIXELS * 4;
    }
    if ((uint64_t)row_size * height > row_limit) {
        return STATUS_LIMIT;
    }
    const uint8_t *palette = data + 16;
    static const uint8_t ega[] = {
        0,0,0, 0,0,170, 0,170,0, 0,170,170, 170,0,0, 170,0,170, 170,85,0, 170,170,170,
        85,85,85, 85,85,255, 85,255,85, 85,255,255, 255,85,85, 255,85,255, 255,255,85, 255,255,255
    };
    static const uint8_t mono[] = {0,0,0, 255,255,255};
    if (bits == 1 && planes == 1) {
        // Versions without palette information use the historical monochrome default.
        // Equal entries in an explicit palette are valid colors, including black.
        if (version == 0 || version == 3) {
            palette = mono;
        }
    } else if (bits * planes <= 4 && (version == 0 || version == 3)) {
        palette = ega;
    }
    uint8_t cga[12];
    if (bits == 2 && planes == 1 && version <= 3) {
        // Early CGA writers encode two hardware register values, not four RGB triples.
        int registers = 1;
        for (unsigned int index = 0; index < 48; index++) {
            if (index != 0 && index != 3 && data[16 + index]) {
                registers = 0;
            }
        }
        if (registers) {
            unsigned int flags = data[19] >> 5;
            unsigned int colors[] = {data[16] >> 4, 2, 4, 6};
            if (flags & 4) {
                colors[1] = 3; colors[2] = 4; colors[3] = 7;
            } else if (flags & 2) {
                colors[1] = 3; colors[2] = 5; colors[3] = 7;
            }
            for (unsigned int index = 0; index < 4; index++) {
                unsigned int color = colors[index] + (index && (flags & 1) ? 8 : 0);
                memcpy(cga + index * 3, ega + color * 3, 3);
            }
            palette = cga;
        }
    }
    uint8_t *row_buffer = encoding ? malloc(row_size) : NULL;
    if (encoding && !row_buffer) {
        return STATUS_LIMIT;
    }
    status = allocate_image(image, width, height, rgb ? 8 : bits * planes, 8, 0);
    LegacyInput input = {data + 128, size - 128};
    for (uint32_t y = 0; status == 0 && y < height; y++) {
        // Raw planes already occupy a complete immutable input span.
        const uint8_t *row = encoding ? row_buffer : legacy_take(&input, row_size);
        if (!row || (encoding && !pcx_row(&input, row_buffer, row_size, encoding))) {
            status = STATUS_INVALID;
            break;
        }
        for (uint32_t x = 0; x < width; x++) {
            uint8_t *pixel = image->pixels + ((size_t)y * width + x) * 4;
            if (rgb) {
                pixel[0] = row[x]; pixel[1] = row[stride + x]; pixel[2] = row[2 * stride + x];
            } else {
                unsigned int index = 0;
                for (unsigned int plane = 0; plane < planes; plane++) {
                    unsigned int shift = 8 - bits - (x * bits % 8);
                    unsigned int value = (row[plane * stride + x * bits / 8] >> shift) & ((1U << bits) - 1);
                    index |= value << (plane * bits);
                }
                // Retain the index in the output allocation until the raster ends.
                // This avoids guessing where a possible palette trailer begins.
                pixel[0] = (uint8_t)index;
            }
            pixel[3] = 255;
        }
    }
    free(row_buffer);
    if (status != 0) {
        return status;
    }
    if (rgb) {
        return input.size ? STATUS_INVALID : 0;
    }
    int gray = 0;
    if (input.size == 769 && input.data[0] == 12) {
        // An exact marker and palette after the last complete row take precedence.
        palette = input.data + 1;
    } else if (input.size) {
        return STATUS_INVALID;
    } else if (bits == 8 && planes == 1) {
        if (pcx_word(data + 68) != 2) {
            return STATUS_INVALID;
        }
        gray = 1;
    }
    for (size_t index = 0; index < (size_t)width * height; index++) {
        uint8_t *pixel = image->pixels + index * 4;
        unsigned int color = pixel[0];
        if (gray) {
            pixel[1] = pixel[2] = pixel[0];
        } else {
            memcpy(pixel, palette + color * 3, 3);
        }
    }
    return 0;
}

/** Skips whitespace and C-style comments without evaluating source code. */
static int
c_space(LegacyInput *input)
{
    while (input->size) {
        if (isspace(*input->data)) {
            legacy_take(input, 1);
        } else if (input->size >= 2 && !memcmp(input->data, "/*", 2)) {
            legacy_take(input, 2);
            while (input->size >= 2 && memcmp(input->data, "*/", 2)) {
                legacy_take(input, 1);
            }
            if (!legacy_take(input, 2)) {
                return 0;
            }
        } else if (input->size >= 2 && !memcmp(input->data, "//", 2)) {
            while (input->size && *input->data != '\n') {
                legacy_take(input, 1);
            }
        } else {
            break;
        }
    }
    return 1;
}

/** Reads one limited C identifier, integer or punctuation token. */
static int
c_token(LegacyInput *input, char token[256])
{
    if (!c_space(input) || !input->size) {
        return 0;
    }
    size_t length = 0;
    if (isalnum(*input->data) || *input->data == '_') {
        while (input->size && (isalnum(*input->data) || *input->data == '_')) {
            if (length == 255) {
                return 0;
            }
            token[length++] = (char)*legacy_take(input, 1);
        }
    } else {
        token[length++] = (char)*legacy_take(input, 1);
    }
    token[length] = 0;
    return 1;
}

/** Parses an unsigned C integer literal, not an expression. */
static int
c_integer(const char *token, uint32_t *value)
{
    if (!isdigit((unsigned char)*token)) {
        return 0;
    }
    char *end;
    unsigned long long number = strtoull(token, &end, 0);
    if (*end || number > UINT32_MAX) {
        return 0;
    }
    *value = (uint32_t)number;
    return 1;
}

/** Matches a bitmap declaration name suffix and retains its common stem. */
static int
bitmap_name(const char *name, const char *suffix, char stem[256])
{
    size_t length = strlen(name), tail = strlen(suffix);
    if (length <= tail || strcmp(name + length - tail, suffix)) {
        return 0;
    }
    size_t prefix = length - tail;
    if (stem[0]) {
        return strlen(stem) == prefix && !memcmp(stem, name, prefix);
    }
    memcpy(stem, name, prefix);
    stem[prefix] = 0;
    return 1;
}

/** Decodes X11 byte and historical X10 word bitmap arrays without a C compiler. */
int
decode_xbm(const uint8_t *data, size_t size, Image *image)
{
    LegacyInput input = {data, size};
    char token[256], stem[256] = {0};
    uint32_t width = 0, height = 0;
    unsigned int fields = 0;
    int words = 0;
    int declaration = 0;
    uint32_t declared_count = 0;
    int has_count = 0;
    while (c_token(&input, token)) {
        if (!strcmp(token, "#")) {
            char name[256];
            uint32_t value;
            if (!c_token(&input, token) || strcmp(token, "define") || !c_token(&input, name) ||
                !c_token(&input, token)) {
                return STATUS_UNSUPPORTED;
            }
            if (bitmap_name(name, "_width", stem)) {
                if (fields & 1 || !c_integer(token, &value)) {
                    return STATUS_INVALID;
                }
                width = value;
                fields |= 1;
            } else if (bitmap_name(name, "_height", stem)) {
                if (fields & 2 || !c_integer(token, &value)) {
                    return STATUS_INVALID;
                }
                height = value;
                fields |= 2;
            } else if (!bitmap_name(name, "_x_hot", stem) && !bitmap_name(name, "_y_hot", stem)) {
                return STATUS_UNSUPPORTED;
            }
        } else if (!strcmp(token, "char") || !strcmp(token, "short")) {
            words = !strcmp(token, "short");
            if (!c_token(&input, token) || !bitmap_name(token, "_bits", stem) ||
                !c_token(&input, token) || strcmp(token, "[") || !c_token(&input, token)) {
                return STATUS_INVALID;
            }
            if (strcmp(token, "]")) {
                has_count = 1;
                if (!c_integer(token, &declared_count) || !c_token(&input, token) || strcmp(token, "]")) {
                    return STATUS_INVALID;
                }
            }
            if (!c_token(&input, token) || strcmp(token, "=") ||
                !c_token(&input, token) || strcmp(token, "{")) {
                return STATUS_INVALID;
            }
            declaration = 1;
            break;
        } else if (strcmp(token, "static") && strcmp(token, "const") &&
                   strcmp(token, "unsigned") && strcmp(token, "signed")) {
            return STATUS_UNSUPPORTED;
        }
    }
    if (!declaration || fields != 3) {
        return STATUS_INVALID;
    }
    int status = check_raster_dimensions(width, height, 1);
    if (status != 0) {
        return status;
    }
    size_t stride = words ? ((width + 15U) / 16U) * 2 : (width + 7U) / 8U;
    size_t count = stride * height;
    if (has_count && declared_count != count / (words ? 2U : 1U)) {
        return STATUS_INVALID;
    }
    uint8_t *bitmap = malloc(count);
    if (!bitmap) {
        return STATUS_LIMIT;
    }
    for (size_t offset = 0; offset < count; offset += words ? 2 : 1) {
        uint32_t value;
        if (!c_token(&input, token) || !c_integer(token, &value) || value > (words ? 65535U : 255U)) {
            status = STATUS_INVALID;
            goto done;
        }
        bitmap[offset] = (uint8_t)value;
        if (words) {
            bitmap[offset + 1] = (uint8_t)(value >> 8);
        }
        if (offset + (words ? 2 : 1) < count &&
            (!c_token(&input, token) || strcmp(token, ","))) {
            status = STATUS_INVALID;
            goto done;
        }
    }
    if (!c_token(&input, token) || (!strcmp(token, ",") && !c_token(&input, token)) ||
        strcmp(token, "}")) {
        status = STATUS_INVALID;
        goto done;
    }
    if (!c_space(&input)) {
        status = STATUS_INVALID;
        goto done;
    }
    if (input.size && *input.data == ';') {
        legacy_take(&input, 1);
    }
    if (!c_space(&input) || input.size) {
        status = STATUS_UNSUPPORTED;
        goto done;
    }
    LegacyInput raster = {bitmap, count};
    status = packed_mono(&raster, image, width, height, stride, 1, 1, 1);
done:
    free(bitmap);
    return status;
}

/** One X11 named color, independent of any host display or color database. */
typedef struct NamedColor {
    /** Lowercase, whitespace-free name. */
    const char *name;
    /** Eight-bit RGB value. */
    uint8_t rgb[3];
} NamedColor;

/** Frozen X.Org RGB name table. */
static const NamedColor named_colors[] = {
#include "x11-colors.inc"
};

/** Compares a normalized color name to a table entry. */
static int
compare_color_name(const void *key, const void *entry)
{
    return strcmp(key, ((const NamedColor *)entry)->name);
}

/** Converts one hexadecimal digit without locale-dependent parsing. */
static int
hex_digit(uint8_t byte)
{
    if (byte >= '0' && byte <= '9') {
        return byte - '0';
    }
    byte = (uint8_t)tolower(byte);
    return byte >= 'a' && byte <= 'f' ? byte - 'a' + 10 : -1;
}

/** Resolves XPM named and numeric RGB colors to 16-bit straight RGBA. */
static int
xpm_color(const char *text, uint16_t rgba[4], unsigned int *depth)
{
    rgba[3] = 65535;
    char name[256];
    size_t length = 0;
    for (const unsigned char *cursor = (const unsigned char *)text; *cursor; cursor++) {
        if (!isspace(*cursor)) {
            if (length == sizeof name - 1) {
                return STATUS_UNSUPPORTED;
            }
            name[length++] = (char)tolower(*cursor);
        }
    }
    name[length] = 0;
    if (!strcmp(name, "none")) {
        memset(rgba, 0, 4 * sizeof *rgba);
        return 0;
    }
    if (name[0] == '#' || !strncmp(name, "rgb:", 4)) {
        int hash = name[0] == '#';
        const char *cursor = name + (hash ? 1 : 4);
        if (hash && (length < 4 || length > 13 || (length - 1) % 3)) {
            return STATUS_INVALID;
        }
        for (unsigned int channel = 0; channel < 3; channel++) {
            unsigned int count = 0, value = 0;
            while (*cursor && (hash ? count < (length - 1) / 3 : *cursor != '/')) {
                int digit = hex_digit((uint8_t)*cursor++);
                if (digit < 0 || count == 4) {
                    return STATUS_INVALID;
                }
                value = value * 16 + (unsigned int)digit;
                count++;
            }
            if (!count || (!hash && channel < 2 && *cursor++ != '/')) {
                return STATUS_INVALID;
            }
            // XParseColor's # notation specifies high bits; rgb: scales its full range.
            rgba[channel] = hash ? (uint16_t)(value << (16 - count * 4)) :
                (uint16_t)((value * 65535U + ((1U << (count * 4)) - 1) / 2) /
                    ((1U << (count * 4)) - 1));
            if (hash && count == 2) {
                // Retain the conventional 8-bit color when the output is promoted.
                rgba[channel] = (uint16_t)(value * 257U);
            }
            if (count > 2) {
                *depth = 16;
            }
        }
        return *cursor ? STATUS_INVALID : 0;
    }
    const NamedColor *color = bsearch(name, named_colors, sizeof named_colors / sizeof named_colors[0],
        sizeof named_colors[0], compare_color_name);
    if (!color) {
        return STATUS_UNSUPPORTED;
    }
    for (unsigned int channel = 0; channel < 3; channel++) {
        rgba[channel] = (uint16_t)(color->rgb[channel] * 257U);
    }
    return 0;
}

/** Reads one XPM2 line or one escaped XPM3 string, preserving symbol whitespace. */
static int
xpm_line(LegacyInput *input, int plain, int separator, char *line, size_t capacity)
{
    if (plain) {
        while (input->size && *input->data == '!') {
            while (input->size && *input->data != '\n') {
                legacy_take(input, 1);
            }
            if (input->size) {
                legacy_take(input, 1);
            }
        }
    } else {
        if (!c_space(input)) {
            return 0;
        }
        if (separator && (!input->size || *legacy_take(input, 1) != ',')) {
            return 0;
        }
        if (!c_space(input) || !input->size || *legacy_take(input, 1) != '"') {
            return 0;
        }
    }
    size_t length = 0;
    int ended = 0;
    while (input->size) {
        uint8_t byte = *legacy_take(input, 1);
        if (byte == (plain ? '\n' : '"')) {
            ended = 1;
            break;
        }
        if (!plain && byte == '\\') {
            if (!input->size) {
                return 0;
            }
            byte = *legacy_take(input, 1);
            if (byte >= '0' && byte <= '7') {
                unsigned int value = byte - '0';
                for (unsigned int count = 1; count < 3 && input->size &&
                     *input->data >= '0' && *input->data <= '7'; count++) {
                    value = value * 8 + *legacy_take(input, 1) - '0';
                }
                if (value > 255) {
                    return 0;
                }
                byte = (uint8_t)value;
            } else if (byte == 'x') {
                unsigned int value = 0;
                unsigned int count = 0;
                while (input->size && hex_digit(*input->data) >= 0) {
                    if (value > 15) {
                        return 0;
                    }
                    value = value * 16 + (unsigned int)hex_digit(*legacy_take(input, 1));
                    count++;
                }
                if (!count) {
                    return 0;
                }
                byte = (uint8_t)value;
            } else if (byte != '\\' && byte != '"' && byte != '?') {
                return 0;
            }
        }
        if (!byte || (!plain && (byte == '\r' || byte == '\n')) || length + 1 >= capacity) {
            return 0;
        }
        line[length++] = (char)byte;
    }
    if (plain && length && line[length - 1] == '\r') {
        length--;
    }
    line[length] = 0;
    return ended || (plain && length);
}

/** One bounded XPM symbol and its resolved color. */
typedef struct XpmEntry {
    /** Fixed-width, zero-padded key for sorted lookup. */
    char symbol[32];
    /** Straight color at up to sixteen bits per channel. */
    uint16_t rgba[4];
} XpmEntry;

/** Sorts and searches symbol keys without hash collision amplification. */
static int
compare_symbol(const void *a, const void *b)
{
    return memcmp(((const XpmEntry *)a)->symbol, ((const XpmEntry *)b)->symbol, 32);
}

/** Selects the color visual first, then grayscale and monochrome alternatives. */
static int
xpm_palette_color(char *text, uint16_t rgba[4], unsigned int *depth)
{
    const char *keys[] = {"c", "g", "g4", "m", "s"};
    char *values[5] = {0};
    char *ends[5] = {0};
    int previous = -1;
    while (*text) {
        while (isspace((unsigned char)*text)) {
            text++;
        }
        if (!*text) {
            break;
        }
        char *start = text;
        while (*text && !isspace((unsigned char)*text)) {
            text++;
        }
        int key = -1;
        for (int index = 0; index < 5; index++) {
            if ((size_t)(text - start) == strlen(keys[index]) && !memcmp(start, keys[index], text - start)) {
                key = index;
                break;
            }
        }
        if (key >= 0) {
            if (values[key]) {
                return STATUS_INVALID;
            }
            if (previous >= 0) {
                ends[previous] = start;
            }
            while (isspace((unsigned char)*text)) {
                text++;
            }
            values[key] = text;
            previous = key;
        } else if (previous < 0) {
            return STATUS_INVALID;
        }
    }
    if (previous >= 0) {
        ends[previous] = text;
    }
    for (int index = 0; index < 4; index++) {
        if (values[index] && ends[index] && values[index] < ends[index]) {
            *ends[index] = 0;
            return xpm_color(values[index], rgba, depth);
        }
    }
    return STATUS_UNSUPPORTED;
}

/** Decodes ordinary XPM2 and XPM3 indexed images, including named colors and transparency. */
int
decode_xpm(const uint8_t *data, size_t size, Image *image)
{
    LegacyInput input = {data, size};
    while (input.size && isspace(*input.data)) {
        legacy_take(&input, 1);
    }
    int plain = input.size >= 6 && !memcmp(input.data, "! XPM2", 6);
    if (plain) {
        while (input.size && *input.data != '\n') {
            legacy_take(&input, 1);
        }
        if (!legacy_take(&input, 1)) {
            return STATUS_INVALID;
        }
    } else {
        char token[256];
        // Only the declaration prefix is skipped; no source expressions are executed.
        int found = 0;
        while (c_token(&input, token)) {
            if (!strcmp(token, "{")) {
                found = 1;
                break;
            }
            if (!strcmp(token, ";") || !strcmp(token, "\"")) {
                return STATUS_INVALID;
            }
        }
        if (!found) {
            return STATUS_INVALID;
        }
    }
    char header[256];
    uint32_t width, height, colors, cpp;
    if (!xpm_line(&input, plain, 0, header, sizeof header)) {
        return STATUS_INVALID;
    }
    LegacyInput fields = {(const uint8_t *)header, strlen(header)};
    if (!pnm_number(&fields, &width) || !pnm_number(&fields, &height) ||
        !pnm_number(&fields, &colors) || !pnm_number(&fields, &cpp) || !colors || !cpp) {
        return STATUS_INVALID;
    }
    pnm_space(&fields);
    if (fields.size && isdigit(*fields.data)) {
        uint32_t hotspot;
        if (!pnm_number(&fields, &hotspot) || !pnm_number(&fields, &hotspot)) {
            return STATUS_INVALID;
        }
        pnm_space(&fields);
    }
    int extensions = fields.size == 6 && !memcmp(fields.data, "XPMEXT", 6);
    if (fields.size && !extensions) {
        return STATUS_UNSUPPORTED;
    }
    int status = check_raster_dimensions(width, height, 1);
    if (status != 0) {
        return status;
    }
    if (cpp > 32 || colors > 65536) {
        return STATUS_LIMIT;
    }
    size_t row_length = (size_t)width * cpp;
    if ((uint64_t)row_length * height > input.size || (uint64_t)colors * (cpp + 2) > input.size) {
        return STATUS_INVALID;
    }
    // Plain XPM2 rows may include a carriage return before the line terminator.
    size_t capacity = row_length + 1 + (plain ? 1 : 0);
    if (capacity < 4096) {
        capacity = 4096;
    }
    char *line = malloc(capacity);
    XpmEntry *palette = calloc(colors, sizeof *palette);
    if (!line || !palette) {
        free(line);
        free(palette);
        return STATUS_LIMIT;
    }
    unsigned int depth = 8;
    int alpha = 0;
    for (uint32_t index = 0; index < colors; index++) {
        if (!xpm_line(&input, plain, 1, line, capacity) || strlen(line) <= cpp ||
            !isspace((unsigned char)line[cpp])) {
            status = STATUS_INVALID;
            goto done;
        }
        memcpy(palette[index].symbol, line, cpp);
        status = xpm_palette_color(line + cpp, palette[index].rgba, &depth);
        if (status != 0) {
            goto done;
        }
        alpha |= palette[index].rgba[3] == 0;
    }
    qsort(palette, colors, sizeof *palette, compare_symbol);
    for (uint32_t index = 1; index < colors; index++) {
        if (!compare_symbol(&palette[index - 1], &palette[index])) {
            status = STATUS_INVALID;
            goto done;
        }
    }
    status = allocate_image(image, width, height, depth, depth, alpha);
    if (status != 0) {
        goto done;
    }
    for (uint32_t y = 0; y < height; y++) {
        if (!xpm_line(&input, plain, 1, line, capacity) || strlen(line) != row_length) {
            status = STATUS_INVALID;
            goto done;
        }
        for (uint32_t x = 0; x < width; x++) {
            XpmEntry key = {0};
            memcpy(key.symbol, line + (size_t)x * cpp, cpp);
            const XpmEntry *entry = bsearch(&key, palette, colors, sizeof *palette, compare_symbol);
            if (!entry) {
                status = STATUS_INVALID;
                goto done;
            }
            size_t offset = ((size_t)y * width + x) * 4;
            for (unsigned int c = 0; c < 4; c++) {
                if (depth == 16) {
                    ((uint16_t *)image->pixels)[offset + c] = entry->rgba[c];
                } else {
                    image->pixels[offset + c] = (uint8_t)(entry->rgba[c] >> 8);
                }
            }
        }
    }
    if (extensions) {
        // Extensions are opaque viewing-irrelevant strings, never interpreted.
        do {
            if (!xpm_line(&input, plain, 1, line, capacity)) {
                status = STATUS_INVALID;
                goto done;
            }
        } while (strcmp(line, "XPMENDEXT"));
    }
    if (!plain) {
        if (!c_space(&input)) {
            status = STATUS_INVALID;
            goto done;
        }
        if (input.size && *input.data == ',') {
            legacy_take(&input, 1);
        }
        if (!c_space(&input) || !input.size || *legacy_take(&input, 1) != '}') {
            status = STATUS_INVALID;
            goto done;
        }
        if (!c_space(&input)) {
            status = STATUS_INVALID;
            goto done;
        }
        if (input.size && *input.data == ';') {
            legacy_take(&input, 1);
        }
        if (!c_space(&input)) {
            status = STATUS_INVALID;
            goto done;
        }
    } else {
        pnm_space(&input);
    }
    status = input.size ? STATUS_UNSUPPORTED : 0;
done:
    free(line);
    free(palette);
    return status;
}

/** Content-detects textual XPM/XBM without trusting a filename or running source. */
int
legacy_text_format(const uint8_t *data, size_t size)
{
    LegacyInput input = {data, size};
    while (input.size && isspace(*input.data)) {
        legacy_take(&input, 1);
    }
    if ((input.size >= 9 && !memcmp(input.data, "/* XPM */", 9)) ||
        (input.size >= 6 && !memcmp(input.data, "! XPM2", 6)) ||
        (input.size >= 10 && !memcmp(input.data, "/* XPM2 C", 9))) {
        return FORMAT_XPM;
    }
    if (c_space(&input) && input.size && *input.data == '#') {
        legacy_take(&input, 1);
        char token[256];
        if (c_token(&input, token) && !strcmp(token, "define")) {
            return FORMAT_XBM;
        }
    }
    return -1;
}
