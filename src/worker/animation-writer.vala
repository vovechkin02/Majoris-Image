namespace ImageKit {
    /** Encodes the bounded IAS1 PNG sequence inside the existing isolated worker. */
    internal class AnimationWriter : Object {
        /** Reads normalized frames, joins them vertically and verifies the encoded timeline. */
        internal static void write (string source, string output, EncoderSettings settings)
                                    throws Error {
            var capability = settings.descriptor ();
            capability.validate_animation (settings);
            capability.validate_installed (settings);
            if (capability.kind != ImageFormat.GIF && capability.kind != ImageFormat.WEBP) {
                throw new ImageError.EXPORT ("Legacy animation requires GIF or WebP");
            }
            if (!ImageNative.animation_encoder_available (capability.id)) {
                throw new ImageError.CODEC_MISSING (
                    "Timed encoding or verification is unavailable");
            }
            var wide = capability.kind == ImageFormat.WEBP && settings.color_profile () == EncoderColorProfile.REC2020_SDR;
            if (settings.bit_depth != 8 || (!wide && settings.color_profile () != EncoderColorProfile.SRGB) ||
                settings.range_mode () != ExportRangeMode.SDR ||
                settings.get_alpha_policy () !=
                    (capability.kind == ImageFormat.GIF ? ExportAlphaMode.COMPOSITE : ExportAlphaMode.PRESERVE)) {
                throw new ImageError.EXPORT ("Animation frames must already be normalized");
            }
            var input = new DataInputStream (File.new_for_path (source).read ());
            if (input.read_uint32 () != EncoderFormat.ANIMATION_MAGIC) {
                throw new ImageError.CORRUPT ("Invalid animation staging signature");
            }
            uint32 count = input.read_uint32 ();
            uint32 loops = input.read_uint32 ();
            if (count < 2 || count > EncoderFormat.MAX_SEQUENCE_IMAGES || loops > 65535) {
                throw new ImageError.CORRUPT ("Invalid animation staging header");
            }
            var frames = new Vips.Image[(int) count];
            var delays = new int[(int) count];
            int64 total_bytes = 12;
            int64 total_pixels = 0;
            for (var index = 0; index < frames.length; index++) {
                uint32 delay = input.read_uint32 ();
                uint32 length = input.read_uint32 ();
                capability.validate_delay (delay);
                total_bytes += 8 + (int64) length;
                if (length < 8 || length > EncoderFormat.MAX_FRAME_BYTES ||
                    total_bytes > EncoderFormat.MAX_ANIMATION_BYTES) {
                    throw new ImageError.MEMORY ("Invalid animation staging byte count");
                }
                var frame = read_frame (input, index, (int) length);
                if (index > 0 && (frame.width () != frames[0].width () ||
                    frame.height () != frames[0].height ())) {
                    throw new ImageError.EXPORT ("Animation frames must have one canvas size");
                }
                total_pixels += (int64) frame.width () * frame.height ();
                if (total_pixels > EncoderFormat.MAX_ANIMATION_PIXELS) {
                    throw new ImageError.MEMORY ("Animation output exceeds the total pixel budget");
                }
                if (wide && !ImageNative.verify_sequence_sdr_profile (frame)) {
                    throw new ImageError.COLOR_PROFILE ("Invalid staged WebP color profile");
                }
                frames[index] = rgba (frame, wide);
                delays[index] = (int) delay;
            }
            if (input.read_bytes (1).get_size () != 0) {
                throw new ImageError.CORRUPT ("Unexpected animation staging data");
            }
            input.close ();
            Vips.Image strip;
            ImageProcessor.check (Vips.arrayjoin (frames, out strip, "across", 1, null));
            strip.set_int ("page-height", frames[0].height ());
            strip.set_int ("n-pages", frames.length);
            strip.set_int ("loop", (int) loops);
            strip.set_array_int ("delay", delays);
            var target = output + "." + capability.id;
            if (wide) {
                ImageNative.write_wide_webp_animation (strip, target, settings.quality,
                    settings.lossless);
            } else if (capability.kind == ImageFormat.WEBP) {
                ImageProcessor.check (strip.write_to_file (target, "Q", settings.quality,
                    "lossless", settings.lossless, "strip", true, null));
            } else {
                ImageProcessor.check (strip.write_to_file (target, "strip", true, null));
            }
            verify_timeline (target, frames[0].width (), frames[0].height (), delays, (int) loops);
            if (wide) {
                var encoded = Vips.Image.from_file (target, "fail_on", 2, null);
                if (encoded == null || !ImageNative.verify_sequence_sdr_profile (encoded)) {
                    throw new ImageError.COLOR_PROFILE ("Encoded WebP lost its wide-gamut profile");
                }
            }
        }

        /** Stages one bounded PNG and inspects its lazy raster before pixel evaluation. */
        private static Vips.Image read_frame (DataInputStream input, int index, int length)
                                              throws Error {
            uint8[] signature = new uint8[8];
            size_t actual;
            if (!input.read_all (signature, out actual) || actual != signature.length ||
                signature[0] != 137 || signature[1] != 80 || signature[2] != 78 ||
                signature[3] != 71 || signature[4] != 13 || signature[5] != 10 ||
                signature[6] != 26 || signature[7] != 10) {
                throw new ImageError.CORRUPT ("Invalid staged animation PNG");
            }
            var path = "/job/animation-frame-%d.png".printf (index);
            var storage = File.new_for_path (path).create (FileCreateFlags.PRIVATE);
            try {
                size_t written;
                if (!storage.write_all (signature, out written) || written != signature.length) {
                    throw new IOError.FAILED ("Incomplete animation PNG header write");
                }
                var remaining = length - signature.length;
                while (remaining > 0) {
                    var bytes = input.read_bytes (int.min (remaining, 256 * 1024));
                    if (bytes.get_size () == 0) {
                        throw new ImageError.CORRUPT ("Truncated staged animation PNG");
                    }
                    if (!storage.write_all (bytes.get_data (), out written) ||
                        written != bytes.get_size ()) {
                        throw new IOError.FAILED ("Incomplete animation PNG write");
                    }
                    remaining -= (int) written;
                }
                storage.close ();
            } finally {
                if (!storage.is_closed ()) {
                    try {
                        storage.close ();
                    } catch (Error error) {
                        debug ("Cannot close staged animation PNG: %s", error.message);
                    }
                }
            }
            var image = Vips.Image.from_file (path, "fail_on", 2, null);
            if (image == null || image.width () < 1 || image.height () < 1 ||
                image.width () > EncoderFormat.MAX_ANIMATION_EDGE ||
                image.height () > EncoderFormat.MAX_ANIMATION_EDGE || image.format () != 0 ||
                !(image.bands () in new int[] { 3, 4 })) {
                throw new ImageError.CORRUPT ("Invalid animation frame raster");
            }
            return image;
        }

        /** Normalizes mixed opaque and transparent frames without changing RGB samples. */
        private static Vips.Image rgba (Vips.Image frame, bool retain_profile) throws Error {
            Vips.Image result = frame;
            if (frame.bands () == 3) {
                Vips.Image black, opaque, alpha, joined;
                ImageProcessor.check (Vips.black (out black, frame.width (),
                    frame.height (), null));
                ImageProcessor.check (Vips.linear (black, out opaque, 0, 255, null));
                ImageProcessor.check (Vips.cast (opaque, out alpha, 0, null));
                ImageProcessor.check (Vips.bandjoin (frame, alpha, out joined, null));
                result = joined;
            }
            Vips.Image tagged;
            ImageProcessor.check (Vips.copy (result, out tagged, "interpretation", 22, null));
            // Keep only the verified common ICC for wide-gamut WebP.
            foreach (var field in tagged.fields ()) {
                if ((!retain_profile && field == "icc-profile-data") || field == "n-pages" || field == "page-height" ||
                    field == "delay" || field == "loop" || field == "exif-data" ||
                    field == "xmp-data" || field == "iptc-data" || field.has_prefix ("exif-") ||
                    field.has_prefix ("xmp-")) {
                    tagged.remove (field);
                }
            }
            return tagged;
        }

        /** Rejects codec timing changes, dropped frames or changed canvas dimensions. */
        private static void verify_timeline (string path, int width, int height, int[] delays,
                                             int loops) throws Error {
            var image = Vips.Image.from_file (path, "fail_on", 2, null);
            var pages = 0;
            var actual_loops = 0;
            if (image == null || image.width () != width || image.height () != height ||
                image.get_int ("n-pages", out pages) != 0 || pages != delays.length ||
                image.get_int ("loop", out actual_loops) != 0 || actual_loops != loops) {
                throw new ImageError.EXPORT ("Encoded animation geometry or loop count changed");
            }
            for (var index = 0; index < delays.length; index++) {
                if (ImageNative.frame_duration (image, index) != delays[index]) {
                    throw new ImageError.EXPORT ("Encoded animation frame timing changed");
                }
            }
        }
    }
}
