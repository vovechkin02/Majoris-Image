namespace ImageKit {
    /** Rectangle in original image pixel coordinates, with positive extents. */
    public struct PixelRegion {
        /** Left pixel edge. */
        public int x;
        /** Top pixel edge. */
        public int y;
        /** Horizontal extent in pixels. */
        public int width;
        /** Vertical extent in pixels. */
        public int height;

        /** Constructs a rectangle; validate against the intended image before use. */
        public PixelRegion (int x, int y, int width, int height) {
            this.x = x;
            this.y = y;
            this.width = width;
            this.height = height;
        }

        /** Tests containment without overflowing edge arithmetic. */
        public bool is_within (int image_width, int image_height) {
            return x >= 0 && y >= 0 && width > 0 && height > 0 &&
                width <= image_width && height <= image_height &&
                x <= image_width - width && y <= image_height - height;
        }
    }
}
