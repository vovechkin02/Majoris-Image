# Priority 3 continuation: reversible LUTs, five-carrier gamut and ICC provenance

## Baseline and implementation

Input: Majoris-Image 2.0.1 Post-Codex Priority 3 Custom HDR ICC White
Luminance. Historical Codex reports are not evidence of a fresh build of this
revision. The Engineering Standards v1.8, public ABI baselines, existing
worker schemas and mandatory dependency contracts are preserved.

- Extend independent PNG and JPEG XL pair authoring to supported reversible
  ICC.1 v2/v4 display-class RGB colorimetric LUTs. Require explicit A2B1 and
  B2A1, bounded classic RGB LUT types, known conventional CICP primaries,
  matching transfer and reference luminance. Use real LittleCMS forward and
  reverse transforms. The forward CMM must reproduce the quantized base in
  the declared linear basis before gain ratios are computed. Inverse failures,
  unrepresentable colors, conflicting or ambiguous profiles and unsupported
  floating-point LUT alternatives fail closed. Existing matrix-shaper behavior
  is retained. JPEG XL uses an explicitly structured alternate color encoding
  for reversible conventional-basis LUT profiles, rather than copying LUT tags
  into an unrelated alternate transfer profile.
- Extend the existing explicit-primary pair API to opaque SDR-base JPEG Ultra
  HDR, HEIF and AVIF using the three supported libuhdr RGB input gamuts:
  sRGB/BT.709, Display P3 and Rec.2020. Convert both independent working-light
  renditions before encoding, reject unrepresentable or transparent inputs,
  and use the actual decoded gamut rather than a hard-coded SDR assumption.
  Require explicit carrier-specific capability flags and additive worker
  envelope 21 over schema 5. Retain the original opaque sRGB entry point.
- Record SHA-256 and byte length of bounded embedded gain-map profiles.
  PNG retains the actual base ICC and selected alternate math-space ICC
  until metadata reporting. JPEG XL records base and decoded alternate ICC
  identities where available. The libuhdr reader reports its exposed base
  ICC. These are identities, not attestation that working RGB retains that
  encoded profile; the bytes are not attached as source export profiles.
- Add a distinct reversible LUT unit target and expand existing native imaging,
  HDR arithmetic, public API, capability-catalog and protocol regression cases.
  Existing qualification targets and tolerances are retained.

## Verification on this revision

| Check | Result |
| --- | --- |
| HDR representations and gain-map arithmetic (including P3/Rec.2020) | Passed with warnings as errors and UBSan |
| Custom matrix ICC SDR/PQ/HLG pair endpoints | Passed with warnings as errors and UBSan |
| ICC matrix regressions | Passed with warnings as errors and UBSan |
| ICC MPE, sparse spectral and environment validation | Passed with warnings as errors and UBSan |
| ICC material composition | Passed with warnings as errors and UBSan |
| HEIF/AVIF sample-description assembly | Passed with warnings as errors and UBSan |
| Independent LittleCMS fixture evaluation (actual installed runtime) | Passed for SDR, PQ and HLG |
| PNG carrier and PNG/ICC test translation units | Compiled with warnings as errors |
| Python release tests | 68/68 passed |
| Declaration documentation | 878 Vala + 281 Python + 355 native header + 971 native definitions = 2485/2485 |
| Full native/worker compilation and execution | Not run locally |
| Actual PNG/JPEG XL inverse LUT carrier tests | Awaiting Codex |
| Actual JPEG/HEIF/AVIF wide-gamut carrier tests | Awaiting Codex |
| Current ABI/GIR/packaging qualification | Awaiting Codex |

The separate LittleCMS runtime reference check evaluated the independently
constructed A2B1/B2A1 fixtures at 16-bit quantization. Maximum channel errors
in working-light units were approximately 0.000040 (SDR), 0.002366 (PQ) and
0.000118 (HLG). Classic 16-bit XYZ PCS precision is included in the bounded
forward/reverse acceptance tolerance. This is not full execution of the
production adapter, and no codec replacements were used. Expected full
Meson inventory: 79 targets (previously 78). The new target must not be
skipped to certify the full build.

## Remaining scope and qualification

This revision does not implement arbitrary non-RGB material-device input,
general sparse intermediate computations, arbitrary LUTs without a validated
relative inverse and declared linear RGB basis, or arbitrary custom ICC
encoding through libuhdr. The latter raw-input contract exposes conventional
RGB gamuts rather than arbitrary ICC transforms. The existing Glycin 1 API
still lacks general decoded-frame ICC attestation; source ICC identity is not
a substitute. Additional standardized cross-container metadata authoring and
external production fixtures remain outstanding. No invented private HDR
metadata or unsafe ICC fallback is introduced to claim feature parity.

Run the complete configured Codex build with mandatory codec dependencies,
all Meson tests, installed consumer/GIR/ABI and Debian packaging checks.
Historical test failures remain unqualified until rerun successfully on the
current source. Priority 3 completion is not certified by the local checks.

Implementation reference: libultrahdr public API, raw image color-gamut and
transfer fields and decoder profile accessor:
https://github.com/google/libultrahdr/blob/main/ultrahdr_api.h

## Archive verification

625 baseline files retained; 32 modified, one added, none removed.
Original modes, engineering standards, ABI baseline files and historical
qualification evidence retained. Syntax checks passed: {'Python': 29, 'XML/UI': 4, 'shell': 2}.
