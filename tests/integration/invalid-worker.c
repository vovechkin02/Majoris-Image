#include <fcntl.h>
#include <ifaddrs.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <unistd.h>

/** Requires an exact soft and hard sandbox limit. */
static int
check_limit(int resource, rlim_t expected)
{
    struct rlimit limits;
    return getrlimit(resource, &limits) == 0 &&
        limits.rlim_cur == expected && limits.rlim_max == expected;
}

/**
 * check_isolation:
 *
 * Confirms the launcher hides host configuration, procfs and HOME.
 *
 * Returns: One if the expected isolation is present, zero otherwise.
 */
static int
check_isolation(void)
{
    FILE *host_config = fopen("/etc/passwd", "r");
    if (host_config != NULL) {
        fclose(host_config);
        return 0;
    }
    FILE *proc_status = fopen("/proc/self/status", "r");
    if (proc_status != NULL) {
        fclose(proc_status);
        return 0;
    }
    const char *hidden_environment[] = {"HOME", "DISPLAY", "WAYLAND_DISPLAY",
        "DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR", "LD_PRELOAD"};
    for (size_t index = 0; index < sizeof hidden_environment / sizeof hidden_environment[0];
         index++) {
        if (getenv(hidden_environment[index])) {
            return 0;
        }
    }
    // Permissions alone cannot establish that the underlying root mount is read-only.
    struct statvfs root;
    if (statvfs("/", &root) != 0 || !(root.f_flag & ST_RDONLY)) {
        return 0;
    }
    int writable = open("/majoris-isolation-probe", O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (writable >= 0) {
        close(writable);
        unlink("/majoris-isolation-probe");
        return 0;
    }
    // A separate network namespace may contain loopback, but no host interfaces.
    struct ifaddrs *interfaces = NULL;
    if (getifaddrs(&interfaces) != 0) {
        return 0;
    }
    int isolated = 1;
    for (struct ifaddrs *entry = interfaces; entry; entry = entry->ifa_next) {
        if (strcmp(entry->ifa_name, "lo")) {
            isolated = 0;
        }
    }
    freeifaddrs(interfaces);
    return isolated && prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1 &&
        check_limit(RLIMIT_AS, 768UL * 1024 * 1024) && check_limit(RLIMIT_CPU, 5) &&
        check_limit(RLIMIT_CORE, 0) && check_limit(RLIMIT_FSIZE, 0) &&
        check_limit(RLIMIT_NOFILE, 64) && check_limit(RLIMIT_NPROC, 1);
}

/**
 * write_color_header:
 * @width: Fake image width.
 * @height: Fake image height.
 * @alpha: Fake source alpha flag.
 * @format: Fake content format identifier.
 * @depth: Fake source sample depth.
 * @storage_depth: Fake RGBA channel storage depth.
 * @hdr: Fake HDR flag.
 * @primaries: Fake RGB primaries.
 * @transfer: Fake transfer function.
 * @length: Number of header bytes to emit.
 *
 * Writes the private little-endian protocol fields, optionally truncated.
 *
 * Returns: One on success, zero on output failure.
 */
static int
write_color_header(uint32_t width, uint32_t height, uint32_t alpha, uint32_t format,
             uint32_t depth, uint32_t storage_depth, uint32_t hdr, uint32_t primaries,
             uint32_t transfer, size_t length)
{
    const uint32_t values[] = {width, height, alpha, format, depth, storage_depth, hdr, primaries, transfer};
    unsigned char header[76] = {0};
    for (size_t index = 0; index < 9; index++) {
        for (size_t byte = 0; byte < 4; byte++) {
            header[index * 4 + byte] = (unsigned char)(values[index] >> (byte * 8));
        }
    }
    header[60] = 1;
    header[72] = 1;
    return fwrite(header, 1, length, stdout) == length;
}

/** Writes the ordinary SDR header used by the existing malformed response cases. */
static int
write_header(uint32_t width, uint32_t height, uint32_t alpha, uint32_t format,
             uint32_t depth, uint32_t storage_depth, size_t length)
{
    return write_color_header(width, height, alpha, format, depth, storage_depth, 0, 1, 13, length);
}

/** Emits a large trailing response after a small valid payload to test early rejection. */
static int
write_oversized_response(void)
{
    const unsigned char block[65536] = {0};
    if (!write_header(1, 1, 0, 0, 8, 8, 76)) {
        return 0;
    }
    // Emit an opaque declared pixel before the trailing bytes.
    if (fwrite("\xff\xff\xff\xff", 1, 4, stdout) != 4) {
        return 0;
    }
    for (size_t index = 0; index < 4096; index++) {
        if (fwrite(block, 1, sizeof block, stdout) != sizeof block) {
            return 0;
        }
    }
    return fputc(0, stdout) != EOF;
}

/** Emits a native-endian float pixel with one intentionally invalid sample. */
static int
write_invalid_float(uint32_t channel, uint32_t bits, uint32_t alpha)
{
    uint32_t samples[] = {0x3f000000, 0x40000000, 0xbf000000, 0x3f800000};
    samples[channel] = bits;
    return write_color_header(1, 1, alpha, 12, 32, 32, 1, 1, 8, 76) &&
        fwrite(samples, 1, sizeof samples, stdout) == sizeof samples;
}

/** Streams a float image, optionally corrupting only the final pixel. */
static int
write_chunked_float(uint32_t width, uint32_t height, int invalid)
{
    const uint32_t valid[] = {0x3f800000, 0x3f800000, 0x3f800000, 0x3f800000};
    const uint32_t peak[] = {0x40800000, 0x40800000, 0x40800000, 0x3f800000};
    const uint32_t bad[] = {0x7fc00000, 0x3f000000, 0x3f000000, 0x3f800000};
    if (!write_color_header(width, height, 0, 14, 32, 32, 1, 1, 8, 76)) {
        return 0;
    }
    size_t count = (size_t)width * height;
    for (size_t index = 0; index < count; index++) {
        const uint32_t *pixel = index == count - 1 ? (invalid ? bad : peak) : valid;
        if (fwrite(pixel, 1, sizeof valid, stdout) != sizeof valid) {
            return 0;
        }
    }
    return 1;
}

/**
 * Streams integer pixels across a 1 MiB boundary, optionally corrupting one
 * alpha byte of the final pixel. A zero bad_byte leaves the payload opaque.
 */
static int
write_integer_alpha(uint32_t depth, uint32_t alpha, size_t bad_byte)
{
    unsigned char row[4096];
    memset(row, 255, sizeof row);
    uint32_t width = depth == 8 ? 1024 : 512;
    if (!write_header(width, 257, alpha, 0, depth, depth, 76)) {
        return 0;
    }
    for (size_t index = 0; index < 257; index++) {
        if (index == 256 && bad_byte) {
            row[sizeof row - bad_byte] = 0;
        }
        if (fwrite(row, 1, sizeof row, stdout) != sizeof row) {
            return 0;
        }
    }
    return 1;
}

/** Emits a two-page TIFF response or stalls when the second page is requested. */
static int
write_stalled_selection(int argc, char **argv)
{
    if (argc != 3 || strcmp(argv[1], "--image-index")) {
        return 0;
    }
    if (!strcmp(argv[2], "1")) {
        sleep(60);
        return 0;
    }
    if (strcmp(argv[2], "default") && strcmp(argv[2], "0")) {
        return 0;
    }
    const unsigned char sequence[16] = {2, [12] = 1};
    const unsigned char pixel[4] = {32, 64, 128, 255};
    return write_header(1, 1, 0, 2, 8, 8, 60) &&
        fwrite(sequence, 1, sizeof sequence, stdout) == sizeof sequence &&
        fwrite(pixel, 1, sizeof pixel, stdout) == sizeof pixel;
}

/** Accepts exactly the expected load or indexed request for a synthetic collection. */
static int
write_routed_selection(int argc, char **argv, unsigned char selector)
{
    const int jxl = selector == 68 || selector == 69;
    const int gif = selector == 71;
    const unsigned char count = selector == 68 ? 3 : 2;
    const char *index = count == 3 ? "2" : "1";
    const char *count_arg = count == 3 ? "3" : "2";
    unsigned char selected = 0;
    if (argc == 3 && !strcmp(argv[1], "--image-index") && !strcmp(argv[2], "default")) {
        // Every newly loaded source must take the ordinary validation path.
    } else if ((jxl || gif) && argc == 4 &&
               !strcmp(argv[1], gif ? "--validated-gif-index" : "--validated-jxl-index") &&
               (!strcmp(argv[2], index) || !strcmp(argv[2], "0")) &&
               !strcmp(argv[3], count_arg)) {
        selected = !strcmp(argv[2], "0") ? 0 : count - 1;
    } else if (!jxl && !gif && argc == 3 && !strcmp(argv[1], "--image-index") &&
               (!strcmp(argv[2], index) || !strcmp(argv[2], "0"))) {
        selected = !strcmp(argv[2], "0") ? 0 : count - 1;
    } else {
        return 0;
    }
    // Long hold prevents automatic advancement before the test pauses the view.
    const unsigned char sequence[16] = {count, [4] = selected,
        [8] = (jxl || gif) ? 0xd0 : 0, [9] = (jxl || gif) ? 7 : 0, [12] = 1};
    const unsigned char pixel[4] = {32, 64, 128, 255};
    return write_header(1, 1, 0, jxl ? 11 : gif ? 4 : 2, 8, 8, 60) &&
        fwrite(sequence, 1, sizeof sequence, stdout) == sizeof sequence &&
        fwrite(pixel, 1, sizeof pixel, stdout) == sizeof pixel;
}

/** Writes one complete indexed opaque AVIF frame of the synthetic three-frame sequence. */
static int
write_avif_frame(unsigned char selected)
{
    const unsigned char sequence[16] = {3, [4] = selected, [8] = 40};
    const unsigned char pixel[4] = {32, 64, selected, 255};
    return write_header(1, 1, 0, 9, 8, 8, 60) &&
        fwrite(sequence, 1, sizeof sequence, stdout) == sizeof sequence &&
        fwrite(pixel, 1, sizeof pixel, stdout) == sizeof pixel;
}

/** Allows ordinary selection but injects distinct failures into a two-frame AVIF range. */
static int
write_avif_response(int argc, char **argv, unsigned char selector)
{
    if (argc == 3 && !strcmp(argv[1], "--image-index")) {
        if (!strcmp(argv[2], "default") || !strcmp(argv[2], "0")) {
            return write_avif_frame(0) && fflush(stdout) == 0 ? 0 : 1;
        }
        if (!strcmp(argv[2], "1") || !strcmp(argv[2], "2")) {
            return write_avif_frame((unsigned char)(argv[2][0] - '0')) &&
                fflush(stdout) == 0 ? 0 : 1;
        }
    }
    if (argc != 4 || strcmp(argv[1], "--avif-range-index") ||
        strcmp(argv[2], "1") || strcmp(argv[3], "2")) {
        return 1;
    }
    if (selector == 72) {
        return 2; // Genuine ineligibility: no response bytes.
    }
    if (selector == 73) {
        return write_header(1, 1, 0, 9, 8, 8, 35) && fflush(stdout) == 0 ? 2 : 1;
    }
    if (!write_avif_frame(1)) {
        return 1;
    }
    if (selector == 75 && !write_avif_frame(2)) {
        return 1;
    }
    if (selector == 77 && !write_header(1, 1, 0, 9, 8, 8, 35)) {
        return 1;
    }
    if (fflush(stdout) != 0) {
        return 1;
    }
    if (selector == 76) {
        sleep(60); // First frame delivered; remaining response deliberately stalls.
        return 1;
    }
    return 2; // Partial or complete response paired with an invalid unsupported exit.
}

/**
 * main:
 * @argc: Number of worker command-line arguments.
 * @argv: Worker arguments, including an optional presentation index.
 *
 * Emits a selected malformed protocol response or stalls after reading input.
 * The ninth input byte selects the case after the PNG detection signature.
 * This helper is never installed and never processes user images.
 *
 * Returns: Zero after writing the selected response, otherwise nonzero.
 */
int
main(int argc, char **argv)
{
    if (!check_isolation()) {
        return 1;
    }
    unsigned char input[9];
    if (fread(input, 1, sizeof input, stdin) != sizeof input) {
        return 1;
    }
    if (input[8] == 45) {
        // Leave a large request blocked on the parent's write.
        sleep(60);
        return 1;
    }
    if (fgetc(stdin) != EOF || ferror(stdin)) {
        return 1;
    }
    int success = 0;
    switch (input[8]) {
        case 0:
            success = write_header(0, 0, 0, 0, 8, 8, 76);
            break;
        case 1:
            success = write_header(8193, 1, 0, 0, 8, 8, 76);
            break;
        case 2:
            success = write_header(8192, 8192, 0, 0, 16, 16, 76);
            break;
        case 3:
            success = write_header(1, 1, 2, 0, 8, 8, 76);
            break;
        case 4:
            success = write_header(1, 1, 0, 0, 8, 8, 35);
            break;
        case 5:
            success = write_header(1, 1, 0, 0, 8, 8, 76) && fwrite("abc", 1, 3, stdout) == 3;
            break;
        case 6:
            success = write_header(1, 1, 0, 0, 8, 8, 76) && fwrite("abc\xff" "e", 1, 5, stdout) == 5;
            break;
        case 7:
            success = write_oversized_response();
            break;
        case 8:
            sleep(60);
            break;
        case 9:
            success = write_header(1, 1, 0, 99, 8, 8, 76) && fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 10:
            success = write_header(1, 1, 0, 0, 12, 8, 76) && fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 11:
            success = write_header(1, 1, 0, 1, 16, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 12:
            success = write_header(1, 1, 0, 0, 8, 12, 76) &&
                fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 13:
            success = write_header(1, 1, 0, 0, 16, 8, 76) &&
                fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 14:
            success = write_header(1, 1, 0, 5, 10, 8, 76) &&
                fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 15:
            success = write_color_header(1, 1, 0, 9, 10, 16, 0, 9, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 16:
            success = write_color_header(1, 1, 0, 9, 10, 16, 1, 99, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 17:
            success = write_color_header(1, 1, 0, 9, 10, 16, 2, 9, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 18:
            success = write_color_header(1, 1, 0, 14, 32, 16, 1, 1, 8, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 19:
            success = write_invalid_float(0, 0x7fc00000, 1);
            break;
        case 20:
            success = write_invalid_float(1, 0x7f800000, 1);
            break;
        case 21:
            success = write_invalid_float(3, 0xbf000000, 1);
            break;
        case 22:
            success = write_invalid_float(3, 0x40000000, 1);
            break;
        case 23:
            success = write_invalid_float(3, 0x3f000000, 0);
            break;
        case 24:
            success = write_invalid_float(3, 0x7fc00000, 1);
            break;
        case 25: {
            const unsigned char metadata[40] = {255, 255, 255, 255, [24] = 1, [36] = 1};
            success = write_color_header(1, 1, 0, 0, 8, 8, 0, 1, 13, 36) &&
                fwrite(metadata, 1, sizeof metadata, stdout) == sizeof metadata &&
                fwrite("abcd", 1, 4, stdout) == 4;
            break;
        }
        case 26:
            // PBM cannot carry alpha or more than one source bit.
            success = write_header(1, 1, 1, 15, 1, 8, 76) && fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 27:
            // A 10-bit PGM requires sixteen-bit storage.
            success = write_header(1, 1, 0, 16, 10, 8, 76) && fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 28:
            // Legacy bitmap readers are SDR sRGB only.
            success = write_color_header(1, 1, 1, 23, 16, 16, 1, 9, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 29:
            // Farbfeld has a defined straight RGBA16 representation.
            success = write_header(1, 1, 0, 23, 16, 16, 76) && fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 30:
            // JP2 cannot declare a 32-bit source sample in this qualified subset.
            success = write_header(1, 1, 0, 30, 32, 8, 76) && fwrite("abcd", 1, 4, stdout) == 4;
            break;
        case 31:
            // SVG has an eight-bit SDR raster contract.
            success = write_header(1, 1, 0, 34, 16, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 32:
            // RAW must not declare an alpha channel.
            success = write_color_header(1, 1, 1, 36, 16, 16, 0, 1, 1, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 33:
            // Developed RAW has a fixed BT.709-like transfer, not sRGB.
            success = write_header(1, 1, 0, 36, 16, 16, 76) &&
                fwrite("abcdefgh", 1, 8, stdout) == 8;
            break;
        case 34:
        case 35:
        case 36:
        case 37:
        case 38: {
            // Count, selected index, duration and plays in a malformed indexed response.
            unsigned char sequence[16] = {1, [12] = 1};
            if (input[8] == 34) {
                sequence[0] = 0;
            } else if (input[8] == 35) {
                sequence[4] = 1;
            } else if (input[8] == 36) {
                sequence[8] = 100;
            } else if (input[8] == 37) {
                sequence[12] = 0;
            } else {
                sequence[1] = 32;
            }
            success = write_header(1, 1, 0, 0, 8, 8, 60) &&
                fwrite(sequence, 1, sizeof sequence, stdout) == sizeof sequence &&
                fwrite("abcd", 1, 4, stdout) == 4;
            break;
        }
        case 39:
            // A RAW header must remain within the separate pixel budget.
            success = write_color_header(8192, 4097, 0, 36, 16, 16, 0, 1, 1, 76);
            break;
        case 40:
            // A valid large RAW header does not excuse a truncated pixel payload.
            success = write_color_header(4097, 4096, 0, 36, 16, 16, 0, 1, 1, 76);
            break;
        case 41:
        case 42:
            success = write_chunked_float(257, 256, input[8] == 41);
            break;
        case 43: {
            // A valid ordinary RGBA8 header and one chunk, then a stalled pipe.
            const unsigned char block[65536] = {0};
            success = write_header(1024, 1024, 1, 0, 8, 8, 76);
            for (size_t index = 0; success && index < 16; index++) {
                success = fwrite(block, 1, sizeof block, stdout) == sizeof block;
            }
            if (success && fflush(stdout) == 0) {
                sleep(60);
            }
            break;
        }
        case 44:
            // Sixteen conversion strips with the ordinary 1 MiB scratch target.
            success = write_chunked_float(1024, 1024, 0);
            break;
        case 46:
            return 1;
        case 47:
            raise(SIGKILL);
            return 1;
        case 48:
        case 50:
        case 51:
        case 52:
        case 53:
        case 56:
        case 57: {
            // Large integer still responses above the ordinary pixel limit.
            uint32_t format = input[8] == 48 ? 0 :
                input[8] == 50 ? 2 : input[8] == 51 ? 9 : input[8] == 52 ? 10 :
                input[8] == 53 ? 11 : input[8] == 56 ? 0 : 32;
            uint32_t width = input[8] == 56 ? 8192 : 4097;
            uint32_t height = input[8] == 56 ? 4097 : 4096;
            const unsigned char block[65536] = {0};
            size_t remaining = (size_t)width * height * 4;
            success = write_header(width, height, 1, format, 8, 8, 76);
            while (success && remaining) {
                size_t length = remaining < sizeof block ? remaining : sizeof block;
                success = fwrite(block, 1, length, stdout) == length;
                remaining -= length;
            }
            break;
        }
        case 54:
            // A large floating-point TIFF must still be rejected.
            success = write_color_header(4097, 4096, 0, 2, 32, 32, 1, 1, 8, 76);
            break;
        case 55: {
            // A large TIFF page is not a single-presentation still.
            const unsigned char header[76] = {
                [0] = 1, [1] = 16, [5] = 16, [12] = 2, [16] = 8, [20] = 8,
                [28] = 1, [32] = 13, [60] = 2, [72] = 1
            };
            success = fwrite(header, 1, sizeof header, stdout) == sizeof header;
            break;
        }
        case 58:
            // Integer HDR stills must retain the 32 Mi-pixel fallback bound.
            success = write_color_header(8192, 4097, 0, 0, 8, 8, 1, 9, 16, 76);
            break;
        case 59:
            // PPM cannot exceed the ordinary limit within the encoded byte budget.
            success = write_color_header(4097, 4096, 0, 17, 8, 8, 0, 1, 13, 76);
            break;
        case 60:
            success = write_integer_alpha(8, 0, 1);
            break;
        case 61:
        case 62:
            success = write_integer_alpha(16, 0, input[8] == 61 ? 1 : 2);
            break;
        case 63:
        case 64:
            success = write_integer_alpha(input[8] == 63 ? 8 : 16, 0, 0);
            break;
        case 65:
        case 66:
            success = write_integer_alpha(input[8] == 65 ? 8 : 16, 1, 1);
            break;
        case 67:
            success = write_stalled_selection(argc, argv);
            break;
        case 68:
        case 69:
        case 70:
        case 71:
            success = write_routed_selection(argc, argv, input[8]);
            break;
        case 72:
        case 73:
        case 74:
        case 75:
        case 76:
        case 77:
            return write_avif_response(argc, argv, input[8]);
        case 49:
            // A large float PNG remains outside the host's payload policy.
            success = write_color_header(4097, 4096, 0, 0, 8, 32, 0, 1, 8, 76);
            break;
    }
    return success && fflush(stdout) == 0 ? 0 : 1;
}
