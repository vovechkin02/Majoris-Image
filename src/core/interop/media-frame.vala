namespace ImageKit {
    /**
     * Immutable, oriented still frame supplied by a media decoder. Samples are native-endian
     * float32 RGBA, straight alpha, linear sRGB primaries with D65 white, and one reference
     * white unit per 203 nits for HDR. The producer performs YUV, transfer, gamut, range,
     * orientation and alpha conversion. This object never owns a decoder or a media session.
     */
    public sealed class MediaFrame : Object {
        /** Decoded pixels retained by reference, without a copy. */
        public PixelBuffer pixels { get; private set; }
        /** Producer-declared source dynamic range, independent of sample extrema. */
        public bool hdr { get; private set; }
        /** Presentation timestamp in microseconds, or -1 when unavailable. */
        public int64 timestamp_us { get; private set; }
        /** Presentation duration in microseconds, or -1 when unavailable. */
        public int64 duration_us { get; private set; }

        /** Captures a decoded frame; pixel values are checked by the isolated processing worker. */
        public MediaFrame (PixelBuffer pixels, bool hdr, int64 timestamp_us = -1,
                           int64 duration_us = -1) throws IOError {
            if (timestamp_us < -1 || duration_us < -1 || duration_us == 0) {
                throw new IOError.INVALID_ARGUMENT ("Invalid media frame timing");
            }
            this.pixels = pixels;
            this.hdr = hdr;
            this.timestamp_us = timestamp_us;
            this.duration_us = duration_us;
        }
    }
}
