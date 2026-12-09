/** Exercises the public cached thumbnail API in an isolated fixture process. */
int main (string[] args) {
    int edge = 0;
    if (args.length != 4 || !int.try_parse (args[3], out edge)) {
        return 2;
    }
    var loop = new MainLoop ();
    var service = new ImageKit.ThumbnailService ();
    var source = new ImageKit.ImageSource (File.new_for_commandline_arg (args[1]));
    var stop = new Cancellable ();
    var sigterm = new Unix.SignalSource (Posix.Signal.TERM);
    sigterm.set_callback (() => {
        stop.cancel ();
        return Source.REMOVE;
    });
    sigterm.attach (null);
    var status = 1;
    service.generate.begin (source, edge, stop, (object, result) => {
        try {
            var png = service.generate.end (result);
            FileUtils.set_data (args[2], png.get_data ());
            status = 0;
        } catch (Error error) {
            stderr.printf ("%s\n", error.message);
        }
        loop.quit ();
    });
    loop.run ();
    sigterm.destroy ();
    return status;
}
