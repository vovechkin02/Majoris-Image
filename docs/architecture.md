# Majoris-Image architecture (0.1 product, ABI 4)

**Status:** Current design reference for Majoris-Image 0.1.33 (ABI 4). This document describes
implementation boundaries and accepted design decisions, not additional public API.
Refer to [the 0.1 API guide](api-0.1.md) for new consumer contracts and [ABI 2](api-2.md) for legacy contracts, and to
[historical verification](verification/README.md) for prior test results.

## Component and dependency map

```text
Host application (Majoris Photos / Files / Paintbrush / other consumer)
  ├── ImageKit.ImageView (src/gtk/; GTK4/GDK)
  │     ├── TileCache, AnimationController, Presentation
  │     └── ImageKit.ImageDocument / DecoderRegistry
  ├── ImageKit.ImageCropView (composes ImageView; captures ImageCrop)
  ├── ImageKit.ImageCanvas (src/gtk/; GTK4/GDK)
  │     ├── ViewportTransform, Presentation, bounded visible textures
  │     └── ImageKit.MutablePixelBuffer
  └── ImageKit Core (src/core/; headless GObject/GIO)
        ├── Decoding selection, source validation, Glycin fallback
        ├── ImageSource / ImageDocument / PixelBuffer / MutablePixelBuffer / options
        ├── WorkerClient and bounded worker-output reader
        ├── ImageConverter / ConversionOptions (typed facade)
        │   └── EncoderRegistry (existing export implementation)
        │     ├── EncoderFormat / EncoderLayouts (shared contract)
        │     ├── EncoderCatalog (version-1 capability description)
        │     └── ExportTransaction (private publication adapter)
        ├── ThumbnailGenerator / ThumbnailService / PreloadManager / JobScheduler
        └── Bubblewrap process boundary → worker (src/worker/)
                                             └── native codec bridge (native/)
```

`ImageKitGtk` depends on `ImageKit` Core, never the reverse. Core holds no GTK
requirement; disabled GTK builds remain valid. The worker is an independent
executable and parses untrusted image content inside Bubblewrap, not in the
consumer process. `native/` supplies the worker's C/C++ codec functionality.
The worker accepts versioned requests; validation and version negotiation remain in
`WorkerRequest` and `WorkerClient`. Existing message keys and resource limits remain stable.

## ABI 3 scope reduction

The only public GTK controls are ImageView, ImageCropView and ImageCanvas. The host owns filmstrips, timeline UI, media pairing and drawing tools. ImageCrop captures original pixels; typed ImageConverter owns conversion. Motion extraction and retired authoring wrappers are no longer part of the worker/library. Neutral-only photographic properties were removed, with explicit validation of legacy serialized fields. Existing low-level codec options remain until the typed processing migration.

## Priority 1 design decisions

| Variation | Pattern / participants | Contract |
| --- | --- | --- |
| Ordinary still, crop, sequence conversion | Facade: `ImageConverter` delegates to `EncoderRegistry` | No native or specialist parameters; options translated before yielding |
| Codecs and native libraries | Existing Strategy/Adapter boundaries | Retain registry and worker; no new codec hierarchy or duplicated tables |
| Desktop versus arbitrary preview thumbnails | Direct policy branch in `ThumbnailService`, exposed by `ThumbnailGenerator` | Shared decode; exact/larger-tier desktop cache reuse or caller-owned publication, private bounded cache for arbitrary previews |
| GTK state and crop notifications | Existing GObject Observer | No new event bus; main-context ownership |

The public format enum replaces the private encoder-kind enum, rather than
adding a second enum and maintaining two parallel mappings. Existing string
identifiers remain only at the existing protocol/catalog and legacy boundaries.
The ABI 3 design is historical; ABI 4 hides the low-level public interfaces. See [ABI 4 scope](abi4-scope.md). Remaining low-level
specialist interfaces are migration-only. No new wrapper class is added per codec.
Mutable buffers and `ImageCanvas` are implemented in Priorities 7 and 8. See [scope](product-scope.md).

## Priority 2 design decisions

