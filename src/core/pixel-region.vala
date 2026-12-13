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

        /** Maps a valid source rectangle into rotated and then mirrored output axes. */
        public PixelRegion orient (int image_width, int image_height, CropRotation rotation,
                                   bool flip_x = false, bool flip_y = false) {
            if (!is_within (image_width, image_height) || (int) rotation < 0 || (int) rotation > 3) {
                return PixelRegion (0, 0, 0, 0);
            }
            PixelRegion result = this;
            switch (rotation) {
                case CropRotation.CLOCKWISE_90:
                    result = PixelRegion (image_height - y - height, x, height, width);
                    break;
                case CropRotation.CLOCKWISE_180:
                    result = PixelRegion (image_width - x - width, image_height - y - height,
                        width, height);
                    break;
                case CropRotation.CLOCKWISE_270:
                    result = PixelRegion (y, image_width - x - width, height, width);
                    break;
                default:
                    break;
            }
            var oriented_width = (int) rotation % 2 == 0 ? image_width : image_height;
            var oriented_height = (int) rotation % 2 == 0 ? image_height : image_width;
            if (flip_x) {
                result.x = oriented_width - result.x - result.width;
            }
            if (flip_y) {
                result.y = oriented_height - result.y - result.height;
            }
            return result;
        }

        /** Inverts output mirrors and rotation; invalid rectangles return an empty region. */
        public PixelRegion unorient (int image_width, int image_height, CropRotation rotation,
                                     bool flip_x = false, bool flip_y = false) {
            if ((int) rotation < 0 || (int) rotation > 3) {
                return PixelRegion (0, 0, 0, 0);
            }
            var oriented_width = (int) rotation % 2 == 0 ? image_width : image_height;
            var oriented_height = (int) rotation % 2 == 0 ? image_height : image_width;
            if (!is_within (oriented_width, oriented_height)) {
                return PixelRegion (0, 0, 0, 0);
            }
            PixelRegion result = this;
            if (flip_x) {
                result.x = oriented_width - x - width;
            }
            if (flip_y) {
                result.y = oriented_height - y - height;
            }
            return result.orient (oriented_width, oriented_height,
                (CropRotation) ((4 - (int) rotation) % 4));
        }
    }
}
