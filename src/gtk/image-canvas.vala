[CCode (gir_namespace = "ImageKitGtk", gir_version = "5.0")]
namespace ImageKit {
    /** Contact and hover phases delivered in original raster coordinates. */
    public enum CanvasPointerPhase {
        /** Pointer moved without an active contact. */
        HOVER,
        /** Pointer left the widget without an active contact. */
        LEAVE,
        /** Primary contact started inside the image. */
        BEGIN,
        /** Active contact moved, potentially outside the image. */
        UPDATE,
        /** Active contact ended. */
        END,
        /** Active contact was interrupted. */
        CANCEL
    }

    /** Cached presentation of one bounded raster region, owned by the canvas. */
    private sealed class CanvasTile : Object {
        /** Original raster coordinates. */
        public PixelRegion region;
        /** One-texel sampling margin in original pixels, clipped to the source extent. */
        public PixelRegion samples;
        /** Source revision that last invalidated this tile. */
        public uint64 revision;
        /** True until the required revision is published. */
        public bool dirty = true;
        /** Last completed texture, retained during same-encoding updates. */
        public Gdk.Texture? texture;

        /** Creates an unprepared region at the current buffer revision. */
        public CanvasTile (PixelRegion region, PixelRegion samples, uint64 revision) {
            this.region = region;
            this.samples = samples;
            this.revision = revision;
        }
    }

    /** Interactive presentation of a caller-owned mutable raster; never applies drawing tools. */
    [CCode (cname = "ImageKitCanvas")]
    public sealed class ImageCanvas : Gtk.Widget {
        /** Source extent of each independently invalidated texture. */
        private const int TILE_EDGE = 256;
        /** Maximum original-pixel edge of a reduced tile, bounding synchronous sampling. */
        private const int MAX_SAMPLE_EDGE = 512;
        /** Maximum retained texture payload, including sampling margins. */
        private const int64 TEXTURE_BUDGET = 64 * 1024 * 1024;
        /** Smallest allowed explicit zoom in logical units per pixel. */
        private const double MIN_ZOOM = 0.001;
        /** Largest allowed explicit zoom in logical units per pixel. */
        private const double MAX_ZOOM = 64;
        /** Physical-pixel magnification at which the optional grid appears. */
        private const double GRID_THRESHOLD = 8;

        /** Source raster, shared with the consumer on the GTK owning context. */
        public MutablePixelBuffer? buffer {
            get {
                return raster;
            }
            set {
                if (disposed || raster == value) {
                    return;
                }
                var previous = raster;
                cancel_contact ();
                if (disposed || raster != previous) {
                    return;
                }
                freeze_notify ();
                disconnect_buffer ();
                raster = value;
                fallback = false;
                if (raster != null) {
                    buffer_changed = raster.changed.connect (invalidate_region);
                }
                pan_x = pan_y = 0;
                contact_active = false;
                reset_tiles ();
                if (raster == null) {
                    presentation_sample_step = 1;
                }
                update_presentation ();
                update_viewport ();
                thaw_notify ();
            }
        }
        /** True when the whole raster is fitted inside the allocation. */
        public bool fit { get; private set; default = true; }
        /** Current magnification in logical units per original pixel. */
        public double zoom { get; private set; default = 1; }
        /** Draws an alpha checkerboard behind the raster, not into its pixels. */
        public bool show_transparency { get; set; default = true; }
        /** Draws pixel boundaries at high magnification. */
        public bool show_pixel_grid { get; set; default = false; }
        /** Enables nearest-neighbor scaling for pixel-accurate magnification. */
        public bool nearest_neighbor { get; set; default = true; }
        /** Enables control-wheel magnification and keyboard navigation. */
        public bool allow_navigation { get; set; default = true; }
        /** Requested color presentation, independent of export. */
        public PresentationPolicy presentation_policy { get; set; default = PresentationPolicy.AUTOMATIC; }
        /** Actual encoding of completed visible textures; never claims physical HDR scanout. */
        public PresentationStatus presentation_status { get; private set; default = PresentationStatus.NONE; }
        /** Original pixels per presentation texel; one means full-resolution sampling. */
        public int presentation_sample_step { get; private set; default = 1; }
        /** Most recent presentation failure; empty when no failure is pending. */
        public string error_message { get; private set; default = ""; }

