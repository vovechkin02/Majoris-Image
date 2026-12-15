using GLib;

/** Verifies that consumers see the documented GType and GTK base class. */
private void test_type_registration () {
    var type = typeof (Majoris.Image.ImageView);
    assert (type.is_a (typeof (Gtk.Widget)));
    assert (type.name () == "MajorisImageImageView");
}

/** Runs the display-independent GObject contract test. */
int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/image-view/type/registration", test_type_registration);
    return Test.run ();
}
