# Priority 3 sparse spectral, calculator environment and wide-gamut continuation

## Baseline

Input: `Majoris-Image-2.0.1-Post-Codex-Priority3-Cross-Carrier-Closure (1).zip`.
The earlier 381-step compilation and 66/70 test result remain historical.
The supplied Cross-Carrier Closure revision contains 74 expected full-profile
Meson targets and the prior four regression corrections. No full qualification
of that input revision is supplied. The current revision retains those targets
and adds an independently registered ICC.2 calculator environment execution
case, for 75 expected full-profile targets.

## Implemented scope

- Extend dense bispectral reflectance projection to distinct incident and
  outgoing uniform wavelength grids using separate illumination and observer
  weights and bounded interpolation. The outgoing grid stays within 360–830
  nm and the incident grid can include UV down to 250 nm. Both axes are
  limited to 128 samples, and dense flattened output remains limited to 128
  channels. Require compatible explicit viewing conditions and complete
  sampling coverage; do not extrapolate missing spectra.
- Project terminal compact sparse-matrix ICC.2 LUTs (`smet`, `sm` PCS) to
  XYZ without allocating dense matrices, preserving validated processing
  prefixes. Support the ICC UInt8, UInt16, Float16 and Float32 storage
  encodings. Validate row boundaries, ordered column indices, dimensions,
  alignment, capacity, finite nonnegative reflectance, spectral white arrays,
  and total storage. Keep the existing 16 MiB profile and CLUT/work limits.
  General sparse intermediate operations are not inferred. Relevant format
  contracts are ICC.2:2023, sparse matrix storage and Annex A.3.22:
  https://www.color.org/specification/ICC.2-2023.pdf
- Support bounded rectangular packed `xclt` elements with existing channel
  continuity, storage-size, interpolation-dimension and operation budgets.
- Add a request-local `DecodeOptions.icc_environment` property, limited to
  32 explicit signature/value pairs. Snapshot values, validate their syntax
  and bounds, and install the immutable configuration in the isolated worker.
  Bind environment operations to literal value/defined-flag instructions in
  a private MPE; rebuild nested element directories and conditional extents,
  then revalidate before passing the transform to iccDEV. Preserve the
  legacy rejection policy when no explicit configuration is provided. The
  worker never looks up OS environment variables for profiles. Glycin cannot
  attest application-bound ICC execution, so requests using this option do
  not silently fall back.
- Add the public `encode_gain_map_pair_with_primaries` method for PNG and
  JPEG XL with explicit sRGB, Display P3 and Rec.2020 D65 linear math spaces.
  Support sRGB-transfer and PQ bases in all three spaces; HLG remains
  Rec.2020. Convert canonical extended linear BT.709 samples into the chosen
  space before base quantization and signed ratio authoring. Reject samples
  that cannot be represented there rather than clipping out-of-gamut values.
  Preserve matching alpha, cICP signaling for PNG, and structured JPEG XL
  base/alternate primaries. Preserve legacy pair behavior and the previously
  implemented JPEG/HEIF/AVIF opaque SDR-base paths. The new API is explicitly
  capability-gated.
- Add worker envelopes 16 and 17. Unwrap and validate the underlying legacy
  schema without relaxing its selection, HDR metadata or resource policies.
  Older workers cannot silently reinterpret the new explicit color options.
  Default requests retain versions 1–15, and the original public ABI
  baseline and native pair entry points are preserved.

## Verification on the current source

| Check | Result |
| --- | --- |
| HDR transfer, gain-map arithmetic, independent wide-gamut endpoints | Passed, UBSan and warnings as errors |
| ICC MPE/PCS, sparse/different-grid projection, packed CLUTs, environment binding | Passed, UBSan and warnings as errors |
| ICC matrix colorants | Passed, UBSan and warnings as errors |
| HEIF/AVIF sample-description assembly | Passed, UBSan and warnings as errors |
| PNG carrier implementation and new PNG/CMM test translation units | Compiled with warnings as errors; not linked/executed locally |
| Python release tests | 68/68 passed |
| Declaration documentation | 874 Vala + 281 Python + 332 headers + 925 native definitions = 2412/2412 |
| Full Meson/Vala compilation, worker protocol execution, ICC.2 CMM execution | Not run locally |
| Actual PNG/JPEG XL explicit-primary pair round trips and new Core API tests | Not run locally |
| Installed ABI/GIR, Debian packaging, all codec and security qualification | Not run locally |

The native suites above use the actual production arithmetic/validation
implementation and no replacement codec stubs. The actual codec and CMM
integration tests are part of the supplied source, but are not claimed as
passed. The previous build/test logs remain byte-identical and cannot qualify
this revision. A full Codex run must execute all 75 targets for the intended
full profile, including the earlier four regression corrections, the new
calculator execution case and the expanded protocol/carrier tests. Retain
mandatory dependencies and do not waive failures.

## Remaining implementation boundaries

This is a continuation, not complete ICC.2 conformance or a certification of
all Priority 3 requirements. General material/multiplex profile chains and
unsupported spectral elements remain outside the bounded RGB-image pipeline.
The compact sparse implementation handles terminal LUTs, not arbitrary
sparse intermediate computations. The explicit pair API supports conventional
D65 primaries rather than arbitrary ICC authoring profiles; JPEG/HEIF/AVIF
retain the earlier opaque SDR-base contract. Glycin 1 cannot attest arbitrary
ICC calculator execution, and unrestricted fallback color provenance remains
unresolved. Additional external production fixtures and remaining standardized
cross-container metadata preservation require work/qualification. Format-native
metadata semantics are preserved rather than replaced by invented fields.

## Packaging verification

Retained 613 original files; 32 modified, one report added,
none removed. Syntax checks passed: {'Python': 29, 'XML/UI': 4, 'shell': 2}. The original executable modes,
engineering standards, ABI baseline lists and historical verification
artifacts remain intact.