        /** Reports the current viewport after allocation, zoom or pan. */
        public signal void transformed ();
        /** Reports a prepared original-pixel rectangle on the GTK owning context. */
        public signal void region_presented (PixelRegion region);
        /**
         * Reports pointer input in continuous original-pixel coordinates. BEGIN is inside;
         * UPDATE/END may be outside, and CANCEL terminates an interrupted contact.
         * Non-tablet contact uses pressure one; hover and release default to zero.
         * The host owns all mutation policy and may write to the buffer from this signal.
         */
        public signal void pointer_input (CanvasPointerPhase phase, double image_x, double image_y,
            bool inside, double pressure, Gdk.ModifierType modifiers, Gdk.DeviceToolType tool);
        /** Receives the existing read-only compositor adapter's notification. */
        internal signal void output_feedback_changed ();

        /** Starts the existing output feedback adapter for this widget. */
        [CCode (cname = "image_output_feedback_start", cheader_filename = "output-feedback.h")]
        private extern static void start_output_feedback (Gtk.Widget widget);
        /** Releases the compositor subscription. */
        [CCode (cname = "image_output_feedback_stop", cheader_filename = "output-feedback.h")]
        private extern static void stop_output_feedback (Gtk.Widget widget);
        /** Refreshes the compositor preference on topology changes. */
        [CCode (cname = "image_output_feedback_refresh", cheader_filename = "output-feedback.h")]
        private extern static void refresh_output_feedback (Gtk.Widget widget);

        /** Current raster reference, disconnected on replacement and disposal. */
        private MutablePixelBuffer? raster;
        /** Subscription to the current raster. */
        private ulong buffer_changed;
        /** Visible tiles only, keyed by row-major source tile index. */
        private Gee.HashMap<int, CanvasTile> tiles = new Gee.HashMap<int, CanvasTile> ();
        /** Last reconciled tile-grid bounds, expressed in tile coordinates. */
        private PixelRegion tile_inventory;
        /** Count of dirty tiles in the current inventory, including the in-flight tile. */
        private int dirty_tiles;
        /** Current reduction filter; changes invalidate reduced textures. */
        private bool sample_nearest = true;
        /** Current texture conversion decision. */
        private PresentationDecision decision;
        /** True after a negotiated encoding failed and working-space fallback was selected. */
        private bool fallback;
        /** Cancellation scope for buffer replacement, color changes and unmap. */
        private Cancellable work = new Cancellable ();
        /** Single idle source that schedules the next tile. */
        private uint idle_id;
        /** True while one tile preparation is in flight. */
        private bool preparing;
        /** Prevents callbacks from updating a disposed canvas. */
        private bool disposed;
        /** Horizontal viewport center displacement in logical units. */
        private double pan_x;
        /** Vertical viewport center displacement in logical units. */
        private double pan_y;
        /** Last explicit magnification, independent of fit. */
        private double custom_zoom = 1;
        /** Tracks actual-size mode across fractional display scale changes. */
        private bool actual;
        /** Last pointer position in widget coordinates. */
        private double pointer_x;
        /** Last pointer position in widget coordinates. */
        private double pointer_y;
        /** Contact origin for drag updates. */
        private double start_x;
        /** Contact origin for drag updates. */
        private double start_y;
        /** GTK owns the motion controller; avoid capturing it in its own closure. */
        private unowned Gtk.EventControllerMotion motion_controller;
        /** GTK owns the primary gesture; use its current event through this borrowed field. */
        private unowned Gtk.GestureDrag contact_controller;
        /** GTK owns the scroll controller. */
        private unowned Gtk.EventControllerScroll scroll_controller;
        /** Whether an input contact started within the raster. */
        private bool contact_active;
        /** Middle-button pan origin. */
        private double pan_start_x;
        /** Middle-button pan origin. */
        private double pan_start_y;
        /** Watched native surface, owned by GTK. */
        private weak Gdk.Surface? watched_surface;
        /** Monitor topology model retained while mapped. */
        private ListModel? monitors;
        /** Surface enter-monitor subscription. */
        private ulong entered_monitor;
        /** Surface leave-monitor subscription. */
        private ulong left_monitor;
        /** Surface scale subscription. */
        private ulong surface_scale_changed;
        /** Monitor model subscription. */
        private ulong monitors_changed;

        static construct {
            set_accessible_role (Gtk.AccessibleRole.IMG);
        }

        /** Registers the widget's GType for GtkBuilder consumers. */
        public static void register_type () {
            typeof (ImageCanvas).ensure ();
        }

