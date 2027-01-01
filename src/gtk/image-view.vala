using GLib;

namespace Majoris.Image {
    /**
     * Neutral GTK4 image surface with asynchronous, isolated loading.
     * Construct and operate on the GTK main context. Host applications own
     * layout and controls. Viewing transforms never modify the source pixels.
     */
    public sealed class ImageView : Gtk.Widget {
        /** Wall-clock deadline for one load, including input and decoder I/O. */
        private const uint REQUEST_TIMEOUT_MS = 20000;
        /** Prepare at most one next texture shortly before its display deadline. */
        private const uint ANIMATION_LEAD_MS = 100;

        /** State of the most recent request; failures leave the view empty. */
        public LoadState load_state { get; private set; default = LoadState.EMPTY; }
        /** Metadata of the displayed image, or null when there is none. */
        public ImageInfo? info { get; private set; }

        /** The immutable GTK texture for the currently displayed image. */
        private Gdk.Texture? texture;
        /** Cached SDR fallback for HDR images on displays without color negotiation. */
        private Gdk.Texture? sdr_texture;
        /** A unique cancellation token identifies the current request. */
        private Cancellable? active_request;

        /** Explicit disposal prevents new requests even during signal delivery. */
        private bool disposed = false;
        /** Prevents reentrant loading while a root is being detached. */
        private bool detaching = false;

        /** True when the oriented image automatically fits the current allocation. */
        public bool fit_mode { get; private set; default = true; }
        /** Current magnification in logical pixels per intrinsic image pixel. */
        public double zoom { get; private set; default = 1.0; }
        /** Clockwise view-only rotation in degrees: 0, 90, 180 or 270. */
        public int rotation { get; private set; default = 0; }
        /** True when the rotated presentation is reflected across its vertical centerline. */
        public bool flipped_horizontal { get; private set; default = false; }
        /** True when the rotated presentation is reflected across its horizontal centerline. */
        public bool flipped_vertical { get; private set; default = false; }

        /** Horizontal image-center displacement in widget logical pixels. */
        private double pan_x;
        /** Vertical image-center displacement in widget logical pixels. */
        private double pan_y;
        /** Last cumulative drag displacement, used to handle clamp reversal. */
        private double drag_x;
        /** Last cumulative vertical drag displacement. */
        private double drag_y;
        /** Last pointer x coordinate, negative when outside the widget. */
        private double pointer_x = -1;
        /** Last pointer y coordinate, negative when outside the widget. */
        private double pointer_y = -1;
        /** Last cumulative pinch scale, used for incremental anchored zoom. */
        private double pinch_scale = 1;
        /** Scroll controller supplies the unit of each wheel or surface event. */
        private Gtk.EventControllerScroll scroll;
        /** Pinch controller also prevents simultaneous single-pointer panning. */
        private Gtk.GestureZoom pinch;

        /** True when animation playback is requested; hidden widgets suspend the clock. */
        public bool playing { get; private set; default = false; }
        /** Encoded bytes retained only for a multi-image source. */
        private Bytes? sequence_source;
        /** GTK-context selection generation, including requests that need no decoding. */
        private uint64 selection_generation;
        /** A bounded AVIF lookahead window, discarded with selection ownership. */
        private DecodedImage[] avif_lookahead = {};
        /** Next unread frame in the optional AVIF lookahead window. */
        private int avif_cursor;
        /** Avoid repeating an ineligible optional range request for this source. */
        private bool avif_batch_disabled;
        /** Identity and cancellation token of the current presentation selection. */
        private Cancellable? sequence_request;
        /** Distinguishes a playback advance from an explicit selection. */
        private bool sequence_automatic;
        /** Single one-shot timer for the displayed frame. */
        private TimeoutSource? animation_timer;
        /** Number of completed traversals during the current playback session. */
        private uint completed_plays;

        /** Encoded bytes retained only for the current SVG or SVGZ. */
        private Bytes? vector_source;
        /** Identity and cancellation token of the latest vector refresh. */
        private Cancellable? vector_request;
        /** One debounce source, destroyed when a newer resolution is requested. */
        private TimeoutSource? vector_timer;
        /** Requested raster width in physical pixels. */
        private int vector_width;
        /** Requested raster height in physical pixels. */
        private int vector_height;

        /** Creates an empty widget using normal GTK floating-reference ownership. */
        public ImageView () {
            Object ();
        }

        /** Installs standard GTK controllers for both direct and GtkBuilder construction. */
        construct {
            set_focusable (true);
            var motion = new Gtk.EventControllerMotion ();
            motion.enter.connect (remember_pointer);
            motion.motion.connect (remember_pointer);
            motion.leave.connect (forget_pointer);
            add_controller (motion);

            scroll = new Gtk.EventControllerScroll (Gtk.EventControllerScrollFlags.VERTICAL);
            scroll.scroll.connect (on_scroll);
            add_controller (scroll);

            pinch = new Gtk.GestureZoom ();
            pinch.begin.connect (on_pinch_begin);
            pinch.scale_changed.connect (on_pinch);
            add_controller (pinch);

            var drag = new Gtk.GestureDrag ();
            drag.set_button (1);
            drag.drag_begin.connect (on_drag_begin);
            drag.drag_update.connect (on_drag_update);
            add_controller (drag);

            var keys = new Gtk.EventControllerKey ();
            keys.key_pressed.connect (on_key_pressed);
            add_controller (keys);
            notify["scale-factor"].connect (on_scale_factor_changed);
        }

        /** Returns to centered aspect-fit without changing the viewing rotation. */
        public void fit_to_view () {
            if (info == null || disposed) {
                return;
            }
            freeze_notify ();
            fit_mode = true;
            pan_x = 0;
            pan_y = 0;
            update_geometry ();
            thaw_notify ();
        }

        /** Sets absolute magnification about the viewport center; 1.0 is actual size. */
        public void zoom_to (double magnification) {
            zoom_at (magnification, get_width () / 2.0, get_height () / 2.0);
        }

