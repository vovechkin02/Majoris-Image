using GLib;

namespace Majoris.Image {
    /** Owns one validated pixel payload and its source metadata. */
    internal sealed class DecodedImage : Object {
        /** Immutable straight RGBA8, RGBA16 or RGBA float32 in top-down native-endian order. */
        internal Bytes pixels { get; private set; }
        /** Validated source information for the public widget. */
        internal ImageInfo info { get; private set; }

        /** Number of bits per stored channel; 32 denotes IEEE float. */
        internal uint32 storage_depth { get; private set; }
        /** H.273 RGB color primaries after decoding. */
        internal uint32 primaries { get; private set; }
        /** H.273 RGB transfer function after decoding. */
        internal uint32 transfer { get; private set; }

        /** Source peak-light hint in cd/m²; zero means unspecified. */
        internal double peak_nits { get; private set; }

        /** Optional adjacent AVIF outputs, admitted within the same bounded worker response. */
        internal DecodedImage[] following = {};

        /** Takes references to the validated immutable result. */
        internal DecodedImage (Bytes pixels, ImageInfo info, uint32 storage_depth,
                               uint32 primaries, uint32 transfer, double peak_nits) {
            this.pixels = pixels;
            this.info = info;
            this.storage_depth = storage_depth;
            this.primaries = primaries;
            this.transfer = transfer;
            this.peak_nits = peak_nits;
        }
    }

    /** Bounded content dispatch and private isolated worker transport. */
    internal sealed class ImageLoader : Object {
        /** AVIF lookahead is restricted to eight RGBA8 frames and four MiB total. */
        internal const int MAX_AVIF_BATCH_FRAMES = 8;
        /** Aggregate pixel bytes for one AVIF lookahead response. */
        internal const size_t MAX_AVIF_BATCH_BYTES = 4 * 1024 * 1024;
        /** Maximum encoded input bytes, shared with the worker protocol. */
        internal const size_t MAX_INPUT = 64 * 1024 * 1024;
        /** Larger input and geometry are permitted only for the recognized RAW reader. */
        private const size_t MAX_ORDINARY_INPUT = 32 * 1024 * 1024;
        /** RAW uses sixteen-bit storage, so the existing response byte cap still applies. */
        private const uint64 MAX_RAW_PIXELS = 32 * 1024 * 1024;
        /** Larger integer SDR still raster allowance; the byte ceiling is unchanged. */
        private const uint64 MAX_LARGE_RASTER_PIXELS = 32 * 1024 * 1024;
        /** Full 256 MiB RGBA8 allowance for simple SDR still readers only. */
        private const uint64 MAX_SDR8_PIXELS = 64 * 1024 * 1024;
        /** Read the exact validated payload in cancellable, pixel-aligned chunks. */
        private const int RESPONSE_CHUNK_SIZE = 1024 * 1024;
        /** Maximum decoded pixel count. */
        internal const uint64 MAX_PIXELS = 16 * 1024 * 1024;
        /** Largest supported side in pixels for current readers. */
        internal const uint32 MAX_DIMENSION = 8192;
        /** Fixed response prefix containing geometry, precision, HDR and RGB color identity. */
        private const size_t HEADER_SIZE = 60;
        /** Indexed loads append count, index, duration and total plays to the fixed prefix. */
        private const size_t INDEXED_HEADER_SIZE = 76;