        construct {
            hexpand = true;
            vexpand = true;
            focusable = true;
            overflow = Gtk.Overflow.HIDDEN;
            update_property (Gtk.AccessibleProperty.LABEL, _("Image canvas"), -1);
            notify["show-transparency"].connect (() => queue_draw ());
            notify["show-pixel-grid"].connect (() => queue_draw ());
            notify["nearest-neighbor"].connect (update_viewport);
            notify["presentation-policy"].connect (output_changed);
            notify["scale-factor"].connect (output_changed);
            output_feedback_changed.connect (update_presentation);
            map.connect (() => {
                watch_output (true);
                output_changed ();
            });
            unmap.connect (() => {
                cancel_contact ();
                watch_output (false);
                reset_tiles ();
            });
            setup_input ();
        }

        /** Fits the raster and recenters the viewport. */
        public void fit_to_view () {
            actual = false;
            fit = true;
            pan_x = pan_y = 0;
            update_viewport ();
        }

        /** Displays each raster pixel as one physical display pixel. */
        public void actual_size () {
            zoom_to (1.0 / display_scale ());
            actual = true;
        }

        /** Sets magnification around a widget-space point, or the viewport center by default. */
        public void zoom_to (double value, double x = -1, double y = -1) {
            if (raster == null || !value.is_finite () || value <= 0 ||
                !x.is_finite () || !y.is_finite ()) {
                return;
            }
            actual = false;
            double next = value.clamp (MIN_ZOOM, MAX_ZOOM);
            double anchor_x = x >= 0 ? x - get_width () / 2.0 : 0;
            double anchor_y = y >= 0 ? y - get_height () / 2.0 : 0;
            double ratio = next / zoom;
            pan_x = anchor_x - (anchor_x - pan_x) * ratio;
            pan_y = anchor_y - (anchor_y - pan_y) * ratio;
            custom_zoom = next;
            fit = false;
            update_viewport ();
        }

        /** Pans in GTK logical units, constrained to the raster extent. */
        public void pan_by (double x, double y) {
            if (raster == null || !x.is_finite () || !y.is_finite ()) {
                return;
            }
            pan_x += x;
            pan_y += y;
            update_viewport ();
        }

        /** Maps widget coordinates to continuous original-pixel coordinates; reports containment. */
        public bool widget_to_image (double x, double y, out double image_x, out double image_y) {
            image_x = image_y = 0;
            if (raster == null || !x.is_finite () || !y.is_finite () ||
                get_width () <= 0 || get_height () <= 0) {
                return false;
            }
            var transform = viewport ();
            transform.to_image (x, y, out image_x, out image_y);
            return image_x >= 0 && image_y >= 0 &&
                image_x < raster.width && image_y < raster.height;
        }

        /** Projects original-pixel coordinates into the widget, including offscreen coordinates. */
        public bool image_to_widget (double image_x, double image_y, out double x, out double y) {
            x = y = 0;
            if (raster == null || !image_x.is_finite () || !image_y.is_finite () ||
                get_width () <= 0 || get_height () <= 0) {
                return false;
            }
            var transform = viewport ();
            transform.to_widget (image_x, image_y, out x, out y);
            return image_x >= 0 && image_y >= 0 &&
                image_x < raster.width && image_y < raster.height;
        }

        /** Retries a failed presentation without changing the raster or its revision. */
        public void refresh () {
            reset_tiles ();
            fallback = false;
            update_presentation ();
        }

        /** Updates fit and pan bounds when GTK assigns a new allocation. */
        protected override void size_allocate (int width, int height, int baseline) {
            base.size_allocate (width, height, baseline);
            update_viewport ();
        }

        /** Returns the shared viewport mapping with no rotation or mirroring. */
        private ViewportTransform viewport () {
            double center_x = get_width () / 2.0 + pan_x;
            double center_y = get_height () / 2.0 + pan_y;
            double offset_x = -raster.width * zoom / 2.0;
            double offset_y = -raster.height * zoom / 2.0;
            double scale = display_scale ();
            double magnification = zoom * scale;
            if (nearest_neighbor && magnification >= 1 &&
                Math.fabs (magnification - Math.round (magnification)) < 0.000001) {
                // Snap original pixel edges to physical pixel boundaries, including HiDPI.
                center_x = Math.round ((center_x + offset_x) * scale) / scale - offset_x;
                center_y = Math.round ((center_y + offset_y) * scale) / scale - offset_y;
            }
            return ViewportTransform (center_x, center_y, offset_x, offset_y, zoom, 0, false, false);
        }

