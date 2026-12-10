namespace ImageKit {
    /** Orchestrates the shared SDR pixel kernel inside the isolated worker. */
    internal class ToneMapper : Object {
        /** Standard CICP identifier for Rec.2020 primaries. */
        private const int REC2020_PRIMARIES = 9;
        /** Standard CICP identifier for Display P3 primaries. */
        private const int DISPLAY_P3_PRIMARIES = 12;

        /** Converts original working pixels without modifying the source or alpha. */
        internal static Vips.Image map (Vips.Image input,
            ToneMappingMode mode = ToneMappingMode.AUTOMATIC) throws Error {
            return ImageNative.tone_map (input, (int) mode);
        }

        /** Maps HDR in the effective SDR destination gamut, not the display gamut. */
        internal static Vips.Image map_for_export (Vips.Image input, ToneMappingMode mode,
                                                   EncoderColorProfile profile) throws Error {
            switch (profile) {
                case EncoderColorProfile.DISPLAY_P3:
                    return ImageNative.tone_map_for_primaries (input, (int) mode, DISPLAY_P3_PRIMARIES);
                case EncoderColorProfile.REC2020_SDR:
                    return ImageNative.tone_map_for_primaries (input, (int) mode, REC2020_PRIMARIES);
                case EncoderColorProfile.ADOBE_RGB:
                case EncoderColorProfile.PROPHOTO:
                case EncoderColorProfile.SOURCE:
                    return ImageNative.tone_map_for_profile (input, (int) mode, profile.token ());
                default:
                    return map (input, mode);
            }
        }
    }
}
