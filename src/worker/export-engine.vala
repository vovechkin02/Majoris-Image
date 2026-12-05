namespace ImageKit {
    /** Encodes a rendered image into the requested destination format. */
    public class ExportEngine : Object {
        /**
         * Writes output using the selected codec while preserving validated export settings.
         * Errors propagate to the caller.
         */
        public static void write (Vips.Image input, string target, ExportOptions options,
            bool source_hdr) throws Error {
            write_with_source (input, target, options, source_hdr, null);
        }

        /** Encodes with a trusted original source path only for explicit mastering retention. */
        internal static void write_with_source (Vips.Image input, string target,
            ExportOptions options, bool source_hdr, string? mastering_source, int mastering_page = -1) throws Error {
            Vips.Image image = input;
            var capability = EncoderFormat.lookup (options.format);
            var settings = capability.resolve (options, source_hdr);
            if (settings.metadata == "remove-gps" || settings.metadata == "remove-identifying" ||
                settings.retain_page_metadata ||
                settings.retain_hdr_mastering != (mastering_source != null)) {
                throw new ImageError.EXPORT ("Source metadata policy requires the metadata adapter");
            }
            capability.validate_installed (settings);
            if (settings.width > 0 || settings.height > 0 || settings.scale != 1) {
                var alpha = image.has_alpha ();
                if (alpha) {
                    Vips.Image premultiplied;
                    ImageProcessor.check (Vips.premultiply (image, out premultiplied,
                        "max_alpha", 1.0, null));
                    image = premultiplied;
                }
                double scale = settings.width > 0 ? (double) settings.width / image.width ()
                    : settings.height > 0 ? (double) settings.height / image.height ()
                    : settings.scale;
                if (settings.width > 0 && settings.height > 0) {
                    scale = double.min (scale, (double) settings.height / image.height ());
                }
                Vips.Image resized;
                if (!settings.maintain_aspect && settings.width > 0 && settings.height > 0) {
                    ImageProcessor.check (Vips.resize (image, out resized,
                        (double) settings.width / image.width (), "vscale",
                        (double) settings.height / image.height (), null));
                } else {
                    ImageProcessor.check (Vips.resize (image, out resized, scale, null));
                }
                image = resized;
                if (alpha) {
                    Vips.Image straight;
                    ImageProcessor.check (Vips.unpremultiply (image, out straight,
                        "max_alpha", 1.0, null));
                    image = straight;
                }
            }
            if (!settings.hdr && source_hdr) {
                image = ToneMapper.map (image, settings.tone_mode);
            }
            // Opaque formats with no interoperable alpha default to a black composite.
            if (capability.uses_fixed_profile () && !capability.supports_alpha (settings.hdr, settings) &&
                settings.alpha_mode == "legacy") {
                settings.alpha_mode = "automatic";
            }
            image = apply_alpha_policy (image, settings, capability);
            // Privacy policy is independent of the color profile. Remove opaque
            // source blobs before encoding; filtered metadata is reattached below.
            foreach (var field in image.fields ()) {
                if (settings.metadata == "remove-all" &&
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
            if (settings.hdr) {
                if (capability.is_direct_hdr (settings)) {
                    try {
                        if (mastering_source != null && mastering_page >= 0) {
                            ImageNative.direct_hdr_write_retaining_item_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == "hlg" ? 18 : 16,
                                settings.reference_white_nits, capability.direct_peak (settings),
                                settings.quality, settings.compression == "none" ? 0 : 6,
                                settings.lossless, settings.hdr_gamut_policy, mastering_source,
                                mastering_page, settings.max_cll_nits, settings.max_fall_nits);
                            return;
                        }
                        if (mastering_source != null) {
                            ImageNative.direct_hdr_write_retaining_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == "hlg" ? 18 : 16,
                                settings.reference_white_nits, capability.direct_peak (settings),
                                settings.quality, settings.compression == "none" ? 0 : 6,
                                settings.lossless, settings.hdr_gamut_policy, mastering_source,
                                settings.max_cll_nits, settings.max_fall_nits);
                            return;
                        }
                        ImageNative.direct_hdr_write_policy (image, target, capability.id,
                            settings.bit_depth,
                            capability.representation (settings) == "hlg" ? 18 : 16,
                            settings.reference_white_nits, capability.direct_peak (settings),
                            settings.quality, settings.compression == "none" ? 0 :
                            settings.compression == "lzw" ? 5 : 6, settings.lossless,
                            settings.hdr_gamut_policy, settings.mastering_display,
                            settings.mastering_min_nits, settings.mastering_max_nits,
                            settings.max_cll_nits, settings.max_fall_nits);
                    } catch (Error error) {
                        throw new ImageError.EXPORT ("%s", error.message);
                    }
                    return;
                }
                if (capability.uses_portable_writer ()) {
                    write_portable (image, target, capability.id);
                    return;
                }
                if (capability.is_jxl_gain_map (settings)) {
                    var mode = capability.representation (settings);
                    if (settings.uses_hlg_gain_map_profile ()) {
                        ImageNative.jxl_gain_map_write_hlg (image, target,
                            mode == "gain-map-hlg-base-rgb");
                    } else {
                        ImageNative.jxl_gain_map_write_profile (image, target,
                            mode == "gain-map-hdr-base" || mode == "gain-map-hdr-base-rgb",
                            mode == "gain-map-rgb" || mode == "gain-map-hdr-base-rgb");
                    }
                    return;
                }
                if (capability.uses_gain_map ()) {
                    try {
                        ImageNative.ultra_encode (image, target, capability.gain_map_container (),
                            settings.quality);
                        if (!ImageNative.ultra_probe (target)) {
                            throw new ImageError.EXPORT ("Encoded gain map cannot be reopened");
                        }
                    } catch (Error error) {
                        throw new ImageError.EXPORT ("%s", error.message);
                    }
                    return;
                }
                if (capability.kind == EncoderKind.EXR) {
                    ImageNative.exr_encode (image, target, settings.bit_depth);
                    return;
                }
                if (capability.kind == EncoderKind.JXL) {
                    ImageNative.jxl_encode (image, target, settings.bit_depth, settings.quality,
                        settings.lossless);
                    return;
                }
                if (capability.kind == EncoderKind.TIFF) {
                    ImageNative.tag_linear (image);
                    ImageProcessor.check (image.write_to_file (target, "compression",
                        settings.compression == "none" ? 0 : settings.compression == "lzw" ? 5 : 2,
                        null));
                    return;
                }
                throw new ImageError.EXPORT (_("This encoder has no verified HDR output path."));
            }
            var heif = capability.kind == EncoderKind.AVIF || capability.kind == EncoderKind.HEIF;
            var profile = capability.kind == EncoderKind.GIF || capability.uses_fixed_profile ()
                ? "srgb" : settings.profile;
            var encoded = ImageNative.convert_profile (image, profile,
                settings.bit_depth > 8 ? 16 : 8);
            // These describe the internal working image, not encoded pixels.
            foreach (var field in encoded.fields ()) {
                if (field.has_prefix ("majoris-image-")) {
                    encoded.remove (field);
                }
            }
            if (capability.uses_raster_adapter ()) {
                try {
                    ImageNative.raster_write (encoded, target, capability.id);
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
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality,
                    "bitdepth", settings.bit_depth, "lossless", settings.lossless, null));
            } else if (capability.kind == EncoderKind.WEBP || capability.kind == EncoderKind.JXL) {
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality,
                    "lossless", settings.lossless, null));
            } else if (capability.kind == EncoderKind.JP2) {
                ImageProcessor.check (encoded.write_to_file (target, "Q", settings.quality,
                    "lossless", settings.lossless, null));
            } else if (capability.kind == EncoderKind.GIF) {
                // GIF quantizes to an SDR palette; do not claim exact pixel or ICC retention.
                ImageProcessor.check (encoded.write_to_file (target, "strip", true, null));
                return;
            } else if (capability.kind == EncoderKind.PNG) {
                ImageProcessor.check (encoded.write_to_file (target, "compression",
                    settings.compression == "none" ? 0 : 6, null));
            } else if (capability.kind == EncoderKind.TIFF) {
                ImageProcessor.check (encoded.write_to_file (target, "compression",
                    settings.compression == "none" ? 0 : settings.compression == "lzw" ? 5 : 2,
                    null));
            } else if (capability.kind == EncoderKind.JPEG) {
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

        /** Applies explicit alpha policy after resizing and HDR-to-SDR tone mapping. */
        private static Vips.Image apply_alpha_policy (Vips.Image image, ExportOptions settings,
                                                       EncoderFormat capability) throws Error {
            if (!image.has_alpha () || settings.alpha_mode == "legacy") {
                return image;
            }
            var continuous = capability.supports_alpha (settings.hdr, settings);
            var mode = settings.alpha_mode;
            if (mode == "automatic") {
                mode = continuous ? "preserve" : "composite";
            }
            if (mode == "preserve" && continuous) {
                return image;
            }
            var alpha = FloatOps.extract_bands (image, 3);
            var rgb = FloatOps.extract_bands (image, 0, 3);
            if (mode == "preserve") {
                // Transported pixels can contain an entirely opaque alpha channel.
                // Allow that case without silently losing meaningful transparency.
                double minimum;
                ImageProcessor.check (Vips.minimum (alpha, out minimum, null));
                if (minimum < 0.999999 || !minimum.is_finite ()) {
                    throw new ImageError.EXPORT (
                        _("This encoder cannot preserve transparency; choose a background."));
                }
            } else if (mode == "composite") {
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
