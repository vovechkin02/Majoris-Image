[CCode (gir_namespace = "ImageKitGtk", gir_version = "2.0")]
namespace ImageKit {
    /** Optional visual crop grid; guides never change output pixels. */
    public enum CropGuide {
        /** A three-by-three grid. */
        THIRDS,
        /** A four-by-four grid. */
        QUARTERS,
        /** Golden-ratio guide positions. */
        GOLDEN_RATIO,
        /** Horizontal and vertical center lines. */
        CENTER
    }

    /**
     * Interactive, non-destructive crop surface using an ImageView for image presentation.
     * All selections are whole-pixel edges of the EXIF-oriented original image. Use on the
     * GTK main context. The host owns save dialogs, commit handling, and the original document.
     */
    [CCode (cname = "ImageKitCropView")]
    public sealed class ImageCropView : Gtk.Widget {
        private const double HANDLE_SIZE = 8;
        private const double HANDLE_HIT_RADIUS = 12;
        private const double TOUCH_HIT_RADIUS = 24;
        private const double TOUCH_HANDLE_SIZE = 16;
        private const double BORDER_WIDTH = 1;

        /** Notifies the host when the crop rectangle or edit orientation changes. */
        public signal void crop_changed ();
        /** Requests that the host commit the current recipe (Enter). */
        public signal void apply_requested ();
        /** Requests that the host leave the crop workflow without saving (Escape). */
        public signal void cancel_requested ();

        /** Owned presentation widget; load a source and control zoom or pan through this view. */
        public ImageView image_view { get; private set; }
        /** Whether there is a valid crop rectangle for the current image. */
        public bool has_selection { get; private set; }
        /** Zero selects free cropping; otherwise this is the output width-to-height ratio. */
        public double aspect_ratio { get; private set; }
        /** Whether the selected composition guides appear inside the output rectangle. */
        public bool show_guides { get; set; default = true; }
        /** Composition guides: thirds, quarters, golden-ratio, or center. */
        public string guide_mode {
            get;
            [CCode (cname = "image_kit_image_crop_view_set_guide_mode_property")]
            private set;
            default = "thirds";
        }
        /** Strongly typed composition guide; visibility is controlled by show_guides. */
        public CropGuide crop_guide {
            get {
                return selected_guide;
            }
        }
        /** Automatically trim empty rotation corners while retaining the selected ratio. */
        public bool auto_trim {
            get;
            [CCode (cname = "image_kit_image_crop_view_set_auto_trim_property")]
            private set;
        }
        /** Route touch to viewer pan/pinch rather than crop handles when enabled. */
        public bool touch_navigation { get; set; }
        /** Post-crop straightening angle in degrees, applied by the render/export recipe. */
        public double straighten_angle { get; private set; }

        /** Whether a validated media preview is being prepared. */
        public bool loading_media { get; private set; }
        private MediaFrame? media_frame;
        private MediaFrameSource? media_source;
        private uint media_generation;
        private uint media_revision;
        private Cancellable? media_work;

        private CropGuide selected_guide = CropGuide.THIRDS;
        private ImageDocument? observed_document;
        private CropRegion selection;
        private CropRegion drag_start;
        private int source_width;
        private int source_height;
        private int previous_turns;
        private bool previous_flip_x;
        private bool previous_flip_y;
        private bool dragging;
        private bool new_selection;
        private int horizontal_handle;
        private int vertical_handle;
        // Gesture offsets are measured against the viewport at drag begin.
        private double drag_scale;
        private double anchor_x;
        private double anchor_y;
        private double pan_offset_x;
        private double pan_offset_y;
        // GTK owns the controller; the borrowed reference avoids a closure cycle.
        private unowned Gtk.GestureDrag crop_drag;
        private ulong transform_handler;
        private ulong state_handler;
        private ulong document_handler;
        private ulong presentation_handler;
        private ulong sampling_handler;
        private ulong tile_handler;
        private bool touch_input;
        private uint observed_generation;
        private bool disposed;

        /** Declares the accessible role shared by all crop surfaces. */
        static construct {
            set_accessible_role (Gtk.AccessibleRole.GROUP);
        }

        /** Registers the crop surface for GtkBuilder and introspection consumers. */
        public static void register_type () {
            typeof (ImageCropView).ensure ();
        }

