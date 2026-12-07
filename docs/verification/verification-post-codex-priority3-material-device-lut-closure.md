# Priority 3 — material-device and HDR LUT correctness closure

## Baseline and scope

Input: `Majoris-Image-2.0.1-Post-Codex-Priority3-Registered-ICC-TIFF-Closure(1).zip`.
Version 2.0.1 and Engineering Standards v1.8 remain in effect. The previous
Codex reports are historical qualification evidence, not results for this
revision.

## Implementation

- Generalize the private ICC.2 material composition, bounded MPE validator,
  environment binder, spectral projection and CMM adapter to Gray, RGB and
  CMYK device input widths. Preserve named material-channel matching, defaults,
  subset validation, resource limits and the existing RGB contracts.
- Add native 8/16-bit Gray and CMYK TIFF material decoding with an explicit
  visualization profile. Retain the original device codes up to the CMM;
  convert to working RGB only after colorimetric evaluation and carry optional
  alpha separately. Reject non-RGB CICP and invalid channel declarations.
- Report source material-channel count and visualization reference luminance
  as separate metadata, without inventing HDR transfer or primary signaling.
- Correct a routing defect where an authoritative HDR ICC with conventional
  CICP primaries could bypass its relative-colorimetric input LUT. Validate
  and use supported LUTs, and reject unsupported perceptual-only transforms.
- Extend the existing material and spectral suites and add an independently
  registered native conventional-primary HDR LUT regression. Existing worker
  envelope 18 and public ABI baseline files are unchanged. No new public
  interface, dependency, relaxed sandbox policy or changed export default.
  The CMM adapter and existing lazy image generator remain the execution
  boundaries; no new pattern framework is introduced.

## Verification on this revision

| Check | Result |
| --- | --- |
| HDR transfer and gain-map arithmetic | Passed with UBSan |
| Custom ICC SDR/PQ/HLG pair endpoints | Passed with UBSan |
| MPE, environment, dense and terminal sparse spectral validation | Passed with UBSan |
| Material profile composition, including Gray/CMYK | Passed with UBSan |
| ICC matrix transformations | Passed with UBSan |
| HEIF/AVIF sample-description metadata | Passed with UBSan |
| Registered ICC metadata and real libtiff multipage round trip | Passed with UBSan |
| Python release tests | 68/68 passed |
| Source declaration documentation | 2,540/2,540 |
| Actual Gray/CMYK material CMM and TIFF raster round trips | Added; not run locally |
| Actual conventional-primary HDR ICC LUT conversion | Added; not run locally |
| Complete Meson/Vala/GTK, worker, installed ABI/GIR and package tests | Not run locally |

The seven standalone native suites compiled with warnings treated as errors
and undefined-behavior sanitizer enabled. Actual material CMM/libvips and
ICC LUT integration require the complete dependency/toolchain environment
(iccDEV, LittleCMS development headers, libvips development headers, Vala
and Meson). No replacement codec or CMM stubs were used. Expected full Meson
suite: 81 targets. Run the entire suite on this revision; do not reuse prior
results or skip mandatory tests.

## Remaining boundaries

Gray, RGB and CMYK material identification are not unrestricted multi-ink
or arbitrary device-channel transport. Terminal compact sparse spectral
projection is not arbitrary sparse intermediate execution. Arbitrary custom
ICC Ultra HDR authoring beyond the available libuhdr raw-input interface,
noninvertible LUT rendition authoring, general Glycin frame ICC attestation,
and further independently authored production fixtures remain outside the
verified implementation. Full Priority 3 completion cannot be certified
until remaining requirements and current-source integration qualification
are addressed.

## Archive checks

Retained 632 original files; 24 modified, one verification
report added, none removed. Syntax checks passed: {'XML/UI': 4, 'Python': 29, 'shell': 2}. Original
permissions and historical qualification artifacts retained. Standards and
ABI baseline files are byte-identical.
