namespace ImageKit {
    /** Shared native source protection and atomic export publication boundary. */
    internal sealed class ExportTransaction : Object {
        /** Maximum complete-buffer publication size for non-native destinations. */
        internal const int64 MAX_EXPORT_BYTES = 268435456;

        /** Pins and verifies a native source before beginning a destination transaction. */
        [CCode (cname = "image_export_prepare_async",
                finish_name = "image_export_prepare_finish",
                cheader_filename = "export-transfer.h")]
        internal static extern async void* prepare_export (File source, File destination,
                                                           Cancellable stop) throws Error;

        /** Releases the source descriptor or token retained for export protection. */
        [CCode (cname = "image_export_source_free", cheader_filename = "export-transfer.h")]
        internal static extern void release_export_source (void* protected_source);

        /** Returns a staging input referring to the original retained native inode. */
        [CCode (cname = "image_export_source_file", cheader_filename = "export-transfer.h")]
        internal static extern File pinned_file (void* protected_source);

        /** Transfers a completed worker export using safe native/remote publication semantics. */
        [CCode (cname = "image_export_transfer_async",
                finish_name = "image_export_transfer_finish", cheader_filename = "export-transfer.h")]
        internal static extern async Bytes? transfer_output (string path, File destination,
                                                             void* protected_source,
                                                             int64 limit, Cancellable stop)
            throws Error;
    }
}
