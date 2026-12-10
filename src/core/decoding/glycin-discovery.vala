namespace ImageKit {
    /** Discovers installed Glycin loader declarations without starting a decoder. */
    internal sealed class GlycinDiscovery : Object {
        /** Compares MIME identities using GLib's platform content-type aliases. */
        [CCode (cname = "image_glycin_discovery_matches_impl")]
        internal static bool matches (string? first, string? second) {
            if (first == second) {
                return true;
            }
            if (first == null || second == null) {
                return false;
            }
            string? a = ContentType.from_mime_type (first);
            string? b = ContentType.from_mime_type (second);
            return a != null && b != null && ContentType.equals (a, b);
        }

        /** Reads valid loader declarations from one data root, overriding earlier entries. */
        private static void load_root (Gee.HashMap<string, string> entries, string root) {
            var path = Path.build_filename (root, "glycin-loaders", "1+", "conf.d");
            try {
                var directory = Dir.open (path);
                string? name;
                while ((name = directory.read_name ()) != null) {
                    if (!name.has_suffix (".conf")) {
                        continue;
                    }
                    var config = new KeyFile ();
                    try {
                        config.load_from_file (Path.build_filename (path, name), KeyFileFlags.NONE);
                    } catch (Error error) {
                        continue;
                    }
                    foreach (var group in config.get_groups ()) {
                        if (!group.has_prefix ("loader:image/")) {
                            continue;
                        }
                        var mime = group.substring ("loader:".length);
                        if (mime.contains (":") || mime.contains (";") || mime.contains (" ") ||
                            mime.contains ("\t") || mime.contains ("\r") || mime.contains ("\n")) {
                            continue;
                        }
                        try {
                            var executable = config.get_string (group, "Exec");
                            entries[mime] = executable;
                        } catch (Error error) {
                            // A missing or invalid Exec does not replace an earlier declaration.
                            continue;
                        }
                    }
                }
            } catch (FileError error) {
                // Missing data roots are normal on systems without the corresponding loaders.
            }
        }

        /** Reads roots in increasing precedence and returns only executable loader MIME types. */
        internal static string[] discover_in_roots (string[] roots) {
            var entries = new Gee.HashMap<string, string> ();
            foreach (var root in roots) {
                load_root (entries, root);
            }
            var mimes = new Gee.ArrayList<string> ();
            foreach (var entry in entries.entries) {
                var executable = entry.value;
                if (Path.is_absolute (executable) &&
                    FileUtils.test (executable, FileTest.IS_REGULAR) &&
                    FileUtils.test (executable, FileTest.IS_EXECUTABLE)) {
                    mimes.add (entry.key);
                }
            }
            // Match the bytewise ordering of the former native implementation.
            mimes.sort ((a, b) => strcmp (a, b));
            return mimes.to_array ();
        }

#if !GLYCIN_DISCOVERY_TEST
        /** Reads system data roots in reverse priority followed by the user data root. */
        [CCode (cname = "image_glycin_discovery_list_impl")]
        internal static string[] discover () {
            unowned string[] system_roots = Environment.get_system_data_dirs ();
            string[] roots = {};
            for (int index = system_roots.length - 1; index >= 0; index--) {
                roots += system_roots[index];
            }
            roots += Environment.get_user_data_dir ();
            return discover_in_roots (roots);
        }
#endif
    }
}