        /** Creates the owned viewer and installs crop-specific input controllers. */
        construct {
            hexpand = true;
            vexpand = true;
            focusable = true;
            overflow = Gtk.Overflow.HIDDEN;
            set_layout_manager (new Gtk.BinLayout ());
            image_view = new ImageView ();
            image_view.focusable = false;
            image_view.set_parent (this);
            transform_handler = image_view.transformed.connect (sync_geometry);
            state_handler = image_view.notify["state"].connect (sync_geometry);
            document_handler = image_view.notify["selected-document"].connect (sync_geometry);
            presentation_handler = image_view.notify["presentation-diagnostic"].connect (
                () => queue_draw ());
            sampling_handler = image_view.notify["nearest-neighbor"].connect (() => queue_draw ());
            tile_handler = image_view.crop_pixels_changed.connect (() => queue_draw ());
            notify["show-guides"].connect (() => queue_draw ());
            notify["touch-navigation"].connect (() => {
                dragging = false;
                crop_drag.reset ();
                queue_draw ();
            });
            notify["has-focus"].connect (() => queue_draw ());
            unmap.connect (cancel_media_load);
            update_property (Gtk.AccessibleProperty.LABEL, _("Crop image"), -1);
            update_property (Gtk.AccessibleProperty.DESCRIPTION,
                _("No image available for cropping"), -1);

            var drag = new Gtk.GestureDrag ();
            crop_drag = drag;
            drag.button = 1;
            drag.propagation_phase = Gtk.PropagationPhase.CAPTURE;
            drag.drag_begin.connect (begin_drag);
            drag.drag_update.connect (update_drag);
            drag.drag_end.connect (end_drag);
            drag.cancel.connect (() => dragging = false);
            add_controller (drag);

            var pan = new Gtk.GestureDrag ();
            pan.button = 2;
            pan.propagation_phase = Gtk.PropagationPhase.CAPTURE;
            pan.drag_begin.connect (() => {
                pan_offset_x = pan_offset_y = 0;
                grab_focus ();
            });
            pan.drag_update.connect ((dx, dy) => {
                if (image_view.allow_pan) {
                    image_view.pan_by (dx - pan_offset_x, dy - pan_offset_y);
                }
                pan_offset_x = dx;
                pan_offset_y = dy;
            });
            add_controller (pan);

            var keys = new Gtk.EventControllerKey ();
            keys.propagation_phase = Gtk.PropagationPhase.CAPTURE;
            keys.key_pressed.connect ((key, code, modifiers) => handle_key (key, modifiers));
            add_controller (keys);
        }

        /** Returns original-image pixel edges; false indicates no available selection. */
        public bool get_crop (out int x, out int y, out int width, out int height) {
            x = selection.x;
            y = selection.y;
            width = selection.width;
            height = selection.height;
            return has_selection;
        }

        /** Sets exact original-image pixel edges, rejecting invalid or unavailable geometry. */
        public void set_crop (int x, int y, int width, int height) throws Error {
            var requested = CropRegion (x, y, width, height);
            if (!has_selection || image_view.state != ViewState.READY ||
                !requested.valid (source_width, source_height)) {
                throw new IOError.INVALID_ARGUMENT ("Crop must be inside the original image");
            }
            if (aspect_ratio != 0) {
                var oriented = orient (requested);
                if (!oriented.fit (aspect_ratio).equals (oriented)) {
                    throw new IOError.INVALID_ARGUMENT ("Crop does not match the selected ratio");
                }
            }
            require_trim_geometry (requested, straighten_angle, auto_trim);
            dragging = false;
            image_view.pause ();
            publish_crop (requested);
        }

        /** Returns the selected original-image rectangle or fails if no image is ready. */
        public PixelRegion get_region () throws Error {
            if (!has_selection) {
                throw new IOError.INVALID_ARGUMENT ("No image is available for cropping");
            }
            return PixelRegion (selection.x, selection.y, selection.width, selection.height);
        }

        /** Sets a typed original-image rectangle using the existing crop validation. */
        public void set_region (PixelRegion region) throws Error {
            set_crop (region.x, region.y, region.width, region.height);
        }

        /** Changes the output aspect ratio and fits the current selection within its old bounds. */
        public void constrain_ratio (double ratio) throws Error {
            if (!ratio.is_finite () || ratio < 0 || (ratio != 0 &&
                (ratio < 1.0 / int.MAX || ratio > int.MAX))) {
                throw new IOError.INVALID_ARGUMENT ("Invalid crop aspect ratio");
            }
            if (has_selection) {
                require_trim_geometry (unorient (orient (selection).fit (ratio)),
                    straighten_angle, auto_trim);
            }
            dragging = false;
            aspect_ratio = ratio;
            if (has_selection) {
                publish_crop (unorient (orient (selection).fit (aspect_ratio)));
            }
        }

        /** Constrains the crop to the original image's currently displayed aspect ratio. */
        public void constrain_original_ratio () throws Error {
            if (!has_selection) {
                throw new IOError.INVALID_ARGUMENT ("No image is available for cropping");
            }
            var full = orient (CropRegion (0, 0, source_width, source_height));
            constrain_ratio ((double) full.width / full.height);
        }

