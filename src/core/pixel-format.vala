namespace ImageKit {
    /** Packed native-endian storage for a mutable raster; integer RGB uses sRGB encoding. */
    public enum PixelFormat {
        /** 8-bit sRGB and straight linear alpha. */
        RGBA8,
        /** 16-bit sRGB and straight linear alpha. */
        RGBA16,
        /** Linear-sRGB binary16 RGB and straight alpha. */
        RGBA16F,
        /** Linear-sRGB binary32 RGB and straight alpha. */
        RGBA32F;

        /** Returns the packed pixel width, or zero for an invalid enum value. */
        public int bytes_per_pixel () {
            switch (this) {
                case RGBA8:
                    return 4;
                case RGBA16:
                case RGBA16F:
                    return 8;
                case RGBA32F:
                    return 16;
                default:
                    return 0;
            }
        }

        /** Reports whether the storage can represent extended linear RGB values. */
        public bool is_floating_point () {
            return this == RGBA16F || this == RGBA32F;
        }
    }

    /** Straight-alpha linear-sRGB sample; HDR uses the canonical reference white. */
    public struct PixelColor {
        /** Linear red channel. */
        public float red;
        /** Linear green channel. */
        public float green;
        /** Linear blue channel. */
        public float blue;
        /** Linear opacity from zero through one. */
        public float alpha;

        /** Creates a sample; storage-specific validation occurs on write. */
        public PixelColor (float red, float green, float blue, float alpha = 1.0f) {
            this.red = red;
            this.green = green;
            this.blue = blue;
            this.alpha = alpha;
        }
    }
}
