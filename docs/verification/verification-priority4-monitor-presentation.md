# Priority 4 — native HDR and wide-gamut monitor presentation

Source baseline: Majoris-Image-2.0.1-Priority3-Color-HDR-Correctness.
This release extends the existing GTK presentation Strategy and native
Adapter, without changing the worker protocol, public enum values, export
semantics, or required dependencies.

## Implemented

- Parametric compositor preference classification for PQ, compatible
  reference-relative extended-linear HDR, HLG, Display P3 and BT.2020 SDR.
  Validate encoding primaries, transfer support and reference luminance;
  ignore physical-target gamut as an encoding declaration.
- Cancellable native conversion to matching float32 texture encodings;
  retain reference-white meaning, straight alpha and bounded buffers. HLG
  uses the shared reference-display OOTF inversion, not retagged PQ pixels.
- Wide-gamut SDR source conversion before gamut compression; SDR transported
  in an HLG texture is bounded at reference white.
- Exact encoding identity in the presentation decision, tile cache and
  animation prefetch; cancel obsolete work on output changes and suppress
  stale encoded textures while awaiting replacement.
- Shared HDR/SDR media-frame crop preview policy, including original-source
  re-rendering on monitor changes, without changing crop geometry or export.
- Existing SDR fallback and existing external texture ownership remain.
  Unsupported or unsuccessful color state creation falls back conservatively.

## Executed verification

- 68/68 Python release tests passed (`python3 -m unittest discover -s
  tests/release -p 'test_*.py'`).
- Declaration-adjacent documentation: Vala 891/891, Python 282/282, native
  headers 387/387, native definitions 1039/1039 (2599/2599 total).
- New standalone HDR and wide-gamut presentation reference test passed using
  GCC `-std=c11 -Wall -Wextra -Werror -fsanitize=undefined`, linking the actual
  GTK-independent production presentation and HDR transfer implementations.
  Covers PQ/linear/HLG reference white and peak values, bounded SDR transport,
  Display P3 primary reconstruction, alpha, nonfinite/invalid buffers,
  cancellation and supported/unsupported feedback classification.

## Added integration coverage (not executed here)

- Expanded presentation policy tests for every new preference and encoding.
- GDK color-state/readback tests for the newly prepared texture encodings.
- Tile cache tests for encoding-only invalidation between HDR representations.
- Media crop HDR preference and SDR restoration tests retaining coordinates and
  original HDR export data.

## Remaining limits and qualification

The full Meson build, native GTK/Vala integration tests and installed ABI/GIR
checks have not been executed in this environment. Historical build directories
and verification reports included in the input archive are not evidence for
this revision. No dependency installation was attempted. The HLG color-state
and renderer path must be tested on the actual GTK and compositor combination.
A fixed reference-relative encoding is supported rather than arbitrary custom
output luminance descriptions; unsupported descriptions use SDR fallback.
For HDR on SDR output, the existing worker's SDR tone mapper remains; a larger
SDR target gamut is not used by that tone mapper. Monitor-specific output
mapping is delegated to the compositor, which owns the target transform.
Physical luminance, gamut, white-level, blending and monitor transitions must
be checked with real SDR/HDR outputs. `NATIVE_HDR` remains reserved and the
library reports `HDR_SUBMITTED`, not verified physical HDR scanout.
