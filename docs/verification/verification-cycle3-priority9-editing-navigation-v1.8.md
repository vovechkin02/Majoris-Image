# Cycle 3, Priority 9 — Editing and navigation completion

## Scope

Input: `Majoris-Image-2.0.1-Cycle3-Priority8-Native-HDR-Presentation(1).zip`.
The supplied engineering standards v1.8 are preserved byte for byte, along
with the version, installed ABI baselines, native codec sources, and
benchmarks. The changes are additive to Core and ImageKitGtk ABI 2; no worker
protocol or package dependency is added.

- Shared straightening tile presentation: inverse-map the outer angle before
  the existing quarter-turn and mirror transforms; keep alpha-safe tile masks
  and the current SDR/PQ texture policy. Tile completion invalidates the crop
  surface as well as its child. Exact recipe previews use the original selected
  source through `ImageDocument.render_edit()` / `CropEdit.render_preview()`.
- Seven reusable filmstrip slots, a 32-entry SDR texture LRU, a separately
  browsable index scale, and one draining cancellation lane. The window follows
  actual navigation and is cleared on source change or unmap.
- Verified prefix timing table, maximum 100,001 entries as allowed by the
  manifest, 64 frames per interactive batch, 1–1,024 per explicit extension.
  Full scans remain opt-in; seeking extends only as far as required. Retained
  boundaries survive cancellation but not source replacement. Positive timing,
  continuity, and source identity checks remain in place.
- Separate accessible draggable range endpoints and independent selections of
  up to 1,024 distinct original indices in inclusion order. `IndexedSelection`
  captures those indices and their document. `EncoderRegistry` reuses the
  existing per-still publication transaction for indexed or consecutive output.
- `MediaEdit` retains exactly one immutable decoded media transport and a
  private recipe. Both in-memory and file-backed inputs can be loaded into the
  crop surface with original pixel geometry and bounded worker-validated SDR
  preview. Captures preserve source timing, original HDR pixels, and ownership
  independently of navigation. Media load generation and cancellation checks
  prevent an obsolete worker result from replacing a newer source.

## Verification performed

| Check | Result |
| --- | --- |
| Existing Python release-policy tests | 68/68 passed |
| Python/XML/UI/shell syntax | 29 / 4 / 2 files passed |
| Frame-selector builder references | 36 references resolved; 40 unique IDs |
| Vala declaration documentation | 821/821 |
| Python declaration documentation | 281/281 |
| Native header documentation | 147/147 |
| Native implementation documentation | 397/397 |
| Existing native APNG compositor compilation | Passed, C11 warnings treated as errors |
| New 520-frame APNG fixture | Native read-back at ten indices matched Pillow RGBA and expected timing; index 520 rejected |
| Full Meson/Vala/GTK compilation, native GTK integration, installed ABI/GIR | Not run |

The fixture test independently generated the exact new integration fixture
using `write_navigation_animation()`, compiled the existing production APNG
compositor with libpng and zlib, and verified geometry, depth, frame count,
loop count, transfer, timestamps, durations, and pixels at indices 0, 1, 6, 7,
255, 256, 511, 512, 518, and 519 against the expected values and Pillow.
This is evidence for the fixture and its decoder, not execution of the new Vala
navigation logic. The existing viewer lifecycle, tile-coverage and installed
GI checks have been extended. No new Meson test registrations or benchmarks
were added. The integration test timeout was increased to cover additional
worker requests, including the existing repeated lifecycle stress test.

## Qualification and limitations

The environment lacks Meson, valac, GTK4, GIO and libvips development packages.
The new Vala code, GTK builder instantiation, actual rotated tile display,
media snapshot export, cancellation and installed ABI/GIR remain to be verified
on the full Debian build. The live straightening overlay is a geometric view;
worker-rendered captured previews use the exact edit recipe. Native tiles are
available only on the existing region-capable still routes, not all animation
or media paths. Imported media uses a deliberately bounded SDR preview, not
native HDR tiles, while retaining original HDR samples for rendering/export.
The timing table removes the former 512-frame selector cap but does not raise
any codec's frame count, memory, or time budget; its scans may still launch one
worker per frame. The virtual filmstrip uses a browse scale and reusable slots,
not a continuously scrolling GTK ListView. Independent selections export
separate stills only, not arbitrary reordered timed animation containers.
Existing explicit touch crop/navigation mode is retained; simultaneous crop
and pinch gesture arbitration is not newly implemented. Full native release
and HDR display qualification remain outstanding from earlier priorities.