        /** Selects the largest crop matching the original image or the active aspect ratio. */
        public void reset_crop () {
            if (has_selection) {
                dragging = false;
                var full = CropRegion (0, 0, source_width, source_height);
                publish_crop (unorient (orient (full).fit (aspect_ratio)));
            }
        }

        /** Sets a live straightening angle without modifying the source. */
        public void set_straightening (double angle) throws Error {
            if (!angle.is_finite () || angle < -45 || angle > 45) {
                throw new IOError.INVALID_ARGUMENT ("Straightening must be between -45 and 45");
            }
            // Avoid numerical noise that cannot produce a meaningful visual change.
            if (Math.fabs (angle) < 0.000001) {
                angle = 0;
            }
            if (has_selection) {
                require_trim_geometry (selection, angle, auto_trim);
            }
            if (straighten_angle != angle) {
                dragging = false;
                image_view.pause ();
                straighten_angle = angle;
                notify_crop ();
            }
        }

        /** Enables safe centered trimming after straightening without changing source edges. */
        public void set_auto_trim (bool enabled) throws Error {
            if (has_selection) {
                require_trim_geometry (selection, straighten_angle, enabled);
            }
            if (auto_trim != enabled) {
                dragging = false;
                auto_trim = enabled;
                notify_crop ();
            }
        }

        /** Selects a supported composition grid without string-based configuration. */
        public void set_guide (CropGuide guide) throws Error {
            string token;
            switch (guide) {
                case CropGuide.THIRDS:
                    token = "thirds";
                    break;
                case CropGuide.QUARTERS:
                    token = "quarters";
                    break;
                case CropGuide.GOLDEN_RATIO:
                    token = "golden-ratio";
                    break;
                case CropGuide.CENTER:
                    token = "center";
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Unknown crop guide mode");
            }
            if (selected_guide != guide) {
                freeze_notify ();
                selected_guide = guide;
                guide_mode = token;
                notify_property ("crop-guide");
                thaw_notify ();
                queue_draw ();
            }
        }

        /** Translates the legacy guide token at the ABI boundary. */
        public void set_guide_mode (string mode) throws Error {
            switch (mode) {
                case "thirds":
                    set_guide (CropGuide.THIRDS);
                    break;
                case "quarters":
                    set_guide (CropGuide.QUARTERS);
                    break;
                case "golden-ratio":
                    set_guide (CropGuide.GOLDEN_RATIO);
                    break;
                case "center":
                    set_guide (CropGuide.CENTER);
                    break;
                default:
                    throw new IOError.INVALID_ARGUMENT ("Unknown crop guide mode");
            }
        }

        /** Rejects rectangles too small to trim safely at the current angle. */
        private void require_trim_geometry (CropRegion region, double angle, bool enabled)
                                            throws Error {
            if (!enabled) {
                return;
            }
            var oriented = orient (region);
            int width, height;
            RenderOptions.straightened_size (oriented.width, oriented.height, angle,
                out width, out height);
        }

        /** Returns exact final dimensions when auto-trim is active, or no rotation is applied. */
        public bool get_output_size (out int width, out int height) throws Error {
            width = height = 0;
            if (!has_selection || (!auto_trim && straighten_angle != 0)) {
                return false;
            }
            var region = orient (selection);
            RenderOptions.straightened_size (region.width, region.height, straighten_angle,
                out width, out height);
            return true;
        }

        /** Loads a decoded frame for non-destructive cropping in original pixel coordinates. */
        public async void load_media_frame (MediaFrame frame, int preview_edge = 4096,
                                             Cancellable? cancel = null) throws Error {
            yield load_media (frame, null, preview_edge, cancel);
        }

        /** Loads a file-backed frame while retaining original dimensions and source ownership. */
        public async void load_media_source (MediaFrameSource source, int preview_edge = 4096,
                                              Cancellable? cancel = null) throws Error {
            yield load_media (null, source, preview_edge, cancel);
        }

        /** Cancels the pending media preview without clearing an already displayed image. */
        public void cancel_media_load () {
            media_work?.cancel ();
        }