        /** Reads a bounded stream without relying on file size or seeking. Does not close it. */
        internal static async Bytes read_limited (InputStream stream, size_t limit,
                                                 Cancellable request) throws Error {
            request.set_error_if_cancelled ();
            if (limit > MAX_INPUT) {
                throw new ImageError.RESOURCE_LIMIT ("Image byte limit exceeded");
            }
            size_t capacity = size_t.min (65536, limit);
            size_t used = 0;
            uint8* memory = null;
            // A one-byte EOF probe avoids growing at exact capacity or consuming
            // more than one excess byte at the limit.
            var probe = new uint8[1];
            try {
                if (capacity != 0) {
                    memory = (uint8*) resize_input (null, capacity);
                    if (memory == null) {
                        throw new ImageError.RESOURCE_LIMIT ("Cannot allocate encoded image");
                    }
                }
                while (true) {
                    request.set_error_if_cancelled ();
                    if (used < capacity) {
                        unowned uint8[] buffer = (uint8[]) memory;
                        buffer.length = (int) capacity;
                        // Preserve bounded, cancellable I/O even for a large allocation.
                        int end = (int) size_t.min (capacity, used + 65536);
                        var received = yield stream.read_async (buffer[(int) used:end],
                            Priority.DEFAULT, request);
                        request.set_error_if_cancelled ();
                        if (received == 0) {
                            break;
                        }
                        used += (size_t) received;
                    } else {
                        var received = yield stream.read_async (probe, Priority.DEFAULT, request);
                        request.set_error_if_cancelled ();
                        if (received == 0) {
                            break;
                        }
                        if (used == limit) {
                            throw new ImageError.RESOURCE_LIMIT ("Image byte limit exceeded");
                        }
                        size_t next_capacity = size_t.min (limit, capacity * 2);
                        uint8* grown = (uint8*) resize_input (memory, next_capacity);
                        if (grown == null) {
                            throw new ImageError.RESOURCE_LIMIT ("Cannot grow encoded image");
                        }
                        memory = grown;
                        capacity = next_capacity;
                        memory[(int) used] = probe[0];
                        used++;
                    }
                }
                var encoded = take_input (memory, used);
                memory = null;
                return encoded;
            } finally {
                free_input (memory);
            }
        }

        /** Resizes encoded storage fallibly; a failed growth leaves the old pointer valid. */
        [CCode (cname = "image_input_resize", cheader_filename = "input-memory.h")]
        private static extern void* resize_input (void* memory, size_t size);

        /** Releases partial encoded storage on read error, cancellation or allocation failure. */
        [CCode (cname = "image_input_free", cheader_filename = "input-memory.h")]
        private static extern void free_input (void* memory);

        /** Transfers acquired storage to immutable bytes without copying. */
        [CCode (cname = "image_input_take", cheader_filename = "input-memory.h")]
        private static extern Bytes take_input (void* memory, size_t size);

        /** Reads one little-endian field from a previously length-checked response. */
        private static uint32 read_le32 (uint8[] data, int offset) {
            return (uint32) data[offset] | ((uint32) data[offset + 1] << 8) |
                ((uint32) data[offset + 2] << 16) | ((uint32) data[offset + 3] << 24);
        }

        /** Transfers a fallibly allocated GLib buffer into immutable byte ownership. */
        [CCode (cname = "g_bytes_new_take", cheader_filename = "glib.h")]
        private static extern Bytes take_payload (void* data, size_t size);

        /** Makes the parent end of a subprocess pipe safe for cancellable GIO writes. */
        [CCode (cname = "g_unix_set_fd_nonblocking", cheader_filename = "glib-unix.h")]
        private static extern bool set_fd_nonblocking (int fd, bool nonblocking) throws Error;

