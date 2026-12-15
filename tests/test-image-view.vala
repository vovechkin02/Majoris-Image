using GLib;

/** Verifies direct construction and attachment to a host window on the GTK thread. */
private void test_construction () {
    var window = new Gtk.Window ();
    window.title = "ImageView construction test";
    window.set_default_size (640, 480);
    var view = new Majoris.Image.ImageView ();
    window.child = view;
    assert (window.child == view);
    assert (view.get_parent () == window);
    assert (view.fit_mode && view.zoom == 1 && view.rotation == 0 && view.get_focusable ());
    window.destroy ();
}

/** Verifies the registered widget is constructible through its documented XML type name. */
private void test_builder () {
    var type = typeof (Majoris.Image.ImageView);
    type.ensure ();
    var builder = new Gtk.Builder.from_string (
        "<interface><object class=\"MajorisImageImageView\" id=\"view\"/></interface>", -1
    );
    var view = builder.get_object ("view") as Majoris.Image.ImageView;
    assert (view != null && view.get_focusable () && view.fit_mode && view.zoom == 1);
}

/** Runs GTK construction tests or returns the Meson skip status if no display is available. */
int main (string[] args) {
    Test.init (ref args);
    if (!Gtk.init_check ()) {
        stderr.printf ("GTK display unavailable; ImageView integration tests were not run.\n");
        return 77;
    }

    Test.add_func ("/image-view/widget/construction", test_construction);
    Test.add_func ("/image-view/widget/builder", test_builder);
    return Test.run ();
}
