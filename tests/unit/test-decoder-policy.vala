using ImageKit;

/** Checks that a decoder label retains the generic worker route. */
private void verify_worker_route (string label) {
    assert (DecoderRoute.from_label (label) == DecoderRoute.WORKER);
}

/** Checks exact fallback and sequence identities, including unknown labels. */
private void verify_loader_routing () {
    assert (DecoderRoute.from_label ("Glycin") == DecoderRoute.FALLBACK);
    assert (DecoderRoute.from_label ("libheif-sequence") == DecoderRoute.SEQUENCE);
    // Custom and native loader labels must not accidentally acquire fallback or
    // sequence semantics, including labels differing only in case or suffix.
    verify_worker_route ("pngload");
    verify_worker_route ("heifload");
    verify_worker_route ("libavif-sequence");
    verify_worker_route ("custom-worker");
    verify_worker_route ("glycin");
    verify_worker_route ("Glycin-custom");
    verify_worker_route ("libheif-sequence-custom");
    verify_worker_route ("");
}

/** Restricts timing and early-stop hints to known native decoder contracts. */
private void verify_timing_routing () {
    assert (DecoderTiming.frame_timing_route ("apng-native", "image/apng") == FrameTimingRoute.GENERIC);
    assert (DecoderTiming.frame_timing_route ("libheif-sequence", "image/heif") == FrameTimingRoute.HEIF);
    assert (DecoderTiming.frame_timing_route ("jxl-sequence-native", "image/jxl") == FrameTimingRoute.GENERIC);
    assert (DecoderTiming.frame_timing_route ("libavif-sequence", "image/avif") == FrameTimingRoute.GENERIC);
    assert (DecoderTiming.frame_timing_route ("Glycin", "image/apng") == FrameTimingRoute.UNSUPPORTED);
    assert (DecoderTiming.frame_timing_route ("custom-worker", "image/jxl") == FrameTimingRoute.UNSUPPORTED);
    assert (DecoderTiming.uses_known_frame_count ("jxl-sequence-native"));
    assert (DecoderTiming.uses_known_frame_count ("libheif-sequence"));
    assert (!DecoderTiming.uses_known_frame_count ("Glycin"));
}

/** Registers the focused decoder route and timing regression tests. */
int main (string[] args) {
    Test.init (ref args);
    Test.add_func ("/decoder-policy/loader-routing", verify_loader_routing);
    Test.add_func ("/decoder-policy/timing-routing", verify_timing_routing);
    return Test.run ();
}
