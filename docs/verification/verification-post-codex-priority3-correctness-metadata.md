# Priority 3 correctness and HDR metadata continuation

## Baseline

Input: `Majoris-Image(20261206-051246).zip` (596 files). Codex's current
`build-retest-2073f2e/` reports successful compilation and 66/69 Meson tests
passing. All historical build evidence is retained, not represented as tests of
this revision. The three failures concern the ICC neutral-axis transform and
HEIF sequence native/public metadata verification. The patched AVIF global
content-light test passed its assertions before the HEIF failure.

## Changes

- Derive Bradford adaptation and D65 working RGB matrices from consistent ICC
  D50 and D65 whites. Preserve the existing PQ error tolerance of 0.015.
- Separate ICC.1 and ICC.2 CMM execution targets so a failure in one cannot
  mask the other. The release inventory replaces the combined target with
  both named targets. Add a numerical HLG LUT reference-display test.
- Retarget explicitly identified standard HLG display-relative ICC LUTs to a
  supported peak/gamma using a PCS luminance scaling factor rather than a
  second HLG transfer. This contract assumes the standard reference-display
  OOTF; arbitrary artistic display transforms cannot be uniquely inverted.
- Interpolate bounded spectral observer and illuminant samples to the profile's
  PCS wavelength grid when their ranges cover that grid. Reject extrapolation,
  invalid sample values and insufficient viewing-condition data.
- Require libheif 1.23.7 or later for the full sequence profile. The prior
  1.23.6 dependency ignores the required per-sample metadata. Add a native
  configure-time production writer/decoder probe with distinct mastering and
  light levels, preserving the existing strict actual-decoder verification.
  Cross builds must qualify this probe on their target. The new dependency
  version and probe are not a claim that the full HEIF regression has passed.
- Add standard independent AVIF sample-description mastering and light metadata
  to the existing bounded movie-table writer, using intra-only picture samples.
  Keep the prior sequence-wide AVIF CLLI path. Verify each sample's actual
  container metadata and reopen the encoded animation through libavif for
  frame geometry, transfer, depth and timing. The canonical reader resolves
  one validated visual description per picture and attaches its fields to the
  selected decoded frame. Noncanonical external files retain the existing
  decoder path. External players' interpretation of every description is not
  asserted.
- Add opt-in automatic MaxCLL/MaxFALL using the existing signed integer options
  (`-1` in both fields). Measure the quantized output RGB input for direct
  PNG/HEIF/AVIF stills, global APNG (maximum across frames), and independent
  HEIF/AVIF frames. Never reuse stale source light values. For HLG use the
  1000-nit reference display; for lossy encoders measure input, not decoded
  reconstruction. All-black content omits the metadata. APNG adds a bounded
  staging prepass and retains the standard global PNG metadata contract.
- Advertise explicit additive worker capabilities and preserve existing public
  ABI, defaults, sandbox, protocol versions and source retention validation.

## Verification on this revision

- Five existing native suites passed with warnings as errors and UBSan: HDR
  representations, ICC matrix, ICC MPE/PCS, PNG gain maps and independent
  sample-table metadata. The sample-table test now exercises both HEVC/AV1
  sample entries and ordinary/extended chunk-offset inputs (four combinations).
- Standalone production sequence writer harness with actual installed libavif
  1.2.1, libpng and libtiff passed distinct-mastering/different-brightness AVIF
  frames for PQ and HLG; the writer reopened and decoded every frame and
  verified its canonical metadata. The same harness passed measured PQ/HLG
  APNG sequences. It exercises the new independent path, not the historical
  patched global AVIF CLLI writer. No temporary codec stubs were used.
- Independent installed LittleCMS runtime check of the original exact PQ ICC
  fixture and new adaptation matrices: maximum error 0.000768 working units
  (original test tolerance 0.015). Full-intensity neutral output approximately
  49.261767, 49.260929, 49.260411; expected 49.261084. This is a numerical
  reference check, not execution of the full combined production CMM adapter.
- 68/68 Python release tests passed. Declaration checker: 870 Vala, 281
  Python, 320 native header and 880 native implementation declarations;
  2,351/2,351 documented. The expected full Meson suite is 70 targets under
  the previous configured profile, including the split CMM targets.
- New public integration cases cover still automatic measurement and AVIF
  sequence metadata; native HEIF measured frame tests and the configure probe
  require the intended dependency. No fresh full Meson/Vala/GTK compilation,
  ICC.2 CMM execution, actual libheif 1.23.7 round trip, installed ABI/GIR,
  or Debian package qualification was run locally.

## Remaining scope

The three historical failures are addressed at the source/dependency contract
level; full Codex execution must confirm them. Do not certify all Priority 3
requirements until actual regression results are available. General spectral
chains and material/fluorescent PCS, application-supplied dynamic calculator
environments, arbitrary nonlinear ICC LUT gain-map math spaces, automatic
light measurement for independent collections and more external production
fixtures remain outstanding. APNG's global properties are a format contract,
not a reason to invent private per-frame metadata. The new canonical AVIF
sample-description profile is not a general arbitrary movie-table reader.

References:

- https://github.com/strukturag/libheif/releases/tag/v1.23.7
- https://sources.debian.org/src/libheif/1.23.7-2/libheif/sequences/track_visual.cc
- https://aomediacodec.github.io/av1-isobmff/
- https://www.w3.org/TR/png-3/
- https://www.color.org/specification/ICC.2-2023.pdf

## Packaging checks

596 baseline files retained; 35 modified, 2 added, none removed.
Original public ABI baselines and standards remain byte-for-byte identical.
Historical evidence unchanged. Executable permissions restored from the
previous source ZIP for debian/rules and tests/release/installed_consumers.py.
Syntax checks passed: {'Python': 29, 'XML/UI': 4, 'shell': 2}.
