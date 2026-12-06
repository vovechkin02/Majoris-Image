# Priority 3 continuation — spectral chains, LUT gain maps and item metadata

## Baseline and scope

Input: Majoris-Image 2.0.1 Post-Codex Priority 3 Correctness Metadata.
The preceding Codex build evidence is historical, not a qualification of this
revision. The prior ICC white-point correction and HEIF 1.23.7 requirement
are retained. No public ABI, protocol version, security limit or default
export policy is changed. New measurement semantics are guarded by the
`measured-hdr-items` capability. The Engineering Standards v1.8 and ABI
baselines are unchanged.

## Implementation

- Share final-code RGB light measurement between timed sequences and
  independent HEIF/AVIF items. Measure after quantization to the requested
  10/12/16-bit grid; use PQ or the existing HLG reference-display policy.
  Explicit `-1`/`-1` requests are distinct from zero and authored values.
  Require the staged item to omit source light values, retain validated
  mastering metadata when requested, and verify resulting item metadata
  on reopening. All-black items omit light metadata.
- Expand spectral PCS projection to a bounded channel-continuous MPE chain
  with a validated three-channel prefix, matrix or CLUT expansion, and
  rectangular affine spectral suffix matrices. Fold the suffix, including
  offsets, into the existing observer/illuminant projection; reject malformed
  directories, channel mismatches, nonfinite coefficients and unsupported
  suffix operations. Accept validated bounded calculator elements in the
  custom colorimetric PCS path.
- Use the ICC CMM for supported relative-colorimetric SDR/HDR LUT base
  conversion in embedded PNG gain-map reconstruction. Identify the selected
  linear RGB application basis from valid profile signaling or matrix
  primaries. An alternate explicit basis can be used when the base LUT does
  not identify its own RGB basis. Do not invent primaries from a perceptual
  LUT or apply the base transfer twice. ISO 21496-1 defines a linear RGB
  gain-application space, not an arbitrary nonlinear LUT space.
- Extend existing native and public worker regressions; retain the current
  test registrations, previous dependency contracts and release inventory.

## Verification on this revision

| Check | Result |
| --- | --- |
| HDR representations and final-code measurement | Passed, warnings as errors and UBSan |
| ICC MPE/PCS validation and spectral projection | Passed, warnings as errors and UBSan |
| ICC matrix regression | Passed, warnings as errors and UBSan |
| HEIF/AVIF sample-description regression | Passed, warnings as errors and UBSan |
| PQ/HLG APNG measured-sequence harness | Passed, actual libpng writer |
| Independent PNG LUT fixture generation | Passed |
| Independent LittleCMS LUT reference calculations | Passed; PQ approximately 0.455, SDR approximately 1.000 in working RGB |
| Collection staging and measurement harness | Passed, including independent black and full-PQ items |
| New ICC/PNG native test translation units | Compiled; full CMM integration not run |
| New HEIF/AVIF actual item encoding regression | Not passed locally; installed libheif 1.19.8 exposes neither HEVC nor AV1 encoder plugins |
| AVIF sequence regression harness | Failed on both input baseline and current code with the same local libavif 1.2.1; not established as a regression |
| Python release tests | 68/68 passed |
| Declaration documentation | 2,365/2,365 documented |
| Complete Meson, Vala, worker, ABI/GIR, Debian qualification | Not run; required in Codex |

Local standalone tests do not establish the complete installed CMM or codec
contract. No stubs are included. The current archive's source and test changes
must be built against the required dependencies; do not waive failing native
or public tests or downgrade mandatory dependencies. The separate previous
Codex ICC/HEIF failures still require full-build confirmation.

## Remaining boundaries

General nonlinear spectral suffix processing, material/fluorescent PCS and
application-defined dynamic calculator environments remain outside the
bounded implemented contract. Nonlinear ICC base conversion does not imply
that any arbitrary nonlinear profile defines a valid ISO 21496-1 linear
application space. More external production fixtures and full cross-codec
qualification remain necessary. Full Priority 3 completion is not certified.

Specification: ISO 21496-1:2025, Gain map metadata for image conversion.
https://www.iso.org/obp/ui/#iso:std:iso:21496:-1:ed-1:v1:en

## Archive checks

Retained 598 original files; 24 modified, one report added.
Syntax checks passed: {'XML/UI': 4, 'Python': 29, 'shell': 2}. Original permissions and historical
qualification artifacts retained. Standards and ABI files are byte-identical.