        /** Prepares validated presentation pixels before atomically changing the edit source. */
        private async void load_media (MediaFrame? frame, MediaFrameSource? source,
            int edge, Cancellable? cancel) throws Error {
            if (disposed) {
                throw new IOError.CLOSED ("Crop surface is disposed");
            }
            if (edge < 1 || edge > 4096 || ((frame != null) == (source != null))) {
                throw new IOError.INVALID_ARGUMENT ("Invalid media crop input");
            }
            cancel?.set_error_if_cancelled ();
            media_work?.cancel ();
            var revision = ++media_revision;
            var generation = image_view.get_document_generation ();
            var stop = new Cancellable ();
            media_work = stop;
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            loading_media = true;
            image_view.pause ();
            try {
                var width = frame != null ? frame.pixels.width : source.width;
                var height = frame != null ? frame.pixels.height : source.height;
                var hdr = frame != null ? frame.hdr : source.hdr;
                PresentationDecision decision;
                Gdk.Texture prepared;
                while (true) {
                    decision = Presentation.inspect (image_view, image_view.presentation_policy, hdr);
                    var requested = decision;
                    try {
                        prepared = yield Presentation.render_media_texture (frame, source, edge, decision, stop);
                    } catch (Error error) {
                        if (decision.encoding == PresentationEncoding.WORKING || stop.is_cancelled ()) {
                            throw error;
                        }
                        decision = Presentation.failed (image_view.presentation_policy, hdr);
                        prepared = yield Presentation.render_media_texture (frame, source, edge, decision, stop);
                    }
                    stop.set_error_if_cancelled ();
                    if (disposed || revision != media_revision ||
                        generation != image_view.get_document_generation ()) {
                        throw new IOError.CANCELLED ("Media edit load was superseded");
                    }
                    var latest = Presentation.inspect (image_view, image_view.presentation_policy, hdr);
                    if (requested.same_pixels (latest)) {
                        decision = decision.same_pixels (latest) ? latest :
                            Presentation.failed (image_view.presentation_policy, hdr);
                        break;
                    }
                }
                // The publication itself advances the viewer generation. Its synchronous
                // observers clear the previous source; they must not cancel this operation.
                media_work = null;
                var published = image_view.set_media_preview (prepared, width, height, hdr,
                    frame, source, edge, decision);
                if (disposed || revision != media_revision || !image_view.is_current (published)) {
                    throw new IOError.CANCELLED ("Media edit publication was superseded");
                }
                media_frame = frame;
                media_source = source;
                media_generation = published;
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
                if (revision == media_revision) {
                    media_work = null;
                    loading_media = false;
                }
            }
        }

        /** Captures the original media transport and recipe independently of the view. */
        public MediaEdit capture_media_edit (RenderOptions? base_recipe = null) throws Error {
            if (disposed || loading_media || !has_selection ||
                image_view.state != ViewState.READY ||
                media_generation != image_view.get_document_generation () ||
                (media_frame == null && media_source == null)) {
                throw new IOError.INVALID_ARGUMENT ("No exportable media edit is ready");
            }
            return new MediaEdit (media_frame, media_source, create_recipe (base_recipe));
        }

        /** Captures the displayed original rectangle and orthogonal orientation. */
        public ImageCrop capture_crop () throws Error {
            var document = selected_crop_document ();
            if (straighten_angle != 0) {
                throw new ImageError.UNSUPPORTED (
                    "Rectangular crop does not support arbitrary straightening");
            }
            int rotation;
            bool flip_x, flip_y;
            image_view.crop_orientation (out rotation, out flip_x, out flip_y);
            return new ImageCrop (document, get_region (), (CropRotation) rotation,
                flip_x, flip_y);
        }

        /** Captures the displayed frame/page and an independent legacy editing recipe together. */
        public CropEdit capture_edit (RenderOptions? base_recipe = null) throws Error {
            return new CropEdit (selected_crop_document (), create_recipe (base_recipe));
        }

        /** Pauses playback and validates that the displayed selection has original pixels. */
        private ImageDocument selected_crop_document () throws Error {
            image_view.pause ();
            var document = image_view.selected_document;
            if (disposed || loading_media || !has_selection || image_view.state != ViewState.READY ||
                document == null ||
                document.width != source_width || document.height != source_height ||
                (document.timed_sequence && !document.animated) ||
                (document.animated && document.frame != image_view.current_frame) ||
                (!document.animated && document.page != image_view.current_page)) {
                throw new IOError.INVALID_ARGUMENT ("No exportable image selection is ready");
            }
            return document;
        }

        /**
         * Returns an independent recipe with crop and orientation replacing those in base_recipe.
         * Source interpretation and sampling settings are preserved. No pixels are decoded here.
         */
        public RenderOptions create_recipe (RenderOptions? base_recipe = null) throws Error {
            if (!has_selection) {
                throw new IOError.INVALID_ARGUMENT ("No image is available for cropping");
            }
            if (base_recipe != null) {
                base_recipe.validate ();
            }
            var result = base_recipe != null ? base_recipe.copy () : new RenderOptions ();
            int rotation;
            bool flip_x, flip_y;
            image_view.crop_orientation (out rotation, out flip_x, out flip_y);
            result.turns = rotation;
            result.flip_x = flip_x;
            result.flip_y = flip_y;
            result.angle = straighten_angle;
            result.straighten_crop = auto_trim && straighten_angle != 0;
            if (result.straighten_crop) {
                require_trim_geometry (selection, straighten_angle, true);
                result.version = int.max (result.version, 3);
            }
            result.crop_x = (double) selection.x / source_width;
            result.crop_y = (double) selection.y / source_height;
            result.crop_width = (double) selection.width / source_width;
            result.crop_height = (double) selection.height / source_height;
            result.validate ();
            return result;
        }

