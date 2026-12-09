using ImageKit;

int main () {
    PresentationPolicy[] policies = {
        PresentationPolicy.AUTOMATIC, PresentationPolicy.SDR, PresentationPolicy.HDR_PREFERRED
    };
    DisplayCapability[] outputs = { DisplayCapability.UNREALIZED, DisplayCapability.SDR,
        DisplayCapability.VERIFIED_HDR, DisplayCapability.UNKNOWN, DisplayCapability.PREFERRED_PQ,
        DisplayCapability.PREFERRED_SDR, DisplayCapability.PREFERRED_LINEAR,
        DisplayCapability.PREFERRED_HLG, DisplayCapability.PREFERRED_P3,
        DisplayCapability.PREFERRED_BT2020_SDR };
    foreach (var policy in policies) {
        foreach (var output in outputs) {
            var sdr = Presentation.choose (policy, false, output);
            assert (sdr.status == PresentationStatus.SDR && !sdr.tone_map && !sdr.hdr_texture);
            var hdr = Presentation.choose (policy, true, output);
            if (output == DisplayCapability.VERIFIED_HDR && policy != PresentationPolicy.SDR) {
                assert (hdr.status == PresentationStatus.NATIVE_HDR && !hdr.tone_map &&
                    hdr.hdr_texture);
                continue;
            }
            if ((output == DisplayCapability.PREFERRED_PQ || output == DisplayCapability.PREFERRED_LINEAR ||
                output == DisplayCapability.PREFERRED_HLG) && policy != PresentationPolicy.SDR) {
                assert (hdr.status == PresentationStatus.HDR_SUBMITTED && !hdr.tone_map &&
                    hdr.hdr_texture);
                assert (hdr.diagnostic.contains ("unverified"));
                continue;
            }
            assert (hdr.tone_map && !hdr.hdr_texture);
            assert (hdr.status == (policy == PresentationPolicy.HDR_PREFERRED ?
                PresentationStatus.HDR_UNAVAILABLE : PresentationStatus.SDR_TONE_MAPPED));
        }
    }
    var pq = Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        DisplayCapability.PREFERRED_PQ);
    var fallback = Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        DisplayCapability.PREFERRED_SDR);
    var forced_sdr = Presentation.choose (PresentationPolicy.SDR, true,
        DisplayCapability.PREFERRED_PQ);
    assert (!pq.same_pixels (fallback));
    assert (!fallback.same_pixels (forced_sdr));
    assert (forced_sdr.encoding == PresentationEncoding.BT2020_TONE_MAPPED);
    assert (Presentation.worker_tone_map (fallback.tone_map, fallback.encoding));
    assert (!Presentation.worker_tone_map (forced_sdr.tone_map, forced_sdr.encoding));
    assert (!pq.same_pixels (Presentation.choose (PresentationPolicy.AUTOMATIC, false,
        DisplayCapability.PREFERRED_PQ)));
    var linear = Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        DisplayCapability.PREFERRED_LINEAR);
    var hlg = Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        DisplayCapability.PREFERRED_HLG);
    var sdr_hlg = Presentation.choose (PresentationPolicy.AUTOMATIC, false,
        DisplayCapability.PREFERRED_HLG);
    var p3 = Presentation.choose (PresentationPolicy.AUTOMATIC, false,
        DisplayCapability.PREFERRED_P3);
    assert (linear.encoding == PresentationEncoding.LINEAR && !pq.same_pixels (linear));
    assert (hlg.encoding == PresentationEncoding.HLG && !hlg.same_pixels (linear));
    assert (sdr_hlg.encoding == PresentationEncoding.HLG_SDR && !hlg.same_pixels (sdr_hlg));
    assert (p3.encoding == PresentationEncoding.P3 && !p3.same_pixels (sdr_hlg));
    foreach (var policy in policies) {
        var p3_hdr = Presentation.choose (policy, true, DisplayCapability.PREFERRED_P3);
        var bt2020_hdr = Presentation.choose (policy, true, DisplayCapability.PREFERRED_BT2020_SDR);
        assert (p3_hdr.tone_map && p3_hdr.encoding == PresentationEncoding.P3_TONE_MAPPED);
        assert (bt2020_hdr.tone_map && bt2020_hdr.encoding == PresentationEncoding.BT2020_TONE_MAPPED);
        assert (!p3_hdr.same_pixels (p3) && !p3_hdr.same_pixels (bt2020_hdr));
        assert (!Presentation.worker_tone_map (p3_hdr.tone_map, p3_hdr.encoding));
        assert (!Presentation.worker_tone_map (bt2020_hdr.tone_map, bt2020_hdr.encoding));
    }
    var forced_hlg = Presentation.choose (PresentationPolicy.SDR, true, DisplayCapability.PREFERRED_HLG);
    assert (forced_hlg.tone_map && forced_hlg.encoding == PresentationEncoding.HLG_TONE_MAPPED);
    assert (!Presentation.worker_tone_map (forced_hlg.tone_map, forced_hlg.encoding));
    assert (!forced_hlg.same_pixels (sdr_hlg));
    assert ((int) PresentationStatus.EXTERNAL_UNVERIFIED == 5);
    assert ((int) PresentationStatus.HDR_SUBMITTED == 6);
    return 0;
}
