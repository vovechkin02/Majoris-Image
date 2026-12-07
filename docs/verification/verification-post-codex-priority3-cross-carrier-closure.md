# Priority 3 cross-carrier rendition and ICC continuation

## Baseline

Input: `Majoris-Image-2.0.1-Post-Codex-Priority3-Regression-Closure(1).zip`.
The previous 381-step build and 66/70 test result are historical. The regression
closure revision introduced fixes for the previous four failures and four
additional ICC.2 targets; no complete qualification of that revision is supplied.
The current revision retains all 74 expected full-profile Meson targets.

## Implementation

- Extend the existing public independent-pair API to JPEG Ultra HDR, HEIF and
  AVIF using the libuhdr raw SDR and HDR input intents. Case-insensitive suffix
  selection also preserves PNG/JPEG XL and rejects unknown extensions. This
  is an intentional change from the former implicit JPEG XL fallback. Ultra
  HDR pairs use an sRGB base, opaque aligned pixels, fixed full-resolution
  three-component gain maps and bounded source allocations. The codec is lossy;
  independent intent readback and error tests are required. No alpha is silently
  discarded and no SDR rendition is synthesized from the supplied HDR rendition.
- Use carrier-specific worker capabilities and existing versioned requests,
  readonly alternate-source binding and staged publication. The native encoder
  probes the generated carrier and reopens both decoded renditions before success.
  Existing PNG/JPEG XL PQ and HLG base modes remain unchanged.
- Extend bounded JPEG XL gain-map decoding to embedded ICC SDR/HDR
  relative-colorimetric LUT bases. Convert the original integer samples in
  bounded CMM batches, resolve an explicitly identified linear RGB application
  basis, and preserve alpha. Allow alternate ICC declarations with explicit
  primaries or validated matrix colorants. Never infer unspecified primaries
  from an arbitrary LUT. Preserve actual direct JPEG XL HDR LUT profiles when
  their explicit CICP declaration identifies conventional RGB primaries.
- Track rectangular ICC.2 calculator input/output dimensions and definite
  assignment on every conditional path. Nested matrix, curve, CLUT and
  calculator operations use their actual input/output stack effects. Existing
  element, depth, stack, temporary and work bounds remain in force.
- Extend bounded dense bispectral reflectance PCS projection to same-grid
  incident/outgoing Donaldson matrices with at most 128 flattened channels,
  explicit observer and illuminant, and the existing D50 connection contract.
  Validate the spectral white array without treating it as a defined absolute
  fluorescence white. Reject mismatched grids, channel counts and invalid data.
  ICC.2:2023 sections 6.3.3.4, 7.2.23, 9.2.112 and Annex A.3.22 inform this
  implementation: https://www.color.org/specification/ICC.2-2023.pdf
- Add independent carrier, numeric, malformed-input and catalog tests to
  existing test targets. Update API and format documentation. Preserve the
  standardized HDR measurement and mastering metadata paths from the input.
  JPEG XL intensity target and OpenEXR whiteLuminance are distinct from
  MaxCLL/MaxFALL; no private metadata field is invented as a substitute.

## Verification of current source

| Check | Result |
| --- | --- |
| HDR transfer, gain-map and Ultra HDR raw-pair arithmetic | Passed, UBSan and warnings as errors |
| ICC MPE/PCS, rectangular calculator and dense bispectral validation | Passed, UBSan and warnings as errors |
| ICC matrix regressions | Passed, UBSan and warnings as errors |
| HEIF/AVIF sample-description assembly | Passed, UBSan and warnings as errors |
| Python release tests | 68/68 passed |
| Declaration documentation | 870 Vala + 281 Python + 326 headers + 901 native definitions = 2378/2378 |
| Python, XML/UI and shell syntax | 29 Python, 4 XML/UI, 2 shell files passed |
| Complete Meson/Vala build, libuhdr raw-pair and libjxl CMM execution | Not run locally |
| Installed ABI/GIR, Debian package, security and hardware qualification | Not run locally |

The independent native and worker test code is included, but execution of the
actual new libuhdr carriers, embedded JPEG XL LUT fixture, and full iccDEV
integration requires the intended development libraries. No codec stubs were
used to pass the standalone tests. The existing reduced-profile rejection
implementation is retained. Historical reports are not current test results.

## Remaining limitations

This is not complete ICC.2 conformance: sparse and differing-grid bispectral
profiles, general material/multiplex profile chains, application-defined
calculator environments and further processing elements remain unsupported.
The new dense fluorescence projection is independently validated numerically,
not yet qualified through the complete CMM. Libuhdr pair export requires an
opaque SDR base; PQ/HLG-base and transparent pairs are supported only by the
existing PNG/JPEG XL contracts. Arbitrary custom gain-map authoring spaces,
additional externally sourced production fixtures, complete Glycin fallback
color attestation, and standardized HDR metadata parity where format support
exists still need work. No claim is made that all Priority 3 items are finished.

Full Codex qualification must run the current 74-target suite and installed
release checks without waiving failed tests or dependency requirements.

## Packaging

Retained 612 original files: 28 modified, one verification
report added, none removed. Original executable modes, engineering standards,
ABI baselines and historical build evidence retained unchanged.
