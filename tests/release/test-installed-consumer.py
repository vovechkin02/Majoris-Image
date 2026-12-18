"""Exercise the installed typelib using system PyGObject, without private hooks."""

import sys
from pathlib import Path

import gi

gi.require_version('Gtk', '4.0')
gi.require_version('MajorisImage', '0.1')
from gi.repository import Gio, GLib, GObject, Gtk, MajorisImage  # noqa: E402


def complete(start, finish):
    """Drive one public async/finish pair and propagate its GError."""
    loop = GLib.MainLoop()
    outcomes = []

    def done(source, result, *unused):
        """Record the finish result before leaving the main loop."""
        try:
            finish(result)
            outcomes.append(None)
        except GLib.Error as error:
            outcomes.append(error)
        loop.quit()

    timer = GLib.timeout_source_new_seconds(25)
    timer.set_callback(lambda *unused: loop.quit())
    timer.attach(None)
    try:
        start(done)
        if not outcomes:
            loop.run()
        if not outcomes:
            raise RuntimeError('Installed typelib operation timed out')
        if outcomes[0] is not None:
            raise outcomes[0]
    finally:
        timer.destroy()


def main():
    """Check GType, read-only properties, async loading, selection and cancellation."""
    if not Gtk.init_check():
        raise RuntimeError('Installed GI consumer requires a GTK display')
    GObject.type_ensure(MajorisImage.ImageView.__gtype__)
    builder = Gtk.Builder.new_from_string(
        '<interface><object class="MajorisImageImageView" id="view"/></interface>', -1)
    view = builder.get_object('view')
    assert isinstance(view, MajorisImage.ImageView)
    assert GObject.type_name(view.__gtype__) == 'MajorisImageImageView'
    for name in ('load-state', 'info', 'fit-mode', 'zoom', 'rotation', 'playing', 'flipped-horizontal', 'flipped-vertical'):
        prop = view.find_property(name)
        assert prop is not None and prop.flags & GObject.ParamFlags.READABLE
        assert not prop.flags & GObject.ParamFlags.WRITABLE
    root = Path(sys.argv[1]) / 'images'
    data = GLib.Bytes.new((root / 'tiff-pages.tiff').read_bytes())
    complete(lambda callback: view.load_bytes_async(data, None, callback, None),
             view.load_bytes_finish)
    assert view.props.load_state == MajorisImage.LoadState.READY
    assert view.props.info.props.format == MajorisImage.ImageFormat.TIFF
    assert view.props.info.props.image_count == 3
    for name in ('format', 'width', 'height', 'bit-depth', 'has-alpha', 'is-hdr',
                 'image-count', 'image-index', 'frame-duration-ms', 'play-count', 'is-animated'):
        prop = view.props.info.find_property(name)
        assert prop is not None and prop.flags & GObject.ParamFlags.READABLE
        assert not prop.flags & GObject.ParamFlags.WRITABLE
    complete(lambda callback: view.select_image_async(2, None, callback, None),
             view.select_image_finish)
    assert view.props.info.props.image_index == 2
    view.rotate(1)
    assert view.props.rotation == 90
    view.flip_horizontal()
    view.flip_vertical()
    assert view.props.flipped_horizontal and view.props.flipped_vertical
    cancel = Gio.Cancellable.new()
    cancel.cancel()
    try:
        complete(lambda callback: view.load_bytes_async(data, cancel, callback, None),
                 view.load_bytes_finish)
    except GLib.Error as error:
        assert error.matches(Gio.io_error_quark(), Gio.IOErrorEnum.CANCELLED)
    else:
        raise AssertionError('Cancellation did not propagate through GIR')
    view.clear()
    assert view.props.info is None and view.props.load_state == MajorisImage.LoadState.EMPTY
    print('PASS: installed MajorisImage-0.1 typelib and async API')


if __name__ == '__main__':
    main()