        /** Restores the full image and orientation, then requests cancellation. */
        public void cancel_edit () {
            dragging = false;
            aspect_ratio = 0;
            straighten_angle = 0;
            auto_trim = false;
            image_view.reset_view ();
            reset_crop ();
            notify_crop ();
            cancel_requested ();
        }

        /** Maps source edges to display-oriented pixel edges using the current view orientation. */
        private CropRegion orient (CropRegion region) {
            int rotation;
            bool flip_x, flip_y;
            image_view.crop_orientation (out rotation, out flip_x, out flip_y);
            return region.orient (source_width, source_height, rotation, flip_x, flip_y);
        }

        /** Maps display-oriented pixel edges back to original image coordinates. */
        private CropRegion unorient (CropRegion region) {
            int rotation;
            bool flip_x, flip_y;
            image_view.crop_orientation (out rotation, out flip_x, out flip_y);
            return region.unorient (source_width, source_height, rotation, flip_x, flip_y);
        }

        /** Resets source-dependent selection and tracks orientation or viewport changes. */
        private void sync_geometry () {
            if (disposed) {
                return;
            }
            dragging = false;
            var document = image_view.document;
            if (image_view.state == ViewState.LOADING && document != null &&
                document == observed_document && has_selection) {
                // Page navigation retains the previous image until the request succeeds.
                media_work?.cancel ();
                queue_draw ();
                return;
            }
            int rotation;
            bool flip_x, flip_y;
            image_view.crop_orientation (out rotation, out flip_x, out flip_y);
            var orientation_changed = rotation != previous_turns || flip_x != previous_flip_x ||
                flip_y != previous_flip_y;
            var quarter_turn_changed = rotation % 2 != previous_turns % 2;
            previous_turns = rotation;
            previous_flip_x = flip_x;
            previous_flip_y = flip_y;
            var generation = image_view.get_document_generation ();
            var source_changed = document != observed_document ||
                (document == null && observed_generation != generation);
            observed_document = document;
            observed_generation = generation;
            if (source_changed) {
                media_work?.cancel ();
                media_frame = null;
                media_source = null;
            }
            var width = image_view.image_width;
            var height = image_view.image_height;
            if (width < 1 || height < 1 || image_view.state != ViewState.READY) {
                var had_selection = has_selection;
                source_width = source_height = 0;
                selection = CropRegion (0, 0, 0, 0);
                has_selection = false;
                straighten_angle = 0;
                if (had_selection) {
                    notify_crop ();
                }
            } else if (source_changed || !has_selection ||
                width != source_width || height != source_height) {
                source_width = width;
                source_height = height;
                var full = CropRegion (0, 0, width, height);
                selection = unorient (orient (full).fit (aspect_ratio));
                straighten_angle = 0;
                has_selection = true;
                notify_crop ();
            } else if (orientation_changed) {
                if (quarter_turn_changed && aspect_ratio != 0) {
                    selection = unorient (orient (selection).fit (aspect_ratio));
                }
                try {
                    require_trim_geometry (selection, straighten_angle, auto_trim);
                } catch (Error error) {
                    straighten_angle = 0;
                }
                notify_crop ();
            }
            queue_draw ();
        }

        /** Publishes changed whole-pixel geometry and schedules only the crop overlay. */
        private void publish_crop (CropRegion requested) {
            if (requested.valid (source_width, source_height) && !selection.equals (requested)) {
                try {
                    require_trim_geometry (requested, straighten_angle, auto_trim);
                } catch (Error error) {
                    // Dragging cannot shrink a valid automatic crop to an unusable rectangle.
                    return;
                }
                selection = requested;
                notify_crop ();
            }
        }

        /** Keeps accessibility text and host observers synchronized with the current selection. */
        private void notify_crop () {
            var description = has_selection ?
                _("Crop: %d by %d pixels at %d, %d. Arrow keys move; Shift+arrows resize.").printf (
                    selection.width, selection.height, selection.x, selection.y) :
                _("No image available for cropping");
            update_property (Gtk.AccessibleProperty.DESCRIPTION, description, -1);
            queue_draw ();
            crop_changed ();
        }