`EncoderFormat` has one enum-keyed identity table. Its protocol identifier and
alias index is derived from that table under a lock, and typed lookup constructs
only the requested descriptor. The existing catalog order and enum values are
unchanged. Both conversion APIs share destination inference. `FormatRegistry`
projects the validated installed worker catalogs into typed public snapshots;
`DecoderCatalog` aggregates reader flags by MIME type and also supplies desktop
thumbnail MIME discovery. No independent native codec or decoder table is added.
Internal range and alpha choices are enums; legacy public string properties
remain the serialization boundary. Other specialist options remain ABI migration
work. No native implementation or sandbox contract is replaced in this stage.

## Source directories

| Path | Responsibility | Boundary |
| --- | --- | --- |
| `src/core/` | Source/document/pixel models, recipes, profiling and preload coordination | Public headless contract and cohesive shared helpers |
| `src/core/decoding/` | Decoder selection, capabilities, probe, sniffing and optional Glycin | Recognize and normalize format-specific behavior |
| `src/core/execution/` | Worker IPC, job scheduling, output validation and worker contract records | Subprocess, cancellation, sandbox and result lifetime |
| `src/core/export/` | Export facade, format and layout contracts, capability description, protected source and bounded publication | Ordinary conversion with private legacy-authoring adapters |
| `src/core/thumbnail/` | Thumbnail generation, file validation and desktop/private cache | Bounded PNG outputs |
| `src/worker/` | Process entry point, operation dispatcher and format processing | Untrusted data processing in sandbox |
| `native/` | C/C++ codec, color, metadata and pixel adapters | Native library interoperability |
| `src/gtk/` | ImageView, ImageCropView, ImageCanvas, animation, tile cache and presentation | GTK lifecycle, input and display presentation |
| `src/thumbnail/` | Desktop thumbnailer executable and registration | Desktop integration |
| `tests/` | Unit, security, integration, benchmark, release and support fixtures | Independent verification |
| `docs/verification/` | Historical, date- and milestone-specific evidence | Never the canonical API or architecture contract |

`src/core/meson.build` declares one `worker_contract` list shared by Core,
the sandboxed worker and the protocol regression. The encoder contract list
includes typed policies and settings separately from the public compatibility
object. GTK compiles the small private `decoder-policy.vala` route classifier
without Core-only sequence timing helpers, which live in `decoder-timing.vala`.
The presentation policy in `presentation.vala` has no output-probing or texture
creation dependencies; `presentation-output.vala` adapts GTK and delegates to
that policy. Policy and tile tests use the same complete policy and viewport
implementations, without target-specific policy method exclusions. Private source
copies generated by Meson avoid conflicting generated C object paths without
maintaining duplicate handwritten logic. See [build boundaries](build-boundaries.md).

## Export responsibilities

New consumers use `ImageConverter` and `ConversionOptions`. The typed facade
constructs private `EncoderSettings` directly for the existing `EncoderRegistry` fidelity policy, preserving
its validation, cancellation, source freshness and protected publication.
`EncoderRegistry` and `ExportOptions` remain compatibility interfaces. Filename inference uses the same static
`EncoderFormat` identifier and alias catalog, not a separate format list.
Complete-document export dispatches to existing still, animation and collection
operations; GTK still and crop helpers capture the original selection and delegate
to the Core facade. `EncoderFormat` retains format
identity, range, precision, alpha, profile, sequence and fidelity decisions.
The shared `EncoderLayouts` module validates explicit storage/texture/sample
selectors for both Core and the worker. It receives the existing descriptor;
no layout object or virtual dispatch is added to pixel or frame processing.
`EncoderCatalog` validates the installed worker catalog and maintains the
existing JSON schema independently of export orchestration. Native publication
bindings and their size limit are shared in `ExportTransaction`.

Independent rendition-pair authoring has been removed from the runtime. Legacy wire requests reject it explicitly; the worker does not stage a second rendition.
The native fixture build is separate from production worker linkage and retains
specialist generators solely to verify decoding. Ordinary conversion does not
call these generators.

## Public declarations and type placement

`src/core/decoding/decoder-types.vala` owns the public `ImageCapabilities`
flags and private `DecodeFailure` classification. The public `RawState`
declaration lives next to its probe representation in
`src/core/decoding/image-probe.vala`. The `DecoderBackend` interface has its
own file, `src/core/decoding/decoder-backend.vala`.

`src/gtk/image-view-types.vala` owns `ViewState`, `FitMode`, and
`ScrollZoomMode`. `src/gtk/presentation-types.vala` owns `PresentationPolicy`
and `PresentationStatus`. `ImageView` remains the implementation in
`src/gtk/image-view.vala`; the names, numeric enum values, GObject properties,
signals and current GIR namespace remain stable. These splits do not create
new classes, objects, resource lifecycles or virtual calls.

