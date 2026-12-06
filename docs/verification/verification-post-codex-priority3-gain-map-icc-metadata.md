# Post-Codex Priority 3 — PNG gain maps, extended ICC and selected-frame metadata

## Baseline

The supplied Priority 3 HDR Color Management archive is the source baseline.
The earlier Codex qualification evidence and dependency packages are retained
unchanged. They do not establish compilation of this revision.

## Implementation

- PNG: native Android/Skia `gmAP`/`gdAT` carrier scanning, ISO 21496-1 metadata,
  CRC and complete framing validation, no nested maps or animated carriers;
  bounded PNG decoding with 8/16-bit samples, map resampling, shared or
  independent gain parameters, straight alpha, and full HDR reconstruction.
  Explicit CICP, matrix-shaper RGB ICC, and D65 chromaticity/transfer handling
  support the bounded base and gain-map math-space contract. Author six
  SDR/PQ/HLG base and scalar/RGB map combinations, reopen the generated file,
  and retain default direct PQ behavior. Worker negotiation is additive.
- ICC: shared fail-closed MPE validation for ICC.1/ICC.2, including segmented
  curve sets, ICC.2 sampled curves (four storage encodings), extended CLUTs,
  emission/reflectance spectral CLUTs with standard connection conditions,
  and bounded straight-line calculator operations. Validate operation count,
  stack, channel range, curve offsets, spectral range, grid and finite sample
  values before invoking the existing real CMM. Preserve the D50 XYZ/203-nit
  physical contract; reject custom connection tags and unsupported PCS forms.
- Metadata: keep the exact validated mastering payload on native-decoded
  frames, route selected APNG/HEIF frame retention through that original raster,
  preserve existing item/still retention, and keep content-light authoring
  explicit. APNG output requires common mastering data across staged frames.
- The preceding required iccDEV and patched libavif dependency contracts remain
  unchanged. No conditional feature downgrade, ABI baseline alteration, new
  wire version, or replacement codec stub is introduced.

## Verification performed on this revision

- Native PNG gain-map tests: six authored SDR/PQ/HLG scalar/RGB profiles;
  independent 8-bit carrier with smaller RGB map and shared parameters;
  numerical straight-alpha checks, malformed version, truncation and invalid
  sample rejection. Passed, with actual libpng/zlib and UBSan.
- Native MPE framing/validation: segmented and sampled curves, calculator
  stack/channel checks, packed CLUT and emission CLUT, invalid bounds and
  unsupported ICC.1/ICC.2 combinations. Passed with UBSan.
- Existing HDR HLG/gain-map arithmetic and ICC matrix suites: passed with UBSan.
- These four standalone native suites were compiled with warnings as errors.
  No dependency stubs were used.
- Expanded CMM test translation unit compiled; actual ICC.2 curve, calculator,
  and spectral CMM execution awaits Codex. Expanded public PNG gain-map and
  selected-frame metadata integration cases also await Codex.
- Python release tests: 68/68 passed. Two new native test targets are mandatory;
  the expected full suite is 68 targets for the same full build configuration.

## Remaining boundaries and release gate

Priority 3 is not certified complete. General ICC.2 custom/spectral PCS,
custom viewing-condition transforms, dynamic or branching/nested calculator
programs and unsupported ICC.1 LUT contracts remain outside the validated
subset. The PNG carrier is the Android/Skia interoperability convention,
not a finalized W3C PNG extension; other proposed PNG gain-map conventions,
external production fixtures and public independent PNG rendition-pair authoring
remain unqualified or unimplemented. Cross-container independent per-frame
metadata outside existing native container facilities and arbitrary HDR ICC
math spaces for gain maps require additional work. The selected-frame retention
route does not fabricate mastering metadata where the decoder does not expose
it. The patched libavif sequence content-light path remains subject to the
mandatory functional dependency probe introduced in the preceding revision.

Codex must provision the mandatory existing dependencies, apply/verify the
libavif patch, run clean Meson configuration and compile every native and Vala
component; run all registered tests and installed consumers, ABI/GIR, sandbox,
security and Debian packaging qualification. Verify the new CMM and public PNG
and metadata tests and external interoperability. Do not weaken the guards or
mark unexecuted tests as passed.

## Format references

- Android 16 / AOSP PNG gain-map format (Skia PNG gain-map reader and writer):
  https://source.android.com/docs/core/display/hdr-gainmap
  https://skia.googlesource.com/skia/+/main/src/codec/SkPngGainmapDecoder.cpp
- ICC.2:2023 specification, sections 11.2.1–11.2.4, 11.2.7 and 11.2.12:
  https://www.color.org/specification/ICC.2-2023.pdf
- W3C PNG gain-map extension work: https://github.com/w3c/PNG/issues/445

## Archive and standards checks

21 original files modified; 8 files added; none removed.
All 2,282 recognized declarations are documented (869 Vala, 281 Python,
307 native headers, 825 native definitions). Source syntax checks: {'xml': 6, 'python': 29, 'shell': 2}.
Original permission bits, standards document, core/GTK ABI baselines and
historical qualification artifacts remain intact.
