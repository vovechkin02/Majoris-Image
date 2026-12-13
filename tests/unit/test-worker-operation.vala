using ImageKit;

/** Verifies current operation identities, round trips and retired token rejection. */
private void verify_tokens () {
    assert (WorkerOperation.parse ("codecs") == WorkerOperation.CODECS);
    assert (WorkerOperation.CODECS.token () == "codecs");
    assert (WorkerOperation.parse ("colour-probe") == WorkerOperation.COLOR_PROBE);
    assert (WorkerOperation.COLOR_PROBE.token () == "colour-probe");
    assert (WorkerOperation.parse ("capture-editable-metadata") == WorkerOperation.CAPTURE_EDITABLE_METADATA);
    assert (WorkerOperation.CAPTURE_EDITABLE_METADATA.token () == "capture-editable-metadata");
    assert (WorkerOperation.parse ("decode") == WorkerOperation.DECODE);
    assert (WorkerOperation.DECODE.token () == "decode");
    assert (WorkerOperation.parse ("encoders") == WorkerOperation.ENCODERS);
    assert (WorkerOperation.ENCODERS.token () == "encoders");
    assert (WorkerOperation.parse ("export") == WorkerOperation.EXPORT);
    assert (WorkerOperation.EXPORT.token () == "export");
    assert (WorkerOperation.parse ("frame-timing") == WorkerOperation.FRAME_TIMING);
    assert (WorkerOperation.FRAME_TIMING.token () == "frame-timing");
    assert (WorkerOperation.parse ("import-raster") == WorkerOperation.IMPORT_RASTER);
    assert (WorkerOperation.IMPORT_RASTER.token () == "import-raster");
    assert (WorkerOperation.parse ("probe") == WorkerOperation.PROBE);
    assert (WorkerOperation.PROBE.token () == "probe");
    assert (WorkerOperation.parse ("render-buffer") == WorkerOperation.RENDER_BUFFER);
    assert (WorkerOperation.RENDER_BUFFER.token () == "render-buffer");
    assert (WorkerOperation.parse ("thumbnail") == WorkerOperation.THUMBNAIL);
    assert (WorkerOperation.THUMBNAIL.token () == "thumbnail");
    assert (WorkerOperation.parse ("tile") == WorkerOperation.TILE);
    assert (WorkerOperation.TILE.token () == "tile");
    foreach (var token in new string[] { "export-animation", "export-apng-range", "export-buffer",
        "export-editable", "export-sequence-frame", "export-staged", "frame-timing-heif",
        "motion-companion", "motion-identifier", "motion-probe", "EXPORT", "export ", "color-probe", "" }) {
        assert (WorkerOperation.parse (token) == WorkerOperation.UNKNOWN);
    }
}

/** Verifies that conversion is the only export error category. */
private void verify_policies () {
    assert (!WorkerOperation.CODECS.is_export ());
    assert (!WorkerOperation.COLOR_PROBE.is_export ());
    assert (!WorkerOperation.CAPTURE_EDITABLE_METADATA.is_export ());
    assert (!WorkerOperation.DECODE.is_export ());
    assert (!WorkerOperation.ENCODERS.is_export ());
    assert (WorkerOperation.EXPORT.is_export ());
    assert (!WorkerOperation.FRAME_TIMING.is_export ());
    assert (!WorkerOperation.IMPORT_RASTER.is_export ());
    assert (!WorkerOperation.PROBE.is_export ());
    assert (!WorkerOperation.RENDER_BUFFER.is_export ());
    assert (!WorkerOperation.THUMBNAIL.is_export ());
    assert (!WorkerOperation.TILE.is_export ());
    assert (!WorkerOperation.UNKNOWN.is_export ());
}

/** Registers the focused worker protocol policy cases. */
int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/worker-operation/tokens", verify_tokens);
    Test.add_func ("/worker-operation/policies", verify_policies);
    return Test.run ();
}
