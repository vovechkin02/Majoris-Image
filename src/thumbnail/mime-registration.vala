namespace ImageKit {
    /** Selects the registration inventory without changing the installed command syntax. */
    [CCode (has_type_id = false)]
    internal enum RegistrationMode {
        /** Reproducible package baseline. */
        BASELINE,
        /** Installed native decoder catalog. */
        NATIVE,
        /** Installed native and Glycin decoder catalogs. */
        GLYCIN,
        /** Automatically select the build's Glycin policy. */
        SYSTEM;

        /** Parses the external command-line mode exactly. */
        internal static RegistrationMode parse (string value) throws Error {
            switch (value) {
                case "baseline":
                    return BASELINE;
                case "native":
                    return NATIVE;
                case "glycin":
                    return GLYCIN;
                case "system":
                    return SYSTEM;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Unknown thumbnail registration mode");
            }
        }

        /** Determines whether this mode includes installed Glycin loaders. */
        internal bool includes_glycin () {
#if HAVE_GLYCIN
            return this == GLYCIN || this == SYSTEM;
#else
            return this == GLYCIN;
#endif
        }
    }

    /** Generates deterministic desktop thumbnail registration from validated reader facts. */
    internal sealed class ThumbnailRegistration : Object {
        /** Checks the same HEIF plugin requirements as native decoder discovery. */
        private static bool glycin_available (string mime) {
            if (ImageRegistrationNative.same_mime (mime, "image/avif")) {
                return ImageRegistrationNative.have_decoder (
                    ImageRegistrationNative.CompressionFormat.AV1) != 0;
            }
            if (ImageRegistrationNative.same_mime (mime, "image/heif") ||
                ImageRegistrationNative.same_mime (mime, "image/heic")) {
                return ImageRegistrationNative.have_decoder (
                    ImageRegistrationNative.CompressionFormat.HEVC) != 0;
            }
            return true;
        }

        /** Collects unique MIME identifiers in first-advertised order. */
        private static string mime_list (RegistrationMode mode) throws Error {
            var seen = new Gee.HashSet<string> ();
            var result = new StringBuilder ();
            if (mode == RegistrationMode.BASELINE) {
                foreach (var mime in ImageRegistrationNative.desktop_baseline ()) {
                    if (seen.add (mime)) {
                        result.append (mime).append_c (';');
                    }
                }
            } else {
                var readers = DecoderCatalog.read (ImageRegistrationNative.codec_catalog_json ());
                foreach (var reader in readers) {
                    if ((reader.capabilities & ImageCapabilities.THUMBNAIL) != 0 &&
                        seen.add (reader.mime_type)) {
                        result.append (reader.mime_type).append_c (';');
                    }
                }
                if (mode.includes_glycin ()) {
                    foreach (var mime in ImageRegistrationNative.discover_glycin ()) {
                        if (glycin_available (mime) && seen.add (mime)) {
                            result.append (mime).append_c (';');
                        }
                    }
                }
            }
            return result.str;
        }

        /** Writes the desktop descriptor using the original template and command contract. */
        internal static void generate (string template, string destination, string executable,
                                       RegistrationMode mode) throws Error {
            var output = new KeyFile ();
            output.load_from_file (template, KeyFileFlags.NONE);
            var mimes = mime_list (mode);
            output.set_string ("Thumbnailer Entry", "TryExec", executable);
            output.set_string ("Thumbnailer Entry", "Exec", executable + " %u %o %s");
            output.set_string ("Thumbnailer Entry", "MimeType", mimes);
            output.save_to_file (destination);
        }
    }

    /** Initializes native discovery and delegates descriptor generation. */
    public int main (string[] args) {
        if (args.length != 5 || Vips.init (args[0]) != 0) {
            return 1;
        }
        try {
            var mode = RegistrationMode.parse (args[4]);
            ThumbnailRegistration.generate (args[1], args[2], args[3], mode);
            return 0;
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
            return 1;
        }
    }
}