        /** Pans by logical pixels; smaller image axes remain centered. */
        public void pan_by (double dx, double dy) {
            if (info == null || disposed || fit_mode ||
                !(Math.fabs (dx) <= double.MAX && Math.fabs (dy) <= double.MAX)) {
                return;
            }
            double previous_x = pan_x;
            double previous_y = pan_y;
            pan_x += dx;
            pan_y += dy;
            clamp_pan ();
            if (pan_x != previous_x || pan_y != previous_y) {
                queue_draw ();
            }
        }

        /** Rotates the presentation by clockwise quarter turns, leaving source metadata intact. */
        public void rotate (int quarter_turns) {
            if (info == null || disposed || quarter_turns % 4 == 0) {
                return;
            }
            freeze_notify ();
            int previous_width = oriented_width ();
            int previous_height = oriented_height ();
            rotation = (rotation + 360 + (quarter_turns % 4) * 90) % 360;
            if (quarter_turns % 2 != 0) {
                bool previous_horizontal = flipped_horizontal;
                flipped_horizontal = flipped_vertical;
                flipped_vertical = previous_horizontal;
            }
            pan_x = 0;
            pan_y = 0;
            update_geometry ();
            if (oriented_width () != previous_width || oriented_height () != previous_height) {
                queue_resize ();
            }
            thaw_notify ();
        }

        /** Mirrors the current presentation left to right without changing source pixels. */
        public void flip_horizontal () {
            if (info == null || disposed) {
                return;
            }
            flipped_horizontal = !flipped_horizontal;
            queue_draw ();
        }

        /** Mirrors the current presentation top to bottom without changing source pixels. */
        public void flip_vertical () {
            if (info == null || disposed) {
                return;
            }
            flipped_vertical = !flipped_vertical;
            queue_draw ();
        }

        /** Width of the oriented presentation before magnification. */
        private int oriented_width () {
            return info == null ? 0 : rotation % 180 == 0 ? info.width : info.height;
        }

        /** Height of the oriented presentation before magnification. */
        private int oriented_height () {
            return info == null ? 0 : rotation % 180 == 0 ? info.height : info.width;
        }

        /** Computes the fit ratio from logical allocation, not the vector raster size. */
        private double fit_scale () {
            if (info == null || get_width () <= 0 || get_height () <= 0) {
                return 1;
            }
            return Math.fmin ((double) get_width () / oriented_width (),
                              (double) get_height () / oriented_height ());
        }

        /** Restricts displacement to overflow on each axis, with no exposed blank edges. */
        private void clamp_pan () {
            double limit_x = Math.fmax (0, (oriented_width () * zoom - get_width ()) / 2);
            double limit_y = Math.fmax (0, (oriented_height () * zoom - get_height ()) / 2);
            pan_x = Math.fmax (-limit_x, Math.fmin (limit_x, pan_x));
            pan_y = Math.fmax (-limit_y, Math.fmin (limit_y, pan_y));
        }

        /** Clamps manual magnification against the current oriented viewport. */
        private double bounded_zoom (double magnification) {
            // Very small images can fit above 64x, and large images below 1/64x.
            double fitted = fit_scale ();
            double lower = Math.fmin (1.0 / 64, fitted);
            double upper = Math.fmax (64, fitted * 4);
            return Math.fmax (lower, Math.fmin (upper, magnification));
        }

        /** Recomputes fit and clamp after allocation or a view transform. */
        private void update_geometry () {
            freeze_notify ();
            double next = zoom;
            if (fit_mode) {
                next = fit_scale ();
            } else if (get_width () > 0 && get_height () > 0) {
                next = bounded_zoom (zoom);
            }
            if (zoom != next) {
                zoom = next;
            }
            clamp_pan ();
            queue_draw ();
            schedule_vector_render ();
            thaw_notify ();
        }

        /** Anchors the same source point at the given widget coordinate where clamping permits. */
        private void zoom_at (double magnification, double x, double y) {
            if (info == null || disposed || !(magnification > 0 && magnification <= double.MAX)) {
                return;
            }
            double next = bounded_zoom (magnification);
            double ratio = next / zoom;
            double dx = x - get_width () / 2.0;
            double dy = y - get_height () / 2.0;
            freeze_notify ();
            pan_x = dx + (pan_x - dx) * ratio;
            pan_y = dy + (pan_y - dy) * ratio;
            fit_mode = false;
            zoom = next;
            update_geometry ();
            thaw_notify ();
        }

        /** Records widget-local pointer coordinates for wheel anchoring. */
        private void remember_pointer (double x, double y) {
            pointer_x = x;
            pointer_y = y;
        }

        /** Falls back to viewport-centered zoom when the pointer leaves. */
        private void forget_pointer () {
            pointer_x = -1;
            pointer_y = -1;
        }

        /** Applies wheel or touchpad zoom using the last local pointer position. */
        private bool on_scroll (double dx, double dy) {
            return scroll_at_pointer (dy, scroll.get_unit ());
        }

        /** Converts smooth surface-pixel deltas to wheel-equivalent zoom steps. */
        private bool scroll_at_pointer (double dy, Gdk.ScrollUnit unit) {
            if (info == null || disposed || dy == 0 || !(Math.fabs (dy) <= double.MAX)) {
                return false;
            }
            // Forty logical pixels of smooth scrolling equal one wheel detent.
            double units = unit == Gdk.ScrollUnit.SURFACE ? dy / 40.0 : dy;
            double step = Math.fmax (-8, Math.fmin (8, units));
            zoom_at (zoom * Math.pow (1.2, -step),
                pointer_x < 0 ? get_width () / 2.0 : pointer_x,
                pointer_y < 0 ? get_height () / 2.0 : pointer_y);
            return true;
        }

