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
                settings.max_cll_nits = settings.max_fall_nits = -1;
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
            if (options.format == "exr" && options.compression == "source-channels") {
                throw new ImageError.EXPORT ("OpenEXR source-channel copy requires the original source");
            }
            var settings = capability.resolve (options, source_hdr);
            if (settings.metadata_mode () in new ExportMetadataMode[] {
                    ExportMetadataMode.REMOVE_GPS,
                    ExportMetadataMode.REMOVE_IDENTIFYING,
                    ExportMetadataMode.COMPATIBLE
                } ||
                settings.retain_page_metadata ||
                settings.retain_hdr_mastering != (mastering_source != null || mastering_frame != null)) {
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
            var output_profile = capability.kind == ImageFormat.GIF || capability.uses_fixed_profile () ||
                EncoderLayouts.uses_precision_layout (capability, settings) ||
                EncoderLayouts.uses_extended_jpeg (capability, settings) ?
                EncoderColorProfile.SRGB : settings.color_profile ();
            if (!settings.hdr && source_hdr) {
                image = ToneMapper.map_for_export (image, settings.tone_mapping (), output_profile);
            }
            // Opaque formats with no interoperable alpha default to a black composite.
            if ((capability.uses_fixed_profile () || EncoderLayouts.uses_precision_layout (capability, settings) ||
                EncoderLayouts.uses_extended_jpeg (capability, settings)) &&
                !capability.supports_alpha (settings.hdr, settings) &&
                settings.get_alpha_policy () == ExportAlphaMode.LEGACY) {
                settings.set_alpha_policy (EncoderLayouts.texture_compression (capability, settings) in
                    new string[] { "bc4", "bc5", "bc4-snorm", "bc5-snorm" } ?
                    ExportAlphaMode.PRESERVE : ExportAlphaMode.AUTOMATIC);
            }
            image = apply_alpha_policy (image, settings, capability);
            // Privacy policy is independent of the color profile. Remove opaque
            // source blobs before encoding; filtered metadata is reattached below.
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
                if (EncoderLayouts.supports_advanced_textures (capability) || EncoderLayouts.uses_astc_profile (capability, settings)) {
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
                                settings.max_cll_nits, settings.max_fall_nits);
                            return;
                        }
                        if (mastering_source != null && mastering_page >= 0) {
                            ImageNative.direct_hdr_write_retaining_item_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                                WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                                settings.quality, direct_compression_selector (capability, settings),
                                settings.lossless, "reject", mastering_source,
                                mastering_page, settings.max_cll_nits, settings.max_fall_nits);
                            return;
                        }
                        if (mastering_source != null) {
                            ImageNative.direct_hdr_write_retaining_mastering (image, target,
                                capability.id, settings.bit_depth,
                                capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                                WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                                settings.quality, direct_compression_selector (capability, settings),
                                settings.lossless, "reject", mastering_source,
                                settings.max_cll_nits, settings.max_fall_nits);
                            return;
                        }
                        ImageNative.direct_hdr_write_policy (image, target, capability.id,
                            settings.bit_depth,
                            capability.representation (settings) == HdrRepresentation.HLG ? 18 : 16,
                            WorkingColor.REFERENCE_WHITE_NITS, capability.direct_peak (settings),
                            settings.quality, direct_compression_selector (capability, settings),
                            settings.lossless,
                            "reject", settings.mastering_mode ().token (),
                            settings.mastering_min_nits, settings.mastering_max_nits,
                            settings.max_cll_nits, settings.max_fall_nits);
                    } catch (Error error) {
                        throw new ImageError.EXPORT ("%s", error.message);
                    }
                    return;
                }
                if (capability.uses_portable_writer ()) {
                    write_portable (image, target, capability.kind == ImageFormat.PFM &&
                        settings.compression == "grayscale" ? "pfm-gray" : capability.id);
                    return;
                }
                if (capability.is_png_gain_map (settings)) {
                    var mode = capability.representation (settings);
                    int transfer = settings.uses_hlg_gain_map_profile () ? 18 :
                        mode == HdrRepresentation.GAIN_MAP_HDR_BASE || mode == HdrRepresentation.GAIN_MAP_HDR_BASE_RGB ? 16 : 13;
                    ImageNative.png_gain_map_write (image, target, transfer,
                        (mode == HdrRepresentation.GAIN_MAP_RGB ||
                            mode == HdrRepresentation.GAIN_MAP_HDR_BASE_RGB ||
                            mode == HdrRepresentation.GAIN_MAP_HLG_BASE_RGB) ? 3 : 1);
                    return;
                }
                if (capability.is_jxl_gain_map (settings)) {
                    var mode = capability.representation (settings);
                    if (settings.uses_hlg_gain_map_profile ()) {
                        ImageNative.jxl_gain_map_write_hlg (image, target,
                            mode == HdrRepresentation.GAIN_MAP_HLG_BASE_RGB);
                    } else {
                        ImageNative.jxl_gain_map_write_profile (image, target,
                            mode == HdrRepresentation.GAIN_MAP_HDR_BASE || mode == HdrRepresentation.GAIN_MAP_HDR_BASE_RGB,
                            mode == HdrRepresentation.GAIN_MAP_RGB || mode == HdrRepresentation.GAIN_MAP_HDR_BASE_RGB);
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
                    if (EncoderLayouts.uses_precision_layout (capability, settings)) {
                        ImageNative.precision_write (image, target, capability.id,
                            settings.bit_depth, EncoderLayouts.precision_layout (capability, settings));
                        return;
                    }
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
            if (EncoderLayouts.uses_extended_jpeg (capability, settings)) {
                ImageNative.jpeg_precision_write (encoded, target, settings.bit_depth,
                    settings.quality, settings.lossless);
                return;
            }
            if (EncoderLayouts.uses_precision_layout (capability, settings)) {
                try {
                    ImageNative.precision_write_quality (encoded, target, capability.id,
                        settings.bit_depth, EncoderLayouts.precision_layout (capability, settings), settings.lossless,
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
            if (EncoderLayouts.uses_astc_profile (capability, settings) ||
                (EncoderLayouts.supports_advanced_textures (capability) && EncoderLayouts.texture_compression (capability, settings) in new string[] { "bc7-mode6", "bc7-balanced", "bc7-linear" })) {
                ImageNative.advanced_texture_write (encoded, target, capability.id,
                    settings.bit_depth, settings.compression);
                return;
            }
            if (capability.uses_raster_adapter ()) {
                try {
                    var raster_id = capability.id;
                    if (EncoderLayouts.uses_basis (capability, settings) ||
                        EncoderLayouts.texture_outer_compression (capability, settings) != "" ||
                        EncoderLayouts.supercompressed_block (capability, settings) != "" ||
                        ((capability.kind == ImageFormat.DDS || capability.kind == ImageFormat.KTX ||
                         capability.kind == ImageFormat.KTX2) &&
                         settings.compression in new string[] { "bc1", "bc2", "bc3", "bc4", "bc5",
                             "bc4-snorm", "bc5-snorm" }) ||
                        (capability.kind == ImageFormat.KTX2 &&
                         settings.compression in new string[] { "zlib", "zstd" }) ||
                        (capability.kind == ImageFormat.BMP &&
                         settings.compression in new string[] { "rgb565", "rgb555", "bgra", "rle4", "rle8" }) ||
                        (capability.kind == ImageFormat.TGA &&
                         settings.compression in new string[] { "none", "rle" }) ||
                        (capability.kind in new ImageFormat[] { ImageFormat.PSD, ImageFormat.PSB } &&
                         settings.compression in new string[] { "none", "rle", "zip" }) ||
                        (capability.kind == ImageFormat.PAM && settings.compression in
                            new string[] { "grayscale", "grayscale-alpha" }) ||
                        (capability.kind == ImageFormat.ICO && settings.compression == "dib") ||
                        (capability.kind in new ImageFormat[] { ImageFormat.BMP, ImageFormat.ICO } &&
                         settings.compression in new string[] { "indexed1", "indexed4", "indexed8" }) ||
                        (capability.kind == ImageFormat.ICNS &&
                         settings.compression in new string[] { "mono", "jp2", "indexed4", "indexed8" })) {
                        raster_id += "-" + settings.compression;
                    }
                    if (raster_id == "ktx2-none-zstd" || raster_id == "ktx2-none-zlib") {
                        raster_id = "ktx2" + EncoderLayouts.texture_outer_compression (capability, settings);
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
            case "planar":
                return direct ? 8 : 2;
            case "tiled":
                return direct ? 9 : 2;
            case "grayscale":
                return direct ? 10 : 2;
            case "grayscale-alpha":
                return direct ? 11 : 2;
            default:
                return direct ? 6 : 2;
            }
        }

        /** Applies the selected alpha policy in linear working space. */
        private static Vips.Image apply_alpha_policy (Vips.Image image, EncoderSettings settings,
                                                       EncoderFormat capability) throws Error {
            if (!image.has_alpha () || settings.get_alpha_policy () == ExportAlphaMode.LEGACY) {
                return image;
            }
            var continuous = capability.supports_alpha (settings.hdr, settings);
            var mode = settings.get_alpha_policy ();
            if (mode == ExportAlphaMode.AUTOMATIC) {
                mode = (continuous || EncoderLayouts.texture_compression (capability, settings) in new string[] { "bc4", "bc5",
                    "bc4-snorm", "bc5-snorm" }) ?
                    ExportAlphaMode.PRESERVE : ExportAlphaMode.COMPOSITE;
            }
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