        /** Resolves fractional output scaling when the native surface exposes it. */
        private double display_scale () {
            var surface = get_native ()?.get_surface ();
            return surface != null ? surface.get_scale () : get_scale_factor ();
        }

        /** Updates viewport geometry without rebuilding unchanged textures. */
        private void update_viewport () {
            if (disposed) {
                return;
            }
            if (raster != null && get_width () > 0 && get_height () > 0) {
                zoom = fit ? double.min ((double) get_width () / raster.width,
                    (double) get_height () / raster.height) : actual ? 1.0 / display_scale () : custom_zoom;
                double max_x = double.max (0, (raster.width * zoom - get_width ()) / 2);
                double max_y = double.max (0, (raster.height * zoom - get_height ()) / 2);
                pan_x = pan_x.clamp (-max_x, max_x);
                pan_y = pan_y.clamp (-max_y, max_y);
                if (get_mapped ()) {
                    var visible = visible_region ();
                    if (visible.width > 0 && visible.height > 0) {
                        update_tiles (visible);
                    }
                }
            }
            queue_draw ();
            transformed ();
        }

        /** Disconnects the previous buffer before releasing it. */
        private void disconnect_buffer () {
            if (raster != null && buffer_changed != 0) {
                raster.disconnect (buffer_changed);
                buffer_changed = 0;
            }
        }

        /** Marks only overlapping cached regions obsolete after a committed write. */
        private void invalidate_region (PixelRegion changed) {
            bool affected = false;
            foreach (var tile in tiles.values) {
                var region = tile.samples;
                if (region.x < changed.x + changed.width && changed.x < region.x + region.width &&
                    region.y < changed.y + changed.height && changed.y < region.y + region.height) {
                    if (!tile.dirty) {
                        tile.dirty = true;
                        dirty_tiles++;
                    }
                    tile.revision = raster.revision;
                    affected = true;
                }
            }
            if (affected) {
                queue_draw ();
            }
        }

        /** Stops scheduled work and releases all textures when their source/encoding changes. */
        private void reset_tiles () {
            work.cancel ();
            work = new Cancellable ();
            if (idle_id != 0) {
                Source.remove (idle_id);
                idle_id = 0;
            }
            tiles.clear ();
            dirty_tiles = 0;
            tile_inventory = PixelRegion (0, 0, 0, 0);
            if (!disposed) {
                presentation_status = PresentationStatus.NONE;
                error_message = "";
                queue_draw ();
            }
        }

        /** Negotiates the same color decision as the read-only viewer. */
        private void update_presentation () {
            if (disposed || raster == null) {
                return;
            }
            bool hdr = raster.dynamic_range == ImageDynamicRange.HDR;
            var next = fallback ? PresentationOutput.failed (presentation_policy, hdr) :
                PresentationOutput.inspect (this, presentation_policy, hdr);
            if (!decision.same_pixels (next)) {
                reset_tiles ();
            }
            decision = next;
            if (presentation_status != PresentationStatus.NONE) {
                presentation_status = next.status;
            }
            queue_draw ();
        }

        /** Rechecks color state after output or policy changes. */
        private void output_changed () {
            fallback = false;
            refresh_output_feedback (this);
            update_presentation ();
            update_viewport ();
        }

        /** Attaches output topology observers only for the mapped native surface. */
        private void watch_output (bool attach) {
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
                entered_monitor = watched_surface.enter_monitor.connect (() => output_changed ());
                left_monitor = watched_surface.leave_monitor.connect (() => output_changed ());
                surface_scale_changed = watched_surface.notify["scale"].connect (output_changed);
                monitors = watched_surface.get_display ().get_monitors ();
                monitors_changed = monitors.items_changed.connect (() => output_changed ());
                start_output_feedback (this);
            }
        }

        /** Determines the visible original-pixel rectangle without exceeding source bounds. */
        private PixelRegion visible_region () {
            double left, top, right, bottom;
            var transform = viewport ();
            transform.to_image (0, 0, out left, out top);
            transform.to_image (get_width (), get_height (), out right, out bottom);
            int x = (int) Math.floor (left.clamp (0, raster.width));
            int y = (int) Math.floor (top.clamp (0, raster.height));
            int end_x = (int) Math.ceil (right.clamp (0, raster.width));
            int end_y = (int) Math.ceil (bottom.clamp (0, raster.height));
            return PixelRegion (x, y, end_x - x, end_y - y);
        }

        /** Computes the source edge per tile at a given sample step. */
        private static int tile_edge (int step) {
            return int.min (MAX_SAMPLE_EDGE, TILE_EDGE * step);
        }

