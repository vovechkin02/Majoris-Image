namespace ImageKit {
    /** Creates a linear-sRGB GTK texture from validated working samples. */
    [CCode (cname = "image_texture_new", cheader_filename = "image-texture.h")]
    private extern static Gdk.Texture create_texture (Bytes bytes, int width, int height,
        size_t stride);

    /** Creates a PQ GTK texture from already converted Rec.2100 samples. */
    [CCode (cname = "image_texture_new_pq", cheader_filename = "image-texture.h")]
    private extern static Gdk.Texture? create_pq_texture (Bytes bytes, int width, int height,
        size_t stride);

    /** Converts immutable working samples to PQ on a background thread. */
    [CCode (cname = "image_hdr_prepare_async", finish_name = "image_hdr_prepare_finish",
        cheader_filename = "image-texture.h")]
    private extern static async Bytes prepare_hdr (Bytes bytes, Cancellable stop) throws Error;

    /** Wraps an ImageKit pixel buffer for SDR previews and filmstrips. */
    internal static Gdk.Texture texture_for_pixels (PixelBuffer buffer) {
        return create_texture (buffer.bytes, buffer.width, buffer.height, buffer.stride);
    }

    /** Builds the selected color texture without retagging linear samples as PQ. */
    internal static async Gdk.Texture presentation_texture_for_pixels (PixelBuffer buffer,
        bool hdr_texture, Cancellable stop) throws Error {
        stop.set_error_if_cancelled ();
        if (!hdr_texture) {
            return texture_for_pixels (buffer);
        }
        var bytes = yield prepare_hdr (buffer.bytes, stop);
        stop.set_error_if_cancelled ();
        var texture = create_pq_texture (bytes, buffer.width, buffer.height, buffer.stride);
        if (texture == null) {
            throw new ImageError.INVALID_RESPONSE ("Invalid HDR presentation texture");
        }
        return texture;
    }
}