        /** Validates the header before allocating an exact, bounded pixel response. */
        private static async DecodedImage read_response_async (Subprocess process, bool indexed,
                                                               int image_index, size_t input_size,
                                                               Cancellable request,
                                                               bool last = true,
                                                               size_t batch_remaining = 0,
                                                               bool avif_batch = false) throws Error {
            size_t header_size = indexed ? INDEXED_HEADER_SIZE : HEADER_SIZE;
            var stream = process.get_stdout_pipe ();
            var data = new uint8[(int) header_size];
            size_t received;
            yield stream.read_all_async (data, Priority.DEFAULT, request, out received);
            if (received != header_size) {
                yield process.wait_async (request);
                request.set_error_if_cancelled ();
                // Only an empty first range response can signal optional ineligibility.
                // Every accepted frame consumes some of the initial byte budget.
                check_status (process, !avif_batch ||
                    (received == 0 && batch_remaining == MAX_AVIF_BATCH_BYTES));
                throw new ImageError.INVALID_DATA ("Incomplete decoder response");
            }
            uint32 width = read_le32 (data, 0);
            uint32 height = read_le32 (data, 4);
            uint32 alpha = read_le32 (data, 8);
            uint32 format = read_le32 (data, 12);
            uint32 depth = read_le32 (data, 16);
            uint32 storage_depth = read_le32 (data, 20);
            uint32 hdr = read_le32 (data, 24);
            uint32 primaries = read_le32 (data, 28);
            uint32 transfer = read_le32 (data, 32);
            uint32 mastering_max = read_le32 (data, 36);
            uint32 mastering_min = read_le32 (data, 40);
            uint32 max_cll = read_le32 (data, 44);
            uint32 max_fall = read_le32 (data, 48);
            uint32 intensity_target = read_le32 (data, 52);
            uint32 gain_headroom = read_le32 (data, 56);
            uint32 presentation_count = indexed ? read_le32 (data, 60) : 1;
            uint32 selected = indexed ? read_le32 (data, 64) : 0;
            uint32 duration = indexed ? read_le32 (data, 68) : 0;
            uint32 plays = indexed ? read_le32 (data, 72) : 1;
            bool animated_format = format == (uint32) ImageFormat.PNG ||
                format == (uint32) ImageFormat.GIF || format == (uint32) ImageFormat.WEBP ||
                format == (uint32) ImageFormat.AVIF || format == (uint32) ImageFormat.JXL;
            bool multi_format = animated_format || format == (uint32) ImageFormat.TIFF ||
                format == (uint32) ImageFormat.HEIF ||
                (format >= (uint32) ImageFormat.PBM && format <= (uint32) ImageFormat.PAM) ||
                (format >= (uint32) ImageFormat.DDS && format <= (uint32) ImageFormat.KTX2) ||
                format == (uint32) ImageFormat.ICO || format == (uint32) ImageFormat.ICNS;
            if (presentation_count == 0 || presentation_count > 4096 ||
                selected >= presentation_count || (indexed && image_index >= 0 &&
                selected != (uint32) image_index) || duration > 86400000 ||
                (presentation_count > 1 && !multi_format) ||
                (duration != 0 && (!animated_format || presentation_count == 1)) ||
                (duration == 0 && plays != 1) ||
                (presentation_count > 1 && animated_format && duration == 0)) {
                throw new ImageError.INVALID_DATA ("Invalid decoder presentation metadata");
            }
            if (mastering_max > 100000000 || mastering_min > mastering_max ||
                max_cll > 100000000 || max_fall > 100000000 ||
                (max_cll != 0 && max_fall > max_cll) || intensity_target > 100000000 ||
                gain_headroom > 16000) {
                throw new ImageError.INVALID_DATA ("Invalid decoder luminance metadata");
            }
            uint64 bytes_per_pixel = (uint64) storage_depth / 8 * 4;
            bool legal_color = (primaries == 1 || primaries == 9 || primaries == 12) &&
                (transfer == 1 || transfer == 8 || transfer == 13 || transfer == 16 ||
                 transfer == 18) && hdr <= 1;
            bool pq_hlg = transfer == 16 || transfer == 18;
            if ((pq_hlg && hdr != 1) || (hdr == 1 && !pq_hlg && transfer != 8)) {
                legal_color = false;
            }
            bool legal_layout = false;
            if (format == (uint32) ImageFormat.PNG || format == (uint32) ImageFormat.TIFF) {
                bool legal_depth = depth == 1 || depth == 2 || depth == 4 ||
                    depth == 8 || depth == 16;
                legal_layout = legal_depth && (storage_depth == (depth == 16 ? 16 : 8) ||
                    (format == (uint32) ImageFormat.TIFF && storage_depth == 16));
                if (format == (uint32) ImageFormat.TIFF && storage_depth == 32) {
                    legal_layout = (depth == 16 || depth == 32) && hdr == 1 && transfer == 8;
                } else if (format == (uint32) ImageFormat.TIFF) {
                    legal_layout = legal_layout && hdr == 0 && primaries == 1 && transfer == 13;
                }
            } else if (format == (uint32) ImageFormat.BMP) {
                legal_layout = depth >= 8 && depth <= 16 &&
                    storage_depth == (depth > 8 ? 16 : 8);
            } else if (format == (uint32) ImageFormat.TGA) {
                legal_layout = depth == 8 && (storage_depth == 8 || storage_depth == 16);
            } else if (format == (uint32) ImageFormat.AVIF || format == (uint32) ImageFormat.HEIF) {
                legal_layout = depth >= 8 && depth <= 16 &&
                    storage_depth == (depth > 8 ? 16 : 8);
            } else if (format == (uint32) ImageFormat.JXL) {
                legal_layout = depth >= 1 && depth <= 32 &&
                    (storage_depth == 8 || storage_depth == 16 || storage_depth == 32) &&
                    depth <= storage_depth;
            } else if (format == (uint32) ImageFormat.EXR) {
                legal_layout = (depth == 16 || depth == 32) && storage_depth == 32 &&
                    hdr == 1 && transfer == 8;
            } else if (format == (uint32) ImageFormat.PFM ||
                       format == (uint32) ImageFormat.RADIANCE ||
                       format == (uint32) ImageFormat.ULTRA_HDR) {
                legal_layout = depth == (format == (uint32) ImageFormat.PFM ? 32 : 8) &&
                    storage_depth == 32 && hdr == 1 && transfer == 8 && alpha == 0;
            } else if (format >= (uint32) ImageFormat.PBM && format <= (uint32) ImageFormat.FARBFELD) {
                legal_color = hdr == 0 && primaries == 1 && transfer == 13 &&
                    mastering_max == 0 && mastering_min == 0 && max_cll == 0 && max_fall == 0 &&
                    intensity_target == 0 && gain_headroom == 0;
                if (format == (uint32) ImageFormat.PBM || format == (uint32) ImageFormat.XBM ||
                    format == (uint32) ImageFormat.WBMP) {
                    legal_layout = depth == 1 && storage_depth == 8 && alpha == 0;
                } else if (format == (uint32) ImageFormat.PCX) {
                    legal_layout = depth >= 1 && depth <= 8 && storage_depth == 8 && alpha == 0;
                } else if (format == (uint32) ImageFormat.FARBFELD) {
                    legal_layout = depth == 16 && storage_depth == 16 && alpha == 1;
                } else if (format == (uint32) ImageFormat.XPM) {
                    legal_layout = (depth == 8 || depth == 16) && storage_depth == depth;
                } else {
                    legal_layout = depth >= 1 && depth <= 16 && storage_depth == (depth > 8 ? 16 : 8) &&
                        (format == (uint32) ImageFormat.PAM || alpha == 0);
                }
            } else if (format >= (uint32) ImageFormat.DDS && format <= (uint32) ImageFormat.ASTC) {
                legal_layout = (hdr == 1 && storage_depth == 32 && transfer == 8 &&
                    (depth == 16 || depth == 32 ||
                     ((depth == 9 || depth == 11) &&
                      format != (uint32) ImageFormat.ASTC))) || (hdr == 0 &&
                    ((depth == 8 && storage_depth == 8) ||
                     (depth > 8 && depth <= 16 && storage_depth == 16)));
                if (format == (uint32) ImageFormat.KTX2 && pq_hlg) {
                    legal_layout = depth >= 8 && depth <= 16 &&
                        storage_depth == (depth > 8 ? 16 : 8);
                }
                legal_color = legal_color && (format == (uint32) ImageFormat.KTX2 ||
                    ((transfer == 8 || transfer == 13) && primaries == 1));
            } else if (format == (uint32) ImageFormat.ICO || format == (uint32) ImageFormat.ICNS) {
                legal_layout = depth >= 1 && depth <= 16 &&
                    (storage_depth == (depth > 8 ? 16 : 8) || (storage_depth == 32 && transfer == 8));
            } else if (format == (uint32) ImageFormat.JP2 || format == (uint32) ImageFormat.J2K ||
                       format == (uint32) ImageFormat.PSD || format == (uint32) ImageFormat.PSB) {
                legal_layout = depth >= 1 && depth <= 16 &&
                    storage_depth == (depth > 8 ? 16 : 8) && hdr == 0 &&
                    primaries == 1 && transfer == 13;
                if (format == (uint32) ImageFormat.PSD || format == (uint32) ImageFormat.PSB) {
                    legal_layout = (legal_layout && (depth == 1 || depth == 8 || depth == 16)) ||
                        (depth == 32 && storage_depth == 32 && hdr == 1 && primaries == 1 && transfer == 8);
                }
            } else if (format == (uint32) ImageFormat.RAW) {
                legal_layout = depth == 16 && storage_depth == 16 && alpha == 0 &&
                    hdr == 0 && primaries == 1 && transfer == 1;
            } else if (format == (uint32) ImageFormat.SVG || format == (uint32) ImageFormat.SVGZ) {
                legal_layout = depth == 8 && storage_depth == 8 && hdr == 0 &&
                    primaries == 1 && transfer == 13;
            } else {
                legal_layout = depth == 8 && storage_depth == 8;
            }
            if (format <= (uint32) ImageFormat.TGA && format != (uint32) ImageFormat.PNG &&
                format != (uint32) ImageFormat.TIFF) {
                legal_color = legal_color && hdr == 0 && primaries == 1 && transfer == 13;
            }
            // ICC conversion yields extended linear sRGB without reducing source precision.
            bool profiled = format == (uint32) ImageFormat.PNG || format == (uint32) ImageFormat.JPEG ||
                format == (uint32) ImageFormat.TIFF || format == (uint32) ImageFormat.WEBP ||
                format == (uint32) ImageFormat.AVIF || format == (uint32) ImageFormat.HEIF ||
                format == (uint32) ImageFormat.JXL || format == (uint32) ImageFormat.BMP ||
                format == (uint32) ImageFormat.JP2 || format == (uint32) ImageFormat.J2K ||
                format == (uint32) ImageFormat.PSD || format == (uint32) ImageFormat.PSB;
            bool profiled_depth = (format == (uint32) ImageFormat.PNG || format == (uint32) ImageFormat.TIFF) ?
                (depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16) :
                (format == (uint32) ImageFormat.JPEG || format == (uint32) ImageFormat.WEBP) ? depth == 8 :
                (format == (uint32) ImageFormat.AVIF || format == (uint32) ImageFormat.HEIF) ?
                depth >= 8 && depth <= 16 : depth >= 1 && depth <= 32;
            if (format == (uint32) ImageFormat.BMP) {
                profiled_depth = depth >= 8 && depth <= 16;
            }
            if (format == (uint32) ImageFormat.JP2 || format == (uint32) ImageFormat.J2K) {
                profiled_depth = depth >= 1 && depth <= 16;
            } else if (format == (uint32) ImageFormat.PSD || format == (uint32) ImageFormat.PSB) {
                profiled_depth = depth == 1 || depth == 8 || depth == 16 || depth == 32;
            }
            if (profiled && storage_depth == 32 && primaries == 1 && transfer == 8 &&
                hdr == 0 && profiled_depth) {
                legal_layout = true;
                legal_color = true;
            }
            if (profiled && profiled_depth && storage_depth == 32 && transfer == 8 && hdr == 1 &&
                (primaries == 9 || (format == (uint32) ImageFormat.HEIF && gain_headroom != 0 &&
                    (primaries == 1 || primaries == 12)))) {
                legal_layout = true;
                legal_color = true;
            }
            uint64 count = (uint64) width * height;
            bool raw = format == (uint32) ImageFormat.RAW;
            var large_raster = (format == (uint32) ImageFormat.JPEG ||
                format == (uint32) ImageFormat.PNG || format == (uint32) ImageFormat.WEBP ||
                format == (uint32) ImageFormat.QOI || format == (uint32) ImageFormat.GIF ||
                format == (uint32) ImageFormat.TIFF ||
                format == (uint32) ImageFormat.AVIF || format == (uint32) ImageFormat.HEIF ||
                format == (uint32) ImageFormat.JXL || format == (uint32) ImageFormat.BMP ||
                format == (uint32) ImageFormat.TGA || format == (uint32) ImageFormat.JP2 ||
                format == (uint32) ImageFormat.J2K || format == (uint32) ImageFormat.PSD ||
                format == (uint32) ImageFormat.PSB || format == (uint32) ImageFormat.PCX ||
                format == (uint32) ImageFormat.XBM || format == (uint32) ImageFormat.XPM ||
                format == (uint32) ImageFormat.WBMP || format == (uint32) ImageFormat.PBM ||
                format == (uint32) ImageFormat.PGM ||
                format == (uint32) ImageFormat.PAM || format == (uint32) ImageFormat.DDS ||
                format == (uint32) ImageFormat.KTX || format == (uint32) ImageFormat.KTX2 ||
                format == (uint32) ImageFormat.ASTC) &&
                (storage_depth == 8 || storage_depth == 16) && presentation_count == 1;
            var full_sdr8 = large_raster && storage_depth == 8 && hdr == 0 &&
                (format == (uint32) ImageFormat.JPEG || format == (uint32) ImageFormat.PNG ||
                 format == (uint32) ImageFormat.QOI);
            uint64 pixel_limit = raw ? MAX_RAW_PIXELS : full_sdr8 ? MAX_SDR8_PIXELS :
                large_raster ? MAX_LARGE_RASTER_PIXELS : MAX_PIXELS;
            if (width == 0 || height == 0 || width > MAX_DIMENSION ||
                height > MAX_DIMENSION || count > pixel_limit ||
                alpha > 1 || format > (uint32) ImageFormat.RAW || !legal_color || !legal_layout ||
                (input_size > MAX_ORDINARY_INPUT && !raw)) {
                throw new ImageError.INVALID_DATA ("Invalid decoder response dimensions");
            }
            uint64 payload_size = count * bytes_per_pixel;
            if (payload_size > MAX_PIXELS * 16) {
                throw new ImageError.RESOURCE_LIMIT ("Decoder pixel byte limit exceeded");
            }
            if (avif_batch && (format != (uint32) ImageFormat.AVIF ||
                depth != 8 || storage_depth != 8 || hdr != 0 || alpha != 0 || presentation_count < 2 ||
                primaries != 1 || transfer != 13 || payload_size > batch_remaining)) {
                throw new ImageError.INVALID_DATA ("Invalid AVIF lookahead response");
            }
            var info = new ImageInfo ((ImageFormat) format, (int) width, (int) height,
                (int) depth, alpha == 1, hdr == 1, (int) presentation_count,
                (int) selected, duration, plays);
            double peak_nits = (max_cll != 0 ? max_cll : intensity_target != 0 ?
                intensity_target : mastering_max) / 10000.0;
            if (gain_headroom != 0) {
                // Gain-map headroom is a relative display boost, not absolute mastering luminance.
                peak_nits = double.max (peak_nits, double.min (10000.0,
                    203.0 * Math.pow (2.0, gain_headroom / 1000.0)));
            }
            // Frame-average light is a lower bound, not a substitute for a measured peak.
            peak_nits = double.max (peak_nits, max_fall / 10000.0);
            uint8* memory = (uint8*) try_malloc ((size_t) payload_size);
            if (memory == null) {
                throw new ImageError.RESOURCE_LIMIT ("Cannot allocate decoder pixel payload");
            }
            try {
#if IMAGEVIEW_MEMORY_PROFILE
                memory_profile_stage ("response-allocated", payload_size);
#endif
                unowned uint8[] payload = (uint8[]) memory;
                payload.length = (int) payload_size;
                for (int offset = 0; offset < payload.length;) {
                    int length = int.min (RESPONSE_CHUNK_SIZE, payload.length - offset);
                    yield stream.read_all_async (payload[offset:offset + length], Priority.DEFAULT,
                                                 request, out received);
                    if (received != length) {
                        throw new ImageError.INVALID_DATA ("Incomplete decoder pixel payload");
                    }
                    if (storage_depth == 32) {
                        validate_float_samples (payload[offset:offset + length], alpha == 1);
                    } else if (alpha == 0) {
                        validate_opaque_integer_samples (payload[offset:offset + length],
                                                         (int) bytes_per_pixel);
                    }
                    request.set_error_if_cancelled ();
                    offset += length;
                }
                if (last) {
                    // The validated header is no longer needed; reuse its first byte.
                    if ((yield stream.read_async (data[0:1], Priority.DEFAULT, request)) != 0) {
                        throw new ImageError.INVALID_DATA ("Unexpected trailing decoder data");
                    }
                    yield process.wait_async (request);
                    request.set_error_if_cancelled ();
                    check_status (process, !avif_batch);
                }
#if IMAGEVIEW_MEMORY_PROFILE
                memory_profile_stage ("response-ready", payload_size);
#endif
                var pixels = take_payload (memory, (size_t) payload_size);
                memory = null;
                return new DecodedImage (pixels, info, storage_depth, primaries, transfer, peak_nits);
            } finally {
                free (memory);
            }
        }