        /** Chooses a power-of-two sampling step from physical zoom and the visible payload budget. */
        private int choose_sample_step (PixelRegion visible) {
            double physical_zoom = zoom * display_scale ();
            int step = 1;
            while (step < MAX_SAMPLE_EDGE && physical_zoom * step * 2 <= 1) {
                step *= 2;
            }
            while (step < MAX_SAMPLE_EDGE) {
                int edge = tile_edge (step);
                int columns = (visible.x + visible.width - 1) / edge - visible.x / edge + 1;
                int rows = (visible.y + visible.height - 1) / edge - visible.y / edge + 1;
                int texels = edge / step + 2;
                int bytes_per_texel = step == 1 && decision.encoding == PresentationEncoding.WORKING &&
                    !decision.tone_map && !raster.format.is_floating_point () ?
                    raster.format.bytes_per_pixel () : 16;
                if ((int64) columns * rows * texels * texels * bytes_per_texel <= TEXTURE_BUDGET) {
                    break;
                }
                step *= 2;
            }
            return step;
        }

        /** Keeps only visible source tiles at the chosen resolution, preserving unchanged textures. */
        private void update_tiles (PixelRegion visible) {
            int step = choose_sample_step (visible);
            freeze_notify ();
            if (step != presentation_sample_step || (step > 1 && sample_nearest != nearest_neighbor)) {
                reset_tiles ();
            }
            if (step != presentation_sample_step) {
                presentation_sample_step = step;
            }
            sample_nearest = nearest_neighbor;
            int edge = tile_edge (step);
            int columns = (raster.width + edge - 1) / edge;
            int first_x = visible.x / edge;
            int first_y = visible.y / edge;
            int last_x = (visible.x + visible.width - 1) / edge;
            int last_y = (visible.y + visible.height - 1) / edge;
            var inventory = PixelRegion (first_x, first_y, last_x - first_x + 1,
                last_y - first_y + 1);
            if (tile_inventory.x == inventory.x && tile_inventory.y == inventory.y &&
                tile_inventory.width == inventory.width && tile_inventory.height == inventory.height) {
                thaw_notify ();
                return;
            }
            var iterator = tiles.map_iterator ();
            while (iterator.next ()) {
                int key = iterator.get_key ();
                int x = key % columns;
                int y = key / columns;
                if (x < first_x || x > last_x || y < first_y || y > last_y) {
                    if (iterator.get_value ().dirty) {
                        dirty_tiles--;
                    }
                    iterator.unset ();
                }
            }
            for (var y = first_y; y <= last_y; y++) {
                for (var x = first_x; x <= last_x; x++) {
                    int key = y * columns + x;
                    if (!tiles.has_key (key)) {
                        int origin_x = x * edge;
                        int origin_y = y * edge;
                        var region = PixelRegion (origin_x, origin_y,
                            int.min (edge, raster.width - origin_x),
                            int.min (edge, raster.height - origin_y));
                        int sample_x = int.max (0, origin_x - step);
                        int sample_y = int.max (0, origin_y - step);
                        int end_x = int.min (raster.width, origin_x + region.width + step);
                        int end_y = int.min (raster.height, origin_y + region.height + step);
                        var samples = PixelRegion (sample_x, sample_y, end_x - sample_x, end_y - sample_y);
                        tiles[key] = new CanvasTile (region, samples, raster.revision);
                        dirty_tiles++;
                    }
                }
            }
            tile_inventory = inventory;
            thaw_notify ();
        }

        /** Schedules at most one tile per idle turn; GTK remains responsive during updates. */
        private void schedule_tile () {
            if (disposed || preparing || idle_id != 0 || dirty_tiles == 0 ||
                error_message != "" || !get_mapped ()) {
                return;
            }
            idle_id = Idle.add (() => {
                idle_id = 0;
                prepare_next.begin ();
                return Source.REMOVE;
            });
        }

