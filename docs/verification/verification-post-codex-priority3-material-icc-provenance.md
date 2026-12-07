# Priority 3 material visualization, custom ICC authoring and color provenance

## Baseline and scope

Input: `Majoris-Image-2.0.1-Post-Codex-Priority3-Sparse-Environment-Wide-Gamut (1).zip`.
The historical Codex build and test reports in that archive remain unchanged.
The input contains 75 expected full-profile Meson targets; two independent
material composition/execution targets are added, for 77 expected targets.
This is a source implementation continuation, not a new full Codex build.

## Implemented

- Explicit RGB ICC.2 material identification/visualization composition. Resolve
  A2M0 to M2B1 or M2S1 with named MCS channels, case-sensitive UTF-8 matching,
  both subset constraints, channel reordering, and ui08/ui16/fl16/fl32
  destination defaults. Reject duplicate or overlapping tag records, invalid
  names, unmatched mandatory channels, invalid numbers and channel discontinuity.
  Build a private bounded RGB-to-PCS MPE and use existing spectral projection
  and ICC.2 CMM execution. The source HDR declaration and visualization's
  explicit reference luminance are required. Source and visualization profiles
  are never rewritten. The implementation follows ICC.2:2023 material connection
  space, mcta, mdv and MPE tag definitions. Native PNG/TIFF RGB worker routes
  require evidence that the requested material profile was consumed. The
  application supplies the visualization explicitly; no system lookup occurs.
  Reference: https://www.color.org/specification/ICC.2-2023.pdf
- Immutable request-local visualization configuration, additive DecodeOptions
  property, worker envelope 18, and strict rejection of missing or incompatible
  material routes. Retain application calculator environments without consulting
  OS state. Reject fallback and coefficient-copy paths that cannot execute the
  requested visualization. Preserve versions 1–17.
- Custom ICC.1 matrix-shaper SDR-base PNG independent rendition pairs, with a
  new `encode_gain_map_pair_with_icc` API and capability. Validate the RGB/XYZ
  profile, linear basis, complete 16-bit monotonic TRCs and representable samples.
  Compute the base code from the actual supplied curve, then calculate gain
  against the quantized base's exact decoded light. Preserve the embedded ICC
  and straight alpha; no conflicting CICP or silent clipping. Add envelope 19
  with conflict and downgrade checks. Existing five-carrier and explicit
  conventional-primary authoring contracts remain intact.
- Use consistent exact D50-to-D65 and D65-to-linear-BT.709 color matrices in
  both HDR matrix-shaper and LUT processing. Keep existing conditioning and
  malformed-profile limits.
- Report source ICC digest, byte count and validation class separately from
  decoded-pixel color attestation. Recognize supported ICC.2 profiles through
  the bounded HDR adapter rather than mislabeling them invalid simply because
  LittleCMS is not an ICC.2 CMM. Glycin fallback provides explicit evidence
  and verification flags, but does not claim arbitrary frame ICC attestation.
- Expose standardized JPEG XL intensity-target, minimum-nits, linear-below and
  relative-to-max-display fields in native HDR still and sequence metadata,
  plus explicit OpenEXR white luminance. Do not relabel any as MaxCLL/MaxFALL
  or invent cross-container representations.
- Add a 600-byte independent LittleCMS-generated custom matrix/TRC profile
  fixture; extend native and public pair round trips, native material tests,
  worker envelope tests and native JPEG XL sequence metadata assertions.
  Preserve prior mandatory test inventory and existing public ABI baseline.

## Verification on this revision

| Check | Result |
| --- | --- |
| HDR transfer, gain-map arithmetic and custom-profile quantized ratios | Passed, warnings as errors and UBSan |
| ICC MPE/PCS validation, sparse and differing-grid projection, environment binding | Passed, warnings as errors and UBSan |
| ICC matrix colorants and inverses | Passed, warnings as errors and UBSan |
| HEIF/AVIF sample-description assembly | Passed, warnings as errors and UBSan |
| Material profile composition, routing/defaults and rejection | Passed, warnings as errors and UBSan |
| Independent LittleCMS custom profile generation, native matrix and inverse check | Passed |
| PNG gain-map implementation and expanded native PNG test translation units | Compiled, warnings as errors; not linked/executed locally |
| Material iccDEV execution test translation unit | Compiled, warnings as errors; not linked/executed locally |
| Python release tests | 68/68 passed |
| Declaration documentation | 877 Vala + 281 Python + 339 headers + 947 native definitions = 2444/2444 |
| Full Meson/Vala, worker protocol and actual material CMM execution | Not run locally |
| Actual PNG custom ICC carrier, public API and JPEG XL metadata regressions | Not run locally |
| Installed ABI/GIR, full codec/security qualification and Debian packaging | Not run locally |

No stub codec was used. The standalone suites exercise production validation,
composition, matrix and gain arithmetic. The material CMM regression is a
separate required target, not implied by the structural validation test.
The spectral M2S1 material link uses the existing bounded spectral projection;
its composed end-to-end CMM route is not locally qualified. The actual
custom PNG carrier test and public worker tests likewise require the full
native/Vala toolchain. Run all 77 targets in the intended full profile, with
mandatory dependencies, before certifying the revision. Existing historical
build evidence applies only to the versions that produced it.

## Remaining boundaries

The bounded RGB-image material path is not unrestricted ICC.2 MCS device
conformance. Arbitrary non-RGB material inputs, other material profile
classes/intents, and general sparse intermediate operations remain unsupported.
Custom ICC authoring is currently limited to PNG SDR-base matrix-shaper RGB;
custom PQ/HLG, nonlinear LUT authoring and arbitrary ICC spaces in other pair
carriers remain outside this implementation. General Glycin frame-level color
attestation requires a newer API that actually exposes those facts; the current
Glycin 1 contract stays fail-closed. Further standardized cross-container HDR
metadata authoring and external production interoperability fixtures remain
unqualified or unimplemented where appropriate. Do not treat native luminance
fields as interchangeable. Full Priority 3 completion cannot be certified.

## Archive integrity

614 original files retained; 36 modified, 5 added, none removed.
Syntax checks passed: {'XML/UI': 4, 'Python': 29, 'shell': 2}. Original permission bits, engineering standards,
ABI baseline and historical qualification reports preserved.