        /** Rejects transparent integer pixels when the source declares no alpha. */
        private static void validate_opaque_integer_samples (uint8[] data, int stride)
                                                             throws ImageError {
            // Opaque RGBA16 has two 0xff alpha bytes in either native byte order.
            for (int offset = stride - 1; offset < data.length; offset += stride) {
                if (data[offset] != 255 || (stride == 8 && data[offset - 1] != 255)) {
                    throw new ImageError.INVALID_DATA ("Invalid opaque integer decoder sample");
                }
            }
        }

        /** Rejects nonfinite native-endian IEEE samples and invalid straight alpha. */
        private static void validate_float_samples (uint8[] data,
                                                    bool has_alpha) throws ImageError {
            for (int offset = 0; offset < data.length; offset += 4) {
                uint32 bits = 0;
                Memory.copy (&bits, &data[offset], 4);
                uint32 magnitude = bits & 0x7fffffff;
                var alpha = offset % 16 == 12;
                if (magnitude >= 0x7f800000 || (alpha &&
                    (magnitude > 0x3f800000 || ((bits >> 31) != 0 && magnitude != 0) ||
                     (!has_alpha && bits != 0x3f800000)))) {
                    throw new ImageError.INVALID_DATA ("Invalid floating-point decoder sample");
                }
            }
        }

