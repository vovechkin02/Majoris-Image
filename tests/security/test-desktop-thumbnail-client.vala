/** Exercises the standard desktop cache through the public typed API. */
int main (string[] args) {
    int edge = 0;
    if (args.length != 5 || !int.try_parse (args[3], out edge) ||
        (args[4] != "lookup" && args[4] != "get")) {
        return 2;
    }
    var loop = new MainLoop ();
    var generator = new ImageKit.ThumbnailGenerator ();
    var source = new ImageKit.ImageSource (File.new_for_commandline_arg (args[1]));
    var stop = new Cancellable ();
    var sigterm = new Unix.SignalSource (Posix.Signal.TERM);
    sigterm.set_callback (() => {
        stop.cancel ();
        return Source.REMOVE;
    });
    sigterm.attach (null);
    var status = 1;
    run_request.begin (generator, source, (ImageKit.ThumbnailSize) edge, args[4] == "lookup",
        args[2], stop, (object, result) => {
            try {
                status = run_request.end (result);
            } catch (Error error) {
                stderr.printf ("%s\n", error.message);
            }
            loop.quit ();
        });
    loop.run ();
    sigterm.destroy ();
    return status;
}

/** Returns a distinct cache-miss status without generating a new thumbnail. */
private async int run_request (ImageKit.ThumbnailGenerator generator, ImageKit.ImageSource source,
                               ImageKit.ThumbnailSize size, bool lookup, string output,
                               Cancellable stop) throws Error {
    Bytes? png;
    if (lookup) {
        png = yield generator.lookup_desktop (source, size, stop);
    } else {
        png = yield generator.get_desktop (source, size, stop);
    }
    if (png == null) {
        return 3;
    }
    FileUtils.set_data (output, png.get_data ());
    return 0;
}