        /** Prepares a compact SDR texture directly or uses the shared canonical color kernel. */
        private async Gdk.Texture prepare_texture (MutablePixelBuffer source, PixelRegion region,
            PresentationDecision selected, int step, bool nearest, Cancellable stop) throws Error {
            if (step == 1 && selected.encoding == PresentationEncoding.WORKING && !selected.tone_map &&
                !source.format.is_floating_point ()) {
                Gdk.MemoryFormat format;
                switch (source.format) {
                    case PixelFormat.RGB8:
                        format = Gdk.MemoryFormat.R8G8B8;
                        break;
                    case PixelFormat.RGBA8:
                        format = Gdk.MemoryFormat.R8G8B8A8;
                        break;
                    case PixelFormat.RGB16:
                        format = Gdk.MemoryFormat.R16G16B16;
                        break;
                    default:
                        format = Gdk.MemoryFormat.R16G16B16A16;
                        break;
                }
                var bytes = source.read_region (region);
                return new Gdk.MemoryTexture (region.width, region.height, format, bytes,
                    (size_t) region.width * source.format.bytes_per_pixel ());
            }
            var pixels = source.sample_region (region, step, nearest, stop);
            var encoding = selected.encoding;
            if (selected.tone_map && encoding == PresentationEncoding.WORKING) {
                encoding = PresentationEncoding.SRGB_TONE_MAPPED;
            }
            return yield presentation_texture_for_encoding (pixels, encoding, stop);
        }

        /** Publishes a prepared tile only when its source, encoding and revision still match. */
        private async void prepare_next () {
            if (disposed || raster == null || !get_mapped () || preparing) {
                return;
            }
            int key = -1;
            int distance = int.MAX;
            CanvasTile? selected_tile = null;
            var visible = visible_region ();
            if (visible.width <= 0 || visible.height <= 0) {
                return;
            }
            int center_x = visible.x + visible.width / 2;
            int center_y = visible.y + visible.height / 2;
            foreach (var entry in tiles.entries) {
                var tile = entry.value;
                if (!tile.dirty) {
                    continue;
                }
                var region = tile.region;
                int dx = int.max (0, int.max (region.x - center_x,
                    center_x - (region.x + region.width - 1)));
                int dy = int.max (0, int.max (region.y - center_y,
                    center_y - (region.y + region.height - 1)));
                int candidate = dx + dy;
                // Fill holes first, then refresh existing textures. For equal priority,
                // prefer the center and use the row-major key to break ties deterministically.
                bool missing = tile.texture == null;
                if (selected_tile == null || (missing && selected_tile.texture != null) ||
                    (missing == (selected_tile.texture == null) &&
                        (candidate < distance || (candidate == distance && entry.key < key)))) {
                    key = entry.key;
                    distance = candidate;
                    selected_tile = tile;
                }
            }
            if (selected_tile == null) {
                return;
            }
            var source = raster;
            var stop = work;
            var selected = decision;
            uint64 revision = selected_tile.revision;
            preparing = true;
            try {
                var texture = yield prepare_texture (source, selected_tile.samples, selected,
                    presentation_sample_step, sample_nearest, stop);
                if (!disposed && !stop.is_cancelled () && raster == source &&
                    tiles.get (key) == selected_tile && revision == selected_tile.revision) {
                    selected_tile.texture = texture;
                    selected_tile.dirty = false;
                    dirty_tiles--;
                    presentation_status = decision.status;
                    if (!disposed && !stop.is_cancelled () && raster == source &&
                        tiles.get (key) == selected_tile && revision == selected_tile.revision) {
                        region_presented (selected_tile.region);
                    }
                }
            } catch (Error error) {
                if (!disposed && !stop.is_cancelled () && raster == source &&
                    tiles.get (key) == selected_tile && revision == selected_tile.revision) {
                    if (!fallback && selected.encoding != PresentationEncoding.WORKING) {
                        fallback = true;
                        update_presentation ();
                    } else {
                        error_message = error.message;
                    }
                }
            }
            preparing = false;
            if (!disposed) {
                queue_draw ();
                schedule_tile ();
            }
        }

        /** Constructs a GTK snapshot rectangle from logical coordinates. */
        private static Graphene.Rect bounds (double x, double y, double width, double height) {
            Graphene.Rect result = {};
            return result.init ((float) x, (float) y, (float) width, (float) height);
        }

        /** Draws a bounded transparency checkerboard, clipped to the visible raster. */
        private void draw_checkerboard (Gtk.Snapshot snapshot, double left, double top,
            double right, double bottom) {
            // Repeat one four-square node rather than constructing thousands of nodes.
            const int edge = 12;
            Gdk.RGBA light = {0.72f, 0.72f, 0.72f, 1};
            Gdk.RGBA dark = {0.52f, 0.52f, 0.52f, 1};
            var pattern = bounds (0, 0, edge * 2, edge * 2);
            snapshot.push_repeat (bounds (left, top, right - left, bottom - top), pattern);
            snapshot.append_color (light, pattern);
            snapshot.append_color (dark, bounds (edge, 0, edge, edge));
            snapshot.append_color (dark, bounds (0, edge, edge, edge));
            snapshot.pop ();
        }

