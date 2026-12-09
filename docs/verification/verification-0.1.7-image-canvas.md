# Majoris-Image 0.1.7 — ImageCanvas

## Implementation

A GTK4 `ImageCanvas` presents caller-owned `MutablePixelBuffer` storage. It
shares viewport transforms, color-policy decisions and texture conversion
with ImageView. It caches visible 256-pixel tiles with one-pixel sampling
margins; one bounded region is prepared at a time, with stale publication
rejected using cancellation, source identity, tile identity and revision.
Integer working-space textures use packed sRGB bytes. Other encodings use
canonical immutable regional snapshots and existing native color conversion.
The additive sRGB tone-mapped encoding uses the existing shared SDR kernel,
not a separate tone mapper. All new widget and example logic is Vala; the
existing C presentation adapter was extended for the new encoding only.
The component does not implement painting tools, undo, layers or file workflows.

## Observed checks

- Python release-policy suite: 105 tests passed.
- Production declaration-documentation presence check: 1152/1152 Vala,
  398/398 Python, 436/436 native header declarations, and 1080/1080 native
  definitions. This is a coverage check, not a semantic documentation audit.
- Compiled and ran the standalone native HDR/wide-gamut presentation reference
  test with GCC, `-Wall -Wextra -Werror`, and `-O2`. All assertions passed,
  including the shared working-space SDR fallback, alpha and cancellation.
- Existing codec, core, worker, thumbnail and VAPI sources were preserved.

## Pending qualification

Meson, valac and GTK4/GLib development metadata are unavailable in the editing
container. Full compilation, generated C/GIR/ABI checks, the registered GTK
canvas test, GDK color-state tests, the real X11 contact tests at scales 1 and 2,
installed examples, and measured latency/memory qualification are not run.
The release gate now requires the new canvas test. The target must also verify
actual stylus pressure/eraser delivery and native HDR on suitable hardware.
No codec requirements were removed or made optional to accommodate the local
limitations. The existing pixel-budget and single-owner contracts apply;
visible textures may cover the whole raster in fit mode and add renderer memory.
Legacy specialist APIs remain for ABI compatibility. Priority 9 will address
native reduction and Vala migration.
