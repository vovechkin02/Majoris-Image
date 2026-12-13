namespace ImageKit {
    /** Encodes a rendered image into the requested destination format. */
    internal class ExportEngine : Object {
        /**
         * Writes output using the selected codec while preserving validated export settings.
         * Errors propagate to the caller.
         */
        internal static void write (Vips.Image input, string target, EncoderSettings options,
            bool source_hdr) throws Error {
            write_with_source (input, target, options, source_hdr, null);
        }

        /** Identifies valid positive source measurements without inventing absent metadata. */
        internal static bool has_source_light (Vips.Image input) {
            double cll = 0;
            double fall = 0;
            return input.get_double ("hdr-max-cll-nits", out cll) == 0 &&
                input.get_double ("hdr-max-fall-nits", out fall) == 0 &&
                cll.is_finite () && fall.is_finite () && fall > 0 && cll >= fall && cll <= 10000;
        }

        /** Stages one HDR frame with only verified mastering and regenerated light metadata. */
        internal static void write_automatic_hdr_stage (Vips.Image input, Vips.Image rendered,
                                                         string target, EncoderSettings options,
                                                         bool hdr) throws Error {
            var settings = options.snapshot ();
            settings.set_metadata_mode (ExportMetadataMode.REMOVE_ALL);
            settings.retain_hdr_mastering = ImageNative.has_mastering_payload (input);
            if (has_source_light (input)) {
                settings.measure_hdr_light = true;
            }
            write_with_source (rendered, target, settings, hdr, null, -1,
                settings.retain_hdr_mastering ? input : null);
        }

        /** Encodes with a trusted original source path only for explicit mastering retention. */
        internal static void write_with_source (Vips.Image input, string target,
            EncoderSettings options, bool source_hdr, string? mastering_source, int mastering_page = -1,
            Vips.Image? mastering_frame = null, string? metadata_donor = null) throws Error {
            Vips.Image image = input;
            var capability = options.descriptor ();
            var settings = capability.resolve (options, source_hdr);
            if (settings.metadata_mode () == ExportMetadataMode.PRESERVE ||
                settings.retain_page_metadata ||
                settings.retain_hdr_mastering != (mastering_source != null || mastering_frame != null)) {
                throw new ImageError.EXPORT ("Source metadata policy requires the metadata adapter");
            }
            capability.validate_installed (settings);
            var output_profile = capability.kind == ImageFormat.GIF || capability.uses_fixed_profile () ||
                capability.uses_precision_layout (settings) ||
                capability.uses_extended_jpeg (settings) ?
                EncoderColorProfile.SRGB : settings.color_profile ();
            if (!settings.hdr && source_hdr) {
                image = ToneMapper.map_for_export (image, output_profile);
            }
            image = apply_alpha_policy (image, settings, capability);
            // Descriptive metadata is independent of the color profile. Remove opaque
            // source blobs before encoding; verified metadata is reattached below.
            foreach (var field in image.fields ()) {
                if (settings.metadata_mode () == ExportMetadataMode.REMOVE_ALL &&
                    (field.has_prefix ("exif-") || field.has_prefix ("xmp-") ||
                    field == "exif-data" || field == "xmp-data" || field == "iptc-data" ||
                    field.has_prefix ("tiff-") || field.has_prefix ("png-comment-") ||
                    field == "comment" || field == "image-description" ||
                    field == "description" || field == "artist" || field == "copyright" ||
                    field == "document-name" || field == "page-name" || field == "software" ||
                    field == "date-time" || field == "host-computer" || field == "make" ||
                    field == "model")) {
                    image.remove (field);
                }
            }
            // Only the isolated metadata adapter may supply a donor. Do not trust
            // an identically named field loaded from an original image.
            image.remove ("imagekit-metadata-donor");
            if (metadata_donor != null) {
                image.set_string ("imagekit-metadata-donor", metadata_donor);
            }
            if (settings.hdr) {
                if (capability.supports_float_textures () || capability.kind == ImageFormat.ASTC) {
                    ImageNative.advanced_texture_write (image, target, capability.id,
                        settings.bit_depth, settings.compression);
                    return;
                }
                if (capability.is_direct_hdr (settings)) {
                    try {
                        if (mastering_frame != null) {
                            ImageNative.direct_hdr_write_retaining_frame_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                                WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                                settings.quality, direct_compression_selector (capability, settings),
                                settings.lossless, "reject", mastering_frame,
                                settings.measure_hdr_light);
                            return;
                        }
                        if (mastering_source != null && mastering_page >= 0) {
                            ImageNative.direct_hdr_write_retaining_item_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                                WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                                settings.quality, direct_compression_selector (capability, settings),
                                settings.lossless, "reject", mastering_source,
                                mastering_page, settings.measure_hdr_light);
                            return;
                        }
                        if (mastering_source != null) {
                            ImageNative.direct_hdr_write_retaining_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                                WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                                settings.quality, direct_compression_selector (capability, settings),
                                settings.lossless, "reject", mastering_source,
                                settings.measure_hdr_light);
                            return;
                        }
                        ImageNative.direct_hdr_write_policy (image, target, capability.id,
                            settings.bit_depth,
                            capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                            WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                            settings.quality, direct_compression_selector (capability, settings),
                            settings.lossless,
                            "reject", settings.measure_hdr_light);
                    } catch (Error error) {
                        throw new ImageError.EXPORT ("%s", error.message);
                    }
                    return;
                }
                if (capability.uses_portable_writer ()) {
                    write_portable (image, target, capability.id);
                    return;
                }
                if (capability.uses_gain_map ()) {
                    try {
                        ImageNative.ultra_encode (image, target, settings.quality);
                        if (!ImageNative.ultra_probe (target)) {
                            throw new ImageError.EXPORT ("Encoded gain map cannot be reopened");
                        }
                    } catch (Error error) {
                        throw new ImageError.EXPORT ("%s", error.message);
                    }
                    return;
                }
                if (capability.kind == ImageFormat.OPEN_EXR) {
                    var layout = settings.compression in new string[] { "none", "deflate", "lzw" } ?
                        "scanline" : settings.compression;
                    ImageNative.exr_encode_layout (image, target, settings.bit_depth, layout);
                    return;
                }
                if (capability.kind == ImageFormat.JPEG_XL) {
                    ImageNative.jxl_encode (image, target, settings.bit_depth, settings.quality,
                        settings.lossless);
                    return;
                }
                if (capability.kind == ImageFormat.TIFF) {
                    ImageNative.tag_linear (image);
                    ImageProcessor.check (image.write_to_file (target, "compression",
                        tiff_compression_selector (settings.compression, false),
                        null));
                    return;
                }
                throw new ImageError.EXPORT (_("This encoder has no verified HDR output path."));
            }
            var heif = capability.kind == ImageFormat.AVIF || capability.kind == ImageFormat.HEIF;
            var profile = output_profile.token ();
            var encoded = ImageNative.convert_profile (image, profile,
                settings.bit_depth > 8 ? 16 : 8);
            // These describe the internal working image, not encoded pixels.
            foreach (var field in encoded.fields ()) {
                if (field.has_prefix ("majoris-image-")) {
                    encoded.remove (field);
                }
            }
            if (capability.uses_extended_jpeg (settings)) {
                ImageNative.jpeg_precision_write (encoded, target, settings.bit_depth,
                    settings.quality, settings.lossless);
                return;
            }
            if (capability.uses_precision_layout (settings)) {
                try {
                    ImageNative.precision_write_quality (encoded, target, capability.id,
                        settings.bit_depth, EncoderFormat.precision_layout (settings), settings.lossless,
                        settings.quality);
                } catch (Error error) {
                    throw new ImageError.EXPORT ("%s", error.message);
                }
                return;
            }
            if (capability.kind == ImageFormat.JPEG_2000_CODESTREAM) {
                try {
                    ImageNative.j2k_write (encoded, target, settings.quality, settings.lossless);
                } catch (Error error) {
                    throw new ImageError.EXPORT ("%s", error.message);
                }
                return;
            }
            if (capability.uses_raster_adapter ()) {
                try {
                    var raster_id = capability.id;
                    if ((capability.kind == ImageFormat.KTX2 &&
                         settings.compression in new string[] { "zlib", "zstd" }) ||
                        (capability.kind == ImageFormat.BMP &&
                         settings.compression in new string[] { "rgb565", "rgb555", "bgra", "rle4", "rle8" }) ||
                        (capability.kind == ImageFormat.TGA &&
                         settings.compression in new string[] { "none", "rle" }) ||
                        (capability.kind in new ImageFormat[] { ImageFormat.PSD, ImageFormat.PSB } &&
                         settings.compression in new string[] { "none", "rle", "zip" }) ||
                        (capability.kind == ImageFormat.PAM && settings.compression in
                            new string[] { "grayscale", "grayscale-alpha" }) ||
                        (capability.kind == ImageFormat.BMP &&
                         settings.compression in new string[] { "indexed1", "indexed4", "indexed8" })) {
                        raster_id += "-" + settings.compression;
                    }

                    ImageNative.raster_write (encoded, target, raster_id);
                } catch (Error error) {
                    throw new ImageError.EXPORT ("%s", error.message);
                }
                return;
            }
            if (capability.uses_portable_writer ()) {
                write_portable (encoded, target, capability.id);
                return;
            }
            if (heif) {
                if (metadata_donor != null) {
                    ImageNative.apply_metadata_donor (encoded, metadata_donor);
                }
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality,
                    "bitdepth", settings.bit_depth, "lossless", settings.lossless, null));
            } else if (capability.kind == ImageFormat.WEBP || capability.kind == ImageFormat.JPEG_XL) {
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality,
                    "lossless", settings.lossless, null));
            } else if (capability.kind == ImageFormat.JPEG_2000) {
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality,
                    "lossless", settings.lossless, null));
            } else if (capability.kind == ImageFormat.GIF) {
                // GIF quantizes to an SDR palette; do not claim exact pixel or ICC retention.
                ImageProcessor.check (encoded.write_to_file (target, "strip", true, null));
                return;
            } else if (capability.kind == ImageFormat.PNG) {
                var level = settings.png_compression_level ();
                var filter = level == 0 ? Vips.PngFilter.NONE :
                    level <= 3 ? Vips.PngFilter.SUB : Vips.PngFilter.ALL;
#if WORKER_PROFILING
                int64 started = get_monotonic_time ();
#endif
                ImageProcessor.check (encoded.write_to_file (target, "compression",
                    level, "filter", filter, null));
#if WORKER_PROFILING
                stderr.printf ("ImageKit-profile worker-png-encode %" + int64.FORMAT + " 1\n",
                    get_monotonic_time () - started);
#endif
            } else if (capability.kind == ImageFormat.TIFF) {
                ImageProcessor.check (encoded.write_to_file (target, "compression",
                    tiff_compression_selector (settings.compression, false),
                    null));
            } else if (capability.kind == ImageFormat.JPEG) {
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality, null));
            } else {
                throw new ImageError.EXPORT (_("This encoder has no verified SDR output path."));
            }
            if (profile == "source") {
                ImageNative.verify_source_icc (image, target);
            }
        }

        /** Preserves the export error category for native portable saver failures. */
        private static void write_portable (Vips.Image image, string target, string format)
                                            throws Error {
            try {
                ImageNative.portable_write (image, target, format);
            } catch (Error error) {
                throw new ImageError.EXPORT ("%s", error.message);
            }
        }

        /** Converts a normalized sRGB background component to linear reference-white units. */
        private static double background_linear (double value) {
            return value <= 0.04045 ? value / 12.92 :
                Math.pow ((value + 0.055) / 1.055, 2.4);
        }

        /** Selects PNG's actual Deflate level or the native TIFF compression identifier. */
        private static int direct_compression_selector (EncoderFormat capability, EncoderSettings settings) {
            return capability.kind == ImageFormat.PNG ? settings.png_compression_level () :
                tiff_compression_selector (settings.compression, true);
        }

        /** Maps validated TIFF compression tokens to libvips or direct HDR selectors. */
        private static int tiff_compression_selector (string compression, bool direct) {
            switch (compression) {
            case "none":
                return 0;
            case "packbits":
                return 3;
            case "lzw":
                return 5;
            case "zstd":
                return 7;
            default:
                return direct ? 6 : 2;
            }
        }

        /** Applies the selected alpha policy in linear working space. */
        private static Vips.Image apply_alpha_policy (Vips.Image image, EncoderSettings settings,
                                                       EncoderFormat capability) throws Error {
            if (!image.has_alpha ()) {
                return image;
            }
            var continuous = capability.supports_alpha (settings.hdr, settings);
            var mode = settings.get_alpha_policy ();
            if (mode == ExportAlphaMode.PRESERVE && continuous) {
                return image;
            }
            var alpha = FloatOps.extract_bands (image, 3);
            var rgb = FloatOps.extract_bands (image, 0, 3);
            if (mode == ExportAlphaMode.PRESERVE) {
                // Transported pixels can contain an entirely opaque alpha channel.
                // Allow that case without silently losing meaningful transparency.
                double minimum;
                ImageProcessor.check (Vips.minimum (alpha, out minimum, null));
                if (minimum < 0.999999 || !minimum.is_finite ()) {
                    throw new ImageError.EXPORT (
                        _("This encoder cannot preserve transparency; choose a background."));
                }
            } else if (mode == ExportAlphaMode.COMPOSITE) {
                // Straight-alpha composition in the working linear space. Background
                // white is SDR reference white, including for HDR output.
                var background = new double[] { background_linear (settings.background_red),
                    background_linear (settings.background_green),
                    background_linear (settings.background_blue) };
                // Resampling can introduce small excursions outside the alpha range.
                alpha = FloatOps.minimum (FloatOps.nonnegative (alpha),
                    FloatOps.scale_offset (alpha, 0, 1));
                var inverse = FloatOps.scale_offset (alpha, -1, 1);
                var red = composite_band (rgb, alpha, inverse, 0, background[0]);
                var green = composite_band (rgb, alpha, inverse, 1, background[1]);
                var blue = composite_band (rgb, alpha, inverse, 2, background[2]);
                rgb = FloatOps.join_bands (FloatOps.join_bands (red, green), blue);
            }
            Vips.Image tagged;
            ImageProcessor.check (Vips.copy (rgb, out tagged, "interpretation", 28, null));
            tagged.set_int ("majoris-image-working-linear", 1);
            return tagged;
        }

        /** Composites one straight RGB channel lazily without allocating a full image buffer. */
        private static Vips.Image composite_band (Vips.Image rgb, Vips.Image alpha,
                                                   Vips.Image inverse, int channel,
                                                   double background) throws Error {
            var foreground = FloatOps.multiply (FloatOps.extract_bands (rgb, channel), alpha);
            return FloatOps.add (foreground, FloatOps.scale_offset (inverse, background));
        }
    }
}
