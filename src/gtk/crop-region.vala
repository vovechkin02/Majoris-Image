namespace ImageKit {
    /** Integer pixel-edge rectangle in source or oriented image coordinates. */
    internal struct CropRegion {
        /** Left edge in image pixels. */
        public int x;
        /** Top edge in image pixels. */
        public int y;
        /** Horizontal extent in image pixels. */
        public int width;
        /** Vertical extent in image pixels. */
        public int height;

        /** Constructs a rectangle with explicit pixel edges and extents. */
        public CropRegion (int x, int y, int width, int height) {
            this.x = x;
            this.y = y;
            this.width = width;
            this.height = height;
        }

        /** Checks positive extents and containment without overflowing edge arithmetic. */
        public bool valid (int image_width, int image_height) {
            return PixelRegion (x, y, width, height).is_within (image_width, image_height);
        }

        /** Compares the exact selected pixel rectangle. */
        public bool equals (CropRegion other) {
            return x == other.x && y == other.y && width == other.width && height == other.height;
        }

        /** Rotates pixel edges clockwise, then applies display-axis mirrors. */
        public CropRegion orient (int image_width, int image_height, int turns,
                                  bool flip_x, bool flip_y) {
            CropRegion result = this;
            switch (turns) {
                case 1:
                    result = CropRegion (image_height - y - height, x, height, width);
                    break;
                case 2:
                    result = CropRegion (image_width - x - width,
                        image_height - y - height, width, height);
                    break;
                case 3:
                    result = CropRegion (y, image_width - x - width, height, width);
                    break;
            }
            var oriented_width = turns % 2 == 0 ? image_width : image_height;
            var oriented_height = turns % 2 == 0 ? image_height : image_width;
            if (flip_x) {
                result.x = oriented_width - result.x - result.width;
            }
            if (flip_y) {
                result.y = oriented_height - result.y - result.height;
            }
            return result;
        }

        /** Undoes display-axis mirrors and rotation to recover the original pixel edges. */
        public CropRegion unorient (int image_width, int image_height, int turns,
                                    bool flip_x, bool flip_y) {
            var oriented_width = turns % 2 == 0 ? image_width : image_height;
            var oriented_height = turns % 2 == 0 ? image_height : image_width;
            CropRegion result = this;
            if (flip_x) {
                result.x = oriented_width - x - width;
            }
            if (flip_y) {
                result.y = oriented_height - y - height;
            }
            return result.orient (oriented_width, oriented_height, (4 - turns) % 4,
                false, false);
        }

        /** Fits the largest whole-pixel rectangle with the ratio inside this rectangle. */
        public CropRegion fit (double ratio) {
            if (ratio == 0 || width < 1 || height < 1) {
                return this;
            }
            var fitted_width = width;
            var fitted_height = height;
            if ((double) width / height > ratio) {
                fitted_width = (int) Math.round ((height * ratio).clamp (1, width));
            } else {
                fitted_height = (int) Math.round ((width / ratio).clamp (1, height));
            }
            return CropRegion (x + (width - fitted_width) / 2,
                y + (height - fitted_height) / 2, fitted_width, fitted_height);
        }

        /** Creates a whole-pixel rectangle anchored at the starting drag corner. */
        public static CropRegion from_drag (double start_x, double start_y, double end_x,
                                           double end_y, int image_width, int image_height,
                                           double ratio) {
            var x0 = (int) Math.round (start_x.clamp (0, image_width));
            var y0 = (int) Math.round (start_y.clamp (0, image_height));
            var x1 = (int) Math.round (end_x.clamp (0, image_width));
            var y1 = (int) Math.round (end_y.clamp (0, image_height));
            var left = int.min (int.min (x0, x1), image_width - 1);
            var top = int.min (int.min (y0, y1), image_height - 1);
            var width = int.max (1, int.max (x1, x0) - int.min (x1, x0));
            var height = int.max (1, int.max (y1, y0) - int.min (y1, y0));
            var bounds = CropRegion (left, top, width, height);
            var fitted = bounds.fit (ratio);
            fitted.x = end_x < start_x ? left + bounds.width - fitted.width : left;
            fitted.y = end_y < start_y ? top + bounds.height - fitted.height : top;
            return fitted;
        }

        /** Moves a selection without changing its dimensions or leaving the image. */
        public CropRegion move (double dx, double dy, int image_width, int image_height) {
            return CropRegion ((int) Math.round ((x + dx).clamp (0, image_width - width)),
                (int) Math.round ((y + dy).clamp (0, image_height - height)), width, height);
        }

        /** Resizes the indicated edges, preserving the opposing anchor and optional ratio. */
        public CropRegion resize (int horizontal, int vertical, double dx, double dy,
                                  int image_width, int image_height, double ratio) {
            var anchor_x = horizontal < 0 ? x + width : x;
            var anchor_y = vertical < 0 ? y + height : y;
            var max_width = horizontal < 0 ? anchor_x : image_width - anchor_x;
            var max_height = vertical < 0 ? anchor_y : image_height - anchor_y;
            var center_x = x + width / 2.0;
            var center_y = y + height / 2.0;
            if (horizontal == 0) {
                max_width = int.max (1, (int) (2 * double.min (center_x, image_width - center_x)));
            }
            if (vertical == 0) {
                max_height = int.max (1,
                    (int) (2 * double.min (center_y, image_height - center_y)));
            }
            var new_width = horizontal == 0 ? width :
                (int) Math.round ((width + horizontal * dx).clamp (1, max_width));
            var new_height = vertical == 0 ? height :
                (int) Math.round ((height + vertical * dy).clamp (1, max_height));
            if (ratio != 0) {
                if (horizontal == 0) {
                    new_width = max_width;
                }
                if (vertical == 0) {
                    new_height = max_height;
                }
                var fitted = CropRegion (0, 0, new_width, new_height).fit (ratio);
                new_width = fitted.width;
                new_height = fitted.height;
            }
            var left = horizontal < 0 ? anchor_x - new_width : anchor_x;
            var top = vertical < 0 ? anchor_y - new_height : anchor_y;
            if (horizontal == 0) {
                left = ((int) Math.round (center_x - new_width / 2.0)).clamp (0,
                    image_width - new_width);
            }
            if (vertical == 0) {
                top = ((int) Math.round (center_y - new_height / 2.0)).clamp (0,
                    image_height - new_height);
            }
            return CropRegion (left, top, new_width, new_height);
        }
    }
}
