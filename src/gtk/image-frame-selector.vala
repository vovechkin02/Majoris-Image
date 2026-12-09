[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /**
     * Reusable frame and page navigator with an owned ImageView, filmstrip,
     * and frame/time navigation.
     * Use on the GTK main context. Save requests carry an immutable document selection;
     * destination selection, export options, and error handling belong to the host.
     */
    [CCode (cname = "ImageKitFrameSelector")]
    public sealed class ImageFrameSelector : Gtk.Widget {
        // Coalesce rapid slider changes before starting any source decoding.
        private const uint SEEK_DELAY_MS = 120;
        private const int MAX_SELECTED_IMAGES = 1024;

        /** Requests that the host save the captured, currently presented image. */
        public signal void save_requested (ImageDocument selection);

        /** Requests host export of an immutable consecutive image range. */
        public signal void range_save_requested (SequenceSelection selection);

        /** Requests host export of distinct images, independent of the consecutive range. */
        public signal void indices_save_requested (IndexedSelection selection);
        /** Number of individually selected images. */
        public int selected_index_count {
            get { return selected_indices.size; }
        }
        /** Zero-based center of the independently browsed thumbnail window. */
        public int thumbnail_index { get; private set; default = -1; }

        /** Whether a complete, validated elapsed-time index is available. */
        public bool timeline_ready {
            get { return time_index != null && time_index.complete; }
        }
        /** Total one-pass animation duration in microseconds, or -1 when unavailable. */
        public int64 total_duration_us {
            get { return timeline_ready ? time_index.duration_us : -1; }
        }
        /** Number of frames in the verified prefix of the elapsed-time index. */
        public int indexed_frame_count {
            get { return time_index != null ? time_index.indexed_count : 0; }
        }
        /** End of the verified prefix in microseconds, or zero before any scan. */
        public int64 indexed_duration_us {
            get { return time_index != null ? time_index.duration_us : 0; }
        }
        /** Start of the presented frame in microseconds, or -1 when unavailable. */
        public int64 position_us {
            get {
                return time_index != null && selected_document != null ?
                    time_index.start_at (current_index ()) : -1;
            }
        }
        /** Whether a cancellable elapsed-time scan is in progress. */
        public bool building_timeline { get; private set; }
        /** Inclusive zero-based start of the export range; -1 when unavailable. */
        public int range_first { get; private set; default = -1; }
        /** Inclusive zero-based end of the export range; -1 when unavailable. */
        public int range_last { get; private set; default = -1; }

        /** The owned viewer; load documents and configure presentation through this widget. */
        public ImageView image_view { get; private set; }
        /** The displayed source selection, independent of later navigation. */
        public ImageDocument? selected_document {
            get {
                return disposed ? null : image_view.selected_document;
            }
        }
        /** True while the selector is decoding a requested frame or page. */
        public bool selecting { get; private set; }
        /** Most recent selection failure, cleared by a new request or source load. */
        public string error_message { get; private set; default = ""; }

        // The builder-created layout is parented once and unparented during disposal.
        private Gtk.Box content;
        private Gtk.Adjustment position;
        private Gtk.Scale timeline;
        private Gtk.SpinButton index_entry;
        private Gtk.Button first_button;
        private Gtk.Button previous_button;
        private Gtk.Button play_button;
        private Gtk.Button next_button;
        private Gtk.Button last_button;
        private Gtk.Button save_button;
        private Gtk.Label status;
        private Gtk.Label message;
        private Gtk.ScrolledWindow filmstrip_scroll;
        private FrameFilmstrip filmstrip;
        private Gtk.Scale browse_thumbnails;
        private Gtk.Box browse_controls;
        private Gtk.Adjustment browse_position;
        private int last_followed_index = -1;
        private Gtk.Box range_sliders;
        private Gtk.Box indices_controls;
        private Gtk.Button mark_index_button;
        private Gtk.Button clear_indices_button;
        private Gtk.Button save_indices_button;
        private Gtk.Label indices_status;
        private Gee.ArrayList<int> selected_indices = new Gee.ArrayList<int> ();
        private Gtk.Box time_controls;
        private Gtk.Scale time_timeline;
        private Gtk.Adjustment time_position;
        private Gtk.Button build_time_button;
        private Gtk.Label time_status;
        private Gtk.SpinButton speed;
        private Gtk.DropDown loop;
        private Gtk.Box range_controls;
        private Gtk.Adjustment start_position;
        private Gtk.Adjustment end_position;
        private Gtk.Label range_status;
        private Gtk.Button save_range_button;
        private FrameTimeline? time_index;
        private Cancellable? timing_work;
        private string timing_error = "";
        private ImageDocument? sequence_source;
        private int marked_first = -1;
        private int marked_last = -1;
        private FrameTimeline? marked_timeline;
        private int marked_count = -1;
        // Only an owned page transition may preserve range state across view generations.
        private uint page_generation;
        private ulong viewer_handler;
        private bool syncing;
        private bool filmstrip_mapped;
        private bool disposed;
        // At most one pending timeout and one active decode; both belong to this selector.
        private uint queued_seek;
        private uint queued_generation;
        // The target is captured before playback notifications can change the adjustment.
        private int queued_index;
        private uint observed_generation;
        private Cancellable? selection_work;

        /** Declares the selector's accessible group role. */
        static construct {
            set_accessible_role (Gtk.AccessibleRole.GROUP);
        }

        /** Registers the widget and its composed viewer for GtkBuilder consumers. */
        public static void register_type () {
            ImageView.register_type ();
            typeof (ImageFrameSelector).ensure ();
        }

        /** Creates the viewer and themed GTK controls from the embedded XML layout. */
        construct {
            hexpand = true;
            vexpand = true;
            set_layout_manager (new Gtk.BinLayout ());
            ImageView.register_type ();
            var builder = new Gtk.Builder.from_resource (
                "/org/majoris/ImageKitGtk/frame-selector.ui");
            content = (Gtk.Box) builder.get_object ("content");
            image_view = (ImageView) builder.get_object ("viewer");
            position = (Gtk.Adjustment) builder.get_object ("position");
            timeline = (Gtk.Scale) builder.get_object ("timeline");
            index_entry = (Gtk.SpinButton) builder.get_object ("index");
            first_button = (Gtk.Button) builder.get_object ("first");
            previous_button = (Gtk.Button) builder.get_object ("previous");
            play_button = (Gtk.Button) builder.get_object ("play");
            next_button = (Gtk.Button) builder.get_object ("next");
            last_button = (Gtk.Button) builder.get_object ("last");
            save_button = (Gtk.Button) builder.get_object ("save");
            status = (Gtk.Label) builder.get_object ("status");
            message = (Gtk.Label) builder.get_object ("message");
            filmstrip_scroll = (Gtk.ScrolledWindow) builder.get_object ("filmstrip-scroll");
            filmstrip = new FrameFilmstrip ((Gtk.Box) builder.get_object ("filmstrip"));
            browse_thumbnails = (Gtk.Scale) builder.get_object ("browse-thumbnails");
            browse_controls = (Gtk.Box) builder.get_object ("browse-controls");
            browse_position = (Gtk.Adjustment) builder.get_object ("browse-position");
            range_sliders = (Gtk.Box) builder.get_object ("range-sliders");
            indices_controls = (Gtk.Box) builder.get_object ("indices-controls");
            mark_index_button = (Gtk.Button) builder.get_object ("mark-index");
            clear_indices_button = (Gtk.Button) builder.get_object ("clear-indices");
            save_indices_button = (Gtk.Button) builder.get_object ("save-indices");
            indices_status = (Gtk.Label) builder.get_object ("indices-status");
            time_controls = (Gtk.Box) builder.get_object ("time-controls");
            time_timeline = (Gtk.Scale) builder.get_object ("time-timeline");
            time_position = (Gtk.Adjustment) builder.get_object ("time-position");
            build_time_button = (Gtk.Button) builder.get_object ("build-time");
            time_status = (Gtk.Label) builder.get_object ("time-status");
            speed = (Gtk.SpinButton) builder.get_object ("speed");
            loop = (Gtk.DropDown) builder.get_object ("loop");
            loop.model = new Gtk.StringList ({ _("Source repeats"), _("Play once"), _("Repeat") });
            range_controls = (Gtk.Box) builder.get_object ("range-controls");
            start_position = (Gtk.Adjustment) builder.get_object ("range-start");
            end_position = (Gtk.Adjustment) builder.get_object ("range-end");
            range_status = (Gtk.Label) builder.get_object ("range-status");
            save_range_button = (Gtk.Button) builder.get_object ("save-range");
            content.set_parent (this);
            update_property (Gtk.AccessibleProperty.LABEL, _("Image frame and page selector"), -1);
            viewer_handler = image_view.notify.connect (on_view_changed);
            position.value_changed.connect (queue_selection);
            first_button.clicked.connect (() => navigate (0));
            previous_button.clicked.connect (() => navigate (current_index () - 1));
            next_button.clicked.connect (() => navigate (current_index () + 1));
            last_button.clicked.connect (() => navigate (image_count () - 1));
            play_button.clicked.connect (toggle_playback);
            save_button.clicked.connect (() => request_save ());
            filmstrip.activated.connect (navigate);
            browse_position.value_changed.connect (() => {
                if (!syncing && !disposed) {
                    thumbnail_index = (int) Math.round (browse_position.value) - 1;
                    sync_controls ();
                }
            });
            mark_index_button.clicked.connect (() => {
                try {
                    var index = current_index ();
                    set_index_selected (index, !is_index_selected (index));
                } catch (Error error) {
                    error_message = error.message;
                    sync_controls ();
                }
            });
            clear_indices_button.clicked.connect (clear_indices);
            save_indices_button.clicked.connect (() => request_indices_save ());
            time_position.value_changed.connect (queue_time_selection);
            build_time_button.clicked.connect (toggle_timeline_build);
            speed.value_changed.connect (update_playback_preferences);
            loop.notify["selected"].connect (update_playback_preferences);
            start_position.value_changed.connect (() => update_range_endpoint (true));
            end_position.value_changed.connect (() => update_range_endpoint (false));
            save_range_button.clicked.connect (() => request_range_save ());
            map.connect (() => {
                filmstrip_mapped = true;
                sync_controls ();
            });
            unmap.connect (() => {
                filmstrip_mapped = false;
                cancel_queued_seek ();
                timing_work?.cancel ();
                filmstrip.clear ();
                sync_controls ();
            });
            sync_controls ();
        }

        /** Selects a zero-based frame or page; a concurrent selector request is rejected. */
        public async void select_index (int index, Cancellable? cancel = null) throws Error {
            if (disposed) {
                throw new IOError.CLOSED ("Frame selector is disposed");
            }
            if (selecting || building_timeline) {
                throw new IOError.PENDING ("An image selection is already in progress");
            }
            cancel?.set_error_if_cancelled ();
            var source = selected_document;
            if (source == null || index < 0 || index >= image_count ()) {
                throw new IOError.INVALID_ARGUMENT ("Image index is outside the active sequence");
            }
            var initial_generation = image_view.get_document_generation ();
            cancel_queued_seek ();
            image_view.pause ();
            if (disposed || initial_generation != image_view.get_document_generation ()) {
                throw new IOError.CANCELLED ("Image selection was superseded");
            }
            error_message = "";
            if (index == current_index ()) {
                sync_controls ();
                return;
            }
            var stop = new Cancellable ();
            selection_work = stop;
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            var animation = image_view.animated;
            uint expected_generation = image_view.get_document_generation () + (animation ? 0 : 1);
            page_generation = animation ? 0 : expected_generation;
            selecting = true;
            sync_controls ();
            try {
                stop.set_error_if_cancelled ();
                if (disposed || initial_generation != image_view.get_document_generation ()) {
                    throw new IOError.CANCELLED ("Image selection was superseded");
                }
                // ImageView owns load generations; verify the completion even if an external
                // host load supersedes the operation without returning a cancellation error.
                if (animation) {
                    yield image_view.seek_frame (index, stop);
                } else {
                    yield image_view.set_page (index, stop);
                }
                stop.set_error_if_cancelled ();
                if (disposed || expected_generation != image_view.get_document_generation () ||
                    selected_document == null || current_index () != index) {
                    throw new IOError.CANCELLED ("Image selection was superseded");
                }
            } catch (Error error) {
                if (!disposed && expected_generation == image_view.get_document_generation () &&
                    !(error is IOError.CANCELLED)) {
                    error_message = error.message;
                }
                throw error;
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
                selection_work = null;
                page_generation = 0;
                selecting = false;
                sync_controls ();
            }
        }

        /** Cancels queued navigation and asks the active selection to stop, if any. */
        public void cancel_selection () {
            cancel_queued_seek ();
            selection_work?.cancel ();
            timing_work?.cancel ();
            sync_controls ();
        }

        /** Pauses playback and emits a captured document; false means unavailable selection. */
        public bool request_save () {
            if (!can_save ()) {
                return false;
            }
            var captured = selected_document;
            if (captured == null) {
                return false;
            }
            image_view.pause ();
            save_requested (captured);
            return true;
        }

        /** Number of selectable images; unavailable animation previews are not navigable. */
        private int image_count () {
            var source = selected_document;
            if (source == null) {
                return 0;
            }
            return image_view.animated ? source.frame_count : source.page_count;
        }

        /** Returns the displayed zero-based position, not a pending timeline target. */
        private int current_index () {
            var source = selected_document;
            return source == null ? 0 : image_view.animated ? source.frame : source.page;
        }

        /** Checks for a stable source selection suitable for the existing still-export API. */
        private bool can_save () {
            var source = selected_document;
            return !disposed && !selecting && !building_timeline && queued_seek == 0 &&
                source != null &&
                (!source.timed_sequence || source.animated) &&
                (!source.animated || image_view.animated);
        }

        /** Starts immediate navigation from a button; errors are surfaced by select_index. */
        private void navigate (int index) {
            if (disposed || selecting || building_timeline || index < 0 ||
                index >= image_count ()) {
                return;
            }
            select_index.begin (index, null, (object, result) => {
                try {
                    select_index.end (result);
                } catch (Error error) {
                    // The public method already records current selection failures.
                }
            });
        }

        /** Schedules one trailing-edge seek rather than decoding for every slider movement. */
        private void queue_selection () {
            queue_index ((int) Math.round (position.value) - 1);
        }

        /** Converts the elapsed-time slider's value to a verified frame index. */
        private void queue_time_selection () {
            if (syncing || time_index == null || time_index.indexed_count == 0) {
                return;
            }
            try {
                var timestamp_us = int64.min (time_index.duration_us - 1,
                    (int64) Math.round (time_position.value * 1000000));
                queue_index (time_index.index_at (timestamp_us));
            } catch (Error error) {
                debug ("Cannot map elapsed time: %s", error.message);
            }
        }

        /** Shares the debounced navigation lane between index and time controls. */
        private void queue_index (int index) {
            if (disposed || syncing || selecting || building_timeline || image_count () < 2 ||
                index < 0 || index >= image_count ()) {
                return;
            }
            cancel_queued_seek ();
            queued_index = index;
            queued_generation = image_view.get_document_generation ();
            queued_seek = Timeout.add (SEEK_DELAY_MS, () => {
                queued_seek = 0;
                if (!disposed && queued_generation == image_view.get_document_generation ()) {
                    navigate (queued_index);
                }
                sync_controls ();
                return Source.REMOVE;
            });
            image_view.pause ();
            sync_controls ();
        }

        /** Removes the queued slider operation without canceling an unrelated viewer load. */
        private void cancel_queued_seek () {
            if (queued_seek != 0) {
                Source.remove (queued_seek);
                queued_seek = 0;
            }
        }

        /** Starts or pauses playback without allowing a queued selection to race it. */
        private void toggle_playback () {
            if (disposed || selecting || building_timeline || queued_seek != 0 ||
                !image_view.animated) {
                return;
            }
            if (image_view.playing) {
                image_view.pause ();
            } else {
                image_view.play ();
            }
        }

        /** Refreshes only selection-related controls and discards queued work on source changes. */
        private void on_view_changed (ParamSpec spec) {
            if (disposed) {
                return;
            }
            switch (spec.name) {
                case "document":
                case "state":
                case "selected-document":
                case "animated":
                case "playing":
                case "playback-rate":
                case "playback-loop":
                case "warning":
                case "error-message":
                    var generation = image_view.get_document_generation ();
                    if (generation != observed_generation) {
                        observed_generation = generation;
                        cancel_queued_seek ();
                        error_message = "";
                        if (!selecting || page_generation != generation) {
                            reset_sequence ();
                        }
                    }
                    if (sequence_source == null && selected_document != null) {
                        sequence_source = selected_document;
                        range_first = 0;
                        range_last = image_count () - 1;
                    }
                    notify_property ("position-us");
                    if (spec.name == "selected-document") {
                        notify_property ("selected-document");
                    }
                    sync_controls ();
                    break;
                default:
                    break;
            }
        }

        /** Updates native GTK range, labels, playback state, and button sensitivity. */
        private void sync_controls () {
            if (disposed) {
                return;
            }
            syncing = true;
            var count = image_count ();
            var index = current_index ();
            var busy = selecting || building_timeline || queued_seek != 0;
            var navigable = count > 1 && !selecting && !building_timeline;
            if (!busy) {
                var upper = int.max (1, count);
                if (position.upper != upper) {
                    position.configure (index + 1, 1, upper, 1, 1, 0);
                } else if (position.value != index + 1) {
                    position.value = index + 1;
                }
            }
            timeline.sensitive = index_entry.sensitive = navigable;
            first_button.sensitive = previous_button.sensitive = navigable && index > 0;
            last_button.sensitive = next_button.sensitive = navigable && index + 1 < count;
            play_button.visible = image_view.animated;
            play_button.sensitive = image_view.animated && !busy;
            var play_label = image_view.playing ? _("Pause") : _("Play");
            play_button.icon_name = image_view.playing ? "media-playback-pause-symbolic"
                : "media-playback-start-symbolic";
            play_button.tooltip_text = play_label;
            play_button.update_property (Gtk.AccessibleProperty.LABEL, play_label, -1);
            save_button.sensitive = can_save ();
            var source = selected_document;
            if (building_timeline) {
                status.label = _("Reading frame timing…");
            } else if (busy) {
                status.label = _("Selecting image…");
            } else if (source == null) {
                status.label = _("No image selected");
            } else if (image_view.animated) {
                status.label = _("Frame %d of %d · %.3f s duration").printf (
                    index + 1, count, source.frame_duration_us / 1000000.0);
                // Only report a timestamp when supplied by the decoder, not an estimated
                // cumulative duration for variable-delay animations.
                if (source.frame_timestamp_us > 0) {
                    status.label += _(" · %.3f s position").printf (
                        source.frame_timestamp_us / 1000000.0);
                }
            } else {
                status.label = _("Page %d of %d").printf (index + 1, count);
            }
            message.label = error_message != "" ? error_message : image_view.error_message != ""
                ? image_view.error_message : image_view.warning;
            message.visible = message.label != "";
            sync_extended_controls (count, index, busy);
            syncing = false;
        }

        /** Completes the elapsed-time index, resuming any previously verified prefix. */
        public async void prepare_timeline (Cancellable? cancel = null) throws Error {
            yield scan_timeline (FrameTimeline.MAX_FRAMES, cancel);
        }

        /** Indexes at most the requested number of additional frames without retaining pixels. */
        public async void extend_timeline (int frames = 64, Cancellable? cancel = null)
                                          throws Error {
            if (frames < 1 || frames > 1024) {
                throw new IOError.INVALID_ARGUMENT ("Invalid timing scan batch size");
            }
            yield scan_timeline (frames, cancel);
        }

        /** Owns the scan lane and publishes only the current source's verified prefix. */
        private async void scan_timeline (int frames, Cancellable? cancel) throws Error {
            if (disposed) {
                throw new IOError.CLOSED ("Frame selector is disposed");
            }
            if (selecting || building_timeline || queued_seek != 0) {
                throw new IOError.PENDING ("Selector is not available for a time scan");
            }
            var source = sequence_source;
            if (source == null || !image_view.animated) {
                throw new IOError.NOT_SUPPORTED ("No navigable animation is loaded");
            }
            cancel?.set_error_if_cancelled ();
            if (timeline_ready) {
                return;
            }
            var generation = image_view.get_document_generation ();
            var index = time_index ?? new FrameTimeline (source.frame_count);
            var discard = false;
            var stop = new Cancellable ();
            timing_work = stop;
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            building_timeline = true;
            timing_error = "";
            image_view.pause ();
            sync_controls ();
            try {
                stop.set_error_if_cancelled ();
                yield index.extend (source, frames, stop);
                stop.set_error_if_cancelled ();
                if (disposed || generation != image_view.get_document_generation ()) {
                    throw new IOError.CANCELLED ("Animation timing scan was superseded");
                }
            } catch (Error error) {
                if (!disposed && generation == image_view.get_document_generation () &&
                    !(error is IOError.CANCELLED)) {
                    timing_error = error.message;
                    // A changed source invalidates all of its previously indexed timing.
                    if (error is ImageError.SOURCE_CHANGED || error is IOError.NOT_FOUND) {
                        discard = true;
                    }
                }
                throw error;
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
                if (!disposed && generation == image_view.get_document_generation ()) {
                    time_index = discard ? null : index;
                    notify_timing ();
                }
                timing_work = null;
                building_timeline = false;
                sync_controls ();
            }
        }

        /** Seeks to the frame containing an elapsed timestamp, building the index if needed. */
        public async void seek_timestamp (int64 timestamp_us, Cancellable? cancel = null)
                                           throws Error {
            if (timestamp_us < 0) {
                throw new IOError.INVALID_ARGUMENT ("Timestamp cannot be negative");
            }
            var generation = image_view.get_document_generation ();
            while (timestamp_us >= indexed_duration_us && !timeline_ready) {
                yield extend_timeline (FrameTimeline.SCAN_BATCH, cancel);
                if (disposed || generation != image_view.get_document_generation ()) {
                    throw new IOError.CANCELLED ("Animation time seek was superseded");
                }
            }
            if (time_index == null || generation != image_view.get_document_generation ()) {
                throw new IOError.CANCELLED ("Animation time seek was superseded");
            }
            yield select_index (time_index.index_at (timestamp_us), cancel);
        }

        /** Selects inclusive, zero-based range endpoints without editing the source. */
        public void set_range (int first, int last) throws Error {
            if (disposed || sequence_source == null || first < 0 || last < first ||
                last >= image_count ()) {
                throw new IOError.INVALID_ARGUMENT ("Image range is outside the active sequence");
            }
            freeze_notify ();
            range_first = first;
            range_last = last;
            thaw_notify ();
            sync_controls ();
        }

        /** Captures the source and inclusive selection independently of future navigation. */
        public SequenceSelection capture_range () throws Error {
            var source = sequence_source;
            if (!can_save () || source == null || range_first < 0 || range_last < range_first ||
                range_last >= image_count ()) {
                throw new IOError.INVALID_ARGUMENT ("No stable image range is selected");
            }
            return new SequenceSelection (source, range_first, range_last - range_first + 1);
        }

        /** Pauses playback and emits the captured range for the host's export workflow. */
        public bool request_range_save () {
            try {
                var captured = capture_range ();
                image_view.pause ();
                range_save_requested (captured);
                return true;
            } catch (Error error) {
                return false;
            }
        }

        /** Browses a thumbnail window without changing the presented frame or page. */
        public void browse_index (int index) throws Error {
            if (disposed || sequence_source == null || index < 0 || index >= image_count ()) {
                throw new IOError.INVALID_ARGUMENT ("Thumbnail index is outside the sequence");
            }
            thumbnail_index = index;
            sync_controls ();
        }

        /** Reports whether an image belongs to the independent still selection. */
        public bool is_index_selected (int index) {
            return selected_indices.contains (index);
        }

        /** Includes or excludes one original index, retaining inclusion order. */
        public void set_index_selected (int index, bool included) throws Error {
            if (disposed || sequence_source == null || index < 0 || index >= image_count ()) {
                throw new IOError.INVALID_ARGUMENT ("Selected index is outside the sequence");
            }
            if (included && !selected_indices.contains (index)) {
                if (selected_indices.size >= MAX_SELECTED_IMAGES) {
                    throw new IOError.NOT_SUPPORTED (
                        "At most 1024 independent images may be selected");
                }
                selected_indices.add (index);
            } else if (!included) {
                selected_indices.remove (index);
            }
            notify_property ("selected-index-count");
            sync_controls ();
        }

        /** Clears the independent selection without changing the consecutive range. */
        public void clear_indices () {
            selected_indices.clear ();
            notify_property ("selected-index-count");
            sync_controls ();
        }

        /** Captures a stable ordered set of distinct images for host export. */
        public IndexedSelection capture_indices () throws Error {
            var source = sequence_source;
            if (!can_save () || source == null || selected_indices.size == 0) {
                throw new IOError.INVALID_ARGUMENT ("No stable independent selection is available");
            }
            var indices = new int[selected_indices.size];
            for (var position = 0; position < indices.length; position++) {
                indices[position] = selected_indices[position];
            }
            return new IndexedSelection (source, indices);
        }

        /** Emits the captured independent selection without retaining the viewer. */
        public bool request_indices_save () {
            try {
                var captured = capture_indices ();
                image_view.pause ();
                indices_save_requested (captured);
                return true;
            } catch (Error error) {
                return false;
            }
        }

        /** Clears source-specific range, filmstrip, and time index when a load supersedes them. */
        private void reset_sequence () {
            timing_work?.cancel ();
            time_index = null;
            timing_error = "";
            sequence_source = null;
            range_first = range_last = -1;
            thumbnail_index = last_followed_index = -1;
            selected_indices.clear ();
            notify_property ("selected-index-count");
            update_range_marks ();
            filmstrip.clear ();
            notify_timing ();
        }

        /** Publishes the derived time properties after replacing the immutable index. */
        private void notify_timing () {
            notify_property ("indexed-frame-count");
            notify_property ("indexed-duration-us");
            notify_property ("timeline-ready");
            notify_property ("total-duration-us");
            notify_property ("position-us");
        }

        /** Starts or cancels an explicit UI timing scan. */
        private void toggle_timeline_build () {
            if (building_timeline) {
                timing_work?.cancel ();
                return;
            }
            extend_timeline.begin (FrameTimeline.SCAN_BATCH, null, (object, result) => {
                try {
                    extend_timeline.end (result);
                } catch (Error error) {
                    // The scan exposes its current failure in the time status label.
                }
            });
        }

        /** Applies the GTK controls to the view's preview-only playback policy. */
        private void update_playback_preferences () {
            if (syncing || disposed) {
                return;
            }
            try {
                var mode = loop.selected == 1 ? PlaybackLoopMode.ONCE :
                    loop.selected == 2 ? PlaybackLoopMode.REPEAT : PlaybackLoopMode.SOURCE;
                image_view.set_playback (speed.value, mode);
            } catch (Error error) {
                error_message = error.message;
                sync_controls ();
            }
        }

        /** Keeps the inclusive start/end controls ordered when either endpoint moves. */
        private void update_range_endpoint (bool start_changed) {
            if (syncing || disposed || image_count () < 2) {
                return;
            }
            var first = (int) Math.round (start_position.value) - 1;
            var last = (int) Math.round (end_position.value) - 1;
            try {
                set_range (start_changed ? first : int.min (first, last),
                    start_changed ? int.max (first, last) : last);
            } catch (Error error) {
                sync_controls ();
            }
        }

        /** Synchronizes filmstrip, time navigation, repeat preferences and export range. */
        private void sync_extended_controls (int count, int index, bool busy) {
            var mapped = filmstrip_mapped;
            var browsing_count = count;
            if (selecting && sequence_source != null && count == 0) {
                browsing_count = sequence_source.animated ? sequence_source.frame_count :
                    sequence_source.page_count;
                index = int.max (0, last_followed_index);
            }
            filmstrip_scroll.visible = browsing_count > 1;
            if (index != last_followed_index || thumbnail_index < 0) {
                last_followed_index = index;
                thumbnail_index = browsing_count > 0 ? index : -1;
            }
            browse_controls.visible = browsing_count > 7;
            browse_thumbnails.sensitive = !busy && !image_view.playing;
            browse_position.configure (int.max (1, thumbnail_index + 1), 1,
                int.max (1, browsing_count), 1, 7, 0);
            filmstrip.update (mapped ? sequence_source : null, index, browsing_count,
                mapped && !busy && !image_view.playing, int.max (0, thumbnail_index));
            time_controls.visible = image_view.animated;
            time_timeline.visible = indexed_frame_count > 0;
            time_timeline.sensitive = indexed_frame_count > 0 && !selecting && !building_timeline;
            build_time_button.visible = !timeline_ready;
            build_time_button.label = building_timeline ? _("Cancel time scan") :
                indexed_frame_count == 0 ? _("Build time timeline") : _("Index more frames");
            build_time_button.sensitive = building_timeline || (!busy && count > 1 &&
                count <= FrameTimeline.MAX_FRAMES);
            if (indexed_frame_count > 0) {
                if (!busy) {
                    var indexed_seconds = indexed_duration_us / 1000000.0;
                    var seconds = position_us >= 0 ? position_us / 1000000.0 : indexed_seconds;
                    time_position.configure (double.min (seconds, indexed_seconds), 0,
                        indexed_seconds, 0.001, 0.1, 0);
                }
                time_status.label = timeline_ready && position_us >= 0 ?
                    _("%.3f / %.3f s").printf (position_us / 1000000.0,
                        total_duration_us / 1000000.0) :
                    _("%d of %d frames indexed · %.3f s").printf (
                        indexed_frame_count, count, indexed_duration_us / 1000000.0);
            } else {
                time_status.label = _("Elapsed time not indexed");
            }
            if (timing_error != "") {
                time_status.label = timing_error;
            }
            speed.value = image_view.playback_rate;
            loop.selected = image_view.playback_loop_mode == PlaybackLoopMode.ONCE ? 1 :
                image_view.playback_loop_mode == PlaybackLoopMode.REPEAT ? 2 : 0;
            speed.sensitive = loop.sensitive = !busy;
            range_controls.visible = count > 1;
            range_controls.sensitive = !busy;
            range_sliders.visible = indices_controls.visible = count > 1;
            range_sliders.sensitive = indices_controls.sensitive = !busy;
            mark_index_button.label = is_index_selected (index) ?
                _("Exclude current") : _("Include current");
            mark_index_button.sensitive = can_save ();
            clear_indices_button.sensitive = selected_index_count > 0;
            save_indices_button.sensitive = can_save () && selected_index_count > 0;
            indices_status.label = _("%d selected").printf (selected_index_count);
            if (count > 1 && range_first >= 0 && range_last >= range_first) {
                if (start_position.upper != count) {
                    start_position.configure (range_first + 1, 1, count, 1, 1, 0);
                    end_position.configure (range_last + 1, 1, count, 1, 1, 0);
                } else {
                    start_position.value = range_first + 1;
                    end_position.value = range_last + 1;
                }
                range_status.label = _("%d images").printf (range_last - range_first + 1);
                if (time_index != null && range_last < indexed_frame_count) {
                    var end_us = time_index.boundary_at (range_last + 1);
                    range_status.label += _(" · %.3f s").printf (
                        (end_us - time_index.start_at (range_first)) / 1000000.0);
                }
            }
            save_range_button.sensitive = can_save () && range_first >= 0 &&
                range_last >= range_first;
            update_range_marks ();
        }

        /** Marks the selected range on both scales without rebuilding marks during playback. */
        private void update_range_marks () {
            if (marked_first == range_first && marked_last == range_last &&
                marked_timeline == time_index && marked_count == indexed_frame_count) {
                return;
            }
            marked_first = range_first;
            marked_last = range_last;
            marked_timeline = time_index;
            marked_count = indexed_frame_count;
            timeline.clear_marks ();
            time_timeline.clear_marks ();
            if (range_first < 0 || range_last < range_first) {
                return;
            }
            timeline.add_mark (range_first + 1, Gtk.PositionType.BOTTOM, null);
            if (range_last != range_first) {
                timeline.add_mark (range_last + 1, Gtk.PositionType.BOTTOM, null);
            }
            if (time_index != null && range_last < indexed_frame_count) {
                var end_us = time_index.boundary_at (range_last + 1);
                time_timeline.add_mark (time_index.start_at (range_first) / 1000000.0,
                    Gtk.PositionType.BOTTOM, null);
                time_timeline.add_mark (end_us / 1000000.0, Gtk.PositionType.BOTTOM, null);
            }
        }

        /** Draws the composed GTK layout using the widget's bin allocation. */
        protected override void snapshot (Gtk.Snapshot snapshot) {
            if (!disposed) {
                snapshot_child (content, snapshot);
            }
        }

        /** Cancels selector work and disconnects the child before unparenting the layout. */
        protected override void dispose () {
            if (!disposed) {
                disposed = true;
                cancel_queued_seek ();
                selection_work?.cancel ();
                timing_work?.cancel ();
                filmstrip.clear ();
                image_view.disconnect (viewer_handler);
                image_view.clear ();
                content.unparent ();
            }
            base.dispose ();
        }
    }
}
