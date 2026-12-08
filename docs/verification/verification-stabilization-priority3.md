# Stabilization Priority 3 — color and fidelity correctness

## Scope and input evidence

Input: `Majoris-Image-2.0.1-Stabilization-Priority2-Scope-Consolidation(1).zip`.
The historical `build-retest-816ded2` logs record 85 passing suites of 88.
They identify three outstanding failures: JPEG XL HDR identity after an HDR
crop, ICC.2 spectral CMM initialization, and HEIF HDR sequence sample
verification. These logs describe an earlier revision and are not qualification
of the current source. All codec families, ABI 2, worker protocol 1, dependencies
and test registrations are retained. No specialist authoring has been added.

## Implementation

- Fidelity still conversion uses the original source bit depth, when known, to
  select the smallest supported ordinary SDR depth sufficient for that source.
  The destination maximum is used when the source exceeds its capabilities.
  Explicit precision, the legacy settings defaults, and unknown-source and
  heterogeneous-sequence defaults are retained. Ordinary JPEG remains eight-bit.
- The still planner distinguishes explicit PQ/HLG and gain-map HDR sources from
  extended-range floating-point sources. For the former it selects direct PQ
  JPEG XL rather than an unmarked linear representation: a dim, explicitly HDR
  image can have no samples above SDR reference white but still be HDR. Explicit
  linear JPEG XL remains available. The destination continues to reject
  unrepresentable gamut or luminance rather than silently clip.
- The JPEG public export regression now checks the source-aware eight-bit plan,
  an explicit sixteen-bit override, JPEG XL PQ selection, reopened HDR status,
  geometry, numeric RGBA values and the existing metadata round trip.
- HEIF/AVIF canonical independent sample descriptions now parse bounded NCLX
  color declarations as well as mastering and content-light metadata. The HEIF
  writer checks actual decoded plane layout, geometry, precision, duration and
  alpha; it can use verified per-sample color declarations when the decoder
  omits both color codes, and rejects contradictory signaling. The HEIF reader
  uses the same per-sample evidence for unedited canonical tracks, without
  overriding an embedded ICC profile. Sample geometry/color/timing and static
  metadata failures have separate diagnostic detail. The existing full decode
  and end-of-sequence checks remain in place.
- The standalone HEIF metadata regression checks both HEVC and AV1 visual
  sample entries, ordinary and extended chunk offsets, independent static HDR
  metadata, retained NCLX code points and malformed reserved bits.
- The isolated ICC.2 CMM adapter supplies registered standard CIE 1931 observer
  and D50 viewing conditions for validated direct spectral CLUTs that otherwise
  lack required PCC conditions. It does not alter the original profile, invent
  spectral samples, override custom viewing conditions or widen the supported
  spectral element inventory. Existing custom projection remains separate.
  The existing spectral execution test retains its numerical assertions.

## Executed verification

- Python release-policy suite: 81 tests passed.
- Declaration documentation: 922 Vala, 310 Python, 409 native headers and
  1,096 native definitions documented (2,737 of 2,737).
- Standalone HEIF independent sample-description test: passed with GCC warnings
  treated as errors and undefined-behavior sanitization (libpng and zlib).
- Standalone ICC MPE validation test: passed with GCC warnings treated as
  errors and undefined-behavior sanitization.
- Original encoder format table, codec build/dependency configuration, ABI
  baseline inventories and all Meson test registrations are byte-identical.

## Remaining qualification and limitations

The complete Vala/native codec build is not available in the local environment.
The HEIF encoder/decoder integration and ICC.2 CMM initialization fixes are
unqualified; the standalone parser and MPE tests do not establish those results.
The JPEG XL crop and precision integration test also requires a fresh build.
Run all 88 registered suites and the Debian package tests in Codex. Do not
interpret the historical 85/88 log as a current result or mark the three
failures resolved before those tests pass.

Generic ICC-tagged Glycin 1 fallback frames still cannot attest decoded color
state; strict export continues to reject uncertain samples. No unsafe relabeling
or guessed source ICC conversion has been added. SDR sequence staging still
uses its existing sRGB policy; independent wide-gamut collection/animation
conversion needs compatible per-item profiles and separate qualification.
Unmarked dim linear HDR representations may not carry a distinguishable HDR
identity; explicitly requested linear exports retain their existing semantics.
Physical display qualification and measured performance belong to later
stabilization priorities. No format is withdrawn.
