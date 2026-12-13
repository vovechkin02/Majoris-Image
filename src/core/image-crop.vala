namespace ImageKit {
    /** Immutable rectangular crop of one selected original-resolution image. */
    public sealed class ImageCrop : Object {
        /** Selected still, page or composited frame; retained independently of the viewer. */
        public ImageDocument document { get; private set; }
        /** Rectangle in EXIF-oriented original-image pixel edges. */
        public PixelRegion region { get; private set; }
        /** Clockwise rotation applied to the selected pixels. */
        public CropRotation rotation { get; private set; }
        /** Mirror across the horizontal display axis after rotation. */
        public bool flip_x { get; private set; }
        /** Mirror across the vertical display axis after rotation. */
        public bool flip_y { get; private set; }
        /** Exact output width, independent of the viewer's zoom or preview size. */
        public int width {
            get {
                return (int) rotation % 2 == 0 ? region.width : region.height;
            }
        }
        /** Exact output height, independent of the viewer's zoom or preview size. */
        public int height {
            get {
                return (int) rotation % 2 == 0 ? region.height : region.width;
            }
        }
        /** Dynamic range of the original selected pixels, not the display presentation. */
        public ImageDynamicRange dynamic_range {
            get {
                return document.hdr ? ImageDynamicRange.HDR : ImageDynamicRange.SDR;
            }
        }

        /** Captures validated geometry without decoding pixels or modifying the source. */
        public ImageCrop (ImageDocument document, PixelRegion region,
                          CropRotation rotation = CropRotation.NONE,
                          bool flip_x = false, bool flip_y = false) throws Error {
            if (!region.is_within (document.width, document.height) ||
                (int) rotation < 0 || (int) rotation > 3) {
                throw new IOError.INVALID_ARGUMENT ("Invalid original-image crop geometry");
            }
            if (document.timed_sequence && !document.animated) {
                throw new ImageError.UNSUPPORTED ("The original selected pixels are unavailable");
            }
            this.document = document;
            this.region = region;
            this.rotation = rotation;
            this.flip_x = flip_x;
            this.flip_y = flip_y;
        }

        /** Builds exact source geometry from the validated selection. */
        internal RenderOptions create_geometry () {
            var geometry = new RenderOptions ();
            if (region.x != 0 || region.y != 0 || region.width != document.width ||
                region.height != document.height) {
                geometry.region = region;
            }
            geometry.rotation = rotation;
            geometry.flip_x = flip_x;
            geometry.flip_y = flip_y;
            return geometry;
        }

        /** Renders original pixels into a bounded preview without converting HDR to SDR. */
        public async PixelBuffer render_preview (int edge = 1600,
                                                Cancellable? cancel = null) throws Error {
            return yield document.render_edit (create_geometry (), edge, false, cancel);
        }

        /** Returns exact canonical pixels or fails when the immutable-buffer budget is exceeded. */
        public async PixelBuffer render_pixels (Cancellable? cancel = null) throws Error {
            cancel?.set_error_if_cancelled ();
            if (!PixelBuffer.supports_dimensions (width, height)) {
                throw new ImageError.MEMORY ("Crop exceeds the immutable pixel buffer budget");
            }
            var route = DecoderRoute.from_label (document.decoder);
            bool fallback = route == DecoderRoute.FALLBACK ||
                (document.animated && document.mime_type == "image/apng" &&
                document.decoder != "apng-native");
            PixelBuffer pixels;
            int edge = int.max (width, height);
            if (fallback && edge <= 4096) {
                // The file-backed fallback geometry route requires a positive edge.
                // An edge equal to the exact output extent must not resample the crop.
                pixels = yield document.render_edit (create_geometry (), edge, false, cancel);
            } else {
                pixels = yield document.render_crop_pixels (create_geometry (), cancel);
            }
            if (pixels.width != width || pixels.height != height) {
                throw new ImageError.INVALID_RESPONSE ("Crop did not return its exact pixel dimensions");
            }
            return pixels;
        }

        /** Renders an exact bounded rectangle in the oriented crop's output coordinates. */
        public async PixelBuffer render_region (PixelRegion selection,
                                                Cancellable? cancel = null) throws Error {
            if (!selection.is_within (width, height)) {
                throw new IOError.INVALID_ARGUMENT ("Region is outside the crop output");
            }
            if (!PixelBuffer.supports_dimensions (selection.width, selection.height)) {
                throw new ImageError.MEMORY ("Crop region exceeds the canonical snapshot budget");
            }
            var original = selection.unorient (region.width, region.height, rotation, flip_x, flip_y);
            original.x += region.x;
            original.y += region.y;
            var part = new ImageCrop (document, original, rotation, flip_x, flip_y);
            int edge = int.max (selection.width, selection.height);
            // A bounded edge also supports the fallback worker's rotated-region contract.
            PixelBuffer pixels;
            if (edge <= 4096) {
                pixels = yield part.render_preview (edge, cancel);
            } else {
                pixels = yield part.render_pixels (cancel);
            }
            if (pixels.width != selection.width || pixels.height != selection.height) {
                throw new ImageError.INVALID_RESPONSE ("Crop region did not return exact dimensions");
            }
            return pixels;
        }
    }
}
