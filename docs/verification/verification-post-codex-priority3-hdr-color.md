# Post-Codex Priority 3 — HDR representations and color management

## Baseline

The input archive `Majoris-Image(20261206-021237).zip` includes the user's
verified Priority 2 test revision. `build-retest-a737e40/tests.log` records 65
passed Meson targets, no failures, skips or timeouts. Those historical logs and
packages are preserved, not represented as current-revision verification.

## Implementation

- ICC.1: bounded explicit HDR CICP, profile table framing, colorimetric A2B1 or
  bounded D2B1 input pipelines, and physical luminance scaling via the media
  luminance tag. Transform original RGB codes through the LittleCMS floating
  PCS path to D50 XYZ, adapt to D65, convert to linear sRGB, then normalize to
  203-nit working white. The CMM includes transfer processing: do not apply PQ
  or HLG again. Preserve separate RGB and straight-alpha code maxima. Explicit
  known CICP primaries retain their previous authoritative transfer path.
- ICC.2: require a real iccDEV IccProfLib2 CMM. The supported subset uses
  explicit HDR RGB, unspecified CICP primaries, D50 XYZ and a validated
  luminance tag. Accept bounded three-channel matrix and floating CLUT elements;
  reject unsupported element types, oversized grids, invalid samples, malformed
  framing, nonstandard PCS header fields and ambiguous luminance contracts.
  ICC.2 profiles lacking supported explicit HDR signaling do not silently use
  the ICC.1 backend. CMM application is serialized per transform.
- HLG: recipe version 4 accepts system gamma zero for automatic peak-derived
  gamma within the existing 1–2 range. Preserve existing explicit settings and
  defaults. Structured JPEG XL stills/animations honor a supported declared
  intensity target; an explicit still-source recipe can override it. Colorimetric
  HLG LUTs have a fixed reference display and reject overrides.
- HEIF/AVIF: when an HDR source leaves primaries unspecified, require a matching
  explicit ICC declaration instead of assuming BT.709. Existing explicitly
  signaled known primaries remain authoritative.
- JPEG XL gain maps: accept structured BT.709 and explicit gamma base transfer
  curves in addition to existing supported linear/sRGB/PQ/HLG paths. Retain
  existing gain-map math-space validation and signed rendition support.
- Metadata: attach validated static HDR metadata on APNG forward-range frames,
  and decoded AVIF/HEIF timed frames where the codec provides the fields. Share
  normalized content-light handling across native HEIF still and timed paths.
  Do not copy stale source content-light measurements into edited output.
- AVIF timed HDR: supply a targeted libavif 1.2.1 source patch fixing the HDR
  property output-stream argument. Require a successful actual two-frame
  encode/decode configuration probe in enabled native sequence builds. Full
  release qualification requires the feature and 10/12-bit PQ/HLG round trips.
  The patch is supplied for the external dependency source, not asserted to
  have rebuilt the historical library binaries in this archive.

## Verification performed on this revision

- HDR reference and gain-map arithmetic suite: passed under UBSan, C11,
  warnings as errors, including automatic HLG gamma references.
- HDR ICC matrix and malformed-profile native suite: passed under UBSan,
  warnings as errors.
- Independently exercised the generated PQ LUT fixture using the actual installed
  LittleCMS runtime: relative-colorimetric XYZ results at black, midpoint and
  white were consistent with expected absolute PQ luminance after scaling.
  This was a fixture/CMM probe, not execution of the complete new adapter.
- New ICC transform test and AVIF configuration probe translation units: compiled
  with warnings as errors. The probe was not executed against the known-broken
  installed libavif; the dependency patch requires Codex verification.
- Python release unit tests: 68/68 passed.
- Declaration documentation: 2,238/2,238 (868 Vala, 281 Python,
  300 native header, 789 native definition declarations).
- Added a mandatory Meson target for the ICC.1 LUT and ICC.2 matrix/CLUT CMM
  fixtures; expanded existing HLG recipe and sequence metadata tests. Expect
  66 targets with the same complete build profile as the verified input.
- Complete Meson, Vala, installed ABI/GIR/worker, ICC.2 runtime, patched AVIF,
  new JPEG XL transfer and HEIF integration tests: not run on this revision.
  Codex must build and run these using actual dependencies.

## Dependency contract and required Codex verification

`debian/dependencies/iccdev` defines the proposed Majoris packaging interface
for the shared IccProfLib2 library (upstream iccDEV >= 2.3.1, with applicable
security fixes). Provision real runtime and development packages and pkg-config
metadata. `debian/dependencies/libavif` provides the upstream source patch.
Apply or verify an equivalent upstream fix, build matching packages, then
perform clean full configuration and run the registered tests, installed ABI,
GIR, packaging and existing security regressions. Do not disable the CMM or
AVIF metadata path to make qualification pass.

## Remaining boundaries

This revision advances Priority 3 but does not claim universal profile support.
Arbitrary ICC.2 calculators, spectral profiles, custom connection conditions,
additional MPE curve types and unbounded transforms remain unsupported. ICC.1
HDR LUT profiles require explicit colorimetric luminance semantics; a conflicting
or ambiguous profile is not guessed. Additional independently produced HDR
profile/gain-map fixtures are needed. HLG LUT displays are fixed, not arbitrary
reference-display reparameterizations. JPEG XL gain maps still require the
existing supported RGB math-space contracts; arbitrary LUT alternate gain-map
math spaces are not implemented. Existing cross-container mastering retention
remains limited to standardized supported carriers; per-frame metadata export
and new timed-container metadata carriers are not added. PNG 3 provides HDR
color and static metadata signaling, but this revision does not claim finalized
PNG gain-map interchange or invent private chunk semantics.

## References

- ICC.1 and ICC.2 specifications: https://www.color.org/specifications/
- ICC reference CMM: https://github.com/InternationalColorConsortium/iccDEV
- PNG specification: https://www.w3.org/TR/png/
- libavif writer: https://github.com/AOMediaCodec/libavif/blob/v1.2.1/src/write.c

Engineering Standards v1.8, public ABI baselines, current version, existing
worker protocol and historical qualification artifacts are retained.
