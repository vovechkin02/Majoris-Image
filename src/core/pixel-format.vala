namespace ImageKit {
    /** Packed native-endian storage for a mutable raster; integer RGB uses sRGB encoding. */
    public enum PixelFormat {
        /** Opaque 8-bit sRGB channels. */
        RGB8,
        /** 8-bit sRGB and straight linear alpha. */
        RGBA8,
        /** Opaque 16-bit sRGB channels. */
        RGB16,
        /** 16-bit sRGB and straight linear alpha. */
        RGBA16,
        /** Linear-sRGB binary16 RGB and straight alpha. */
        RGBA16F,
        /** Linear-sRGB binary32 RGB and straight alpha. */
        RGBA32F;

        /** Returns the packed pixel width, or zero for an invalid enum value. */
        public int bytes_per_pixel () {
            switch (this) {
                case RGB8:
                    return 3;
                case RGBA8:
                    return 4;
                case RGB16:
                    return 6;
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

        /** Reports whether the storage includes an independently writable alpha channel. */
        public bool has_alpha () {
            return this == RGBA8 || this == RGBA16 || is_floating_point ();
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
