using ImageKit;

/** Creates a minimal host demonstrating the canvas and independent pixel operations. */
private void activate_canvas (Gtk.Application app) {
    if (app.active_window != null) {
        app.active_window.present ();
        return;
    }
    try {
        var buffer = new MutablePixelBuffer (320, 240);
        buffer.fill_region (PixelRegion (32, 32, 128, 96), PixelColor (0.1f, 0.3f, 0.8f, 1));
        var canvas = new ImageCanvas ();
        canvas.buffer = buffer;
        canvas.show_pixel_grid = true;
        // This example host chooses one pixel replacement on contact. The component
        // itself never changes pixels in response to input.
        canvas.pointer_input.connect ((phase, x, y, inside, pressure, modifiers, tool) => {
            if (phase != CanvasPointerPhase.BEGIN || !inside) {
                return;
            }
            try {
                buffer.set_pixel ((int) x, (int) y,
                    PixelColor (1, 0, 0, 1));
            } catch (Error error) {
                warning ("Pixel replacement failed: %s", error.message);
            }
        });
        var window = new Gtk.ApplicationWindow (app);
        window.title = "Image canvas example";
        window.set_default_size (640, 480);
        window.child = canvas;
        window.present ();
    } catch (Error error) {
        warning ("Canvas setup failed: %s", error.message);
    }
}

/** Runs the example using GTK's normal application lifecycle. */
int main (string[] args) {
    var app = new Gtk.Application ("org.majoris.Image.CanvasExample", ApplicationFlags.DEFAULT_FLAGS);
    app.activate.connect (() => activate_canvas (app));
    return app.run (args);
}
