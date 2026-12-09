[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /** Reusable GTK4 image widget for loading, presentation, navigation and gestures. */
    [CCode (cname = "ImageKitView")]
    public sealed class ImageView : Gtk.Widget {
        /** Current image-loading lifecycle state exposed by the widget. */
        public ViewState state { get; private set; default = ViewState.EMPTY; }
        /** Document currently presented by this widget; null when empty or loading. */
        public ImageDocument? document {
            get {
                return current_document;
            }
        }
        /** The presented frame or page, or null while no source document is displayed.
         * Unlike document, this changes as animation frames are presented. Retain the returned
         * document to capture the selection independently of subsequent playback.
         */
        public ImageDocument? selected_document {
            get {
                if (disposed || (state != ViewState.READY && state != ViewState.PREVIEW_READY)) {
                    return null;
                }
                return frame_source != null ? frame_source : current_document;
            }
        }
        private ImageDocument? current_document;
        /** Requests a fresh custom crop snapshot after asynchronous tile publication. */
        internal signal void crop_pixels_changed ();
        /** Width of the currently displayed image in pixels. */
        public int image_width { get; private set; }
        /** Height of the currently displayed image in pixels. */
        public int image_height { get; private set; }
        /** Number of document pages, distinct from its animation frame count. */
        public int page_count { get; private set; }
        /** Zero-based page currently shown in the view. */
        public int current_page { get; private set; }
        /** Parsed metadata for the displayed document, or null before a document is ready. */
        public ImageMetadata? metadata { get; private set; }
        /** Human-readable name of the decoder that opened the image. */
        public string decoder { get; private set; default = ""; }
        /** Nonfatal decoder or presentation diagnostic shown to the caller. */
        public string warning { get; private set; default = ""; }
        /** Most recent fatal loading or presentation error shown by the widget. */
        public string error_message { get; private set; default = ""; }
        /** Whether the displayed source contains HDR information. */
        public bool hdr_source { get; private set; }
        /** Policy used to choose HDR/SDR output presentation. */
        public PresentationPolicy presentation_policy { get; set; default = PresentationPolicy.AUTOMATIC; }
        /** Current presentation mode selected for the output. */
        public PresentationStatus presentation_status { get; private set; }
        /** Description of presentation capability or a fallback decision. */
        public string presentation_diagnostic {
            get {
                if (presentation_pending && presented.encoding != PresentationEncoding.WORKING) {
                    return "Updating output presentation.";
                }
                return texture != null ? presented.diagnostic : "";
            }
        }
        /** Whether the image contains animation frames. */
        public bool animated { get; private set; }
        /** Whether frame playback is currently active. */
        public bool playing { get; private set; }
        /** Preview playback rate multiplier; source frame timing is unchanged. */
        public double playback_rate { get; private set; default = 1; }
        /** Preview repeat policy: source, once, or repeat. */
        public string playback_loop { get; private set; default = "source"; }
        /** Typed playback repeat policy; the legacy string property remains ABI compatible. */
        public PlaybackLoopMode playback_loop_mode {
            get {
                return loop_mode;
            }
        }
        /** Number of native animation frames, or zero when no animation is available. */
        public int frame_count {
            get {
                return animated && document != null ? document.frame_count : 0;
            }
        }
        /** Zero-based animation frame currently presented by the widget. */
        public int current_frame { get; private set; }
        /** Duration of the current frame in milliseconds. */
        public int frame_duration_ms { get; private set; }
        /** Rule used to fit image dimensions into the allocated viewport. */
        public FitMode fit_mode { get; set; default = FitMode.CONTAIN; }
        /** Policy controlling how scrolling changes the zoom level. */
        public ScrollZoomMode scroll_zoom_mode { get; set; default = ScrollZoomMode.ALWAYS; }
        /** Per-image description. Host-provided GTK accessible labels are independent. */
        public string accessible_description { get; set; default = ""; }
        /** Whether user interaction is permitted to change the zoom level. */
        public bool allow_zoom { get; set; default = true; }
        /** Whether user interaction is permitted to pan the image. */
        public bool allow_pan { get; set; default = true; }
        /** Whether pixel sampling avoids interpolation in rendering or display. */
        public bool nearest_neighbor { get; set; }
        /** Lower zoom multiplier accepted for interactive scaling; default 0.01. */
        public double minimum_zoom { get; set; default = 0.01; }
        /** Upper zoom multiplier accepted for interactive scaling; default 64. */
        public double maximum_zoom { get; set; default = 64; }
        /** Effective image scale multiplier after fit mode and output scaling. */
        public double zoom {
            get {
                return effective_zoom ();
            }
        }

        /** Emitted when interactive rotation, flip, zoom or pan changes the presentation. */
        public signal void transformed ();

        /** Internal notification from the read-only compositor feedback adapter. */
        internal signal void output_feedback_changed ();

        /** Starts read-only feedback for the current mapped surface. */
        [CCode (cname = "image_output_feedback_start", cheader_filename = "output-feedback.h")]
        private extern static void start_output_feedback (Gtk.Widget widget);

        /** Releases the feedback subscription before unmapping. */
        [CCode (cname = "image_output_feedback_stop", cheader_filename = "output-feedback.h")]
        private extern static void stop_output_feedback (Gtk.Widget widget);

        /** Requests a fresh preference after output topology changes. */
        [CCode (cname = "image_output_feedback_refresh", cheader_filename = "output-feedback.h")]
        private extern static void refresh_output_feedback (Gtk.Widget widget);

        private PlaybackLoopMode loop_mode = PlaybackLoopMode.SOURCE;
        private AnimationController animation;
        private Gdk.Texture? texture;
        private Gdk.Texture? sdr_fallback;
        private ImageDocument? sdr_fallback_source;
        private PresentationDecision sdr_fallback_decision;
        private PresentationDecision presented;
        private ImageDocument? frame_source;
        private uint presentation_generation;
        private Cancellable presentation_work = new Cancellable ();
        private bool presentation_pending;
        private bool media_preview;
        private MediaFrame? preview_media_frame;
        private MediaFrameSource? preview_media_source;
        private int preview_media_edge;
        private PresentationDecision pending_decision;
        private ListModel? monitors;
        private ulong monitors_changed;
        private ulong surface_scale_changed;
        private Cancellable pending = new Cancellable ();
        private uint generation;
        private bool disposed;
        // GTK owns these controllers. Using fields avoids capturing the controllers
        // and the view together in their signal closures.
        private unowned Gtk.EventControllerScroll scroll_controller;
        private unowned Gtk.GestureZoom pinch_controller;
        private TileCache tiles = new TileCache ();
        private double custom_zoom = 1;
        private FitMode applied_fit_mode = FitMode.CONTAIN;
        private double applied_zoom = 1;
        private uint transform_revision;
        private int transform_width;
        private int transform_height;
        private double pan_x;
        private double pan_y;
        private double start_x;
        private double start_y;
        private double pinch_start;
        private double pointer_x;
        private double pointer_y;
        private int turns;
        private bool flipped_x;
        private bool flipped_y;
        private weak Gdk.Surface? watched_surface;
        private ulong entered_monitor;
        private ulong left_monitor;

        static construct {
            set_accessible_role (Gtk.AccessibleRole.IMG);
        }

        /** Ensures the public ImageView GType is registered for GtkBuilder consumers. */
        public static void register_type () {
            typeof (ImageView).ensure ();
        }

        construct {
            animation = new AnimationController (this);
            hexpand = true;
            vexpand = true;
            focusable = true;
            overflow = Gtk.Overflow.HIDDEN;
            notify["accessible-description"].connect (update_accessible_description);
            notify["state"].connect (() => {
                update_accessible_description ();
                notify_property ("selected-document");
                update_state (Gtk.AccessibleState.BUSY, state == ViewState.LOADING, -1);
            });
            notify["fit-mode"].connect (() => {
                if (applied_fit_mode != fit_mode) {
                    update_transform ();
                }
            });
            notify["nearest-neighbor"].connect (() => queue_draw ());
            notify["animated"].connect (() => notify_property ("frame-count"));
            notify["document"].connect (() => notify_property ("frame-count"));
            tiles.changed.connect (() => {
                queue_draw ();
                crop_pixels_changed ();
            });
            notify["presentation-policy"].connect (update_presentation);
            output_feedback_changed.connect (update_presentation);
            notify["scale-factor"].connect (update_output_scale);
            map.connect (() => {
                watch_output ();
                update_presentation ();
                update_transform ();
                animation.resume_if_requested ();
            });
            unmap.connect (() => {
                watch_output (false);
                tiles.reset (null);
                animation.suspend ();
                update_presentation ();
            });

            var motion = new Gtk.EventControllerMotion ();
            motion.motion.connect ((x, y) => {
                pointer_x = x;
                pointer_y = y;
            });
            add_controller (motion);
            var scroll = new Gtk.EventControllerScroll (Gtk.EventControllerScrollFlags.BOTH_AXES);
            scroll_controller = scroll;
            scroll.propagation_phase = Gtk.PropagationPhase.BUBBLE;
            scroll.scroll.connect ((dx, dy) => {
                var modifiers = scroll_controller.get_current_event_state ();
                if (scroll_zoom_mode == ScrollZoomMode.DISABLED || dy == 0 ||
                    Math.fabs (dx) >= Math.fabs (dy) ||
                    (modifiers & (Gdk.ModifierType.SHIFT_MASK | shortcut_modifiers ())) != 0 ||
                    (scroll_zoom_mode == ScrollZoomMode.CONTROL &&
                     (modifiers & Gdk.ModifierType.CONTROL_MASK) == 0)) {
                    return false;
                }
                return interactive_zoom (zoom * Math.pow (1.15, -dy), pointer_x, pointer_y);
            });
            add_controller (scroll);
            var drag = new Gtk.GestureDrag ();
            drag.drag_begin.connect (() => {
                grab_focus ();
                start_x = pan_x;
                start_y = pan_y;
            });
            drag.drag_update.connect ((x, y) => {
                if (!allow_pan) {
                    return;
                }
                pan_x = start_x + x;
                pan_y = start_y + y;
                update_transform ();
            });
            add_controller (drag);
            var pinch = new Gtk.GestureZoom ();
            pinch_controller = pinch;
            pinch.begin.connect (() => pinch_start = zoom);
            pinch.scale_changed.connect (scale => {
                if (!allow_zoom) {
                    return;
                }
                double x, y;
                if (pinch_controller.get_bounding_box_center (out x, out y)) {
                    interactive_zoom (pinch_start * scale, x, y);
                }
            });
            add_controller (pinch);
            var click = new Gtk.GestureClick ();
            click.pressed.connect ((count, x, y) => {
                grab_focus ();
                if (allow_zoom && count == 2) {
                    if (fit_mode != FitMode.CONTAIN) {
                        fit_to_view ();
                    } else {
                        zoom_to (1.0 / device_scale (), x, y);
                    }
                }
            });
            add_controller (click);
            var keys = new Gtk.EventControllerKey ();
            keys.key_pressed.connect ((key, code, modifiers) => {
                if (texture == null ||
                    (modifiers & (shortcut_modifiers () | Gdk.ModifierType.CONTROL_MASK)) != 0) {
                    return false;
                }
                switch (key) {
                    case Gdk.Key.plus:
                    case Gdk.Key.equal:
                    case Gdk.Key.KP_Add:
                        return interactive_zoom (zoom * 1.25);
                    case Gdk.Key.minus:
                    case Gdk.Key.KP_Subtract:
                        return interactive_zoom (zoom / 1.25);
                    case 0x30:
                    case Gdk.Key.KP_0:
                        if (!allow_zoom) {
                            return false;
                        }
                        fit_to_view ();
                        return true;
                    case Gdk.Key.Left:
                        return keyboard_pan (64, 0);
                    case Gdk.Key.Right:
                        return keyboard_pan (-64, 0);
                    case Gdk.Key.Up:
                        return keyboard_pan (0, 64);
                    case Gdk.Key.Down:
                        return keyboard_pan (0, -64);
                    default:
                        return false;
                }
            });
            add_controller (keys);
        }

        /** Returns the modifier mask required for the widget keyboard shortcuts. */
        private static Gdk.ModifierType shortcut_modifiers () {
            return Gdk.ModifierType.ALT_MASK | Gdk.ModifierType.SUPER_MASK | Gdk.ModifierType.META_MASK |
                   Gdk.ModifierType.HYPER_MASK;
        }

        /** Refreshes the accessible description from current image and loading state. */
        private void update_accessible_description () {
            if (accessible_description != null && accessible_description != "") {
                update_property (Gtk.AccessibleProperty.DESCRIPTION, accessible_description, -1);
            } else if (texture != null) {
                update_property (Gtk.AccessibleProperty.DESCRIPTION, _("Image preview"), -1);
            } else {
                reset_property (Gtk.AccessibleProperty.DESCRIPTION);
            }
        }

        /** Changes the viewport center by a keyboard-directed amount. */
        private bool keyboard_pan (double x, double y) {
            if (!allow_pan) {
                return false;
            }
            double previous_x = pan_x, previous_y = pan_y;
            pan_by (x, y);
            return pan_x != previous_x || pan_y != previous_y;
        }

        /** Invalidates cached drawing state and schedules a new widget snapshot. */
        private uint invalidate () {
            generation++;
            media_preview = false;
            preview_media_frame = null;
            preview_media_source = null;
            preview_media_edge = 0;
            cancel_presentation ();
            frame_source = null;
            sdr_fallback = null;
            sdr_fallback_source = null;
            pending.cancel ();
            pending = new Cancellable ();
            animation.reset ();
            animated = false;
            current_frame = frame_duration_ms = 0;
            tiles.reset (null);
            return generation;
        }

        /** Resets the widget to an empty image state, invalidating pending asynchronous work. */
        public void clear () {
            if (!disposed) {
                clear_request ();
            }
        }

        /** Cancels outstanding loads and prevents superseded callbacks from publishing. */
        private uint clear_request (bool take_description = false) {
            freeze_notify ();
            uint request = invalidate ();
            if (!take_description || state != ViewState.EMPTY) {
                accessible_description = "";
            }
            current_document = null;
            notify_property ("document");
            notify_property ("selected-document");
            texture = null;
            image_width = image_height = current_page = page_count = 0;
            metadata = null;
            decoder = warning = error_message = "";
            hdr_source = false;
            notify_property ("presentation-diagnostic");
            presented = {};
            presentation_status = PresentationStatus.NONE;
            update_accessible_description ();
            state = ViewState.EMPTY;
            turns = 0;
            flipped_x = flipped_y = false;
            pan_x = pan_y = 0;
            if (fit_mode == FitMode.CUSTOM) {
                fit_mode = FitMode.CONTAIN;
            }
            uint revision = transform_revision;
            thaw_notify ();
            if (is_current (request) && transform_revision == revision) {
                update_transform ();
            }
            return request;
        }

        /** Updates the display texture and associated presentation data. */
        public void set_texture (Gdk.Texture value) {
            if (disposed) {
                return;
            }
            var retained = value;
            uint request = clear_request (true);
            if (!is_current (request)) {
                return;
            }
            freeze_notify ();
            texture = retained;
            image_width = retained.get_width ();
            image_height = retained.get_height ();
            page_count = 1;
            bool external_hdr;
            var decision = Presentation.external (retained, out external_hdr);
            hdr_source = external_hdr;
            publish_presentation (decision);
            state = ViewState.READY;
            thaw_notify ();
            if (is_current (request)) {
                update_transform ();
            }
        }

        /** Displays prepared media pixels while retaining the original immutable transport. */
        internal uint set_media_preview (Gdk.Texture prepared, int width, int height,
            bool source_hdr, MediaFrame? frame, MediaFrameSource? source, int edge,
            PresentationDecision decision) {
            var request = clear_request ();
            if (!is_current (request)) {
                return request;
            }
            freeze_notify ();
            texture = prepared;
            media_preview = true;
            preview_media_frame = frame;
            preview_media_source = source;
            preview_media_edge = edge;
            image_width = width;
            image_height = height;
            page_count = 1;
            hdr_source = source_hdr;
            publish_presentation (decision);
            state = ViewState.READY;
            thaw_notify ();
            if (is_current (request)) {
                update_transform ();
            }
            return request;
        }

        /** Displays an opened document using the legacy fire-and-forget entry point. */
        public void set_document (ImageDocument value) {
            if (!disposed) {
                load_document.begin (value, null, (object, result) => {
                    try {
                        load_document.end (result);
                    } catch (Error error) {
                        // load_document has already published the current request's error state.
                    }
                });
            }
        }

        /** Presents an opened document asynchronously, with cancellation and error propagation. */
        public async void load_document (ImageDocument value, Cancellable? cancel = null)
                                          throws Error {
            if (disposed) {
                throw new IOError.CLOSED ("Image view is disposed");
            }
            uint request = clear_request (true);
            if (!is_current (request)) {
                throw new IOError.CANCELLED ("Image request was replaced");
            }
            var stop = pending;
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            state = ViewState.LOADING;
            try {
                yield present_document (value, request, stop);
            } catch (Error error) {
                if (is_current (request)) {
                    show_error (error);
                }
                throw error;
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
            }
        }

        /** Rejects an obsolete async result when its generation or document is no longer active. */
        internal bool is_current (uint request) {
            return !disposed && request == generation;
        }

        /** Publishes the decoded preview and triggers output presentation selection. */
        private async void present_document (ImageDocument value, uint request, Cancellable stop) throws Error {
            stop.set_error_if_cancelled ();
            if (!is_current (request)) {
                throw new IOError.CANCELLED ("Image request was replaced");
            }
            var animation_error = "";
            if (can_play (value) && value.mime_type == "image/apng" &&
                value.decoder != "apng-native" &&
                DecoderRoute.from_label (value.decoder) != DecoderRoute.FALLBACK) {
                try {
                    value = yield value.open_frame (value.frame, stop);
                    if (DecoderRoute.from_label (value.decoder) != DecoderRoute.FALLBACK) {
                        animation_error = _("APNG animation requires Glycin.");
                    }
                } catch (Error error) {
                    if (error is IOError.CANCELLED) {
                        throw error;
                    }
                    animation_error = _("Animation unavailable: ") + error.message;
                }
            }
            while (is_current (request)) {
                var decision = Presentation.inspect (this, presentation_policy, value.hdr);
                var requested = decision;
                Gdk.Texture prepared;
                try {
                    prepared = yield Presentation.render_texture (value, decision, stop);
                } catch (Error error) {
                    if (decision.encoding == PresentationEncoding.WORKING || stop.is_cancelled ()) {
                        throw error;
                    }
                    decision = Presentation.failed (presentation_policy, value.hdr);
                    prepared = yield Presentation.render_texture (value, decision, stop);
                }
                stop.set_error_if_cancelled ();
                var latest = Presentation.inspect (this, presentation_policy, value.hdr);
                if (!requested.same_pixels (latest)) {
                    continue;
                }
                if (!is_current (request)) {
                    throw new IOError.CANCELLED ("Image request was replaced");
                }
                show_document (value, prepared, decision.same_pixels (latest) ? latest : decision,
                    animation_error);
                // READY/document notifications can synchronously replace this source.
                stop.set_error_if_cancelled ();
                if (!is_current (request)) {
                    throw new IOError.CANCELLED ("Image request was replaced");
                }
                return;
            }
            throw new IOError.CANCELLED ("Image request was replaced");
        }

        /** Attaches or detaches output monitor/surface signals for HDR changes. */
        private void watch_output (bool attach = true) {
            stop_output_feedback (this);
            if (watched_surface != null) {
                watched_surface.disconnect (entered_monitor);
                watched_surface.disconnect (left_monitor);
                watched_surface.disconnect (surface_scale_changed);
            }
            if (monitors != null) {
                monitors.disconnect (monitors_changed);
                monitors = null;
            }
            watched_surface = attach ? get_native ()?.get_surface () : null;
            if (watched_surface != null) {
                entered_monitor = watched_surface.enter_monitor.connect ((monitor) => output_topology_changed ());
                left_monitor = watched_surface.leave_monitor.connect ((monitor) => output_topology_changed ());
                surface_scale_changed =
                    watched_surface.notify["scale"].connect (update_output_scale);
                monitors = watched_surface.get_display ().get_monitors ();
                monitors_changed = monitors.items_changed.connect (() => output_topology_changed ());
                start_output_feedback (this);
            }
        }

        /** Invalidates the previous preferred encoding before a monitor transition. */
        private void output_topology_changed () {
            refresh_output_feedback (this);
            update_presentation ();
        }

        /** Recalculates display scaling after output changes. */
        private void update_output_scale () {
            update_presentation ();
            if (!disposed && fit_mode == FitMode.ACTUAL && zoom != applied_zoom) {
                update_transform ();
            }
        }

        /** Cancels presentation conversion made obsolete by a newer request. */
        private void cancel_presentation () {
            presentation_generation++;
            presentation_work.cancel ();
            presentation_work = new Cancellable ();
            presentation_pending = false;
        }

        /** Retains a bounded SDR still preview to avoid a blank frame on downgrade. */
        private void remember_sdr_fallback (PresentationDecision decision) {
            if (!animated && (media_preview || document != null) && hdr_source &&
                decision.tone_map && texture != null &&
                (int64) texture.get_width () * texture.get_height () * 16 <= 32 * 1024 * 1024) {
                sdr_fallback = texture;
                sdr_fallback_source = document;
                sdr_fallback_decision = decision;
            }
        }

        /** Publishes a completed presentation texture only if its generation is current. */
        private void publish_presentation (PresentationDecision decision) {
            presented = decision;
            remember_sdr_fallback (decision);
            tiles.reset_encoding (get_mapped () && !animated && texture != null ? document : null,
                decision.tone_map, decision.encoding);
            presentation_status = decision.status;
            notify_property ("presentation-diagnostic");
            queue_draw ();
            crop_pixels_changed ();
        }

        /** Selects the appropriate output profile and updates the displayed pixels. */
        private void update_presentation () {
            var source = frame_source ?? document;
            if (disposed) {
                return;
            }
            if (source == null && !media_preview) {
                if (texture != null) {
                    bool external_hdr;
                    publish_presentation (Presentation.external (texture, out external_hdr));
                }
                return;
            }
            var hdr = source != null ? source.hdr : hdr_source;
            var decision = Presentation.inspect (this, presentation_policy, hdr);
            if (presentation_pending && pending_decision.same_pixels (decision)) {
                // A duplicate monitor/feedback notification does not restart conversion.
                pending_decision = decision;
                return;
            }
            cancel_presentation ();
            if (texture != null && presented.same_pixels (decision)) {
                publish_presentation (decision);
                animation.resume_after_presentation ();
                return;
            }
            if (decision.tone_map && !animated && sdr_fallback != null &&
                sdr_fallback_source == source && sdr_fallback_decision.same_pixels (decision)) {
                texture = sdr_fallback;
                publish_presentation (decision);
                animation.resume_after_presentation ();
                return;
            }
            tiles.reset (null);
            presentation_pending = true;
            pending_decision = decision;
            if (presented.encoding != PresentationEncoding.WORKING) {
                presentation_status = PresentationStatus.NONE;
                notify_property ("presentation-diagnostic");
            }
            queue_draw ();
            crop_pixels_changed ();
            animation.hold_for_presentation ();
            refresh_presentation.begin (source, preview_media_frame, preview_media_source,
                preview_media_edge, hdr, decision, presentation_generation, presentation_work);
        }

        /** Rebuilds presentation decisions after output capability changes. */
        private async void refresh_presentation (ImageDocument? source, MediaFrame? media_frame,
            MediaFrameSource? media_source, int edge, bool hdr, PresentationDecision decision,
            uint request, Cancellable stop) {
            try {
                Gdk.Texture prepared;
                try {
                    prepared = yield render_source_texture (source, media_frame, media_source,
                        edge, decision, stop);
                } catch (Error error) {
                    if (decision.encoding == PresentationEncoding.WORKING || stop.is_cancelled ()) {
                        throw error;
                    }
                    decision = Presentation.failed (presentation_policy, hdr);
                    prepared = yield render_source_texture (source, media_frame, media_source,
                        edge, decision, stop);
                }
                if (disposed || stop.is_cancelled () || request != presentation_generation) {
                    return;
                }
                var latest = Presentation.inspect (this, presentation_policy, hdr);
                if (!pending_decision.same_pixels (latest)) {
                    update_presentation ();
                    return;
                }
                pending_decision = latest;
                texture = prepared;
                presentation_pending = false;
                publish_presentation (decision.same_pixels (pending_decision) ?
                    pending_decision : Presentation.failed (presentation_policy, hdr));
            } catch (Error error) {
                if (!stop.is_cancelled () && request == presentation_generation) {
                    warning = error.message;
                    if (presented.encoding != PresentationEncoding.WORKING) {
                        // Never retain stale encoded pixels on an incompatible output.
                        texture = null;
                        presented = {};
                        presentation_status = PresentationStatus.NONE;
                        notify_property ("presentation-diagnostic");
                        queue_draw ();
                        crop_pixels_changed ();
                    } else {
                        publish_presentation (presented);
                    }
                }
            } finally {
                if (!disposed && request == presentation_generation) {
                    presentation_pending = false;
                    notify_property ("presentation-diagnostic");
                    queue_draw ();
                    crop_pixels_changed ();
                    animation.resume_after_presentation ();
                }
            }
        }

        /** Prepares the retained source without changing crop geometry or the selected frame. */
        private async Gdk.Texture render_source_texture (ImageDocument? source, MediaFrame? media_frame,
            MediaFrameSource? media_source, int edge, PresentationDecision decision,
            Cancellable stop) throws Error {
            if (source != null) {
                return yield Presentation.render_texture (source, decision, stop);
            }
            return yield Presentation.render_media_texture (media_frame, media_source, edge, decision, stop);
        }

        /** Checks whether document animation has frames and supported playback timing. */
        private static bool can_play (ImageDocument value) {
            return value.animated && value.frame_count > 1 &&
                (value.capabilities & ImageCapabilities.ANIMATION) != 0;
        }

        /** Displays an already opened image document in this widget. */
        private void show_document (ImageDocument value, Gdk.Texture prepared, PresentationDecision decision,
                                    string animation_error) {
            uint request = generation;
            freeze_notify ();
            cancel_presentation ();
            current_document = value;
            sdr_fallback = null;
            sdr_fallback_source = null;
            notify_property ("document");
            notify_property ("selected-document");
            frame_source = null;
            texture = prepared;
            image_width = value.width;
            image_height = value.height;
            page_count = value.page_count;
            current_page = value.page;
            decoder = value.decoder;
            warning = animation_error != "" ? animation_error : value.warning;
            metadata = value.metadata;
            hdr_source = value.hdr;
            animated = can_play (value) && animation_error == "";
            current_frame = value.frame;
            frame_duration_ms = value.frame_duration_ms;
            animation.set_initial_frame (value);
            publish_presentation (decision);
            state = value.raw_state == RawState.RAW_PREVIEW_AVAILABLE ? ViewState.PREVIEW_READY
                : ViewState.READY;
            thaw_notify ();
            if (is_current (request)) {
                update_transform ();
            }
        }

        /**
         * Opens and displays a GIO file asynchronously without blocking GTK. Errors propagate to
         * the caller.
         */
        public async void load_file (File file, DecodeOptions? options = null,
            Cancellable? cancel = null) throws Error {
            yield load_source (new ImageSource (file), options, cancel);
        }

        /** Loads a stream from its current position; the caller retains and closes the stream. */
        public async void load_stream (InputStream stream, DecodeOptions? options = null,
                                       Cancellable? cancel = null) throws Error {
            yield open_input (null, stream, options, cancel);
        }

        /** Loads encoded image bytes using the same bounded staging and decoding path. */
        public async void load_bytes (Bytes bytes, DecodeOptions? options = null,
                                      Cancellable? cancel = null) throws Error {
            yield load_stream (new MemoryInputStream.from_bytes (bytes), options, cancel);
        }

        /**
         * Exports the currently displayed frame or page, including view rotation and mirroring.
         * Zoom, pan and monitor presentation never affect the saved pixels. Captures the
         * selected document and geometry before yielding; later navigation cannot change them.
         * A texture or undeveloped preview without an exportable document is rejected.
         */
        public async void export_still (File destination, ExportOptions? options = null,
                                        Cancellable? cancel = null) throws Error {
            var selection = selected_document;
            if (state != ViewState.READY || selection == null ||
                (selection.timed_sequence && !selection.animated) ||
                (selection.animated && selection.frame != current_frame) ||
                (!selection.animated && selection.page != current_page)) {
                throw new IOError.INVALID_ARGUMENT ("No exportable image selection is ready");
            }
            var recipe = new RenderOptions ();
            int rotation;
            bool flip_x, flip_y;
            crop_orientation (out rotation, out flip_x, out flip_y);
            recipe.turns = rotation;
            recipe.flip_x = flip_x;
            recipe.flip_y = flip_y;
            yield new EncoderRegistry ().encode_document (selection, destination, options, recipe, cancel);
        }

        /** Keep the supplied source alive, including privately staged stream or memory inputs. */
        public async void load_source (ImageSource source, DecodeOptions? options = null,
                                        Cancellable? cancel = null) throws Error {
            yield open_input (source, null, options, cancel);
        }

        /** Owns staging, decoding and presentation under a single cancellable generation. */
        private async void open_input (ImageSource? source, InputStream? stream,
                                       DecodeOptions? options, Cancellable? cancel) throws Error {
            if (disposed) {
                throw new IOError.CLOSED ("Image view is disposed");
            }
            uint request = clear_request (true);
            if (!is_current (request)) {
                throw new IOError.CANCELLED ("Image request was replaced");
            }
            var stop = pending;
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            var decode = (options ?? new DecodeOptions ()).copy ();
            decode.sdr_presentation = false;
            state = ViewState.LOADING;
            var registry = new DecoderRegistry ();
            try {
                stop.set_error_if_cancelled ();
                if (source == null) {
                    assert (stream != null);
                    source = yield ImageSource.from_stream (stream, stop);
                }
                stop.set_error_if_cancelled ();
                if (!is_current (request)) {
                    throw new IOError.CANCELLED ("Image request was replaced");
                }
                ImageDocument? preview = null;
                var header = yield registry.inspect (source, stop);
                if (header.raw && decode.raw_preview_first && !decode.raw_preview_only) {
                    var fast = decode.copy ();
                    fast.raw_preview_only = true;
                    try {
                        var candidate = yield registry.open (source, fast, stop);
                        stop.set_error_if_cancelled ();
                        if (is_current (request)) {
                            yield present_document (candidate, request, stop);
                            preview = candidate;
                        }
                    } catch (Error e) {
                        stop.set_error_if_cancelled ();
                    }
                }
                try {
                    var result = yield registry.open (source, decode, stop);
                    stop.set_error_if_cancelled ();
                    if (is_current (request)) {
                        yield present_document (result, request, stop);
                    }
                } catch (Error e) {
                    if (preview == null || stop.is_cancelled ()) {
                        throw e;
                    }
                    if (is_current (request)) {
                        warning = "Full RAW development failed: " + e.message;
                    }
                }
                stop.set_error_if_cancelled ();
                if (!is_current (request)) {
                    throw new IOError.CANCELLED ("Image request was replaced");
                }
            } catch (Error e) {
                if (is_current (request)) {
                    show_error (e);
                }
                throw e;
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
            }
        }

        /** Reports a fatal image failure and clears obsolete presentation state. */
        private void show_error (Error error) {
            freeze_notify ();
            error_message = (error is IOError.CANCELLED) ? "" : error.message;
            if (error is IOError.CANCELLED) {
                state = ViewState.CANCELED;
            } else if (error is ImageError.UNSUPPORTED || error is ImageError.RAW_UNSUPPORTED) {
                state = ViewState.UNSUPPORTED;
            } else if (error is ImageError.CODEC_MISSING) {
                state = ViewState.DECODER_UNAVAILABLE;
            } else if (error is ImageError.CORRUPT) {
                state = ViewState.CORRUPT;
            } else {
                state = ViewState.ERROR;
            }
            thaw_notify ();
        }

        /**
         * Navigates to the requested zero-based page asynchronously. Errors propagate to the
         * caller.
         */
        public async void set_page (int page, Cancellable? cancel = null) throws Error {
            if (disposed) {
                throw new IOError.CLOSED ("Image view is disposed");
            }
            if (document == null) {
                throw new IOError.INVALID_ARGUMENT ("No image is loaded");
            }
            var source = document;
            if (page < 0 || page >= source.page_count) {
                throw new IOError.INVALID_ARGUMENT ("Page is outside the active document");
            }
            cancel?.set_error_if_cancelled ();
            if (state == ViewState.READY && page == current_page) {
                return;
            }
            // Keep the previous selection intact until a new page can be presented.
            // Supersede pending source/page work without clearing its visible pixels.
            freeze_notify ();
            uint request = ++generation;
            pending.cancel ();
            pending = new Cancellable ();
            var stop = pending;
            animation.reset ();
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            state = ViewState.LOADING;
            thaw_notify ();
            try {
                stop.set_error_if_cancelled ();
                var result = yield source.open_page (page, stop);
                stop.set_error_if_cancelled ();
                if (!is_current (request)) {
                    throw new IOError.CANCELLED ("Image request was replaced");
                }
                yield present_document (result, request, stop);
            } catch (Error e) {
                if (is_current (request) && state == ViewState.LOADING) {
                    freeze_notify ();
                    state = source.raw_state == RawState.RAW_PREVIEW_AVAILABLE ?
                        ViewState.PREVIEW_READY : ViewState.READY;
                    if (!(e is IOError.CANCELLED)) {
                        warning = e.message;
                    }
                    var selected = frame_source ?? source;
                    animation.set_initial_frame (selected);
                    thaw_notify ();
                }
                throw e;
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
            }
        }

        /** Accepts the legacy wire tokens and delegates to the typed playback policy. */
        public void configure_playback (double rate, string loop_mode) throws Error {
            switch (loop_mode) {
                case "source":
                    set_playback (rate, PlaybackLoopMode.SOURCE);
                    break;
                case "once":
                    set_playback (rate, PlaybackLoopMode.ONCE);
                    break;
                case "repeat":
                    set_playback (rate, PlaybackLoopMode.REPEAT);
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Invalid playback preferences");
            }
        }

        /** Configures native image animation without requiring string-based loop settings. */
        public void set_playback (double rate, PlaybackLoopMode mode) throws Error {
            if (!rate.is_finite () || rate < 0.25 || rate > 4) {
                throw new IOError.INVALID_ARGUMENT ("Invalid playback rate");
            }
            string token;
            switch (mode) {
                case PlaybackLoopMode.SOURCE:
                    token = "source";
                    break;
                case PlaybackLoopMode.ONCE:
                    token = "once";
                    break;
                case PlaybackLoopMode.REPEAT:
                    token = "repeat";
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Unknown playback loop mode");
            }
            if (playback_rate == rate && loop_mode == mode) {
                return;
            }
            var repeat_changed = loop_mode != mode;
            freeze_notify ();
            playback_rate = rate;
            loop_mode = mode;
            playback_loop = token;
            if (repeat_changed) {
                notify_property ("playback-loop-mode");
            }
            animation.refresh_timing (repeat_changed);
            thaw_notify ();
        }

        /** Begins timed frame advancement when the image can play. */
        public void play () {
            animation.play ();
        }

        /** Stops timed advancement while retaining the current frame. */
        public void pause () {
            animation.pause ();
        }

        /**
         * Advances the animation by one frame in the requested direction. Errors propagate to
         * the caller.
         */
        public void step_frame () {
            animation.step_frame ();
        }

        /** Seek within the active timed sequence. Older frame requests are canceled. */
        public async void seek_frame (int frame, Cancellable? cancel = null) throws Error {
            yield animation.seek_frame (frame, cancel);
        }

        /** Reports whether the view has entered teardown and must reject callbacks. */
        internal bool is_disposed () {
            return disposed;
        }

        /** Returns the active load generation used to reject obsolete results. */
        internal uint get_document_generation () {
            return generation;
        }

        /** Indicates whether a presentation conversion is still in progress. */
        internal bool is_presentation_pending () {
            return presentation_pending;
        }

        /** Synchronizes the public playback flag with controller state. */
        internal void update_playing (bool value) {
            playing = value;
        }

        /** Reports failed frame loading without letting old work overwrite the view. */
        internal void report_animation_error (Error error) {
            warning = error.message;
        }

        /** Displays a decoded animation frame through the presentation pipeline. */
        internal void show_animation_frame (AnimationFrame loaded, int index) {
            freeze_notify ();
            current_frame = index;
            frame_duration_ms = (int) (loaded.duration_us / 1000).clamp (0, int.MAX);
            frame_source = loaded.source;
            texture = loaded.texture;
            bool geometry_changed = false;
            if (frame_source != null) {
                geometry_changed = image_width != frame_source.width || image_height != frame_source.height;
                image_width = frame_source.width;
                image_height = frame_source.height;
                hdr_source = frame_source.hdr;
                metadata = frame_source.metadata;
            }
            uint request = generation;
            notify_property ("selected-document");
            if (frame_source != null && (presentation_pending ||
                this.presented.status != loaded.decision.status ||
                    !this.presented.same_pixels (loaded.decision))) {
                cancel_presentation ();
                publish_presentation (loaded.decision);
            }
            queue_draw ();
            thaw_notify ();
            if (geometry_changed && is_current (request)) {
                update_transform ();
            }
        }

        /** Returns the effective output scale factor for widget pixel calculations. */
        private double device_scale () {
            var surface = get_native ()?.get_surface ();
            return surface != null ? surface.get_scale () : get_scale_factor ();
        }

        /** Computes displayed geometry after quarter turns and axis flips. */
        private void rotated_image_size (out int width, out int height) {
            var quarter_turn = turns % 2 != 0;
            width = quarter_turn ? image_height : image_width;
            height = quarter_turn ? image_width : image_height;
        }

        /** Shares the snapshot orientation as crop-then-rotate-then-flip recipe values. */
        internal void crop_orientation (out int rotation, out bool flip_x, out bool flip_y) {
            rotation = turns;
            flip_x = turns % 2 == 0 ? flipped_x : flipped_y;
            flip_y = turns % 2 == 0 ? flipped_y : flipped_x;
        }

        /** Returns oriented image bounds in GTK logical coordinates, including viewport pan. */
        internal void crop_viewport (out double x, out double y, out double scale,
                                     out int width, out int height) {
            rotated_image_size (out width, out height);
            scale = zoom;
            x = get_width () / 2.0 + pan_x - width * scale / 2;
            y = get_height () / 2.0 + pan_y - height * scale / 2;
        }

        /** Maps widget logical coordinates to original image pixel-edge coordinates.
         * Returns false for invalid geometry or points outside the half-open image bounds.
         * The output coordinates remain useful for clamping a drag outside the image.
         */
        public bool widget_to_image (double x, double y, out double image_x, out double image_y) {
            image_x = image_y = 0;
            if (!has_mapping () || !x.is_finite () || !y.is_finite ()) {
                return false;
            }
            var transform = viewport_transform ();
            transform.to_image (x, y, out image_x, out image_y);
            return image_x >= 0 && image_y >= 0 && image_x < image_width && image_y < image_height;
        }

        /** Maps original image pixel-edge coordinates to widget logical coordinates.
         * Returns false for invalid geometry or coordinates outside the closed image rectangle.
         * A valid point may lie outside the visible widget when the image is zoomed or panned.
         */
        public bool image_to_widget (double image_x, double image_y, out double x, out double y) {
            x = y = 0;
            if (!has_mapping () || !image_x.is_finite () || !image_y.is_finite () ||
                image_x < 0 || image_y < 0 || image_x > image_width || image_y > image_height) {
                return false;
            }
            var transform = viewport_transform ();
            transform.to_widget (image_x, image_y, out x, out y);
            return true;
        }

        /** Checks whether the current allocation and image define meaningful coordinates. */
        private bool has_mapping () {
            return !disposed && texture != null && image_width > 0 && image_height > 0 &&
                get_width () > 0 && get_height () > 0 && zoom.is_finite () && zoom > 0;
        }

        /** Captures the same transform used by the image snapshot and tile planner. */
        private ViewportTransform viewport_transform () {
            double scale = zoom;
            return ViewportTransform (get_width () / 2.0 + pan_x, get_height () / 2.0 + pan_y,
                -image_width * scale / 2.0, -image_height * scale / 2.0, scale,
                turns, flipped_x, flipped_y);
        }

        /** Indicates whether a texture may be drawn during an asynchronous color transition. */
        private bool can_draw_texture () {
            if (texture == null) {
                return false;
            }
            if (presented.encoding != PresentationEncoding.WORKING) {
                var source = frame_source ?? document;
                var latest = Presentation.inspect (this, presentation_policy,
                    source != null ? source.hdr : hdr_source);
                return !presentation_pending && presented.same_pixels (latest);
            }
            return true;
        }

        /** Draws the shared tile renderer under the crop surface's outer rotation. */
        internal void snapshot_crop_image (Gtk.Snapshot snapshot, double angle) {
            snapshot_image (snapshot, angle);
        }

        /** Computes display zoom after the selected fitting policy is applied. */
        private double effective_zoom () {
            if (texture == null || image_width < 1 || image_height < 1) {
                return 1;
            }
            if (fit_mode == FitMode.CUSTOM) {
                return custom_zoom;
            }
            if (get_width () < 1 || get_height () < 1) {
                return 1;
            }
            int rotated_width;
            int rotated_height;
            rotated_image_size (out rotated_width, out rotated_height);
            double width = (double) get_width () / rotated_width;
            double height = (double) get_height () / rotated_height;
            switch (fit_mode) {
                case FitMode.WIDTH:
                    return width;
                case FitMode.HEIGHT:
                    return height;
                case FitMode.ACTUAL:
                    return 1.0 / device_scale ();
                case FitMode.COVER:
                    return double.max (width, height);
                default:
                    return double.min (width, height);
            }
        }

        /** Updates cached zoom, pan and orientation geometry for rendering. */
        private void update_transform () {
            if (disposed) {
                return;
            }
            transform_revision++;
            applied_fit_mode = fit_mode;
            transform_width = get_width ();
            transform_height = get_height ();
            double scale = zoom;
            var allocated = transform_width > 0 && transform_height > 0;
            if (allocated) {
                int rotated_width;
                int rotated_height;
                rotated_image_size (out rotated_width, out rotated_height);
                double max_x = double.max (0, (rotated_width * scale - transform_width) / 2);
                double max_y = double.max (0, (rotated_height * scale - transform_height) / 2);
                pan_x = pan_x.clamp (-max_x, max_x);
                pan_y = pan_y.clamp (-max_y, max_y);
            }
            if (scale != applied_zoom) {
                applied_zoom = scale;
                notify_property ("zoom");
            }
            queue_draw ();
            if (allocated) {
                transformed ();
            }
        }

        /** Computes the image scale dictated by the selected fit policy. */
        private void apply_fit_mode (FitMode mode) {
            uint revision = transform_revision;
            if (fit_mode != mode) {
                fit_mode = mode;
            }
            // A direct property assignment normally updates through notify.
            // Apply immediately when notifications are frozen or mode is unchanged.
            if (transform_revision == revision) {
                update_transform ();
            }
        }

        /** Recomputes viewport geometry and cached presentation on GTK allocation. */
        protected override void size_allocate (int width, int height, int baseline) {
            base.size_allocate (width, height, baseline);
            if (transform_width != get_width () || transform_height != get_height ()) {
                update_transform ();
            }
        }

        /** Clamps an interactive scale to the configured zoom limits. */
        private double bounded_zoom (double value) {
            double low = minimum_zoom.is_finite () ? minimum_zoom.clamp (0.001, 64) : 0.01;
            double high = maximum_zoom.is_finite () ? maximum_zoom.clamp (low, 64) : 64;
            return value.clamp (low, high);
        }

        /** Applies a zoom gesture about its focal point while preserving pan context. */
        private bool interactive_zoom (double value, double x = -1, double y = -1) {
            if (!allow_zoom || texture == null || !value.is_finite () || bounded_zoom (value) == zoom) {
                return false;
            }
            zoom_to (value, x, y);
            return true;
        }

        /** Sets the image scale to a requested bounded multiplier. */
        public void zoom_to (double value, double x = -1, double y = -1) {
            if (texture == null || !value.is_finite ()) {
                return;
            }
            double next = bounded_zoom (value);
            if (fit_mode == FitMode.CUSTOM && applied_fit_mode == FitMode.CUSTOM &&
                next == custom_zoom) {
                return;
            }
            double anchor_x = x >= 0 ? x - get_width () / 2.0 : 0;
            double anchor_y = y >= 0 ? y - get_height () / 2.0 : 0;
            double ratio = next / zoom;
            pan_x = anchor_x - (anchor_x - pan_x) * ratio;
            pan_y = anchor_y - (anchor_y - pan_y) * ratio;
            custom_zoom = next;
            apply_fit_mode (FitMode.CUSTOM);
        }

        /** Increases the view magnification by the configured step. */
        public void zoom_in () {
            zoom_to (zoom * 1.25);
        }

        /** Decreases the view magnification by the configured step. */
        public void zoom_out () {
            zoom_to (zoom / 1.25);
        }

        /** Chooses a zoom level that keeps the image inside the viewport. */
        public void fit_to_view () {
            if (fit_mode == FitMode.CONTAIN && applied_fit_mode == FitMode.CONTAIN &&
                pan_x == 0 && pan_y == 0) {
                return;
            }
            pan_x = pan_y = 0;
            apply_fit_mode (FitMode.CONTAIN);
        }

        /** Displays pixels at the actual-size scale for the current output. */
        public void actual_size () {
            if (fit_mode != FitMode.ACTUAL || applied_fit_mode != FitMode.ACTUAL ||
                zoom != applied_zoom) {
                apply_fit_mode (FitMode.ACTUAL);
            }
        }

        /** Moves the visible image within viewport bounds by the requested offsets. */
        public void pan_by (double x, double y) {
            if (!x.is_finite () || !y.is_finite ()) {
                return;
            }
            pan_x += x;
            pan_y += y;
            update_transform ();
        }

        /** Rotates the displayed image 90 degrees clockwise without editing the source. */
        public void rotate_clockwise () {
            turns = (turns + 1) % 4;
            update_transform ();
        }

        /** Rotates the displayed image 90 degrees counterclockwise without editing the source. */
        public void rotate_counterclockwise () {
            turns = (turns + 3) % 4;
            update_transform ();
        }

        /** Mirrors the current presentation horizontally without modifying image bytes. */
        public void flip_horizontal () {
            if (turns % 2 == 0) {
                flipped_x = !flipped_x;
            } else {
                flipped_y = !flipped_y;
            }
            update_transform ();
        }

        /** Mirrors the current presentation vertically without modifying image bytes. */
        public void flip_vertical () {
            if (turns % 2 == 0) {
                flipped_y = !flipped_y;
            } else {
                flipped_x = !flipped_x;
            }
            update_transform ();
        }

        /** Restores the unrotated and unflipped viewport fitting state. */
        public void reset_view () {
            if (turns == 0 && !flipped_x && !flipped_y) {
                fit_to_view ();
                return;
            }
            turns = 0;
            flipped_x = flipped_y = false;
            pan_x = pan_y = 0;
            apply_fit_mode (FitMode.CONTAIN);
        }

        /** Computes the current image bounds in widget coordinates. */
        private Graphene.Rect bounds (double x, double y, double width, double height) {
            Graphene.Rect rect = {};
            return rect.init ((float) x, (float) y, (float) width, (float) height);
        }

        /** Draws the visible texture and tiles using the current GTK snapshot. */
        protected override void snapshot (Gtk.Snapshot snapshot) {
            snapshot_image (snapshot, 0);
        }

        /** Draws preview and tiles in source coordinates, planning for the outer rotation. */
        private void snapshot_image (Gtk.Snapshot snapshot, double angle) {
            if (!can_draw_texture ()) {
                return;
            }
            double scale = zoom;
            double center_x = get_width () / 2.0 + pan_x, center_y = get_height () / 2.0 + pan_y;
            double offset_x = -image_width * scale / 2.0, offset_y = -image_height * scale / 2.0;
            double pixel_zoom = scale * device_scale ();
            var filter = nearest_neighbor ? Gsk.ScalingFilter.NEAREST : Gsk.ScalingFilter.LINEAR;
            Graphene.Point center = {};
            center.init ((float) center_x, (float) center_y);
            snapshot.save ();
            snapshot.translate (center);
            snapshot.rotate (90 * turns);
            snapshot.scale (flipped_x ? -1 : 1, flipped_y ? -1 : 1);
            var preview_rect = bounds (offset_x, offset_y, -2 * offset_x, -2 * offset_y);
            if (document == null || animated || texture.get_width () >= image_width * pixel_zoom &&
                (document == null || !document.vector)) {
                snapshot.append_scaled_texture (texture, filter, preview_rect);
                snapshot.restore ();
                return;
            }

            var viewport = TileBounds.from_view (get_width (), get_height (), center_x, center_y,
                offset_x, offset_y, scale, turns, flipped_x, flipped_y, angle);
            var visible = tiles.visible (viewport, pixel_zoom);
            var ready = false;
            foreach (var tile in visible) {
                if (tile.texture != null) {
                    ready = true;
                    break;
                }
            }
            if (ready) {
                // Punch out tile areas so transparent pixels composite exactly once.
                snapshot.push_mask (Gsk.MaskMode.INVERTED_ALPHA);
                Gdk.RGBA opaque = { 0, 0, 0, 1 };
                foreach (var tile in visible) {
                    if (tile.texture != null) {
                        snapshot.append_color (opaque,
                            bounds (offset_x + tile.x * scale, offset_y + tile.y * scale,
                                                                  tile.width * scale, tile.height * scale));
                    }
                }
                snapshot.pop ();
            }
            snapshot.append_scaled_texture (texture, filter, preview_rect);
            if (ready) {
                snapshot.pop ();
            }
            foreach (var tile in visible) {
                if (tile.texture == null) {
                    continue;
                }
                snapshot.push_clip (bounds (offset_x + tile.x * scale, offset_y + tile.y * scale,
                                            tile.width * scale, tile.height * scale));
                snapshot.append_scaled_texture (tile.texture, filter,
                    bounds (offset_x + tile.decode_x * scale, offset_y + tile.decode_y * scale,
                            tile.decode_width * scale, tile.decode_height * scale));
                snapshot.pop ();
            }
            snapshot.restore ();
        }

        /** Cancels pending work and disconnects observers before GTK destroys the widget. */
        protected override void dispose () {
            if (!disposed) {
                disposed = true;
                watch_output (false);
                invalidate ();
                animation.detach ();
                current_document = null;
                texture = null;
                metadata = null;
                presented = {};
            }
            base.dispose ();
        }
    }
}
