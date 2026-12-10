namespace ImageKit {
    /** An asynchronously loaded frame and its associated timing metadata. */
    internal class AnimationFrame : Object {
        public Gdk.Texture texture;
        public int64 duration_us;
        public ImageDocument? source;
        public PresentationDecision decision;
        public PresentationDecision requested_decision;

        /** Associates decoded frame pixels with the presentation timestamp. */
        public AnimationFrame (Gdk.Texture texture, int64 duration_us) {
            this.texture = texture;
            this.duration_us = duration_us;
        }
    }

    /** Owns playback timing, frame prefetch and cancellation for ImageView. */
    internal class AnimationController : Object {
        // Timers and in-flight frame loads may outlive the widget.
        private weak ImageView? view;
        private bool playback_requested;
        private uint animation_timer;
        private bool frame_pending;
        private bool seeking;
        private uint playback_generation;
        private Cancellable playback = new Cancellable ();
        private int64 frame_delay_us;
        private int64 frames_presented;
        private AnimationFrame? prefetched;
        private bool advance_due;
        private bool manual_advance;
        private const int64 TEXTURE_CACHE_BYTES = 32 * 1024 * 1024;
        private const int TEXTURE_CACHE_ENTRIES = 8;
        private Gee.ArrayList<AnimationFrame> prepared = new Gee.ArrayList<AnimationFrame> ();
        private int64 prepared_bytes;

        /** Attaches playback state and callbacks to its owning image view. */
        internal AnimationController (ImageView view) {
            this.view = view;
        }

        /** Resets playback state when a different image is loaded. */
        internal void reset () {
            pause ();
            cancel_frame_work ();
            frame_pending = seeking = advance_due = manual_advance = false;
            prefetched = null;
            clear_prepared ();
            frames_presented = 0;
        }

        /** Stops callbacks and releases frame state before the owning view is destroyed. */
        internal void detach () {
            clear_prepared ();
            view = null;
        }

        /** Publishes the first frame before scheduling subsequent playback. */
        internal void set_initial_frame (ImageDocument source) {
            frame_delay_us = source.frame_duration_us;
            frames_presented = source.frame + 1;
        }

        /** Resumes playback only if the user still requested it. */
        internal void resume_if_requested () {
            if (playback_requested) {
                play ();
            }
        }

        /** Suspends animation while the active display presentation is being changed. */
        internal void hold_for_presentation () {
            prefetched = null;
            clear_prepared ();
            stop_timer ();
        }

        /** Restarts playback after output presentation is stable. */
        internal void resume_after_presentation () {
            if (advance_due) {
                advance_when_ready ();
            } else {
                schedule_frame ();
            }
        }

        /** Stops a scheduled playback timer to avoid stale callbacks. */
        private void stop_timer () {
            if (animation_timer != 0) {
                Source.remove (animation_timer);
                animation_timer = 0;
            }
        }

        /** Cancels frame decoding and prefetch work for an obsolete generation. */
        private void cancel_frame_work () {
            playback_generation++;
            playback.cancel ();
            playback = new Cancellable ();
        }

        /** Checks that a pending asynchronous result still belongs to the active request. */
        private bool is_current (uint request) {
            return view != null && view.is_current (request);
        }

        /** Charges both the retained source preview and a conservative float RGBA texture. */
        private int64 prepared_charge (AnimationFrame frame) {
            return (int64) frame.source.preview.bytes.get_size () +
                (int64) frame.texture.get_width () * frame.texture.get_height () * 16;
        }

        /** Drops display-specific frames when the document or presentation changes. */
        private void clear_prepared () {
            prepared.clear ();
            prepared_bytes = 0;
        }

        /** Finds a prepared texture only for the exact returned source and output encoding. */
        private AnimationFrame? find_prepared (ImageDocument source, PresentationDecision decision) {
            for (var i = 0; i < prepared.size; i++) {
                var frame = prepared[i];
                if (frame.source == source && frame.decision.same_pixels (decision)) {
                    prepared.remove_at (i);
                    prepared.add (frame);
                    frame.requested_decision = decision;
                    frame.decision = decision;
                    return frame;
                }
            }
            return null;
        }

        /** Retains only successfully presented textures, with independent strict cache bounds. */
        private void remember_prepared (AnimationFrame frame) {
            if (frame.source == null || !frame.requested_decision.same_pixels (frame.decision) ||
                prepared.contains (frame)) {
                return;
            }
            var charge = prepared_charge (frame);
            if (charge > TEXTURE_CACHE_BYTES) {
                return;
            }
            while (prepared.size >= TEXTURE_CACHE_ENTRIES ||
                   charge > TEXTURE_CACHE_BYTES - prepared_bytes) {
                prepared_bytes -= prepared_charge (prepared.remove_at (0));
            }
            prepared.add (frame);
            prepared_bytes += charge;
        }

        /** Makes a decoded frame current only when generation and lifecycle still match. */
        private void publish_frame (AnimationFrame frame, int index, int64 count) {
            frames_presented = count;
            frame_delay_us = frame.duration_us;
            var owner = view;
            if (owner == null) {
                return;
            }
            uint request = owner.get_document_generation ();
            uint frame_request = playback_generation;
            owner.show_animation_frame (frame, index);
            if (is_current (request) && frame_request == playback_generation) {
                remember_prepared (frame);
            }
        }

        /** Begins timed frame advancement when the image can play. */
        internal void play () {
            if (view == null || view.is_disposed () || !view.animated ||
                view.state == ViewState.LOADING) {
                return;
            }
            playback_requested = true;
            if (view.playing || !view.get_mapped ()) {
                return;
            }
            view.update_playing (true);
            if (playback_finished ()) {
                uint request = view.get_document_generation ();
                seek_frame.begin (0, null, (object, reply) => {
                    try {
                        seek_frame.end (reply);
                    } catch (Error error) {
                        if (is_current (request) && !(error is IOError.CANCELLED)) {
                            view.report_animation_error (error);
                        }
                    }
                });
            } else {
                schedule_frame ();
            }
        }

        /** Temporarily stops playback without clearing the user request. */
        internal void suspend () {
            stop_timer ();
            advance_due = manual_advance = false;
            view?.update_playing (false);
        }

        /** Stops timed advancement while retaining the current frame. */
        internal void pause () {
            playback_requested = false;
            suspend ();
        }

        /** Advances the animation by one frame in the requested direction. */
        internal void step_frame () {
            pause ();
            if (view == null || !view.animated || view.state == ViewState.LOADING) {
                return;
            }
            manual_advance = advance_due = true;
            advance_when_ready ();
        }

        /** Moves to a specific zero-based animation frame. */
        internal async void seek_frame (int frame, Cancellable? cancel = null) throws Error {
            var source = view?.document;
            if (view == null || view.is_disposed () || source == null || !view.animated ||
                view.state == ViewState.LOADING || frame < 0 || frame >= source.frame_count) {
                throw new IOError.INVALID_ARGUMENT ("Frame is outside the active sequence");
            }
            stop_timer ();
            cancel_frame_work ();
            var stop = playback;
            ulong handler = cancel != null ? cancel.connect (() => stop.cancel ()) : 0;
            prefetched = null;
            advance_due = manual_advance = false;
            frame_pending = seeking = true;
            uint request = view.get_document_generation ();
            uint seek = playback_generation;
            try {
                var loaded = yield load_frame (source, frame, stop);
                stop.set_error_if_cancelled ();
                if (!is_current (request) || seek != playback_generation) {
                    throw new IOError.CANCELLED ("Frame request was replaced");
                }
                publish_frame (loaded, frame, frame + 1);
                stop.set_error_if_cancelled ();
                if (!is_current (request) || seek != playback_generation) {
                    throw new IOError.CANCELLED ("Frame request was replaced");
                }
            } finally {
                if (handler != 0) {
                    cancel.disconnect (handler);
                }
                if (is_current (request) && seek == playback_generation) {
                    frame_pending = seeking = false;
                    schedule_frame ();
                }
            }
        }

        /** Restarts the current frame timer after a preview preference change. */
        internal void refresh_timing (bool repeat_changed) {
            if (repeat_changed && view != null) {
                frames_presented = view.current_frame + 1;
            }
            stop_timer ();
            schedule_frame ();
        }

        /** Handles end-of-sequence repeat or stop behavior. */
        private bool playback_finished () {
            var owner = view;
            var source = owner?.document;
            if (owner == null || source == null || source.frame_count <= 1 ||
                owner.playback_loop_mode == PlaybackLoopMode.REPEAT) {
                return false;
            }
            var loops = owner.playback_loop_mode == PlaybackLoopMode.ONCE ? 1 : source.loop_count;
            return loops > 0 && frames_presented >= (int64) source.frame_count * loops;
        }

        /** Schedules the next frame according to its declared presentation duration. */
        private void schedule_frame () {
            if (view == null || view.is_disposed () || !view.playing || !view.get_mapped () ||
                view.state == ViewState.LOADING || seeking || view.is_presentation_pending () ||
                animation_timer != 0 || advance_due) {
                return;
            }
            var delay_ms = (frame_delay_us / (1000.0 * view.playback_rate)).clamp (10, uint.MAX);
            animation_timer = Timeout.add ((uint) delay_ms, () => {
                animation_timer = 0;
                if (playback_finished ()) {
                    pause ();
                } else {
                    advance_due = true;
                    advance_when_ready ();
                }
                return Source.REMOVE;
            });
            if (!playback_finished () && view.document != null &&
                view.document.preview.bytes.get_size () <= 64 * 1024 * 1024) {
                prefetch.begin ();
            }
        }

        /** Computes the next frame index, accounting for sequence bounds. */
        private int next_frame_index () {
            var source = view?.document;
            return source != null && source.frame_count > 1
                ? (view.current_frame + 1) % source.frame_count
                : (int) ((frames_presented + 1) % int.MAX);
        }

        /** Advances only after the next frame has been decoded successfully. */
        private void advance_when_ready () {
            if (view == null || view.is_presentation_pending () || !advance_due ||
                (!manual_advance && (!view.playing || !view.get_mapped ()))) {
                return;
            }
            if (prefetched == null) {
                prefetch.begin ();
                return;
            }
            var loaded = prefetched;
            prefetched = null;
            if (loaded.source != null &&
                !loaded.requested_decision.same_pixels (
                    PresentationOutput.inspect (view, view.presentation_policy, loaded.source.hdr))) {
                prefetch.begin ();
                return;
            }
            if (loaded.source != null) {
                var latest = PresentationOutput.inspect (view, view.presentation_policy, loaded.source.hdr);
                loaded.decision = loaded.decision.same_pixels (latest) ? latest :
                    PresentationOutput.failed (view.presentation_policy, loaded.source.hdr);
            }
            advance_due = manual_advance = false;
            publish_frame (loaded, next_frame_index (), frames_presented + 1);
            schedule_frame ();
        }

        /** Loads the requested frame asynchronously and rejects stale completions. */
        private async AnimationFrame load_frame (ImageDocument source, int index,
            Cancellable stop) throws Error {
            var frame = yield source.open_frame (index, stop);
            while (true) {
                if (view == null) {
                    throw new IOError.CANCELLED ("Viewer was disposed");
                }
                var decision = PresentationOutput.inspect (view, view.presentation_policy, frame.hdr);
                var requested = decision;
                stop.set_error_if_cancelled ();
                var cached = find_prepared (frame, decision);
                if (cached != null) {
                    return cached;
                }
                Gdk.Texture texture;
                try {
                    texture = yield PresentationOutput.render_texture (frame, decision, stop);
                } catch (Error error) {
                    if (decision.encoding == PresentationEncoding.WORKING || stop.is_cancelled () || view == null) {
                        throw error;
                    }
                    decision = PresentationOutput.failed (view.presentation_policy, frame.hdr);
                    texture = yield PresentationOutput.render_texture (frame, decision, stop);
                }
                stop.set_error_if_cancelled ();
                if (view == null) {
                    throw new IOError.CANCELLED ("Viewer was disposed");
                }
                var latest = PresentationOutput.inspect (view, view.presentation_policy, frame.hdr);
                if (!requested.same_pixels (latest)) {
                    continue;
                }
                var result = new AnimationFrame (texture, frame.frame_duration_us);
                result.source = frame;
                result.requested_decision = latest;
                result.decision = decision.same_pixels (latest) ? latest :
                    PresentationOutput.failed (view.presentation_policy, frame.hdr);
                return result;
            }
        }

        /** Queues nearby frames to reduce playback stalls. */
        private async void prefetch () {
            var source = view?.document;
            if (source == null || prefetched != null || frame_pending) {
                return;
            }
            frame_pending = true;
            int index = next_frame_index ();
            uint request = view.get_document_generation ();
            uint seek = playback_generation;
            var stop = playback;
            try {
                var loaded = yield load_frame (source, index, stop);
                if (is_current (request) && seek == playback_generation) {
                    prefetched = loaded;
                }
            } catch (Error error) {
                if (!stop.is_cancelled () && is_current (request) && seek == playback_generation) {
                    var owner = view;
                    pause ();
                    owner.report_animation_error (error);
                }
            } finally {
                if (is_current (request) && seek == playback_generation) {
                    frame_pending = false;
                    advance_when_ready ();
                }
            }
        }
    }
}
