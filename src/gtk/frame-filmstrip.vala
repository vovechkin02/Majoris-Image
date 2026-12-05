namespace ImageKit {
    /** Owns a small moving window of preview thumbnails and one cancellable decode lane. */
    internal sealed class FrameFilmstrip : Object {
        private const int WINDOW_SIZE = 7;
        private const int PREVIEW_EDGE = 128;
        private const int CACHE_SIZE = 32;
        /** Requests selection of a thumbnail's original zero-based index. */
        internal signal void activated (int index);
        private Gtk.Box content;
        private ImageDocument? source;
        private Gtk.Button[] buttons = {};
        private Gtk.Picture[] pictures = {};
        private Gtk.Label[] labels = {};
        private Gee.HashMap<int, Gdk.Texture> cache = new Gee.HashMap<int, Gdk.Texture> ();
        private Gee.ArrayList<int> recent = new Gee.ArrayList<int> ();
        private bool[] finished = {};
        private ulong[] handlers = {};
        private int first;
        private uint revision;
        private bool enabled;
        private Cancellable? work;

        /** Uses the host's builder-created thumbnail box. */
        internal FrameFilmstrip (Gtk.Box content) {
            this.content = content;
        }

        /** Discards obsolete thumbnails and cancels any in-flight decode. */
        internal void clear () {
            revision++;
            enabled = false;
            work?.cancel ();
            source = null;
            cache.clear ();
            recent.clear ();
            for (var slot = 0; slot < handlers.length; slot++) {
                if (handlers[slot] != 0) {
                    buttons[slot].disconnect (handlers[slot]);
                }
            }
            while (content.get_first_child () != null) {
                content.remove (content.get_first_child ());
            }
            buttons = {};
            pictures = {};
            labels = {};
            finished = {};
            handlers = {};
        }

        /** Reuses visible slots as the independently browsed index moves through the source. */
        internal void update (ImageDocument? document, int index, int count, bool active,
                              int browse_index) {
            if (document == null || count < 2) {
                if (source != null) {
                    clear ();
                }
                return;
            }
            var start = (browse_index - WINDOW_SIZE / 2).clamp (0,
                int.max (0, count - WINDOW_SIZE));
            if (source != document) {
                clear ();
                source = document;
                var length = int.min (WINDOW_SIZE, count);
                buttons = new Gtk.Button[length];
                pictures = new Gtk.Picture[length];
                labels = new Gtk.Label[length];
                finished = new bool[length];
                handlers = new ulong[length];
                for (var slot = 0; slot < length; slot++) {
                    append_slot (slot);
                }
                first = -1;
            }
            if (start != first) {
                revision++;
                work?.cancel ();
                first = start;
                for (var slot = 0; slot < buttons.length; slot++) {
                    var original = first + slot;
                    var label = document.animated ? _("Frame %d").printf (original + 1) :
                        _("Page %d").printf (original + 1);
                    labels[slot].label = label;
                    buttons[slot].tooltip_text = label;
                    buttons[slot].update_property (Gtk.AccessibleProperty.LABEL, label, -1);
                    var cached = cache.get (original);
                    pictures[slot].set_paintable (cached);
                    finished[slot] = cached != null;
                    if (cached != null) {
                        remember (original, cached);
                    }
                }
            }
            enabled = active;
            for (var slot = 0; slot < buttons.length; slot++) {
                if (first + slot == index) {
                    buttons[slot].add_css_class ("suggested-action");
                } else {
                    buttons[slot].remove_css_class ("suggested-action");
                }
                buttons[slot].sensitive = active;
            }
            if (enabled) {
                start_work ();
            } else {
                work?.cancel ();
            }
        }

        /** Constructs a reusable accessible native GTK thumbnail slot. */
        private void append_slot (int slot) {
            var button = new Gtk.Button ();
            var layout = new Gtk.Box (Gtk.Orientation.VERTICAL, 4);
            var picture = new Gtk.Picture ();
            picture.content_fit = Gtk.ContentFit.CONTAIN;
            picture.set_size_request (88, 56);
            layout.append (picture);
            var label = new Gtk.Label ("");
            layout.append (label);
            button.set_child (layout);
            handlers[slot] = button.clicked.connect (() => activated (first + slot));
            buttons[slot] = button;
            pictures[slot] = picture;
            labels[slot] = label;
            content.append (button);
        }

        /** Keeps at most 32 SDR thumbnails in least-recently-used order. */
        private void remember (int index, Gdk.Texture texture) {
            recent.remove (index);
            recent.add (index);
            cache.set (index, texture);
            if (recent.size > CACHE_SIZE) {
                cache.unset (recent.remove_at (0));
            }
        }

        /** Starts work only when no earlier canceled or active request is still draining. */
        private void start_work () {
            if (!enabled || work != null || source == null) {
                return;
            }
            foreach (var complete in finished) {
                if (!complete) {
                    work = new Cancellable ();
                    load_window.begin (source, first, revision, work);
                    return;
                }
            }
        }

        /** Decodes at most one thumbnail at a time and rejects stale window results. */
        private async void load_window (ImageDocument document, int start, uint request,
                                        Cancellable stop) {
            try {
                for (var slot = 0; request == revision && slot < finished.length; slot++) {
                    stop.set_error_if_cancelled ();
                    if (finished[slot]) {
                        continue;
                    }
                    try {
                        var frame = yield document.open_preview_index (start + slot,
                            PREVIEW_EDGE, stop);
                        var pixels = yield frame.render_preview (true, stop);
                        stop.set_error_if_cancelled ();
                        if (request != revision || !enabled) {
                            return;
                        }
                        var texture = texture_for_pixels (pixels);
                        remember (start + slot, texture);
                        pictures[slot].set_paintable (texture);
                        finished[slot] = true;
                    } catch (Error error) {
                        if (stop.is_cancelled () || request != revision) {
                            return;
                        }
                        buttons[slot].tooltip_text = _("Thumbnail unavailable: %s").printf (
                            error.message);
                        finished[slot] = true;
                    }
                }
            } catch (Error error) {
                if (!stop.is_cancelled () && request == revision) {
                    enabled = false;
                    debug ("Thumbnail loading stopped: %s", error.message);
                }
            } finally {
                work = null;
                start_work ();
            }
        }
    }
}