        /** Applies the live angle to a logical-coordinate displacement, or its inverse. */
        private void rotate_offset (ref double x, ref double y, bool inverse = false) {
            var radians = straighten_angle * Math.PI / 180 * (inverse ? -1 : 1);
            var cosine = Math.cos (radians);
            var sine = Math.sin (radians);
            var rotated_x = x * cosine - y * sine;
            y = x * sine + y * cosine;
            x = rotated_x;
        }

        /** Rotates the snapshot about the current image center, not the crop center. */
        private void rotate_snapshot (Gtk.Snapshot snapshot, double x, double y) {
            Graphene.Point pivot = {};
            pivot.init ((float) x, (float) y);
            snapshot.translate (pivot);
            snapshot.rotate ((float) straighten_angle);
            pivot.init ((float) (-x), (float) (-y));
            snapshot.translate (pivot);
        }

        /** Selects a nearby edge, preferring the closest when handles overlap. */
        private static int hit_edge (double position, int start, int extent, double radius) {
            var low = Math.fabs (position - start);
            var high = Math.fabs (position - start - extent);
            if (double.min (low, high) > radius) {
                return 0;
            }
            return low <= high ? -1 : 1;
        }

        /** Claims primary drags over the image and captures stable starting geometry. */
        private void begin_drag (double x, double y) {
            dragging = false;
            if (!has_selection || image_view.state != ViewState.READY) {
                crop_drag.set_state (Gtk.EventSequenceState.DENIED);
                return;
            }
            double origin_x, origin_y, scale;
            int width, height;
            image_view.crop_viewport (out origin_x, out origin_y, out scale, out width, out height);
            if (!scale.is_finite () || scale <= 0 || width < 1 || height < 1 ||
                !x.is_finite () || !y.is_finite ()) {
                crop_drag.set_state (Gtk.EventSequenceState.DENIED);
                return;
            }
            var device = crop_drag.get_device ();
            touch_input = device != null && device.get_source () == Gdk.InputSource.TOUCHSCREEN;
            if (touch_input && touch_navigation) {
                crop_drag.set_state (Gtk.EventSequenceState.DENIED);
                return;
            }
            // Inverse map the displayed pointer into the orthogonal source rectangle.
            var px = x - origin_x - width * scale / 2;
            var py = y - origin_y - height * scale / 2;
            rotate_offset (ref px, ref py, true);
            px = px / scale + width / 2.0;
            py = py / scale + height / 2.0;
            var radius = (touch_input ? TOUCH_HIT_RADIUS : HANDLE_HIT_RADIUS) / scale;
            if (px < -radius || py < -radius || px > width + radius ||
                py > height + radius) {
                crop_drag.set_state (Gtk.EventSequenceState.DENIED);
                return;
            }
            if (!crop_drag.set_state (Gtk.EventSequenceState.CLAIMED)) {
                return;
            }
            grab_focus ();
            image_view.pause ();
            drag_start = orient (selection);
            drag_scale = scale;
            new_selection = px < drag_start.x - radius || py < drag_start.y - radius ||
                px > drag_start.x + drag_start.width + radius ||
                py > drag_start.y + drag_start.height + radius;
            horizontal_handle = hit_edge (px, drag_start.x, drag_start.width, radius);
            vertical_handle = hit_edge (py, drag_start.y, drag_start.height, radius);
            anchor_x = px.clamp (0, width);
            anchor_y = py.clamp (0, height);
            dragging = true;
        }

        /** Updates the selection from pointer offsets, without scheduling a decode or export. */
        private void update_drag (double dx, double dy) {
            if (!dragging || !dx.is_finite () || !dy.is_finite ()) {
                return;
            }
            double origin_x, origin_y, scale;
            int width, height;
            image_view.crop_viewport (out origin_x, out origin_y, out scale, out width, out height);
            rotate_offset (ref dx, ref dy, true);
            dx /= drag_scale;
            dy /= drag_scale;
            CropRegion region;
            if (new_selection) {
                region = CropRegion.from_drag (anchor_x, anchor_y, anchor_x + dx,
                    anchor_y + dy, width, height, aspect_ratio);
            } else if (horizontal_handle == 0 && vertical_handle == 0) {
                region = drag_start.move (dx, dy, width, height);
            } else {
                region = drag_start.resize (horizontal_handle, vertical_handle, dx, dy,
                    width, height, aspect_ratio);
            }
            publish_crop (unorient (region));
        }

        /** Applies the last drag offset and ends the interaction. */
        private void end_drag (double dx, double dy) {
            update_drag (dx, dy);
            dragging = false;
        }