        /** Draws only visible original-pixel boundaries at useful magnification. */
        private void draw_grid (Gtk.Snapshot snapshot, PixelRegion visible) {
            Gdk.RGBA line = {0.35f, 0.35f, 0.35f, 0.65f};
            double thickness = 1.0 / display_scale ();
            double left, top, right, bottom;
            var transform = viewport ();
            transform.to_widget (visible.x, visible.y, out left, out top);
            transform.to_widget (visible.x + visible.width, visible.y + visible.height,
                out right, out bottom);
            for (var x = 0; x <= visible.width; x++) {
                snapshot.append_color (line, bounds (left + x * zoom, top, thickness, bottom - top));
            }
            for (var y = 0; y <= visible.height; y++) {
                snapshot.append_color (line, bounds (left, top + y * zoom, right - left, thickness));
            }
        }

        /** Paints the visible raster, alpha background and optional pixel grid. */
        protected override void snapshot (Gtk.Snapshot snapshot) {
            if (raster == null || disposed || get_width () <= 0 || get_height () <= 0) {
                return;
            }
            var visible = visible_region ();
            if (visible.width <= 0 || visible.height <= 0) {
                return;
            }
            var source = raster;
            update_tiles (visible);
            if (disposed || raster != source) {
                return;
            }
            double left, top, right, bottom;
            var transform = viewport ();
            transform.to_widget (0, 0, out left, out top);
            transform.to_widget (raster.width, raster.height, out right, out bottom);
            if (show_transparency && raster.format.has_alpha ()) {
                draw_checkerboard (snapshot, double.max (0, left), double.max (0, top),
                    double.min (get_width (), right), double.min (get_height (), bottom));
            }
            var filter = nearest_neighbor ? Gsk.ScalingFilter.NEAREST : Gsk.ScalingFilter.LINEAR;
            foreach (var tile in tiles.values) {
                if (tile.texture != null) {
                    double x, y;
                    transform.to_widget (tile.region.x, tile.region.y, out x, out y);
                    snapshot.push_clip (bounds (x, y, tile.region.width * zoom, tile.region.height * zoom));
                    transform.to_widget (tile.samples.x, tile.samples.y, out x, out y);
                    snapshot.append_scaled_texture (tile.texture, filter,
                        bounds (x, y, (double) tile.texture.get_width () * presentation_sample_step * zoom,
                            (double) tile.texture.get_height () * presentation_sample_step * zoom));
                    snapshot.pop ();
                }
            }
            if (show_pixel_grid && presentation_sample_step == 1 && zoom * display_scale () >= GRID_THRESHOLD) {
                snapshot.push_clip (bounds (left, top, right - left, bottom - top));
                draw_grid (snapshot, visible);
                snapshot.pop ();
            }
            schedule_tile ();
        }

        /** Delivers contact input without altering pixels or clamping outside coordinates. */
        private void emit_pointer (CanvasPointerPhase phase, double x, double y, Gdk.Event? event) {
            double image_x, image_y;
            bool inside = widget_to_image (x, y, out image_x, out image_y);
            if (phase == CanvasPointerPhase.LEAVE) {
                inside = false;
            }
            double pressure = phase == CanvasPointerPhase.BEGIN || phase == CanvasPointerPhase.UPDATE ? 1 : 0;
            Gdk.ModifierType modifiers = (Gdk.ModifierType) 0;
            Gdk.DeviceToolType tool = Gdk.DeviceToolType.UNKNOWN;
            if (event != null) {
                double axis;
                if (event.get_axis (Gdk.AxisUse.PRESSURE, out axis) && axis.is_finite ()) {
                    pressure = axis.clamp (0, 1);
                }
                modifiers = event.get_modifier_state ();
                var device_tool = event.get_device_tool ();
                if (device_tool != null) {
                    tool = device_tool.get_tool_type ();
                }
            }
            pointer_input (phase, image_x, image_y, inside, pressure, modifiers, tool);
        }

        /** Ends an interrupted contact exactly once. */
        private void cancel_contact () {
            if (contact_active) {
                contact_active = false;
                emit_pointer (CanvasPointerPhase.CANCEL, pointer_x, pointer_y, null);
            }
        }