        /** Overrides the test worker path without changing the process environment. */
#if IMAGEVIEW_TEST
        internal static string? worker_override_for_test;

        /** Starts a mandatory restricted process, with no unrestricted fallback. */
#endif
        private static Subprocess start_worker (int render_width, int render_height,
                                                int image_index, int validated_count,
                                                ImageFormat validated_format,
                                                int avif_frames = 1)
                                                throws ImageError {
            string worker = WORKER_PATH;
#if IMAGEVIEW_TEST
            // Only the non-installed integration executable compiles this branch.
            worker = worker_override_for_test ??
                Environment.get_variable ("MAJORIS_IMAGE_TEST_WORKER") ?? WORKER_PATH;
#endif
            if (!Path.is_absolute (worker)) {
                throw new ImageError.DECODER_FAILED ("Decoder path must be absolute");
            }
            string[] argv = {
                "/usr/bin/bwrap", "--unshare-all", "--unshare-user", "--disable-userns",
                "--die-with-parent", "--new-session", "--cap-drop", "ALL", "--clearenv",
                "--setenv", "OMP_NUM_THREADS", "1", "--setenv", "RAYON_NUM_THREADS", "1",
                "--ro-bind", "/usr/lib", "/usr/lib", "--ro-bind-try", "/lib", "/lib",
                "--ro-bind-try", "/lib64", "/lib64",
                // SVG text can use read-only system fonts, never the user's home or font cache.
                "--ro-bind-try", "/usr/share/fonts", "/usr/share/fonts",
                "--ro-bind-try", "/etc/fonts", "/etc/fonts",
                "--ro-bind-try", "/usr/share/fontconfig", "/usr/share/fontconfig",
                "--ro-bind", "/usr/bin/prlimit", "/prlimit",
                "--ro-bind", worker, "/decoder", "--remount-ro", "/", "--chdir", "/", "--",
                "/prlimit", "--as=805306368:805306368", "--cpu=5:5",
                "--core=0:0", "--fsize=0:0", "--nofile=64:64", "--nproc=1:1", "--", "/decoder"
            };
            if (render_width > 0 && render_height > 0) {
                argv += "--vector-size";
                argv += render_width.to_string ();
                argv += render_height.to_string ();
            } else if (avif_frames > 1) {
                argv += "--avif-range-index";
                argv += image_index.to_string ();
                argv += avif_frames.to_string ();
            } else if (validated_count > 0) {
                argv += validated_format == ImageFormat.GIF ?
                    "--validated-gif-index" : "--validated-jxl-index";
                argv += image_index.to_string ();
                argv += validated_count.to_string ();
            } else {
                argv += "--image-index";
                argv += image_index < 0 ? "default" : image_index.to_string ();
            }
            try {
                return new Subprocess.newv (argv, SubprocessFlags.STDIN_PIPE |
                    SubprocessFlags.STDOUT_PIPE | SubprocessFlags.STDERR_SILENCE);
            } catch (Error error) {
                throw new ImageError.DECODER_FAILED ("Cannot start isolated decoder: %s",
                                                     error.message);
            }
        }