        /** Handles keyboard movement, resizing, pan, zoom and commit/cancel requests. */
        private bool handle_key (uint key, Gdk.ModifierType modifiers) {
            if (!has_selection || image_view.state != ViewState.READY ||
                (modifiers & (Gdk.ModifierType.ALT_MASK |
                    Gdk.ModifierType.SUPER_MASK | Gdk.ModifierType.META_MASK)) != 0) {
                return false;
            }
            var control = (modifiers & Gdk.ModifierType.CONTROL_MASK) != 0;
            if (control && key != Gdk.Key.Left && key != Gdk.Key.Right &&
                key != Gdk.Key.Up && key != Gdk.Key.Down) {
                return false;
            }
            var dx = 0;
            var dy = 0;
            switch (key) {
                case Gdk.Key.Left:
                    dx = -1;
                    break;
                case Gdk.Key.Right:
                    dx = 1;
                    break;
                case Gdk.Key.Up:
                    dy = -1;
                    break;
                case Gdk.Key.Down:
                    dy = 1;
                    break;
                case Gdk.Key.Return:
                case Gdk.Key.KP_Enter:
                    apply_requested ();
                    return true;
                case Gdk.Key.Escape:
                    cancel_edit ();
                    return true;
                case Gdk.Key.plus:
                case Gdk.Key.equal:
                case Gdk.Key.KP_Add:
                    if (!image_view.allow_zoom) {
                        return false;
                    }
                    image_view.zoom_in ();
                    return true;
                case Gdk.Key.minus:
                case Gdk.Key.KP_Subtract:
                    if (!image_view.allow_zoom) {
                        return false;
                    }
                    image_view.zoom_out ();
                    return true;
                case 0x30:
                case Gdk.Key.KP_0:
                    if (!image_view.allow_zoom) {
                        return false;
                    }
                    image_view.fit_to_view ();
                    return true;
                default:
                    return false;
            }
            if (control) {
                if (!image_view.allow_pan) {
                    return false;
                }
                image_view.pan_by (-dx * 64, -dy * 64);
                return true;
            }
            double origin_x, origin_y, scale;
            int width, height;
            image_view.crop_viewport (out origin_x, out origin_y, out scale, out width, out height);
            image_view.pause ();
            var region = orient (selection);
            if ((modifiers & Gdk.ModifierType.SHIFT_MASK) != 0) {
                region = region.resize (dx != 0 ? 1 : 0, dy != 0 ? 1 : 0, dx, dy,
                    width, height, aspect_ratio);
            } else {
                region = region.move (dx, dy, width, height);
            }
            publish_crop (unorient (region));
            return true;
        }

        /** Draws a positive-area logical-coordinate rectangle into the overlay snapshot. */
        private static void fill (Gtk.Snapshot snapshot, Gdk.RGBA color,
                                  double x, double y, double width, double height) {
            if (width <= 0 || height <= 0) {
                return;
            }
            Graphene.Rect bounds = {};
            bounds.init ((float) x, (float) y, (float) width, (float) height);
            snapshot.append_color (color, bounds);
        }

        /** Draws the border of the selected input or output rectangle. */
        private static void outline (Gtk.Snapshot snapshot, Gdk.RGBA color,
                                     double x, double y, double w, double h) {
            fill (snapshot, color, x, y, w, BORDER_WIDTH);
            fill (snapshot, color, x, y + h - BORDER_WIDTH, w, BORDER_WIDTH);
            fill (snapshot, color, x, y, BORDER_WIDTH, h);
            fill (snapshot, color, x + w - BORDER_WIDTH, y, BORDER_WIDTH, h);
        }

        /** Draws the chosen composition grid in the axis-aligned output rectangle. */
        private void draw_guides (Gtk.Snapshot snapshot, Gdk.RGBA color,
                                  double x, double y, double w, double h) {
            if (!show_guides) {
                return;
            }
            double[] positions;
            switch (selected_guide) {
                case CropGuide.QUARTERS:
                    positions = { 0.25, 0.5, 0.75 };
                    break;
                case CropGuide.GOLDEN_RATIO:
                    positions = { 0.38196601125, 0.61803398875 };
                    break;
                case CropGuide.CENTER:
                    positions = { 0.5 };
                    break;
                default:
                    positions = { 1.0 / 3, 2.0 / 3 };
                    break;
            }
            foreach (var position in positions) {
                fill (snapshot, color, x + w * position, y, BORDER_WIDTH, h);
                fill (snapshot, color, x, y + h * position, w, BORDER_WIDTH);
            }
        }

