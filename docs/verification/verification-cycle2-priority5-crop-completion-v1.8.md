# Cycle 2, Priority 5 — Crop surface completion

Base: `Majoris-Image-2.0.1-Cycle2-Priority4-Fallback-Metadata.zip`.
Engineering standard: Majoris v1.8, byte-identical to the supplied standard.

## Implementation

- The crop widget rotates the already-presented texture live at -45 to +45
  degrees and maps pointer offsets back into original integer source edges.
  The output guide remains axis-aligned. Orthogonal presentation continues
  to use the existing tiled viewer; live angled presentation uses its retained
  preview texture rather than decoding or materializing a new image.
- Automatic trim is opt-in. The shared `RenderOptions.straightened_size()`
  calculation derives a centered safe interior with the pre-rotation crop
  ratio, integer rounding, and a conservative two-pixel source-edge inset.
  The worker rotates linear premultiplied samples, crops the centered
  interior, and restores straight alpha. Too-small crops fail explicitly.
  Existing transparent source content is not removed by geometric trimming.
- Recipe version 3 and worker request version 6 gate the additive trim
  property, including combinations with selected-image and HDR policies.
  Versions 1–2 and request versions 1–5 retain their existing behavior.
- Four guide modes are provided: thirds, quarters, golden ratio, and center.
  Touch crop mode enlarges the hit region and handles after touch input;
  explicit navigation mode delegates touch pan/pinch to ImageView. This does
  not claim simultaneous touch cropping and pinch zoom.
- `CropEdit` captures the selected frame/page and a private recipe snapshot.
  Returned recipes are defensive copies; the host uses the existing encoder
  and original source verification. Equal-dimension source replacements reset
  geometry via the viewer's load generation. Existing frame geometry is
  retained across same-size animation frame navigation.
- No new codec dependency, worker operation name, or application save dialog.
  No new benchmark or Meson test registration. Existing recipe, protocol,
  GTK input/lifecycle and installed GI coverage has been extended.

## Verification performed

| Check | Result |
| --- | --- |
| Existing Python tests | 68 passed |
| Python syntax | 29 files parsed |
| XML/UI syntax | 4 files parsed |
| Shell syntax | 2 files checked |
| Declaration documentation | Vala 634/634; Python 278/278; native headers 61/61; native definitions 170/170 |
| Independent geometry model | 540 valid combinations contained within the inset; 270 too-small combinations rejected |
| Engineering standard | Byte-identical |
| Existing ABI baseline and benchmark files | Preserved |
| Native Vala/GTK/libvips compilation and runtime tests | Not run; native toolchain/development dependencies unavailable |

The independent geometry calculation is a mathematical reproduction, not
execution of the Vala or libvips code. The existing native regressions check
actual output geometry and corner samples, rotated input, recipe cloning,
source replacement, selected frame capture and protocol downgrade rejection.
They remain unexecuted. No native, physical touchscreen, Wayland, HiDPI or
HDR display qualification is claimed. Installed API/ABI must be verified on
a configured Debian/Majoris runner. The earlier mandatory libuhdr package
requirement remains unchanged.

## Remaining boundaries

Live angled preview uses the presentation texture, not arbitrary-angle tiled
full-resolution preview. Final output uses the existing full-resolution export
path. Native rotation rasterization and exact corner sampling require the
actual native regression tests. Automatic trim retains the oriented input
ratio up to pixel rounding and may discard extra edge pixels for safety.
Application controls and save dialogs remain host-owned. Touch navigation is
an explicit mode. No change to frame selector, sequence export, codec coverage,
metadata retention or the media-library boundary is included in this pass.
