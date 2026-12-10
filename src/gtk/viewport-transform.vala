namespace ImageKit {
    /** Shared quarter-turn, mirror and scale transform for snapshots and pixel hit testing. */
    internal struct ViewportTransform {
        /** Horizontal viewport center in logical units. */
        public double center_x;
        /** Vertical viewport center in logical units. */
        public double center_y;
        /** Horizontal image offset before orientation. */
        public double offset_x;
        /** Vertical image offset before orientation. */
        public double offset_y;
        /** Image-to-logical-unit scale. */
        public double scale;
        /** Number of clockwise quarter turns. */
        public int turns;
        /** Whether the source is mirrored horizontally. */
        public bool flipped_x;
        /** Whether the source is mirrored vertically. */
        public bool flipped_y;

        /** Captures a valid image viewport in GTK logical units. */
        public ViewportTransform (double center_x, double center_y, double offset_x,
                                  double offset_y, double scale, int turns,
                                  bool flipped_x, bool flipped_y) {
            this.center_x = center_x;
            this.center_y = center_y;
            this.offset_x = offset_x;
            this.offset_y = offset_y;
            this.scale = scale;
            this.turns = turns;
            this.flipped_x = flipped_x;
            this.flipped_y = flipped_y;
        }

        /** Inverts rotation and mirroring, including an optional outer crop rotation. */
        public void to_image (double widget_x, double widget_y, out double image_x,
                              out double image_y, double angle = 0) {
            double x = widget_x - center_x;
            double y = widget_y - center_y;
            if (angle != 0) {
                double radians = angle * Math.PI / 180;
                double cosine = Math.cos (radians);
                double sine = Math.sin (radians);
                double rotated_x = cosine * x + sine * y;
                y = -sine * x + cosine * y;
                x = rotated_x;
            }
            for (var turn = 0; turn < turns; turn++) {
                double old_x = x;
                x = y;
                y = -old_x;
            }
            image_x = ((flipped_x ? -x : x) - offset_x) / scale;
            image_y = ((flipped_y ? -y : y) - offset_y) / scale;
        }

#if !TILE_COVERAGE_TEST
        /** Projects original image pixel edges into GTK logical coordinates. */
        public void to_widget (double image_x, double image_y, out double widget_x,
                               out double widget_y) {
            double x = image_x * scale + offset_x;
            double y = image_y * scale + offset_y;
            if (flipped_x) {
                x = -x;
            }
            if (flipped_y) {
                y = -y;
            }
            for (var turn = 0; turn < turns; turn++) {
                double old_x = x;
                x = -y;
                y = old_x;
            }
            widget_x = x + center_x;
            widget_y = y + center_y;
        }
#endif
    }
}