        /** Maps a completed worker status without exposing raw parser diagnostics. */
        private static void check_status (Subprocess process, bool allow_unsupported = true)
                                          throws ImageError {
            if (process.get_successful ()) {
                return;
            }
            if (process.get_if_exited ()) {
                switch (process.get_exit_status ()) {
                    case 2:
                        if (!allow_unsupported) {
                            throw new ImageError.INVALID_DATA ("Unsupported exit after AVIF range data");
                        }
                        throw new ImageError.UNSUPPORTED (
                            "Image format or representation is not implemented");
                    case 3:
                        throw new ImageError.INVALID_DATA ("Invalid image input");
                    case 4:
                        throw new ImageError.RESOURCE_LIMIT ("Decoder resource limit exceeded");
                }
            }
            throw new ImageError.DECODER_FAILED ("Sandbox or decoder failed");
        }

        /** Decodes bounded input off the GTK thread and reaps the worker on every exit path. */
        internal static async DecodedImage decode_async (owned Bytes? input,
                                                         Cancellable request,
                                                         int render_width = 0,
                                                         int render_height = 0,
                                                         int image_index = -1,
                                                         int validated_count = 0,
                                                         ImageFormat validated_format = ImageFormat.JXL,
                                                         int avif_frames = 1) throws Error {
            request.set_error_if_cancelled ();
            if (input == null) {
                throw new ImageError.INVALID_DATA ("No encoded image supplied");
            }
            size_t input_size = input.get_size ();
            if (input_size > MAX_INPUT) {
                throw new ImageError.RESOURCE_LIMIT ("Encoded image exceeds the byte limit");
            }
            unowned uint8[]? input_data = input.get_data ();
            if (input_data == null) {
                throw new ImageError.INVALID_DATA ("Input has no bytes");
            }
            bool indexed = render_width == 0 && render_height == 0;
            if (avif_frames < 1 || avif_frames > MAX_AVIF_BATCH_FRAMES ||
                (avif_frames > 1 && (!indexed || image_index < 0 ||
                 image_index > 4096 - avif_frames || validated_count != 0))) {
                throw new ImageError.INVALID_DATA ("Invalid AVIF lookahead request");
            }
            var process = start_worker (render_width, render_height, image_index,
                validated_count, validated_format, avif_frames);
            ulong handler = request.connect ((source) => {
                process.force_exit ();
            });
            try {
                var output = process.get_stdin_pipe ();
                // The Unix pipe can be writable for only part of this request.
                // Keep the main context free to dispatch cancellation if it fills.
                int fd = -1;
                output.get ("fd", out fd);
                if (fd < 0 || !set_fd_nonblocking (fd, true)) {
                    throw new ImageError.DECODER_FAILED ("Cannot configure decoder input pipe");
                }
                size_t written;
                yield output.write_all_async (input_data, Priority.DEFAULT, request,
                                              out written);
                if (written != input_size) {
                    throw new ImageError.DECODER_FAILED ("Incomplete decoder input");
                }
                input_data = null;
                input = null;
                yield output.close_async (Priority.DEFAULT, request);
                if (avif_frames == 1) {
                    return yield read_response_async (process, indexed, image_index,
                                                      input_size, request);
                }
                size_t remaining = MAX_AVIF_BATCH_BYTES;
                var first = yield read_response_async (process, true, image_index,
                    input_size, request, false, remaining, true);
                remaining -= first.pixels.get_size ();
                var following = new DecodedImage[avif_frames - 1];
                for (int i = 1; i < avif_frames; i++) {
                    var frame = yield read_response_async (process, true, image_index + i,
                        input_size, request, i == avif_frames - 1, remaining, true);
                    if (frame.info.image_count != first.info.image_count ||
                        frame.info.play_count != first.info.play_count) {
                        throw new ImageError.INVALID_DATA ("Inconsistent AVIF lookahead metadata");
                    }
                    remaining -= frame.pixels.get_size ();
                    following[i - 1] = frame;
                }
                first.following = (owned) following;
                return first;
            } catch (Error error) {
                process.force_exit ();
                yield process.wait_async (null);
                request.set_error_if_cancelled ();
                // Pipe errors are transport failures, not filesystem errors from the caller.
                if (error is IOError) {
                    throw new ImageError.DECODER_FAILED ("Decoder transport failed: %s",
                                                         error.message);
                }
                throw error;
            } finally {
                if (handler != 0) {
                    request.disconnect (handler);
                }
            }
        }
    }
}
