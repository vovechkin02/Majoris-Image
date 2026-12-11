using ImageKit;

/** Verifies every existing wire token, case sensitivity and operation identity. */
private void verify_tokens () {
    assert (WorkerOperation.parse ("codecs") == WorkerOperation.CODECS);
    assert (WorkerOperation.parse ("colour-probe") == WorkerOperation.COLOR_PROBE);
    assert (WorkerOperation.parse ("capture-editable-metadata") == WorkerOperation.CAPTURE_EDITABLE_METADATA);
    assert (WorkerOperation.parse ("export-editable") == WorkerOperation.EXPORT_EDITABLE);
    assert (WorkerOperation.parse ("import-raster") == WorkerOperation.IMPORT_RASTER);
    assert (WorkerOperation.parse ("decode") == WorkerOperation.DECODE);
    assert (WorkerOperation.parse ("encoders") == WorkerOperation.ENCODERS);
    assert (WorkerOperation.parse ("export") == WorkerOperation.EXPORT);
    assert (WorkerOperation.parse ("export-animation") == WorkerOperation.EXPORT_ANIMATION);
    assert (WorkerOperation.parse ("export-apng-range") == WorkerOperation.EXPORT_APNG_RANGE);
    assert (WorkerOperation.parse ("export-buffer") == WorkerOperation.EXPORT_BUFFER);
    assert (WorkerOperation.parse ("export-jxl-pair") == WorkerOperation.EXPORT_JXL_PAIR);
    assert (WorkerOperation.parse ("export-media-frame") == WorkerOperation.EXPORT_MEDIA_FRAME);
    assert (WorkerOperation.parse ("export-media-source") == WorkerOperation.EXPORT_MEDIA_SOURCE);
    assert (WorkerOperation.parse ("export-png-pair") == WorkerOperation.EXPORT_PNG_PAIR);
    assert (WorkerOperation.parse ("export-sequence-frame") == WorkerOperation.EXPORT_SEQUENCE_FRAME);
    assert (WorkerOperation.parse ("export-staged") == WorkerOperation.EXPORT_STAGED);
    assert (WorkerOperation.parse ("export-ultra-pair") == WorkerOperation.EXPORT_ULTRA_PAIR);
    assert (WorkerOperation.parse ("frame-timing") == WorkerOperation.FRAME_TIMING);
    assert (WorkerOperation.parse ("frame-timing-heif") == WorkerOperation.FRAME_TIMING_HEIF);
    assert (WorkerOperation.parse ("motion-companion") == WorkerOperation.UNKNOWN);
    assert (WorkerOperation.parse ("motion-identifier") == WorkerOperation.UNKNOWN);
    assert (WorkerOperation.parse ("motion-probe") == WorkerOperation.UNKNOWN);
    assert (WorkerOperation.parse ("probe") == WorkerOperation.PROBE);
    assert (WorkerOperation.parse ("render-buffer") == WorkerOperation.RENDER_BUFFER);
    assert (WorkerOperation.parse ("render-media-frame") == WorkerOperation.RENDER_MEDIA_FRAME);
    assert (WorkerOperation.parse ("render-media-source") == WorkerOperation.RENDER_MEDIA_SOURCE);
    assert (WorkerOperation.parse ("thumbnail") == WorkerOperation.THUMBNAIL);
    assert (WorkerOperation.parse ("tile") == WorkerOperation.TILE);
    assert (WorkerOperation.parse ("EXPORT") == WorkerOperation.UNKNOWN);
    assert (WorkerOperation.parse ("export ") == WorkerOperation.UNKNOWN);
    assert (WorkerOperation.parse ("color-probe") == WorkerOperation.UNKNOWN);
    assert (WorkerOperation.parse ("") == WorkerOperation.UNKNOWN);
}

/** Verifies the export error categories and narrower source operation permissions. */
private void verify_policies () {
    assert (WorkerOperation.CODECS.is_export () == false);
    assert (WorkerOperation.COLOR_PROBE.is_export () == false);
    assert (WorkerOperation.DECODE.is_export () == false);
    assert (WorkerOperation.ENCODERS.is_export () == false);
    assert (WorkerOperation.EXPORT.is_export () == true);
    assert (WorkerOperation.EXPORT_ANIMATION.is_export () == true);
    assert (WorkerOperation.EXPORT_APNG_RANGE.is_export () == true);
    assert (WorkerOperation.EXPORT_BUFFER.is_export () == true);
    assert (WorkerOperation.EXPORT_JXL_PAIR.is_export () == true);
    assert (WorkerOperation.EXPORT_MEDIA_FRAME.is_export () == true);
    assert (WorkerOperation.EXPORT_MEDIA_SOURCE.is_export () == true);
    assert (WorkerOperation.EXPORT_PNG_PAIR.is_export () == true);
    assert (WorkerOperation.EXPORT_SEQUENCE_FRAME.is_export () == true);
    assert (WorkerOperation.EXPORT_STAGED.is_export () == true);
    assert (WorkerOperation.EXPORT_ULTRA_PAIR.is_export () == true);
    assert (WorkerOperation.FRAME_TIMING.is_export () == false);
    assert (WorkerOperation.FRAME_TIMING_HEIF.is_export () == false);
    assert (WorkerOperation.PROBE.is_export () == false);
    assert (WorkerOperation.RENDER_BUFFER.is_export () == false);
    assert (WorkerOperation.RENDER_MEDIA_FRAME.is_export () == false);
    assert (WorkerOperation.RENDER_MEDIA_SOURCE.is_export () == false);
    assert (WorkerOperation.THUMBNAIL.is_export () == false);
    assert (WorkerOperation.TILE.is_export () == false);
    assert (!WorkerOperation.UNKNOWN.is_export ());
    assert (WorkerOperation.EXPORT_JXL_PAIR.is_retired_pair ());
    assert (WorkerOperation.EXPORT_PNG_PAIR.is_retired_pair ());
    assert (WorkerOperation.EXPORT_ULTRA_PAIR.is_retired_pair ());
    assert (!WorkerOperation.EXPORT.is_retired_pair ());
    assert (WorkerOperation.EXPORT_EDITABLE.is_export ());
    assert (!WorkerOperation.CAPTURE_EDITABLE_METADATA.is_export ());
    assert (WorkerOperation.EXPORT_EDITABLE.supports_still_export ());
    assert (WorkerOperation.EXPORT.supports_still_export ());
    assert (!WorkerOperation.EXPORT_ANIMATION.supports_still_export ());
    assert (WorkerOperation.EXPORT_ANIMATION.supports_jxl_tone ());
    assert (!WorkerOperation.EXPORT_SEQUENCE_FRAME.supports_jxl_tone ());
    assert (WorkerOperation.PROBE.supports_icc_source ());
    assert (!WorkerOperation.THUMBNAIL.supports_icc_source ());
}

/** Registers the focused worker protocol policy cases. */
int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/worker-operation/tokens", verify_tokens);
    Test.add_func ("/worker-operation/policies", verify_policies);
    return Test.run ();
}
