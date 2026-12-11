using ImageKit;

/** Creates one controlled Glycin configuration directory. */
private string configuration_root (string parent, string name) {
    var root = Path.build_filename (parent, name);
    var directory = Path.build_filename (root, "glycin-loaders", "1+", "conf.d");
    assert (DirUtils.create_with_parents (directory, 0700) == 0);
    return root;
}

/** Writes the controlled loader configuration for a data root. */
private void write_configuration (string root, string text) throws Error {
    var path = Path.build_filename (root, "glycin-loaders", "1+", "conf.d", "loaders.conf");
    FileUtils.set_contents (path, text);
}

/** Removes a controlled configuration directory without traversing unrelated data. */
private void remove_configuration (string root) {
    var directory = Path.build_filename (root, "glycin-loaders", "1+", "conf.d");
    FileUtils.remove (Path.build_filename (directory, "loaders.conf"));
    DirUtils.remove (directory);
    DirUtils.remove (Path.get_dirname (directory));
    DirUtils.remove (Path.build_filename (root, "glycin-loaders"));
    DirUtils.remove (root);
}

/** Checks precedence, missing keys, executable validation and stable MIME order. */
private void verify_discovery () {
    try {
        var parent = DirUtils.make_tmp ("imagekit-glycin-discovery-XXXXXX");
        var lower = configuration_root (parent, "lower");
        var higher = configuration_root (parent, "higher");
        try {
            write_configuration (lower,
                "[loader:image/png]\nExec=/bin/sh\n" +
                "[loader:image/webp]\nExec=/bin/sh\n" +
                "[loader:image/jpeg]\nExec=relative\n" +
                "[loader:image/invalid;name]\nExec=/bin/sh\n" +
                "[loader:video/mp4]\nExec=/bin/sh\n");
            write_configuration (higher,
                "[loader:image/png]\nExec=/nonexistent/imagekit-test-loader\n" +
                "[loader:image/jpeg]\nExec=/bin/sh\n" +
                "[loader:image/webp]\nOther=value\n");
            string[] roots = {lower, higher, Path.build_filename (parent, "missing")};
            var mimes = GlycinDiscovery.discover_in_roots (roots);
            assert (mimes.length == 2);
            assert (mimes[0] == "image/jpeg");
            assert (mimes[1] == "image/webp");
            string[] empty_roots = {};
            assert (GlycinDiscovery.discover_in_roots (empty_roots).length == 0);
        } finally {
            remove_configuration (higher);
            remove_configuration (lower);
            DirUtils.remove (parent);
        }
    } catch (Error error) {
        Test.message ("Configuration fixture failed: %s", error.message);
        Test.fail ();
    }
}

/** Confirms exact matches, unequal MIME types and nullable C compatibility. */
private void verify_mime_matching () {
    assert (GlycinDiscovery.matches ("image/png", "image/png"));
    assert (!GlycinDiscovery.matches ("image/png", "image/jpeg"));
    assert (GlycinDiscovery.matches (null, null));
    assert (!GlycinDiscovery.matches ("image/png", null));
}

/** Checks the production discovery entry point without requiring specific installed loaders. */
private void verify_default_discovery () {
    var mimes = GlycinDiscovery.discover ();
    for (var index = 0; index < mimes.length; index++) {
        assert (mimes[index].has_prefix ("image/"));
        if (index > 0) {
            assert (strcmp (mimes[index - 1], mimes[index]) < 0);
        }
    }
}

/** Registers the focused loader discovery tests. */
int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/glycin-discovery/precedence", verify_discovery);
    Test.add_func ("/glycin-discovery/mime-matching", verify_mime_matching);
    Test.add_func ("/glycin-discovery/default-roots", verify_default_discovery);
    return Test.run ();
}
