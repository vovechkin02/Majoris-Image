# Majoris-Image product scope — 0.1

The 0.1 product restart is strictly a reusable image component: **view, crop,
convert, generate thumbnails, and provide mutable pixel primitives**. It is not
an image editing application. Native image animation and independent image pages
are viewing/conversion features; video-backed motion belongs to Media.

## Current implementation and next priorities

| Capability | Current source status |
| --- | --- |
| Still, native animation, multipage viewing and HDR display | Priority 4 viewer API and lifecycle consolidated |
| All reference readers and 34 raster output identifiers | Existing codec implementations retained; full build defaults required |
| Rectangular crop | Priority 6 typed rectangular capture, exact pixel extraction, bounded preview and direct export |
| Compatible still and complete-document conversion | Typed facade, planning, source scope and canonical pixel export consolidated |
| Desktop thumbnails | Typed generator and uncached desktop command added; existing private previews retained |
| Mutable pixel buffer | Priority 7 six typed storage formats, pixel and region access, revision, dirty signal and snapshots |
| GTK `ImageCanvas` | Priority 8 visible-region presentation, viewport, contact and overlays |
| Codec, HDR and viewer consolidation | Priorities 2–4 implemented in source; qualification pending |
| Unified conversion | Priority 5 implemented in source; qualification pending |
| Native reduction, Vala migration, production qualification | Priorities 9–10 |

## Excluded from the new API

Layers, masks, brushes, undo, filters, photographic adjustments, arbitrary
straightening/auto-trim, professional RAW development, ICC profile authoring,
creative HDR grading/mastering, independently authored gain-map renditions,
texture mipmap generation, layout/channel authoring, vector authoring, filmstrip
and timeline authoring controls, media pairing and video processing. Correct
interpretation of these representations in existing inputs is not excluded.
Compatible flattening, source-preserving sequence conversion and gain-map
construction from a single HDR image remain ordinary conversion.

## ABI 2 migration boundary

The product release restarts at 0.1.0. Core and GTK keep SONAME 2, the installed
VAPI/pkg-config identities and the worker wire protocol. Their additive library
version is now 2.8.0. Debian uses epoch 1 for monotonic package upgrades. Do not use
the product version as an ABI or worker protocol identifier.

The reference has existing ABI 2 consumers, tests and worker contracts.
`ExportOptions`, `RenderOptions`, `EncoderRegistry` specialist methods, media
interop types, frame selector/filmstrip and timeline APIs, and crop straightening
remain compiled for compatibility. They are not part of the new supported
consumer scope. Previously rejected authoring remains rejected; this change does
not reactivate it. Physical removal requires an explicit ABI migration, consumer
inventory, replacement coverage, and removal of associated legacy-only tests.
No native decoder/encoder is deleted solely for supporting complex inputs.
The compatibility decision is intentional, not a claim that the legacy surface
has already been physically eliminated.

## Design rules

Use Vala for owned policy and orchestration; use C with GLib/GIO where necessary
for native APIs and validated kernels. Prefer enums, flags and existing types
for closed choices. A single adapter translates typed conversion options to
existing wire tokens. Do not alter public ABI or serialized identifiers silently.
The registry is the authority for format aliases, not a second format list.

The desktop thumbnail manager owns the shared freedesktop cache. Its command
must only write the requested output, not populate a duplicate private cache.
The private arbitrary-size preview cache remains bounded. Direct desktop cache
lookup/publication outside the existing host infrastructure is not yet added.

## Acceptance

New API entry points expose ordinary conversion only, with explicit alpha/range
policies. New code must not introduce any specialist authoring dependency.
Compilation, full format tests, native HDR display, ABI comparison and package
qualification are required before publication. See [0.1 API](api-0.1.md).

Earlier scope/ABI details are retained in [ABI 2 reference](api-2.md) and
[historical verification](verification/README.md).

## Priority 2 update (0.1.1)

Typed format discovery and shared thumbnail MIME discovery are implemented in
source, retaining all existing encoders and native decoder implementations.
ABI 2 remains additive (library version 2.2.0). Legacy specialist options and
entry points remain for compatibility. Compilation, real codec qualification
and installed ABI checks must be performed in the target build environment.


## Priority 3 update (0.1.2)

Shared SDR mapping and native working-white constants replace duplicated
presentation and worker calculations. Legacy tone tokens are interpreted via
one typed compatibility enum; ordinary conversion retains its two range choices.
No editing or mastering features are added. All codec paths, the existing
thumbnail executable, and ABI 2 remain supported at the source level. Full
build, codec and physical display qualification are pending.

## Priority 4 update (0.1.3)

ImageView input, viewport coordinate mapping and selection lifecycle are
consolidated. Its typed playback state and cancellable loading operations
are additive under ABI 2 (library version 2.4.0). Still, animation, multipage,
SDR/HDR and tiled rendering remain in scope. External textures remain a
caller-prepared presentation input, not an exportable image document. No
specialist editor or mastering features have been added. Priority 5 is unified
conversion; full native and GTK runtime qualification remains pending.

## Priority 5 update (0.1.4)

The unified Vala facade exposes explicit selected/complete source conversion,
source-dependent planning, standard SDR color-space selection, quality-controlled
lossy encoding requests and immutable pixel-buffer conversion. All routes use
the existing encoder policy and protected publication transaction. Pixel export
shares the existing isolated canonical-pixel transport; no media application or
specialist authoring API is required. The 34 output identities and all native
codecs remain unchanged. Priority 6 consolidates the rectangular crop API.
Full build and runtime qualification remain pending.


## Priority 6 update (0.1.5)

`ImageCrop` captures one original still, page or frame without a legacy editing
recipe. Its immutable geometry and quarter-turn/mirror orientation support
preview, exact pixels within the existing immutable-buffer budget, and direct
export. `ImageCropView` uses typed guides and preserves crop geometry during
failed page navigation. Arbitrary straightening and media editing remain
compatibility-only. Priority 7 is mutable pixel storage.

## Priority 7 update (0.1.6)

`MutablePixelBuffer` adds compact integer SDR storage and float16/float32
linear storage for extended color/HDR. Explicit range and alpha contracts
reject unrepresentable values, and staged region commits cannot invalidate
immutable rendering/export data. GObject change notifications and regional
snapshots establish the canvas boundary. No drawing tools or editing history
are included. Priority 8 adds the canvas consumer of these primitives.


## Priority 8 update (0.1.7)

`ImageCanvas` is a reusable GTK4 consumer of `MutablePixelBuffer`. It presents
committed pixels, handles viewport mapping and forwards contact input including
available pressure/tool data. Only visible regions are cached, and overlapping
writes invalidate their textures. No painting, brush, selection, layer, undo or
file-save workflow is implemented in the control. Source and export remain
independent of output tone mapping. Priority 9 is native reduction and Vala
migration; compiled and hardware qualification remain pending.


## Priority 9 update (0.1.8)

Desktop registration and worker operation policy are Vala-first. The native
allocation migration preserves recoverable allocation failures and existing
codec ownership. No new specialist authoring features or public API changes
are introduced. The installed ABI remains 2, additive library version 2.8.0.
Full build, numerical/performance and ABI qualification remains Priority 10.


## Priority 10 update (0.1.9)

The source candidate retains the five intended capabilities and ABI 2. The
release gate now exercises typed conversion and mutable raster bindings in
installed packages, including canvas presentation and HDR snapshot export.
Actual application qualification includes Paintbrush. Production status is
pending the compiled, package, performance and physical target gates; no
specialist authoring API is added.