        /** Draws live rotated pixels, source handles, and the axis-aligned output crop. */
        protected override void snapshot (Gtk.Snapshot snapshot) {
            if (disposed) {
                return;
            }
            if (!has_selection) {
                snapshot_child (image_view, snapshot);
                return;
            }
            double origin_x, origin_y, scale;
            int width, height;
            image_view.crop_viewport (out origin_x, out origin_y, out scale, out width, out height);
            var region = orient (selection);
            var x = origin_x + region.x * scale;
            var y = origin_y + region.y * scale;
            var w = region.width * scale;
            var h = region.height * scale;
            var pivot_x = origin_x + width * scale / 2;
            var pivot_y = origin_y + height * scale / 2;
            snapshot.save ();
            if (straighten_angle != 0) {
                rotate_snapshot (snapshot, pivot_x, pivot_y);
                image_view.snapshot_crop_image (snapshot, straighten_angle);
            } else {
                snapshot_child (image_view, snapshot);
            }
            // Neutral light/dark overlay colors ensure contrast over arbitrary image content.
            Gdk.RGBA shade = { 0, 0, 0, 0.55f };
            Gdk.RGBA white = { 1, 1, 1, 1 };
            Gdk.RGBA guide = { 1, 1, 1, 0.6f };
            fill (snapshot, shade, origin_x, origin_y, width * scale, y - origin_y);
            fill (snapshot, shade, origin_x, y + h, width * scale,
                origin_y + height * scale - y - h);
            fill (snapshot, shade, origin_x, y, x - origin_x, h);
            fill (snapshot, shade, x + w, y, origin_x + width * scale - x - w, h);
            snapshot.restore ();
            if (straighten_angle != 0) {
                var center_x = x + w / 2 - pivot_x;
                var center_y = y + h / 2 - pivot_y;
                rotate_offset (ref center_x, ref center_y);
                center_x += pivot_x;
                center_y += pivot_y;
                var radians = Math.fabs (straighten_angle) * Math.PI / 180;
                var output_w = w * Math.cos (radians) + h * Math.sin (radians);
                var output_h = h * Math.cos (radians) + w * Math.sin (radians);
                if (auto_trim) {
                    try {
                        int trimmed_w, trimmed_h;
                        RenderOptions.straightened_size (region.width, region.height,
                            straighten_angle, out trimmed_w, out trimmed_h);
                        output_w = trimmed_w * scale;
                        output_h = trimmed_h * scale;
                    } catch (Error error) {
                        // Invalid trim geometry cannot be exported; omit the misleading guide.
                        return;
                    }
                }
                var left = center_x - output_w / 2;
                var top = center_y - output_h / 2;
                if (auto_trim) {
                    // The extra shading distinguishes the safe output from its source crop.
                    fill (snapshot, shade, 0, 0, get_width (), top);
                    fill (snapshot, shade, 0, top + output_h, get_width (),
                        get_height () - top - output_h);
                    fill (snapshot, shade, 0, top, left, output_h);
                    fill (snapshot, shade, left + output_w, top,
                        get_width () - left - output_w, output_h);
                }
                outline (snapshot, white, left, top, output_w, output_h);
                draw_guides (snapshot, guide, left, top, output_w, output_h);
            }
            snapshot.save ();
            if (straighten_angle != 0) {
                rotate_snapshot (snapshot, pivot_x, pivot_y);
            } else {
                draw_guides (snapshot, guide, x, y, w, h);
            }
            // Keep source handles editable in the rotated source coordinate space.
            outline (snapshot, white, x, y, w, h);
            var handle_size = touch_input ? TOUCH_HANDLE_SIZE : HANDLE_SIZE;
            for (var row = 0; row < 3; row++) {
                for (var column = 0; column < 3; column++) {
                    if (row == 1 && column == 1) {
                        continue;
                    }
                    var left = x + column * w / 2 - handle_size / 2;
                    var top = y + row * h / 2 - handle_size / 2;
                    fill (snapshot, shade, left - 1, top - 1, handle_size + 2, handle_size + 2);
                    fill (snapshot, white, left, top, handle_size, handle_size);
                }
            }
            snapshot.restore ();
            if ((get_state_flags () & Gtk.StateFlags.FOCUSED) != 0) {
                snapshot.render_focus (get_style_context (), 0, 0, get_width (), get_height ());
            }
        }

        /** Disconnects child observers and releases the GTK-owned presentation widget. */
        protected override void dispose () {
            if (!disposed) {
                disposed = true;
                media_work?.cancel ();
                media_frame = null;
                media_source = null;
                observed_document = null;
                dragging = false;
                image_view.disconnect (transform_handler);
                image_view.disconnect (state_handler);
                image_view.disconnect (document_handler);
                image_view.disconnect (presentation_handler);
                image_view.disconnect (sampling_handler);
                image_view.disconnect (tile_handler);
                image_view.clear ();
                image_view.unparent ();
            }
            base.dispose ();
        }
    }
}
