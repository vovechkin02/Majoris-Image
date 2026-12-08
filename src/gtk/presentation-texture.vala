namespace ImageKit {
    /** Creates a linear-sRGB GTK texture from validated working samples. */
    [CCode (cname = "image_texture_new", cheader_filename = "image-texture.h")]
    private extern static Gdk.Texture create_texture (Bytes bytes, int width, int height,
        size_t stride);

    /** Creates a correctly tagged GTK texture from already converted samples. */
    [CCode (cname = "image_texture_new_presentation", cheader_filename = "image-texture.h")]
    private extern static Gdk.Texture? create_presentation_texture (Bytes bytes, int width, int height,
        size_t stride, int encoding);

    /** Converts immutable working samples to the selected encoding on a background thread. */
    [CCode (cname = "image_presentation_prepare_with_tone_async", finish_name = "image_presentation_prepare_finish",
        cheader_filename = "image-texture.h")]
    private extern static async Bytes prepare_presentation (Bytes bytes, int encoding, int tone,
        Cancellable stop) throws Error;

    /** Wraps an ImageKit pixel buffer for SDR previews and filmstrips. */
    internal static Gdk.Texture texture_for_pixels (PixelBuffer buffer) {
        return create_texture (buffer.bytes, buffer.width, buffer.height, buffer.stride);
    }

    /** Builds the selected color texture without relabeling unconverted samples. */
    internal static async Gdk.Texture presentation_texture_for_encoding (PixelBuffer buffer,
        PresentationEncoding encoding, Cancellable stop, string tone_mode = "automatic") throws Error {
        stop.set_error_if_cancelled ();
        if (encoding == PresentationEncoding.WORKING) {
            return texture_for_pixels (buffer);
        }
        var tone = tone_mode == "highlights" ? 1 : tone_mode == "bright" ? 2 : 0;
        var bytes = yield prepare_presentation (buffer.bytes, (int) encoding, tone, stop);
        stop.set_error_if_cancelled ();
        var texture = create_presentation_texture (bytes, buffer.width, buffer.height, buffer.stride,
            (int) encoding);
        if (texture == null) {
            throw new ImageError.INVALID_RESPONSE ("Invalid color presentation texture");
        }
        return texture;
    }

    /** Retains the internal PQ/SDR convenience used by existing consumers and tests. */
    internal static async Gdk.Texture presentation_texture_for_pixels (PixelBuffer buffer,
        bool hdr_texture, Cancellable stop) throws Error {
        return yield presentation_texture_for_encoding (buffer, hdr_texture ? PresentationEncoding.PQ :
            PresentationEncoding.WORKING, stop);
    }
}
