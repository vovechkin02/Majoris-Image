namespace ImageKit {
    /** Isolates independent rendition authoring from ordinary worker conversion. */
    internal sealed class GainMapPairWriter : Object {
        /** Validates both canonical inputs and the fixed independent-pair export contract. */
        internal static void write (string source, string output,
                                                WorkerRequest request, string edge,
                                                string format) throws Error {
            var settings = request.export_options;
            var mode = settings.hdr_representation;
            var ultra = format in new string[] { "uhdr", "heif", "avif" };
            if (edge != "0" || request.export_selection != "none" ||
                (ultra ? request.version != 5 : !(request.version in new int[] { 14, 15 })) ||
                (request.pair_icc != "" && (ultra || request.pair_primaries != 0)) ||
                request.options.page != 0 ||
                request.sequence_frames != 0 || request.hdr_hint != -1 ||
                !request.transform.is_default () || settings.format != format ||
                !settings.hdr || settings.dynamic_range != "legacy" ||
                settings.metadata != "remove-all" || settings.retain_hdr_mastering ||
                settings.retain_page_metadata || settings.has_hdr_metadata () ||
                settings.has_sequence_policy () || settings.profile != "source" ||
                settings.reference_white_nits != 203 || settings.peak_luminance_nits != 0 ||
                settings.hdr_gamut_policy != "reject" || settings.bit_depth != 0 ||
                settings.width != 0 || settings.height != 0 || settings.scale != 1 ||
                settings.alpha_mode != "legacy" ||
                (ultra ? mode != "gain-map" : !(mode in new string[] { "gain-map-rgb",
                    "gain-map-hdr-base-rgb", "gain-map-hlg-base-rgb" })) ||
                ImageNative.media_validate_pixels (source) != 1 ||
                ImageNative.media_validate_pixels ("/alternate-source") != 1) {
                throw new ImageError.EXPORT ("Invalid gain-map rendition pair request");
            }
            settings.validate ();
            var low = ImageNative.read_pixels (source);
            var high = ImageNative.read_pixels ("/alternate-source");
            int transfer = mode == "gain-map-rgb" ? 13 : mode == "gain-map-hdr-base-rgb" ? 16 : 18;
            try {
                if (request.pair_icc != "") {
                    var profile = Base64.decode (request.pair_icc);
                    if (Base64.encode (profile) != request.pair_icc) {
                        throw new ImageError.COLOR_PROFILE ("Invalid custom ICC profile encoding");
                    }
                    if (format == "png") {
                        ImageNative.png_gain_map_write_pair_icc_transfer (low, high, output + ".png",
                            transfer, profile);
                    } else {
                        ImageNative.jxl_gain_map_write_pair_icc (low, high, output + ".jxl",
                            transfer, profile);
                    }
                } else if (format == "png") {
                    ImageNative.png_gain_map_write_pair_primaries (low, high, output + ".png",
                        transfer, request.pair_primaries);
                } else if (format == "jxl") {
                    ImageNative.jxl_gain_map_write_pair_primaries (low, high, output + ".jxl",
                        transfer, request.pair_primaries);
                } else {
                    var container = format == "uhdr" ? 0 : format == "heif" ? 1 : 2;
                    ImageNative.ultra_encode_pair_primaries (low, high, output + "." + format,
                        container, request.pair_primaries == 0 ? 1 : request.pair_primaries);
                }
            } catch (Error error) {
                throw new ImageError.EXPORT ("Gain-map rendition pair: %s", error.message);
            }
        }
    }
}
