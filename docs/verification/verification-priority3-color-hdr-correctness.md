# Priority 3 — image display and conversion color correctness

Source baseline: Majoris-Image-2.0.1-Priority2-Fidelity-Export. Product scope:
accurate display, cross-format conversion and basic geometry, not specialist
profile or image authoring. No public API or dependency changes.

## Implemented

- Shared SDR transfer decoding for full-range RGB CICP 1, 6, 8, 13, 14 and
  15, alongside existing PQ and HLG. Unsupported encoded transfers are not
  silently interpreted as linear light.
- PNG native color interpretation for Rec.709/sRGB, Rec.2020 and Display P3
  with supported SDR or HDR transfers; validated CICP takes precedence over
  fallback declarations. PNG gain-map reconstruction also uses the shared
  SDR transfer math.
- Bounded PNG prefix validation for sRGB, gAMA and cHRM, including CRC,
  length, duplication and gamma validity. When no stronger declaration is
  present, a deterministic ICC interpretation is constructed from gAMA and
  cHRM; its provenance is explicitly distinguished from embedded ICC.
  Missing gamma or chromaticities use the corresponding sRGB convention.
- Supported non-sRGB unprofiled HEIF/AVIF NCLX SDR stills and independent
  items use the direct RGB sample path. Embedded SDR ICC profiles retain
  the existing managed decoder route.
- Native managed APNG rectangle conversion and composition in float linear
  RGBA, preserving source color identity, alpha, timing and disposal. The
  existing bounded integer fast paths remain. Managed canvases are limited
  to 8 Mi-pixels, in addition to existing sequence and worker limits.
- Fidelity export selects a compatible RGB destination profile when the
  source ICC does not support the required output intent. The existing
  legacy export API behavior is retained.
- Explicit PNG sRGB fallback recognition when a native header cannot be
  opened; generic ICC fallback is not promoted to verified color management.

## Verification performed

- All 68 Python release-policy tests passed.
- Declaration documentation check: Vala 885/885, Python 282/282, native
  headers 381/381, native definitions 1028/1028 (2576 total).
- Standalone native HDR/gain-map reference suite, extended with SDR transfer
  numerical tests: passed with GCC warnings-as-errors and UBSan.
- Standalone PNG metadata parser: six cases passed (CICP, gamma,
  chromaticity, zero gamma, duplicate sRGB, invalid gamma CRC), using zlib
  and UBSan.
- Added integration fixtures/assertions for Display P3 CICP SDR, gamma PNG,
  ICC-tagged APNG composition and disposal, and updated the viewer regression
  expectation for native ICC APNG. These require the full native build.

## Remaining qualification and limits

The complete Meson build and full worker/GTK integration suite have not been
executed for this source revision. Previous bundled qualification binaries
and reports are historical, not evidence for the modified code. Actual
native HEIF/AVIF and ICC APNG output, PNG ICC synthesis, and cross-format
round trips require compilation and integration qualification. The supported
Glycin 1 API does not expose decoded-frame ICC color-state attestation; for
ICC-tagged sources only decodable through that fallback, strict color-managed
export remains rejected. No speculative reassignment of the source profile
or double conversion is introduced. Other unsupported transfer/primary
combinations and specialist profile authoring are not declared implemented.
Monitor presentation and broader descriptive metadata preservation are separate
priorities under the revised product scope.