## GoF pattern decisions

| GoF pattern or principle | Project participants | Intent / ownership |
| --- | --- | --- |
| **Strategy** | `DecoderBackend.accepts()`, `DecoderRegistry` | Vary registered worker acceptance and selection through an interface |
| **Facade** | `DecoderRegistry`, `ImageDocument`, `EncoderRegistry`, `ImageView` | Stable host-facing operations hide worker, codec and presentation details |
| **Observer** | GObject notifications/signals, `TileCache.changed` | Invalidate and redraw from events, not polling |
| **Singleton** | Internal `JobScheduler.shared()` | One bounded job admission policy; not a generic service locator |
| **Adapter-like integration** | Glycin fallback and native bridge | Normalize unrelated dependency APIs into existing image types; not a formal object Adapter |
| **Proxy-like boundary** | `WorkerClient` | Mediate sandbox requests without claiming a full GoF Proxy API |
| **State machine** | `ViewState`, animation generation counters | Explicit state and cancellation; not a polymorphic GoF State hierarchy |
| **Typed routing policy** | `DecoderRoute`, `WorkerLoaderPolicy` | Centralize backend/loader identity tests; not separately a GoF Strategy |

**Composition over inheritance:** `ImageView` composes TileCache,
AnimationController and Presentation. ImageDocument composes the image source,
probe, preview and worker. Do not replace these with subtype families merely
to match a pattern diagram.

**Accepted, bounded exceptions:** Glycin is a fallback path rather than an
implementation of the registered-worker Strategy execution interface. Some
GTK presentation choices depend on the private fallback route. No new
execution-provider interface is justified unless additional implementations
require true substitutability and a compatibility-preserving design is proven.
The worker's finite protocol operations remain explicit dispatch rather than
a Command-object hierarchy. Keep these decisions explicit; do not advertise
them as fully implemented GoF patterns.

## Safety, ownership and performance invariants

- Update public ABI, SONAME, GIR/VAPI and worker contracts together when scope requires retirement.
- Core processing and worker parsing remain independent of GTK.
- Worker output is validated through a stable descriptor and bounded reads.
- Native export protects source identity and publication; non-native export
  retains the verified complete-buffer compatibility path.
- Cancellation and generation checks prevent stale results from replacing
  the active document or presentation.
- Tile resources, preloads and worker jobs retain their documented budgets.
- Maintain asynchronous I/O and avoid unnecessary allocations or new virtual
  dispatch in pixel, frame and tile hot paths.
- Some metadata values have legacy wire spellings (`colour-managed`); never
  rename them while preserving protocol 1.

## Verification before changing structure

This restructuring is intended to change locations and declaration grouping,
not behavior. Revalidate a configured Meson build, all Core and GTK ABI 4
baselines, generated GIR/VAPI, installed external consumers, worker protocol,
headless builds and the relevant test profiles on the release toolchain.
Historical benchmark figures remain evidence for their recorded revisions,
**not** measurements for this source layout. See [test procedures](TESTING.md)
and [the project README](../README.md).

## Priority 3 color and HDR consolidation

The source decoder interprets ICC, CICP, PQ, HLG, gain maps and supported
linear HDR representations into the existing straight-alpha float32 linear
sRGB working representation. One HDR reference-white unit represents 203 nits;
negative and extended RGB values are retained until the destination requires
mapping. `native/working-color.h` centralizes the native luminance constants;
`WorkingColor.REFERENCE_WHITE_NITS` expresses the same value in the Vala
protocol and encoder policy. Existing codec interpretation, ICC validation and
native metadata handling remain in their respective adapters.

Vala `ToneMappingMode` centralizes legacy token interpretation without adding
JSON fields. Invalid export tokens remain errors; unknown legacy decode tokens
retain automatic behavior. Ordinary `ConversionOptions` still provides only
preserve and SDR dynamic-range choices. The worker `ToneMapper` delegates to
`image_codec_tone_map`, a thin lazy libvips adapter of the same scalar kernel
used by GTK. This avoids separate arithmetic graphs and preserves source
alpha, original geometry, and bounded region evaluation. Nonfinite RGB in the
kernel is rejected. Mapping occurs only when the selected path calls for SDR;
GTK wide-gamut paths transform to their target primaries before mapping.
The worker uses the same curve in a validated destination ICC matrix gamut
for Adobe RGB, ProPhoto RGB and compatible source-profile export. The native
profile adapter owns ICC selection and bounded colorant extraction. The shared
Vala source-color policy negotiates ordinary SDR TIFF pages independently
from their actual decoded color facts; the existing native directory writer
verifies each staged profile.