        /** Resets the incremental pinch baseline for a new gesture. */
        private void on_pinch_begin (Gdk.EventSequence? sequence) {
            pinch_scale = 1;
        }

        /** Applies the relative pinch scale around the gesture's current center. */
        private void on_pinch (double scale) {
            double x, y;
            if (pinch.get_bounding_box_center (out x, out y)) {
                apply_pinch_scale (scale, x, y);
            }
        }

        /** Applies cumulative gesture scale incrementally at a resolved widget-local center. */
        private void apply_pinch_scale (double scale, double x, double y) {
            if (scale > 0 && scale <= double.MAX) {
                zoom_at (zoom * (scale / pinch_scale), x, y);
                pinch_scale = scale;
            }
        }

        /** Starts a primary-button pan and allows keyboard navigation when focused. */
        private void on_drag_begin (double x, double y) {
            drag_x = 0;
            drag_y = 0;
            if (info != null) {
                grab_focus ();
            }
        }

        /** Uses incremental offsets so reversing at a pan limit responds immediately. */
        private void on_drag_update (double x, double y) {
            if (!pinch.is_active ()) {
                pan_by (x - drag_x, y - drag_y);
            }
            drag_x = x;
            drag_y = y;
        }

        /** Handles focused viewing shortcuts without taking modified host shortcuts. */
        private bool on_key_pressed (uint keyval, uint keycode, Gdk.ModifierType state) {
            if (info == null || (state & (Gdk.ModifierType.CONTROL_MASK |
                Gdk.ModifierType.ALT_MASK | Gdk.ModifierType.SUPER_MASK)) != 0) {
                return false;
            }
            // Let host navigation see arrow keys when the respective axis cannot pan.
            if ((keyval == Gdk.Key.Left || keyval == Gdk.Key.Right) &&
                (fit_mode || oriented_width () * zoom <= get_width ())) {
                return false;
            }
            if ((keyval == Gdk.Key.Up || keyval == Gdk.Key.Down) &&
                (fit_mode || oriented_height () * zoom <= get_height ())) {
                return false;
            }
            switch (keyval) {
                case Gdk.Key.plus:
                case Gdk.Key.equal:
                case Gdk.Key.KP_Add:
                    zoom_to (zoom * 1.2);
                    break;
                case Gdk.Key.minus:
                case Gdk.Key.KP_Subtract:
                    zoom_to (zoom / 1.2);
                    break;
                case Gdk.Key.@0:
                case Gdk.Key.KP_0:
                    fit_to_view ();
                    break;
                case Gdk.Key.@1:
                case Gdk.Key.KP_1:
                    zoom_to (1);
                    break;
                case Gdk.Key.r:
                    rotate (1);
                    break;
                case Gdk.Key.R:
                    rotate (-1);
                    break;
                case Gdk.Key.Left:
                    pan_by (32, 0);
                    break;
                case Gdk.Key.Right:
                    pan_by (-32, 0);
                    break;
                case Gdk.Key.Up:
                    pan_by (0, 32);
                    break;
                case Gdk.Key.Down:
                    pan_by (0, -32);
                    break;
                default:
                    return false;
            }
            return true;
        }

        /** Recomputes viewport geometry after a GTK logical allocation change. */
        public override void size_allocate (int width, int height, int baseline) {
            base.size_allocate (width, height, baseline);
            update_geometry ();
        }

        /** Requests a new sampling density when GTK changes the device scale. */
        private void on_scale_factor_changed (ParamSpec pspec) {
            schedule_vector_render ();
        }

        /** Stops pending or active SVG refresh without clearing the last good presentation. */
        private void cancel_vector_render () {
            vector_timer?.destroy ();
            vector_timer = null;
            var previous = vector_request;
            vector_request = null;
            previous?.cancel ();
        }

        /** Requests at most one debounced bounded vector raster for the latest view density. */
        private void schedule_vector_render () {
            if (vector_source == null || info == null || !get_mapped () || disposed ||
                get_width () <= 0 || get_height () <= 0) {
                return;
            }
            double density = zoom * get_scale_factor ();
            // Keep the same intrinsic aspect ratio and the existing worker limits.
            density = Math.fmin (density, (double) ImageLoader.MAX_DIMENSION /
                Math.fmax (info.width, info.height));
            density = Math.fmin (density, Math.sqrt ((double) ImageLoader.MAX_PIXELS /
                info.width / info.height));
            int width = (int) Math.fmax (1, Math.floor (info.width * density));
            int height = (int) Math.fmax (1, Math.floor (info.height * density));
            if (vector_request != null && width == vector_width && height == vector_height) {
                return;
            }
            cancel_vector_render ();
            if (texture != null && width == texture.get_width () &&
                height == texture.get_height ()) {
                return;
            }
            var request = new Cancellable ();
            vector_request = request;
            vector_width = width;
            vector_height = height;
            vector_timer = new TimeoutSource (120);
            vector_timer.set_callback (() => {
                vector_timer = null;
                if (vector_request == request && vector_source != null) {
                    render_vector_async.begin (vector_source, width, height, request);
                }
                return Source.REMOVE;
            });
            vector_timer.attach (MainContext.ref_thread_default ());
        }

        /** Replaces only the vector texture after a current, validated refresh succeeds. */
        private async void render_vector_async (Bytes source, int width, int height,
                                                Cancellable request) {
            var deadline = new TimeoutSource (REQUEST_TIMEOUT_MS);
            deadline.set_callback (() => {
                request.cancel ();
                return Source.REMOVE;
            });
            deadline.attach (MainContext.ref_thread_default ());
            try {
                var result = yield prepare_image_async (source, request, width, height);
                request.set_error_if_cancelled ();
                if (vector_request != request || disposed || info == null ||
                    result.info.format != info.format) {
                    return;
                }
                texture = result.texture;
                queue_draw ();
            } catch (Error error) {
                // Refresh is best effort; the original READY image remains visible.
            } finally {
                deadline.destroy ();
                if (vector_request == request) {
                    vector_request = null;
                }
            }
        }

