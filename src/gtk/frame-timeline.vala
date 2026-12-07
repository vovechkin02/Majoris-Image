namespace ImageKit {
    /** A resumable cumulative timing index retaining only verified frame boundaries. */
    internal sealed class FrameTimeline : Object {
        /** Matches the manifest's maximum selectable image count. */
        internal const int MAX_FRAMES = 100001;
        /** Number of frames indexed by one interactive scan step. */
        internal const int SCAN_BATCH = 64;
        // Keep microseconds exactly representable by the GTK double-valued adjustment.
        private const int64 MAX_DURATION_US = 9007199254740991L;
        private int64[] boundaries;
        private bool timing_unavailable;
        /** Number of consecutive frames with validated timing. */
        internal int indexed_count { get; private set; }
        /** True when the complete source timeline has been indexed. */
        internal bool complete {
            get { return indexed_count == boundaries.length - 1; }
        }
        /** End of the verified prefix, in microseconds. */
        internal int64 duration_us {
            get { return boundaries[indexed_count]; }
        }

        /** Allocates a bounded timing table without decoding any frames. */
        internal FrameTimeline (int count) throws Error {
            if (count < 2 || count > MAX_FRAMES) {
                throw new IOError.NOT_SUPPORTED ("Time index exceeds the source manifest limit");
            }
            boundaries = new int64[count + 1];
        }

        /** Extends the verified prefix; cancellation retains previously completed entries. */
        internal async void extend (ImageDocument source, int limit, Cancellable stop)
                                    throws Error {
            if (!source.animated || source.frame_count != boundaries.length - 1 || limit < 1) {
                throw new IOError.INVALID_ARGUMENT ("Timing index does not match the source");
            }
            var end = indexed_count + int.min (limit, source.frame_count - indexed_count);
            int64[]? container_durations = null;
            if (!timing_unavailable) {
                try {
                    container_durations = yield source.read_frame_durations (stop);
                    stop.set_error_if_cancelled ();
                } catch (ImageError.UNSUPPORTED error) {
                    // Not every native/custom decoder exposes an exact header timeline.
                    timing_unavailable = true;
                } catch (ImageError.CODEC_MISSING error) {
                    // Retain the established per-frame route on reduced installations.
                    timing_unavailable = true;
                } catch (ImageError.DECODE error) {
                    if (error.message != "Unknown decoder operation") {
                        throw error;
                    }
                    timing_unavailable = true;
                }
            }
            while (indexed_count < end) {
                stop.set_error_if_cancelled ();
                var index = indexed_count;
                int64 delay_us;
                int64 timestamp_us = 0;
                if (container_durations != null) {
                    delay_us = container_durations[index];
                } else {
                    var frame = yield source.open_preview_index (index, 1, stop);
                    delay_us = frame.frame_duration_us;
                    timestamp_us = frame.frame_timestamp_us;
                }
                stop.set_error_if_cancelled ();
                if (delay_us <= 0 || delay_us > MAX_DURATION_US - boundaries[index] ||
                    (timestamp_us > 0 &&
                    Math.fabs ((double) timestamp_us - boundaries[index]) > 1000)) {
                    throw new IOError.INVALID_DATA ("Frame timing is missing or discontinuous");
                }
                boundaries[index + 1] = boundaries[index] + delay_us;
                indexed_count++;
            }
        }

        /** Returns a known boundary, including the end of the verified prefix. */
        internal int64 boundary_at (int index) {
            return index >= 0 && index <= indexed_count ? boundaries[index] : -1;
        }

        /** Returns the beginning of a verified frame in microseconds. */
        internal int64 start_at (int index) {
            return index >= 0 && index < indexed_count ? boundaries[index] : -1;
        }

        /** Finds the frame containing a timestamp in the verified half-open interval. */
        internal int index_at (int64 timestamp_us) throws Error {
            if (timestamp_us < 0 || timestamp_us >= duration_us) {
                throw new IOError.INVALID_ARGUMENT ("Timestamp is outside the indexed prefix");
            }
            var lower = 0;
            var upper = indexed_count;
            while (upper - lower > 1) {
                var middle = lower + (upper - lower) / 2;
                if (boundaries[middle] <= timestamp_us) {
                    lower = middle;
                } else {
                    upper = middle;
                }
            }
            return lower;
        }
    }
}
