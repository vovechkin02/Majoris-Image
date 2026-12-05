# Priority 5: GTK interactive crop surface

## Scope

Input: `Majoris-Image-2.0.1-Priority4-Selected-Image-Export(1).zip`.
The GTK library now contains `ImageCropView`, a compositional surface that
uses the existing `ImageView` and internal integer-pixel `CropRegion` value
geometry. The new API exposes exact pixel selection, ratio constraints,
rule-of-thirds guides, movement, resizing, quarter-turn and flip-aware
geometry, keyboard operations, and an independent `RenderOptions` recipe.
Straightening is a validated post-crop recipe value; arbitrary-angle live
preview is not implemented. Application-specific buttons and numeric fields
are deliberately host-owned. A fully developed image (not an embedded RAW
preview) is required to establish original-image coordinates. Texture-only
sources provide selection geometry without an exportable document.

## Implementation decisions and compatibility

- Composition and native GTK/GObject notifications are used; no new
  polymorphic rendering or decoder abstraction is introduced.
- The child view supplies its actual viewport and orientation. Crop geometry
  is stored in original-image integer pixel edges and mapped to display axes
  for gestures. The recipe swaps mirror axes for odd quarter turns to match
  the worker's crop/rotate/flip ordering.
- The overlay updates without requesting image processing or copying a
  full-resolution buffer. The existing child retains HDR and tile support.
- The crop widget supplies only its owned image child and imperative overlay;
  host layout and controls can be declared in GtkBuilder XML. Neutral overlay
  colors provide contrast over varying image content without new theme CSS.
- The worker protocol, Core code, encoding code, dependencies and previous ABI
  baseline symbol files remain unchanged. Public GTK API additions require
  generated C header/VAPI/GIR/typelib compilation and ABI verification.
- No new tests or benchmark registrations. Existing GTK input tests at
  scales 1 and 2 and the GTK lifecycle test have been extended with handle,
  keyboard, orientation, exact crop, ratio, recipe, selected-pixel export and
  disposal checks. The new native cases are not executed here.

## Checks performed

| Check | Result |
| --- | --- |
| Input archive CRC and extracted file inventory | Passed |
| Python release-policy unit tests | 68 passed |
| Python syntax | 29 files parsed |
| Shell syntax | Passed |
| Production Vala declaration documentation | 550/550 |
| Python declaration documentation | 277/277 |
| Native header declaration documentation | 46/46 |
| Native implementation documentation | 142/142 |
| Supplied engineering standards v1.8 | Byte-identical to bundled standard |
| Existing ABI baseline files | Unchanged |
| Native Meson build, generated API/ABI and GTK runtime tests | Not run; required native toolchain/development packages absent |
| Hardware HDR, HiDPI runtime and Wayland verification | Not run |

## Native verification on Debian/Majoris

Configure and compile using the normal repository instructions, then run the
existing tests (with Xvfb/XTest available for the input cases):

```sh
meson test -C build --print-errorlogs \
  'GTK input and accessibility at scale 1' \
  'GTK input and accessibility at scale 2' \
  'GTK view lifecycle and navigation'
```

Run the standard correctness and ABI/installed-consumer checks before
release. Existing performance matrices need not be expanded for this change.
Verify the crop overlay in a real GTK session if approving the feature for
shipping. Do not treat the static checks as native compilation evidence.