        /** Releases every retained AVIF lookahead frame with its selection ownership. */
        private void discard_avif_lookahead () {
            avif_lookahead = {};
            avif_cursor = 0;
        }

        /** Invalidates prior selection intent and returns its replacement generation. */
        private uint64 cancel_selection () {
            // Capture ownership before canceling, which may invoke synchronous observers.
            var generation = ++selection_generation;
            discard_avif_lookahead ();
            animation_timer?.destroy ();
            animation_timer = null;
            var previous = sequence_request;
            sequence_request = null;
            sequence_automatic = false;
            previous?.cancel ();
            return generation;
        }

        /** Pauses timed playback while retaining the currently displayed frame. */
        public void pause () {
            discard_avif_lookahead ();
            animation_timer?.destroy ();
            animation_timer = null;
            if (sequence_automatic) {
                cancel_selection ();
            }
            playing = false;
        }

        /** Starts timed playback from the current frame, with a fresh repetition budget. */
        public void play () {
            if (disposed || detaching || info == null || !info.is_animated || playing) {
                return;
            }
            selection_generation++;
            completed_plays = 0;
            playing = true;
            schedule_animation ();
        }

        /** Schedules one next frame only while the current animation is visible. */
        private void schedule_animation () {
            if (!playing || info == null || !info.is_animated || sequence_source == null ||
                !get_mapped () || disposed || sequence_request != null || animation_timer != null) {
                return;
            }
            uint hold = uint.max (20, info.frame_duration_ms);
            int64 not_before = get_monotonic_time () + (int64) hold * TimeSpan.MILLISECOND;
            bool terminal = info.image_index + 1 == info.image_count && info.play_count != 0 &&
                completed_plays >= info.play_count - 1;
            uint delay = terminal ? hold : hold - uint.min (hold, ANIMATION_LEAD_MS);
            var timer = new TimeoutSource (delay);
            animation_timer = timer;
            timer.set_callback (() => {
                animation_timer = null;
                if (!playing || info == null || !get_mapped () || disposed || detaching ||
                    sequence_request != null) {
                    return Source.REMOVE;
                }
                int next = info.image_index + 1;
                if (next == info.image_count) {
                    if (info.play_count != 0 && completed_plays >= info.play_count - 1) {
                        discard_avif_lookahead ();
                        playing = false;
                        return Source.REMOVE;
                    }
                    next = 0;
                }
                select_presentation_async.begin (next, null, true, not_before, (obj, result) => {
                    try {
                        select_presentation_async.end (result);
                    } catch (Error error) {
                        // The request owner already paused on failure or was superseded.
                    }
                });
                return Source.REMOVE;
            });
            timer.attach (MainContext.ref_thread_default ());
        }

        /** Selects an independent image or animation frame and pauses automatic playback. */
        public extern async void select_image_async (int index, Cancellable? cancellable = null)
                                                     throws Error;

        /** Performs a selection for the explicit GTask that owns its final error. */
        internal async void select_image_request_async (int index, Task task) throws Error {
            var cancellable = task.get_cancellable ();
            if (disposed || detaching || info == null || index < 0 || index >= info.image_count) {
                throw new ImageError.INVALID_DATA ("Image index is outside the current collection");
            }
            if (cancellable != null) {
                cancellable.set_error_if_cancelled ();
            }
            var previous_info = info;
            var generation = cancel_selection ();
            if (generation != selection_generation || sequence_request != null) {
                throw new IOError.CANCELLED ("Image selection superseded");
            }
            playing = false;
            // A synchronous notification may have issued a newer selection, even a no-op.
            if (generation != selection_generation || info != previous_info ||
                sequence_request != null || playing || disposed || detaching) {
                throw new IOError.CANCELLED ("Image selection superseded");
            }
            if (cancellable != null) {
                cancellable.set_error_if_cancelled ();
            }
            if (index == previous_info.image_index) {
                return;
            }
            yield select_presentation_async (index, task, false);
        }

        /** Waits on the initiating context until a deadline or cancellation. */
        private static async void wait_until_async (int64 not_before, Cancellable request)
                                                         throws Error {
            request.set_error_if_cancelled ();
            int64 remaining = not_before - get_monotonic_time ();
            if (remaining <= 0) {
                return;
            }
            var timer = new TimeoutSource ((uint) ((remaining + 999) / 1000));
            timer.set_callback (() => {
                wait_until_async.callback ();
                return Source.REMOVE;
            });
            // Attach before exposing the source to cross-thread cancellation.
            // Only make the source ready; the coroutine resumes on its own context.
            timer.attach (MainContext.ref_thread_default ());
            ulong handler = request.connect ((source) => { timer.set_ready_time (0); });
            yield;
            if (handler != 0) {
                request.disconnect (handler);
            }
            timer.destroy ();
            request.set_error_if_cancelled ();
        }

        /** Acquires a process-wide slot only when actual capacity is available. */
        [CCode (cname = "image_preparation_try_acquire", cheader_filename = "preparation-admission.h")]
        private static extern bool try_acquire_preparation ();

        /** Registers the source and rechecks capacity under the native admission lock. */
        [CCode (cname = "image_preparation_watch", cheader_filename = "preparation-admission.h")]
        private static extern void watch_preparation (Source source);

        /** Unregisters before destroying the source, excluding concurrent wakeups. */
        [CCode (cname = "image_preparation_unwatch", cheader_filename = "preparation-admission.h")]
        private static extern void unwatch_preparation (Source source);

        /** Releases capacity only after the admitted pipeline has finished cleanup. */
        [CCode (cname = "image_preparation_release", cheader_filename = "preparation-admission.h")]
        private static extern void release_preparation ();

