# Priority 6 — GTK frame and page selector

## Scope

Base: `Majoris-Image-2.0.1-Priority5-Image-Crop-View(1).zip`.
Majoris Engineering Standards v1.8 remains unchanged. The new selector
composes ImageView with native GTK controls from an embedded UI resource.
The existing animation controller, Core export engine, worker protocol and
codec implementations remain unchanged. `ImageView.selected_document` is an
additive property; `ImageView.document` continues to retain the original
animation document. The selected frame or page is the already decoded document,
not a new pixel allocation. Save requests retain that source selection and
leave the actual encoding and destination choice to the application.

The one-based UI timeline is an image-index timeline, not a time-proportional
filmstrip. Duration and available decoder timestamps are displayed separately.
Slider changes are coalesced for 120 ms; active navigation is single-flight,
and generation checks reject stale source results. This pass does not add
thumbnail strips, video-backed motion-photo decoding, or animated encoding.
The Priority 5 live arbitrary-angle crop preview remains outside this scope.

## Checks performed

| Check | Result |
| --- | --- |
| Existing Python release-policy tests | 68 passed |
| Python syntax | 29 files parsed |
| XML syntax | 4 files parsed; UI IDs and resource declaration matched |
| Shell syntax | 2 files passed |
| Declaration documentation | Vala 572/572; Python 277/277; native headers 46/46; native functions 142/142 |
| Existing Core, worker, native, benchmark and ABI baseline source files | Byte-identical to input |
| Engineering standard | Byte-identical to supplied v1.8 |
| Native build, resource compilation, GTK runtime and installed GI | Not run: Meson, valac, glib-compile-resources and required development dependencies unavailable |

Existing GTK lifecycle coverage was extended with a GtkBuilder selector,
coalesced timeline selection, a captured noninitial GIF frame exported after
subsequent navigation, replacement by a multipage TIFF, page selection and
cancellation. The installed GI builder check now also constructs the selector.
No new registered test or benchmark is added.

On Debian 13 with the normal development dependencies, run the configured
Meson build and the existing `GTK view lifecycle and navigation` test, the
regular unit/integration/security suites, and installed ABI/GI checks. Verify
that the resource is compiled and linked into the GTK library, that the
selected output pixels match the captured frame, and that existing playback
and crop behavior are unchanged. Native compilation and runtime qualification
must not be inferred from the static checks above.
