# Priority 6 — Crop and geometry fidelity

## Scope

Based on the Priority 5 metadata-preservation source. Correct original-resolution
crop, rotation, mirroring and basic straightening, without extending ImageKit
into professional editing. Public API/ABI 2 and worker protocol 1 are retained.

## Changes

- Resolve normalized crop rectangles consistently on the oriented source raster,
  retaining the legacy floor, clipping and minimum-one-pixel policy.
- Convert to the working linear color representation before arbitrary-angle
  interpolation in both trimmed and expanded rotation. Rely on the affine
  operation's alpha-aware interpolation rather than double premultiplying.
  Honor nearest-neighbor selection during arbitrary-angle rotation.
- Apply fallback crop geometry before preview downsampling, using private
  file-backed MIF2 staging of only the selected original-resolution rectangle.
  Keep selected frame/page identity checks, cancellation and cleanup. The preview
  path does not weaken the existing unverified-ICC export rejection policy.
- Resolve SVG region coordinates against original integer crop edges. Bound
  dimensions and reject invalid/unrepresentable region geometry. For arbitrary
  rotation, use the nominal source raster to avoid resolution-dependent trim.

## Regression coverage added

- Eight EXIF orientations, independently known colors and transformed corner crop.
- Original-resolution crop with a deliberately tiny preview, SDR 16-bit and HDR
  source, TIFF output, alpha, pixel values, geometry and output precision.
- Expanded and trimmed arbitrary-angle HDR rotation, fractional-alpha edges,
  nearest-neighbor sampling and TIFF round trip.
- Selected fallback still and animation-frame transforms.
- File-backed Glycin crop staging matches direct full-resolution selected samples;
  invalid geometry fails without appending output.

## Verification status

- Python release-policy suite: 68 passed.
- Source declaration-documentation checker: 901/901 Vala, 282/282 Python,
  401/401 native headers and 1068/1068 native definitions (2652 total).
- Full native/Vala compilation, new native tests and Meson integration/GTK
  tests: not executed in this environment; require current-source qualification.
  Previous build directories and reports are historical evidence only.

## Remaining limits

Existing fallback ICC verification, codec-specific precision and metadata limits,
worker size budgets and physical HDR presentation qualification are unchanged.
The live interactive crop overlay and scaled SVG region preview are not exact
predictions of every exported raster sample. Expanded rotation retains existing
background behavior for opaque sources. The new regressions are not an exhaustive
Cartesian product of every format and geometry option. Do not declare runtime
qualification complete until the registered tests pass on the full build.