        /** Waits for capacity or cancellation without reserving a slot or polling. */
        private static async void wait_for_preparation_async (Cancellable request) throws Error {
            request.set_error_if_cancelled ();
            var wakeup = new TimeoutSource (0);
            wakeup.set_ready_time (-1);
            wakeup.set_callback (() => {
                wait_for_preparation_async.callback ();
                return Source.REMOVE;
            });
            // Release and cancellation may race with registration, but not attachment.
            wakeup.attach (MainContext.ref_thread_default ());
            ulong handler = request.connect ((source) => { wakeup.set_ready_time (0); });
            watch_preparation (wakeup);
            yield;
            unwatch_preparation (wakeup);
            if (handler != 0) {
                request.disconnect (handler);
            }
            wakeup.destroy ();
            request.set_error_if_cancelled ();
        }

        /** Decodes one presentation and atomically replaces the ready texture on success. */
        private async void select_presentation_async (int index, Task? task,
                                                       bool automatic, int64 not_before = 0)
                                                       throws Error {
            if (sequence_source == null || info == null || disposed || detaching ||
                sequence_request != null) {
                throw new IOError.CANCELLED ("Image collection no longer available");
            }
            var source = sequence_source;
            var previous_info = info;
            var request = new Cancellable ();
            sequence_request = request;
            sequence_automatic = automatic;
            // Match the load path: the first caller cancellation or deadline wins.
            int cancellation_reason = 0;
            var caller = task != null ? task.get_cancellable () : null;
            ulong handler = 0;
            if (caller != null) {
                handler = caller.connect ((source) => {
                    AtomicInt.compare_and_exchange (ref cancellation_reason, 0, 1);
                    request.cancel ();
                });
            }
            var deadline = new TimeoutSource (REQUEST_TIMEOUT_MS);
            deadline.set_callback (() => {
                if (sequence_request == request && !request.is_cancelled () &&
                    AtomicInt.compare_and_exchange (ref cancellation_reason, 0, 2)) {
                    request.cancel ();
                }
                return Source.REMOVE;
            });
            deadline.attach (MainContext.ref_thread_default ());
            try {
                // The initial load validated the complete sequence. The same immutable
                // retained Bytes is used for every selection until replacement or clear.
                int validated_count = (previous_info.format == ImageFormat.JXL ||
                    previous_info.format == ImageFormat.GIF) &&
                    previous_info.is_animated ? previous_info.image_count : 0;
                DecodedImage? cached = null;
                int avif_frames = 1;
                if (automatic && previous_info.format == ImageFormat.AVIF) {
                    if (avif_cursor < avif_lookahead.length &&
                        avif_lookahead[avif_cursor].info.image_index == index) {
                        cached = avif_lookahead[avif_cursor++];
                        if (avif_cursor == avif_lookahead.length) {
                            discard_avif_lookahead ();
                        }
                    } else {
                        discard_avif_lookahead ();
                        if (!avif_batch_disabled && !previous_info.is_hdr &&
                            !previous_info.has_alpha && previous_info.bit_depth == 8 &&
                            (uint64) previous_info.width * previous_info.height * 4 *
                            ImageLoader.MAX_AVIF_BATCH_FRAMES <= ImageLoader.MAX_AVIF_BATCH_BYTES) {
                            avif_frames = int.min (ImageLoader.MAX_AVIF_BATCH_FRAMES,
                                previous_info.image_count - index);
                        }
                    }
                }
                PreparedImage result;
                try {
                    result = yield prepare_image_async (source, request, 0, 0, index,
                        null, null, validated_count, previous_info.format, cached, avif_frames);
                } catch (ImageError.UNSUPPORTED error) {
                    if (avif_frames == 1) {
                        throw error;
                    }
                    // Range ineligibility does not reject an otherwise valid current frame.
                    request.set_error_if_cancelled ();
                    if (sequence_request != request) {
                        throw new IOError.CANCELLED ("Image selection superseded");
                    }
                    avif_batch_disabled = true;
                    result = yield prepare_image_async (source, request, 0, 0, index,
                        null, null, validated_count, previous_info.format);
                }
                request.set_error_if_cancelled ();
                bool netpbm = previous_info.format >= ImageFormat.PBM &&
                    previous_info.format <= ImageFormat.PAM && result.info.format >= ImageFormat.PBM &&
                    result.info.format <= ImageFormat.PAM;
                if ((!netpbm && result.info.format != previous_info.format) ||
                    result.info.image_count != previous_info.image_count ||
                    result.info.is_animated != previous_info.is_animated ||
                    result.info.play_count != previous_info.play_count) {
                    throw new ImageError.INVALID_DATA ("Inconsistent image collection metadata");
                }
                request.set_error_if_cancelled ();
                // The decode deadline covers actual preparation, not the intentional hold.
                deadline.destroy ();
                if (automatic) {
                    yield wait_until_async (not_before, request);
                }
                request.set_error_if_cancelled ();
                if (sequence_request != request || disposed || info != previous_info) {
                    throw new IOError.CANCELLED ("Image selection superseded");
                }
                if (result.following.length > 0) {
                    avif_lookahead = result.following;
                    avif_cursor = 0;
                }
                sequence_request = null;
                sequence_automatic = false;
                freeze_notify ();
                // Count only a successfully displayed wrap, not an attempted decode.
                if (automatic && index == 0 && previous_info.play_count != 0) {
                    completed_plays++;
                }
                texture = result.texture;
                sdr_texture = result.fallback;
                info = result.info;
                // Frame content changes do not invalidate an unchanged natural size.
                if (previous_info.width != result.info.width ||
                    previous_info.height != result.info.height) {
                    queue_resize ();
                }
                update_geometry ();
                thaw_notify ();
                schedule_animation ();
            } catch (Error error) {
                // Snapshot the cause before changing playing (notifications may reenter).
                int reason = AtomicInt.get (ref cancellation_reason);
                bool canceled = reason == 1 || request.is_cancelled ();
                if (sequence_request == request) {
                    discard_avif_lookahead ();
                    sequence_request = null;
                    sequence_automatic = false;
                    if (playing) {
                        playing = false;
                    }
                }
                if (reason == 2) {
                    throw new ImageError.TIMED_OUT ("Image selection exceeded its deadline");
                }
                if (canceled) {
                    throw new IOError.CANCELLED ("Image selection canceled");
                }
                throw error;
            } finally {
                deadline.destroy ();
                if (caller != null && handler != 0) {
                    caller.disconnect (handler);
                }
            }
        }

