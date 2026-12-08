namespace ImageKit {
    /** Compatibility adapter for independently authored SDR/HDR renditions. */
    internal sealed class GainMapPairExporter : Object {
        /** Bounds the two aligned input buffers and their staged representations. */
        private const int64 MAX_GAIN_MAP_PAIR_PIXELS = 160 * 1024 * 1024 / 14;

        /** Stages and publishes the shared independent rendition-pair operation. */
        internal static async void encode (EncoderRegistry registry, WorkerClient worker,
            PixelBuffer sdr, PixelBuffer hdr,
            File destination, string base_transfer, int pair_primaries, string pair_icc,
            Cancellable? cancel) throws Error {
            if (sdr.width != hdr.width || sdr.height != hdr.height ||
                (int64) sdr.width * sdr.height > MAX_GAIN_MAP_PAIR_PIXELS ||
                !(base_transfer in new string[] { "srgb", "pq", "hlg" })) {
                throw new ImageError.EXPORT ("Invalid gain-map rendition geometry or base transfer");
            }
            // Both input buffers are immutable and staged before binding into the sandbox.
            var stop = cancel ?? new Cancellable ();
            var parser = new Json.Parser ();
            parser.load_from_data (yield registry.installed_encoders (stop));
            var basename = destination.get_basename ();
            var name = basename == null ? "" : basename.down ();
            string format;
            if (name.has_suffix (".png")) {
                format = "png";
            } else if (name.has_suffix (".jxl")) {
                format = "jxl";
            } else if (name.has_suffix (".jpg") || name.has_suffix (".jpeg")) {
                format = "uhdr";
            } else if (name.has_suffix (".heif") || name.has_suffix (".heic")) {
                format = "heif";
            } else if (name.has_suffix (".avif")) {
                format = "avif";
            } else {
                throw new ImageError.EXPORT ("Unsupported gain-map rendition pair destination");
            }
            var ultra = format in new string[] { "uhdr", "heif", "avif" };
            if (pair_icc != "" && (ultra || pair_primaries != 0)) {
                throw new ImageError.EXPORT ("Custom ICC requires a PNG or JPEG XL rendition pair");
            }
            if (ultra && (base_transfer != "srgb" || sdr.width < 8 || sdr.height < 8 ||
                sdr.width > 8192 || sdr.height > 8192 ||
                (int64) sdr.width * sdr.height > 160 * 1024 * 1024 / 32)) {
                throw new ImageError.EXPORT ("Ultra HDR rendition pair geometry or transfer unsupported");
            }
            var flag = format + "-gain-map-pair" + (pair_icc != "" ?
                (base_transfer == "srgb" ? "-icc" : "-icc-hdr") :
                pair_primaries == 0 ? "" : "-primaries");
            if (!parser.get_root ().get_object ().get_boolean_member_with_default (flag, false)) {
                throw new ImageError.CODEC_MISSING ("Update the worker for the requested rendition pair");
            }
            var settings = new ExportOptions ();
            settings.format = format;
            settings.hdr = true;
            settings.bit_depth = 0;
            settings.metadata = "remove-all";
            settings.hdr_representation = ultra ? "gain-map" :
                base_transfer == "srgb" ? "gain-map-rgb" :
                base_transfer == "pq" ? "gain-map-hdr-base-rgb" : "gain-map-hlg-base-rgb";
            settings.validate ();
            var low = yield WorkerClient.stage_pixels (sdr, stop);
            var high = yield WorkerClient.stage_pixels (hdr, stop);
            void* protected_source = null;
            string? output = null;
            try {
                protected_source = yield ExportTransaction.prepare_export (low.file, destination, stop);
                var operation = ultra ? "export-ultra-pair" :
                    format == "png" ? "export-png-pair" : "export-jxl-pair";
                output = yield worker.run (low.file, operation, null, stop, 0, null, settings,
                    false, protected_source, "none", high.file, pair_primaries, pair_icc);
                var payload = yield ExportTransaction.transfer_output (output + "." + settings.format, destination,
                    protected_source, ExportTransaction.MAX_EXPORT_BYTES, stop);
                if (payload != null) {
                    yield publish_non_native_async (destination, payload, stop);
                }
            } finally {
                if (output != null) {
                    WorkerClient.cleanup (output);
                }
                ExportTransaction.release_export_source (protected_source);
            }
        }
    }
}
