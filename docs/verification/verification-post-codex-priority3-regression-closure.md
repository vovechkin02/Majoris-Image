# Priority 3: regression closure and nonlinear spectral chains

## Baseline and scope

The input is `Majoris-Image(20261206-084040).zip`. The corresponding
`build-retest-e2fe821/` reports 381 successful compilation steps and 66 of 70
passing Meson test targets. These historical results are retained unchanged;
they do not qualify the present revision.

## Implementation

- ICC.2: the CMM adapter now isolates the validated relative-colorimetric
  A2B1 or D2B1 MPE before registering the transform. The generic color LUT
  selector with the appropriate D2B selection replaces the colorimetric-only
  selector, which skips ICC.2 D2B tags in the iccDEV implementation. The
  adapter explicitly checks MPE selection and provides diagnostics for
  registration, initialization and channel contract failures. No unrelated
  matrix/TRC fallback is allowed. The source reference is iccDEV's
  `IccProfLib/IccCmm.cpp`, CIccXform::Create, and its `IccCmm.h` interface:
  https://github.com/InternationalColorConsortium/iccDEV/tree/master/IccProfLib
- HEIF: the two native HEIF sequence readback calls now select HEIF instead
  of AVIF. The existing mandatory libheif dependency and configuration probe
  remain in place.
- Worker: valid PNG, HEIF and AVIF sequence mastering retention is accepted
  consistently with the public encoder. Existing version, metadata policy,
  selection and request validation remain enforced; positive and negative
  protocol regression cases are added.
- Collection measurement: two deterministic neutral source pages replace an
  ambiguous relative brightness assertion. The independent ST 2084 reference
  checks both MaxCLL and MaxFALL for each page, with a bounded allowance for
  quantization and rounding. The original mastering retention assertions
  remain. A native final-code measurement regression checks 11 and 108 nits.
- Spectral PCS: bounded channel-changing matrix, curve-set and ordinary float
  CLUT chains can retain nonlinear operations followed by an explicit observer
  projection into XYZ. Affine chains still use the existing folding path.
  Channel continuity, finite parameters, profile size, grid size and execution
  budgets are checked. Native regression cases include rectangular CLUTs,
  nonlinear spectral suffixes and invalid intermediate channel counts.
- Tests: existing ICC.1 and ICC.2 execution targets are retained; four further
  ICC.2 targets independently cover curves, calculators, spectral projection
  and rectangular nonlinear execution. The mandatory release inventory is
  expanded accordingly (74 expected full-suite targets).

## Verification of the present revision

| Check | Result |
| --- | --- |
| Native HDR representations and light measurement | Passed with UBSan and warnings as errors |
| Native ICC MPE and PCS validation | Passed with UBSan and warnings as errors |
| Native ICC matrix | Passed with UBSan and warnings as errors |
| Native HEIF/AVIF sample-description assembly | Passed with UBSan and warnings as errors |
| ICC transform regression translation unit | Compiled; CMM execution not run |
| Python release tests | 68/68 passed |
| Declaration documentation | 2,371/2,371 documented |
| Python, XML/UI and shell syntax | 29, 2 and 2 files checked |
| Actual iccDEV execution and full public/worker suite | Not run; Codex required |
| Complete Meson/Vala, ABI/GIR and Debian build | Not run; Codex required |

No temporary codec stubs are included. In particular, the standalone results
are not evidence that the four previous Codex test failures have passed in
the complete configured build. The independent ICC.2 tests are designed to
identify any remaining execution issues individually. The collection test
must pass actual encoded item readback, not only native arithmetic.

## Remaining boundaries

This pass implements the known regression corrections and bounded nonlinear
spectral processing. Arbitrary application-defined calculator environments,
material and fluorescent PCS, and unrestricted spectral transform elements
remain unsupported. External production interoperability fixtures and full
current-revision qualification remain outstanding. Do not classify the
entire ICC.2 specification or Priority 3 as qualified based on the standalone
checks. Keep the original tolerances and security/resource checks when
running the full build.