        /** Installs primary contact, hover, middle-button pan and keyboard/scroll navigation. */
        private void setup_input () {
            var motion = new Gtk.EventControllerMotion ();
            motion_controller = motion;
            motion.motion.connect ((x, y) => {
                pointer_x = x;
                pointer_y = y;
                if (!contact_active && raster != null) {
                    emit_pointer (CanvasPointerPhase.HOVER, x, y, motion_controller.get_current_event ());
                }
            });
            motion.leave.connect (() => {
                if (!contact_active && raster != null) {
                    emit_pointer (CanvasPointerPhase.LEAVE, pointer_x, pointer_y, null);
                }
            });
            add_controller (motion);
            var drag = new Gtk.GestureDrag ();
            contact_controller = drag;
            drag.button = 1;
            drag.drag_begin.connect ((x, y) => {
                double image_x, image_y;
                if (!widget_to_image (x, y, out image_x, out image_y)) {
                    return;
                }
                var source = raster;
                grab_focus ();
                if (raster != source || disposed || !get_mapped ()) {
                    return;
                }
                contact_active = true;
                start_x = pointer_x = x;
                start_y = pointer_y = y;
                emit_pointer (CanvasPointerPhase.BEGIN, x, y,
                    contact_controller.get_last_event (contact_controller.get_last_updated_sequence ()));
            });
            drag.drag_update.connect ((x, y) => {
                if (contact_active) {
                    pointer_x = start_x + x;
                    pointer_y = start_y + y;
                    emit_pointer (CanvasPointerPhase.UPDATE, pointer_x, pointer_y,
                        contact_controller.get_last_event (contact_controller.get_last_updated_sequence ()));
                }
            });
            drag.drag_end.connect ((x, y) => {
                if (contact_active) {
                    contact_active = false;
                    emit_pointer (CanvasPointerPhase.END, start_x + x, start_y + y,
                        contact_controller.get_last_event (contact_controller.get_last_updated_sequence ()));
                }
            });
            drag.cancel.connect (() => cancel_contact ());
            add_controller (drag);
            var pan = new Gtk.GestureDrag ();
            pan.button = 2;
            pan.drag_begin.connect (() => {
                pan_start_x = pan_x;
                pan_start_y = pan_y;
            });
            pan.drag_update.connect ((x, y) => {
                if (allow_navigation && !contact_active) {
                    pan_x = pan_start_x + x;
                    pan_y = pan_start_y + y;
                    update_viewport ();
                }
            });
            add_controller (pan);
            var scroll = new Gtk.EventControllerScroll (Gtk.EventControllerScrollFlags.BOTH_AXES);
            scroll_controller = scroll;
            scroll.scroll.connect ((dx, dy) => {
                if (!allow_navigation || contact_active || raster == null || dy == 0 ||
                    (scroll_controller.get_current_event_state () & Gdk.ModifierType.CONTROL_MASK) == 0) {
                    return false;
                }
                zoom_to (zoom * Math.pow (1.25, -dy), pointer_x, pointer_y);
                return true;
            });
            add_controller (scroll);
            var keys = new Gtk.EventControllerKey ();
            keys.key_pressed.connect ((key, code, modifiers) => {
                if (!allow_navigation || contact_active || raster == null ||
                    (modifiers & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.ALT_MASK |
                    Gdk.ModifierType.SUPER_MASK)) != 0) {
                    return false;
                }
                switch (key) {
                    case Gdk.Key.plus:
                    case Gdk.Key.equal:
                    case Gdk.Key.KP_Add:
                        zoom_to (zoom * 1.25);
                        break;
                    case Gdk.Key.minus:
                    case Gdk.Key.KP_Subtract:
                        zoom_to (zoom / 1.25);
                        break;
                    case 0x30:
                    case Gdk.Key.KP_0:
                        fit_to_view ();
                        break;
                    case 0x31:
                    case Gdk.Key.KP_1:
                        actual_size ();
                        break;
                    case Gdk.Key.Left:
                        pan_by (64, 0);
                        break;
                    case Gdk.Key.Right:
                        pan_by (-64, 0);
                        break;
                    case Gdk.Key.Up:
                        pan_by (0, 64);
                        break;
                    case Gdk.Key.Down:
                        pan_by (0, -64);
                        break;
                    default:
                        return false;
                }
                return true;
            });
            add_controller (keys);
        }

        /** Disconnects the raster and output observers and cancels pending tile preparation. */
        protected override void dispose () {
            if (!disposed) {
                disposed = true;
                contact_active = false;
                watch_output (false);
                disconnect_buffer ();
                raster = null;
                reset_tiles ();
            }
            base.dispose ();
        }
    }
}