        /** Loads a GIO file; opens and closes its stream without blocking GTK. */
        public extern async void load_async (File file, Cancellable? cancellable = null)
                                             throws Error;

        /** Loads from the stream's current position; the caller retains stream ownership. */
        public extern async void load_stream_async (InputStream stream,
                                                    Cancellable? cancellable = null) throws Error;

        /** Loads immutable encoded bytes without requiring a filename. */
        public extern async void load_bytes_async (Bytes bytes,
                                                   Cancellable? cancellable = null) throws Error;

        /** Cancels the active request and clears metadata and pixels synchronously. */
        public void clear () {
            if (disposed) {
                return;
            }
            var previous = active_request;
            active_request = null;
            previous?.cancel ();
            publish (LoadState.EMPTY, null, null);
        }

        /** Atomically updates the observable state before emitting property notifications. */
        private void publish (LoadState state, ImageInfo? image_info, Gdk.Texture? image_texture,
                              Gdk.Texture? fallback = null, Bytes? encoded_source = null) {
            freeze_notify ();
            cancel_vector_render ();
            cancel_selection ();
            bool vector = image_info != null && (image_info.format == ImageFormat.SVG ||
                image_info.format == ImageFormat.SVGZ);
            vector_source = vector ? encoded_source : null;
            sequence_source = image_info != null && image_info.image_count > 1 ?
                encoded_source : null;
            avif_batch_disabled = false;
            completed_plays = 0;
            playing = image_info != null && image_info.is_animated;
            fit_mode = true;
            rotation = 0;
            flipped_horizontal = false;
            flipped_vertical = false;
            pan_x = 0;
            pan_y = 0;
            texture = image_texture;
            sdr_texture = fallback;
            info = image_info;
            load_state = state;
            queue_resize ();
            update_geometry ();
            thaw_notify ();
            schedule_animation ();
        }

        /** Cancels superseded work and commits only the still-current request. */
        internal async void load_source_async (File? file, InputStream? stream, Bytes? bytes,
                                               Task task) throws Error {
            var caller = task.get_cancellable ();
            if (disposed || detaching) {
                throw new IOError.CLOSED ("ImageView is disposed or detaching");
            }
            var previous = active_request;
            var request = new Cancellable ();
            active_request = request;
            previous?.cancel ();
            // The caller may cancel from another thread. Record the first cause
            // atomically before forwarding cancellation to the private token.
            // 0: no cause, 1: caller cancellation, 2: deadline.
            int cancellation_reason = 0;
            ulong handler = 0;
            if (caller != null) {
                handler = caller.connect ((source) => {
                    AtomicInt.compare_and_exchange (ref cancellation_reason, 0, 1);
                    request.cancel ();
                });
            }
            var deadline = new TimeoutSource (REQUEST_TIMEOUT_MS);
            deadline.set_callback (() => {
                if (active_request == request && !request.is_cancelled () &&
                    AtomicInt.compare_and_exchange (ref cancellation_reason, 0, 2)) {
                    request.cancel ();
                }
                return Source.REMOVE;
            });
            deadline.attach (MainContext.ref_thread_default ());
            publish (LoadState.LOADING, null, null);
            try {
                request.set_error_if_cancelled ();
                var result = yield prepare_image_async (bytes, request, 0, 0, -1, file, stream);
                request.set_error_if_cancelled ();
                if (active_request != request || disposed) {
                    throw new IOError.CANCELLED ("Image request superseded");
                }
                active_request = null;
                publish (LoadState.READY, result.info, result.texture, result.fallback,
                         result.encoded_source);
            } catch (Error error) {
                // Freeze the cause before publishing state (notifications may reenter).
                int reason = AtomicInt.get (ref cancellation_reason);
                bool timed_out = reason == 2;
                bool cancelled = reason == 1 || request.is_cancelled ();
                if (active_request == request) {
                    active_request = null;
                    publish (cancelled && !timed_out ? LoadState.EMPTY :
                             LoadState.FAILED, null, null);
                }
                if (timed_out) {
                    throw new ImageError.TIMED_OUT ("Image request exceeded its deadline");
                }
                if (cancelled) {
                    throw new IOError.CANCELLED ("Image request cancelled");
                }
                throw error;
            } finally {
                deadline.destroy ();
                if (caller != null && handler != 0) {
                    caller.disconnect (handler);
                }
            }
        }

        /** Completed texture preparation, published atomically by the caller. */
        private struct PreparedImage {
            /** Validated metadata for the selected image. */
            public ImageInfo info;
            /** Native texture retaining the source presentation precision. */
            public Gdk.Texture texture;
            /** Tone-mapped texture for an SDR destination, when needed. */
            public Gdk.Texture? fallback;
            /** Encoded input retained only for initial vector or collection presentations. */
            public Bytes? encoded_source;
            /** Bounded AVIF outputs kept as pixels until their automatic selection. */
            public DecodedImage[] following;
        }