The scalar kernel and fixed luminance constants are native because they are
shared by GTK and the libvips region callback at the per-pixel hot path. Policy,
selection, request lifecycle and error propagation remain in Vala. The GTK
private `DisplayCapability` is distinct from the public codec `OutputCapability`.
The display submission/scanout distinction and original-source export routing
are unchanged. Existing native format readers and writers remain intact.

Verification: standalone HDR representation and presentation reference tests,
source documentation and Python policy tests are runnable independently of GTK.
The new GLib/libvips test verifies the actual worker adapter; target Meson build,
full codec regression, physical HDR and comparative performance qualification
remain required before declaring production readiness.

## Priority 4 ImageView consolidation

The GTK viewer is the reusable presentation facade. It composes its existing
`AnimationController`, `TileCache` and output-presentation adapter. The internal `ViewportTransform` value type centralizes quarter-turn/mirror/scale
geometry for both tile planning and public coordinate projection. It is not a
new object hierarchy or rendering backend. The tile planner still owns
coverage, prefetch and memory limits; the snapshot still composites alpha only
once when replacing preview regions. Existing native display negotiation and
texture conversion remain unchanged.

`ImageView.open_input()` owns a single generation and cancellable for stream
staging, decoding and presentation. The legacy document setter delegates to an
awaitable document-loading operation. Page requests validate bounds before
changing state and retain their previous image until a new result is committed.
The controller cancels previous animation work during page navigation and
suppresses timed playback during pending seeks. Frame publication rechecks the
request after GObject notifications; old frames cannot repopulate the cache
following a reentrant load. `PlaybackLoopMode` is authoritative for internal
repeat decisions; the old string property is a compatibility projection.

The GTK main context owns viewport, document selection and notifications.
Worker and presentation cancellation remain separate from source selection;
rendering caches are not an export source. No GTK controls for file dialogs,
mastering, editing, or frame authoring have been introduced. All reader/writer
and desktop thumbnail modules are retained. Runtime tests exercise stream
ownership, byte input, opened documents, page rejection/cancellation, typed
playback state and public pixel-coordinate round trips within existing test
windows. Full GTK and target codec qualification remain required.

## Unified conversion facade (Priority 5)

`ImageConverter` delegates to `EncoderRegistry` and the shared `EncoderFormat`
policy. `ConversionOptions` translates closed range, alpha, metadata, compression,
color and precision choices at the compatibility boundary. `ConversionPlan` is
an immutable policy projection, not a second planner. Complete source export
freezes options before opening a bounded preview and delegates to the same
complete-document transaction. The selection or source is retained until
publication; cancellation propagates through the existing async operations.

Canonical buffer export and legacy media-frame export share
`EncoderRegistry.encode_pixels()`, `WorkerClient.stage_pixels()` and the
existing pinned export transaction. Imported mutable rasters and their exact
snapshots retain a private metadata envelope. A distinct isolated editable
operation restores compatible source ICCs and uses the same descriptive adapter
as staged fallback export; caller-created pixels and Media frames remain
metadata-free. The canonical pixel transport is unchanged. This extends the
existing Facade and Adapter boundaries without introducing a new codec or service. The format matrix,
HDR alpha tests, and wide-gamut sequence tests now exercise the typed facade.

## Priority 7 design decisions

`MutablePixelBuffer` owns a single packed allocation; `PixelFormat` describes
its fixed layout and `PixelStorage` privately translates to/from `PixelColor`.
A closed switch expresses the six layouts without per-pixel strategy objects.
Integer layouts use normalized sRGB, float layouts use linear sRGB, and
straight alpha is consistent throughout. `PixelBuffer` remains unchanged.
The canonical snapshot is an owned, immutable copy, not a Memento/undo system.
Packed storage has its own byte limit. Original-source imports reuse bounded
crop regions; mutable export stages canonical strips in the existing MIF2
transport. No additional worker messages or codec adapters are introduced.
GObject Observer (`changed`, `notify::revision`) reports committed writes in the
owner context. Reentrant writes are rejected, and staged commits optionally
check a revision. No shared mutable alias or lock-based thread model is added.
Region operations validate all input before committing. Snapshot and import
check cancellation at row boundaries. The API guide defines resource limits,
ownership, errors and precision behavior. Qualification includes all six
storage layouts, invalid/stale writes, known half-float values, and encoder
round trips. Performance of large operations and future canvas integration
requires target measurement, not speculative additional caching.


