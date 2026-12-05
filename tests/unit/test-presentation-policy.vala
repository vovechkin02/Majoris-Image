using ImageKit;

int main () {
    PresentationPolicy[] policies = {
        PresentationPolicy.AUTOMATIC, PresentationPolicy.SDR, PresentationPolicy.HDR_PREFERRED
    };
    OutputCapability[] outputs = { OutputCapability.UNREALIZED, OutputCapability.SDR,
        OutputCapability.VERIFIED_HDR, OutputCapability.UNKNOWN, OutputCapability.PREFERRED_PQ,
        OutputCapability.PREFERRED_SDR };
    foreach (var policy in policies) {
        foreach (var output in outputs) {
            var sdr = Presentation.choose (policy, false, output);
            assert (sdr.status == PresentationStatus.SDR && !sdr.tone_map && !sdr.hdr_texture);
            var hdr = Presentation.choose (policy, true, output);
            if (output == OutputCapability.VERIFIED_HDR && policy != PresentationPolicy.SDR) {
                assert (hdr.status == PresentationStatus.NATIVE_HDR && !hdr.tone_map &&
                    hdr.hdr_texture);
                continue;
            }
            if (output == OutputCapability.PREFERRED_PQ && policy != PresentationPolicy.SDR) {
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
        OutputCapability.PREFERRED_PQ);
    var fallback = Presentation.choose (PresentationPolicy.AUTOMATIC, true,
        OutputCapability.PREFERRED_SDR);
    var forced_sdr = Presentation.choose (PresentationPolicy.SDR, true,
        OutputCapability.PREFERRED_PQ);
    assert (!pq.same_pixels (fallback));
    assert (fallback.same_pixels (forced_sdr));
    assert (!pq.same_pixels (Presentation.choose (PresentationPolicy.AUTOMATIC, false,
        OutputCapability.PREFERRED_PQ)));
    assert ((int) PresentationStatus.EXTERNAL_UNVERIFIED == 5);
    assert ((int) PresentationStatus.HDR_SUBMITTED == 6);
    return 0;
}