        /** Shares admission, input acquisition, decoding and fallback across presentation paths. */
        private static async PreparedImage prepare_image_async (Bytes? source, Cancellable request,
            int render_width = 0, int render_height = 0, int image_index = -1,
            File? file = null, InputStream? stream = null,
            int validated_count = 0, ImageFormat validated_format = ImageFormat.JXL,
            DecodedImage? cached = null, int avif_frames = 1) throws Error {
            // Take ownership in the same coroutine that releases the slot.
            // A cancellable async handoff can discard a successful admission.
            while (true) {
                request.set_error_if_cancelled ();
                if (try_acquire_preparation ()) {
                    break;
                }
                yield wait_for_preparation_async (request);
            }
            try {
                // Acquire only after admission so queued file/stream requests cannot
                // accumulate their own full encoded buffers.
#if IMAGEVIEW_MEMORY_PROFILE
                if (render_width == 0 && image_index == -1) {
                    memory_profile_stage ("input-admitted", 0);
                }
#endif
                Bytes? encoded = source;
                FileInputStream? owned_stream = null;
                try {
                    request.set_error_if_cancelled ();
                    if (file != null) {
                        owned_stream = yield file.read_async (Priority.DEFAULT, request);
                        stream = owned_stream;
                    }
                    if (stream != null) {
                        encoded = yield ImageLoader.read_limited (stream, ImageLoader.MAX_INPUT,
                            request);
                    }
                } finally {
                    if (owned_stream != null) {
                        owned_stream.close_async.begin (Priority.DEFAULT, null);
                    }
                }
                if (encoded == null) {
                    throw new ImageError.INVALID_DATA ("No image input supplied");
                }
#if IMAGEVIEW_MEMORY_PROFILE
                if (render_width == 0 && image_index == -1) {
                    memory_profile_stage ("encoded-ready", encoded.get_size ());
                }
#endif
                DecodedImage result;
                if (cached != null) {
                    result = cached;
                } else {
                    result = yield ImageLoader.decode_async (encoded, request, render_width,
                        render_height, image_index, validated_count, validated_format, avif_frames);
                }
                // A still raster no longer needs its acquired encoded bytes during
                // potentially large texture and fallback allocations.
                Bytes? retained_source = null;
                if (render_width == 0 && image_index == -1 &&
                    (result.info.format == ImageFormat.SVG ||
                     result.info.format == ImageFormat.SVGZ || result.info.image_count > 1)) {
                    retained_source = encoded;
                }
                encoded = null;
#if IMAGEVIEW_MEMORY_PROFILE
                if (render_width == 0 && image_index == -1) {
                    memory_profile_stage ("input-released",
                        retained_source != null ? retained_source.get_size () : 0);
                }
#endif
                request.set_error_if_cancelled ();
                if (render_width > 0 && (result.info.is_hdr ||
                    (result.info.format != ImageFormat.SVG && result.info.format != ImageFormat.SVGZ) ||
                    result.info.width != render_width || result.info.height != render_height)) {
                    throw new ImageError.INVALID_DATA ("Invalid vector refresh response");
                }
                var image_texture = create_texture (result);
#if IMAGEVIEW_MEMORY_PROFILE
                memory_profile_stage ("native-ready", result.pixels.get_size ());
#endif
                Gdk.Texture? sdr = null;
                if (result.info.is_hdr) {
                    size_t stride = (size_t) result.info.width * (result.storage_depth / 8 * 4);
                    try {
                        sdr = yield create_sdr_texture_async (image_texture, result.pixels,
                            stride, result.peak_nits, request);
                    } catch (Error error) {
                        request.set_error_if_cancelled ();
                        throw new ImageError.RESOURCE_LIMIT ("Cannot create SDR presentation");
                    }
                }
                request.set_error_if_cancelled ();
                return {result.info, image_texture, sdr, retained_source, result.following};
            } finally {
#if IMAGEVIEW_MEMORY_PROFILE
                if (render_width == 0 && image_index == -1) {
                    memory_profile_stage ("preparation-released", 0);
                }
#endif
                release_preparation ();
            }
        }

        /** Creates a native GDK texture without quantizing or mislabeling HDR samples. */
        private static Gdk.Texture create_texture (DecodedImage result) throws Error {
            var memory_format = result.storage_depth == 32 ? Gdk.MemoryFormat.R32G32B32A32_FLOAT :
                result.storage_depth == 16 ? Gdk.MemoryFormat.R16G16B16A16 :
                Gdk.MemoryFormat.R8G8B8A8;
            size_t stride = (size_t) result.info.width * (result.storage_depth / 8 * 4);
            if (result.primaries == 1 && result.transfer == 13) {
                return new Gdk.MemoryTexture (result.info.width, result.info.height,
                    memory_format, result.pixels, stride);
            }
            return new_color_texture (result.info.width, result.info.height, memory_format,
                                      result.pixels, stride, result.primaries, result.transfer);
        }

        /** Bridges the small GDK color builder API absent from baseline Vala bindings. */
        [CCode (cname = "image_texture_new_with_color", cheader_filename = "texture-color.h")]
        private static extern Gdk.Texture new_color_texture (int width, int height,
            Gdk.MemoryFormat format, Bytes bytes, size_t stride, uint primaries,
            uint transfer) throws Error;

        /** Tracks the preferred native surface description while mapped. */
        [CCode (cname = "image_view_track_output", cheader_filename = "texture-color.h")]
        private static extern void track_output (Gtk.Widget widget, bool mapped);

        /** Selects HDR only when the compositor supplies positive surface feedback. */
        [CCode (cname = "image_view_prefers_hdr", cheader_filename = "texture-color.h")]
        private static extern bool prefers_hdr (Gtk.Widget widget);

        /** Starts asynchronous output feedback on mapping. */
        public override void map () {
            base.map ();
            track_output (this, true);
            update_geometry ();
            schedule_animation ();
        }

        /** Stops output feedback before the native surface can be detached. */
        public override void unmap () {
            cancel_vector_render ();
            cancel_selection ();
            track_output (this, false);
            base.unmap ();
        }

        /** Produces an SDR fallback using GTK color conversion and a highlight shoulder. */
        [CCode (cname = "image_texture_sdr_fallback_async",
                finish_name = "image_texture_sdr_fallback_finish", cheader_filename = "texture-color.h")]
        private static extern async Gdk.Texture create_sdr_texture_async (Gdk.Texture texture,
            Bytes pixels, size_t stride, double peak_nits, Cancellable request) throws Error;