## Priority 8 design decisions

`ImageCanvas` composes the existing `ViewportTransform`, `Presentation` and
texture conversion adapter, without inheriting `ImageView` or adding a second
codec path. A local tile record owns texture identity, source rectangle, sampling
margin and invalidation revision. GObject Observer connects the buffer's dirty
signal to the canvas, with explicit disconnect and main-context ownership.
Only the visible tile set is retained. Physical zoom and a 64 MiB texture
payload budget choose a power-of-two sampling step. Compact integer
working-space textures at full resolution avoid canonical expansion; reduced
textures use canonical central sampling or alpha-weighted linear filtering.
Other output encodings prepare one bounded immutable region at a time. Cancellation, buffer identity, tile identity and tile revision
protect publication. A failed negotiated output can fall back through the shared
working-space tone mapper; further failure is reported until retry. Display
mapping and input hit testing share geometry. Host input handlers, not the
library, decide how to mutate the buffer. No new design-pattern framework or
editor-specific state is introduced.


## Priority 9 design decisions

The worker command boundary translates the existing string protocol to a closed
`WorkerOperation` enum exactly once. The dispatcher and failure policy consume
that type; no per-request list of operation strings is allocated. This is a
fixed enum policy, not a GoF State hierarchy. Unknown tokens retain their
existing rejection path. The desktop registration executable uses the same
`DecoderCatalog` parser and `InputFormatInfo` capabilities as the core; its
native discovery functions remain narrow adapters and the standalone tool
continues to work before the core package is installed.

The [native ownership record](native-boundaries.md) describes retained native
boundaries, allocator contracts and the limits of this migration.

### Stabilization Priority 2 — Vala discovery and native ownership

Core and desktop registration use the same private Vala `GlycinDiscovery`
implementation. The ABI adapter retains the original C exports. Native codec
allocation families and all direct consumers use GLib ownership, with only
explicit external-allocator exceptions. See [native boundaries](native-boundaries.md)
for the ownership inventory, design rationale, and verification boundary.

## Current crop, thumbnail and color policies

`ImageCrop` retains one source-stamped original selection, rectangular geometry
and orthogonal orientation. The host can request exact pixels, bounded preview
or protected export through the converter. The crop widget composes ImageView;
no editing-recipe object, video extraction or timeline control is required.

`ThumbnailGenerator` and `ThumbnailService` share decoding and validation.
Standard desktop requests use URI-based cache keys and the four standard
size tiers; arbitrary previews remain in the bounded private cache. See
[desktop cache](desktop-cache.md) for ownership, cancellation and publication.

The conversion policy uses destination-aware SDR mapping for sRGB, Display P3
and Rec.2020; see [conversion fidelity](conversion-fidelity.md) for remaining
ICC and gamut limitations. The [typed policy boundary](typed-policy.md)
records the retained legacy properties and external token contracts.

## Historical design records

Detailed previous implementation notes are preserved separately in
`Majoris-Image-0.1.14-Historical-Documentation.zip` (original paths and contents).
The [historical API reference](api-2.md) and [verification index](verification/README.md)
remain available; neither is a current ABI contract.

## Performance and fidelity refinement (0.1.33)

The canvas retains its existing presentation strategy and bounded tile cache.
The inventory is reconciled only when its visible grid bounds change; tile
selection prefers missing textures, then center proximity, then the existing
row-major key. The existing per-tile revision, cancellation and ownership
checks remain the publication contract. This is a local scheduling refinement,
not a new scheduler or cache abstraction. Editable conversion retains its
immutable metadata context, but only stages a sidecar if descriptive tags or
source ICC restoration are needed. The existing isolated worker remains the
owner of metadata validation, pixel encoding and atomic export preparation.
See [performance and fidelity closure](performance-fidelity.md).
