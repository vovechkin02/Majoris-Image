/** Native discovery operations used by the build-time desktop registration tool. */
namespace ImageRegistrationNative {
    /** Returns the reproducible baseline MIME list. */
    [CCode (cname = "image_codec_desktop_baseline", cheader_filename = "bridge.h",
        array_length = false, array_null_terminated = true)]
    public string[] desktop_baseline ();

    /** Returns the installed native reader and writer catalog. */
    [CCode (cname = "image_codec_catalog_json", cheader_filename = "bridge.h")]
    public string codec_catalog_json ();

    /** Returns installed Glycin loader declarations in deterministic order. */
    [CCode (cname = "image_discover_glycin_loaders", cheader_filename = "glycin-discovery.h",
        array_length = false, array_null_terminated = true)]
    public string[] discover_glycin ();

    /** Compares external MIME aliases using the same rules as the core. */
    [CCode (cname = "image_mime_matches", cheader_filename = "glycin-discovery.h")]
    public bool same_mime (string first, string second);

    /** Native HEIF decoder compression identities. */
    [CCode (cname = "enum heif_compression_format", cheader_filename = "libheif/heif.h",
        cprefix = "heif_compression_", has_type_id = false)]
    public enum CompressionFormat {
        HEVC,
        AV1
    }

    /** Checks whether the requested HEIF compression decoder is installed. */
    [CCode (cname = "heif_have_decoder_for_format", cheader_filename = "libheif/heif.h")]
    public int have_decoder (CompressionFormat format);
}