        /** Supplies a resolved scroll unit without synthesizing a hardware event. */
#if IMAGEVIEW_TEST
        internal bool scroll_for_test (double delta, Gdk.ScrollUnit unit) {
            return scroll_at_pointer (delta, unit);
        }

        /** Resets the pinch baseline without requiring a physical touchscreen. */
        internal void begin_pinch_for_test () {
            on_pinch_begin (null);
        }

        /** Exercises the production pinch math with a resolved gesture center. */
        internal void pinch_for_test (double scale, double x, double y) {
            apply_pinch_scale (scale, x, y);
        }

        /** Observes the complete lifetime of a pending or running vector refresh. */
        internal bool vector_pending_for_test () {
            return vector_request != null;
        }

        /** Observes a pending indexed request in the non-installed integration tests. */
        internal Cancellable? running_selection_for_test () {
            return sequence_request;
        }

        /** Counts unread bounded AVIF lookahead frames in the non-installed test build. */
        internal int avif_lookahead_for_test () {
            return avif_lookahead.length - avif_cursor;
        }

        /** Distinguishes a pending automatic advance from a competing manual selection. */
        internal bool automatic_selection_for_test () {
            return sequence_request != null && sequence_automatic;
        }

        /** Supplies the current source or refreshed vector texture to non-installed tests. */
        internal Gdk.Texture? source_texture_for_test () {
            return texture;
        }
        /** Observes an already started vector request only in the non-installed test build. */
        internal Cancellable? running_vector_request_for_test () {
            return vector_timer == null ? vector_request : null;
        }

        /** Exercises the same fallback task and cancellation in the non-installed test build. */
        internal static async Gdk.Texture prepare_fallback_for_test (Gdk.Texture source,
            Bytes pixels, size_t stride, Cancellable request) throws Error {
            return yield create_sdr_texture_async (source, pixels, stride, 0, request);
        }

        /** Reads the private native admission count for the test build. */
        [CCode (cname = "image_preparation_active_count", cheader_filename = "preparation-admission.h")]
        private static extern int preparation_active_count ();

        /** Observes admitted work without retaining any additional request objects. */
        internal static int active_preparations_for_test () {
            return preparation_active_count ();
        }

        /** Overrides only the test build's destination decision, never the installed library. */
        private int test_destination = -1;

        /** Simulates a destination change to exercise the actual snapshot selection. */
        internal void select_destination_for_test (int destination) {
            test_destination = destination;
            queue_draw ();
        }
        /** Cancels pending work when detached from a root; ready pixels survive reparenting. */
#endif
        public override void unroot () {
            detaching = true;
            cancel_selection ();
            if (active_request != null) {
                clear ();
            }
            base.unroot ();
            detaching = false;
        }

        /** Releases resources and prevents a late result from committing after disposal. */
        public override void dispose () {
            if (!disposed) {
                disposed = true;
                freeze_notify ();
                cancel_vector_render ();
                vector_source = null;
                cancel_selection ();
                sequence_source = null;
                playing = false;
                track_output (this, false);
                var previous = active_request;
                active_request = null;
                previous?.cancel ();
                texture = null;
                sdr_texture = null;
                info = null;
                load_state = LoadState.EMPTY;
                fit_mode = true;
                zoom = 1;
                rotation = 0;
                flipped_horizontal = false;
                flipped_vertical = false;
                pan_x = 0;
                pan_y = 0;
                thaw_notify ();
            }
            base.dispose ();
        }

        /** Supplies the image's natural size without imposing a minimum on the host layout. */
        public override void measure (Gtk.Orientation orientation, int for_size,
                                      out int minimum, out int natural,
                                      out int minimum_baseline, out int natural_baseline) {
            minimum = 0;
            natural = 0;
            minimum_baseline = -1;
            natural_baseline = -1;
            natural = orientation == Gtk.Orientation.HORIZONTAL ? oriented_width () :
                oriented_height ();
        }

        /** Draws the transformed image with viewport clipping only where necessary. */
        public override void snapshot (Gtk.Snapshot snapshot) {
            if (texture == null || info == null || get_width () <= 0 || get_height () <= 0) {
                return;
            }
            bool hdr_destination = prefers_hdr (this);
#if IMAGEVIEW_TEST
            if (test_destination >= 0) {
                hdr_destination = test_destination != 0;
            }
#endif
            Gdk.Texture? displayed = info.is_hdr && !hdr_destination ? sdr_texture : texture;
            if (displayed == null) {
                return;
            }
            float width = (float) (info.width * zoom);
            float height = (float) (info.height * zoom);
            float center_x = (float) (get_width () / 2.0 + pan_x);
            float center_y = (float) (get_height () / 2.0 + pan_y);
            bool clipped = oriented_width () * zoom > get_width () + 0.001 ||
                oriented_height () * zoom > get_height () + 0.001;
            Graphene.Rect bounds = Graphene.Rect ();
            if (clipped) {
                bounds.init (0, 0, get_width (), get_height ());
                snapshot.push_clip (bounds);
            }
            if (rotation == 0 && !flipped_horizontal && !flipped_vertical) {
                bounds.init (center_x - width / 2, center_y - height / 2, width, height);
                snapshot.append_texture (displayed, bounds);
            } else {
                snapshot.save ();
                Graphene.Point center = Graphene.Point ();
                center.init (center_x, center_y);
                snapshot.translate (center);
                if (flipped_horizontal || flipped_vertical) {
                    snapshot.scale (flipped_horizontal ? -1.0f : 1.0f,
                                    flipped_vertical ? -1.0f : 1.0f);
                }
                snapshot.rotate ((float) rotation);
                bounds.init (-width / 2, -height / 2, width, height);
                snapshot.append_texture (displayed, bounds);
                snapshot.restore ();
            }
            if (clipped) {
                snapshot.pop ();
            }
        }
    }
}
