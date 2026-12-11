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
            if (document.raw_state == RawState.RAW_PREVIEW_AVAILABLE ||
                (document.timed_sequence && !document.animated)) {
                throw new ImageError.UNSUPPORTED ("The original selected pixels are unavailable");
            }
            this.document = document;
            this.region = region;
            this.rotation = rotation;
            this.flip_x = flip_x;
            this.flip_y = flip_y;
        }

        /** Builds the private compatibility recipe from the validated integer rectangle. */
        private RenderOptions create_recipe () {
            var recipe = new RenderOptions ();
            recipe.crop_x = (double) region.x / document.width;
            recipe.crop_y = (double) region.y / document.height;
            recipe.crop_width = (double) region.width / document.width;
            recipe.crop_height = (double) region.height / document.height;
            recipe.turns = (int) rotation;
            recipe.flip_x = flip_x;
            recipe.flip_y = flip_y;
            return recipe;
        }

        /** Renders original pixels into a bounded preview without converting HDR to SDR. */
        public async PixelBuffer render_preview (int edge = 1600,
                                                Cancellable? cancel = null) throws Error {
            return yield document.render_edit (create_recipe (), edge, false, cancel);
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
                pixels = yield document.render_edit (create_recipe (), edge, false, cancel);
            } else {
                pixels = yield document.render_crop_pixels (create_recipe (), cancel);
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
            // Undo output-axis mirrors before undoing the quarter turn on pixel edges.
            int x = flip_x ? width - selection.x - selection.width : selection.x;
            int y = flip_y ? height - selection.y - selection.height : selection.y;
            int w = selection.width;
            int h = selection.height;
            PixelRegion original;
            switch (rotation) {
                case CropRotation.CLOCKWISE_90:
                    original = PixelRegion (y, region.height - x - w, h, w);
                    break;
                case CropRotation.CLOCKWISE_180:
                    original = PixelRegion (region.width - x - w, region.height - y - h, w, h);
                    break;
                case CropRotation.CLOCKWISE_270:
                    original = PixelRegion (region.width - y - h, x, h, w);
                    break;
                default:
                    original = PixelRegion (x, y, w, h);
                    break;
            }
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

        /** Exports directly from the selected original source using the typed encoder policy. */
        public async void export_to (File destination, ConversionOptions options,
                                     Cancellable? cancel = null) throws Error {
            var settings = options.to_encoder_options ();
            yield new EncoderRegistry ().encode_document_typed (document, destination, settings,
                create_recipe (), cancel);
        }
    }
}
