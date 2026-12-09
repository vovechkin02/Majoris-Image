namespace ImageKit {
    /** Orchestrates the shared SDR pixel kernel inside the isolated worker. */
    internal class ToneMapper : Object {
        /** Converts original working pixels without modifying the source or alpha. */
        internal static Vips.Image map (Vips.Image input,
            ToneMappingMode mode = ToneMappingMode.AUTOMATIC) throws Error {
            return ImageNative.tone_map (input, (int) mode);
        }
    }
}
