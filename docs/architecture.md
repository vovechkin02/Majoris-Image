# Majoris-Image architecture (0.1 product, ABI 2)

**Status:** Current design reference for Majoris-Image 0.1.9. This document describes
implementation boundaries and accepted design decisions, not additional public API.
Refer to [the 0.1 API guide](api-0.1.md) for new consumer contracts and [ABI 2](api-2.md) for legacy contracts, and to
[historical verification](verification/README.md) for prior test results.

## Component and dependency map

```text
Host application (Majoris Photos / Files / other consumer)
  ├── ImageKit.ImageView (src/gtk/; GTK4/GDK)
  │     ├── TileCache, AnimationController, Presentation
  │     └── ImageKit.ImageDocument / DecoderRegistry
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
The worker accepts version-1 legacy requests, version-2 explicit export
policy requests, version-3 selected-image export requests, and version-4
staged-animation requests. Existing message keys and resource limits remain stable.

## Priority 1 design decisions

| Variation | Pattern / participants | Contract |
| --- | --- | --- |
| Ordinary still, crop, sequence conversion | Facade: `ImageConverter` delegates to `EncoderRegistry` | No native or specialist parameters; options translated before yielding |
| Codecs and native libraries | Existing Strategy/Adapter boundaries | Retain registry and worker; no new codec hierarchy or duplicated tables |
| Desktop versus arbitrary preview thumbnails | Direct policy branch in `ThumbnailService`, exposed by `ThumbnailGenerator` | Shared decode; caller-owned cache for desktop, private bounded cache for previews |
| GTK state and crop notifications | Existing GObject Observer | No new event bus; main-context ownership |

The public format enum replaces the private encoder-kind enum, rather than
adding a second enum and maintaining two parallel mappings. Existing string
identifiers remain only at the existing protocol/catalog and legacy boundaries.
The product restart retains ABI 2 and the worker contract; specialist public
symbols remain migration-only. No new wrapper class is added per codec.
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
| `src/core/thumbnail/` | Thumbnail generation, file validation and private cache | Bounded PNG outputs |
| `src/worker/` | Process entry point, operation dispatcher and format processing | Untrusted data processing in sandbox |
| `native/` | C/C++ codec, color, metadata and pixel adapters | Native library interoperability |
| `src/gtk/` | ImageView, animation, tile cache, presentation and private rendering support | GTK lifecycle, input and display presentation |
| `src/thumbnail/` | Desktop thumbnailer executable and registration | Desktop integration |
| `tests/` | Unit, security, integration, benchmark, release and support fixtures | Independent verification |
| `docs/verification/` | Historical, date- and milestone-specific evidence | Never the canonical API or architecture contract |

One authoritative `src/core/meson.build` registers all Core and shared worker
contract sources. Source files referenced by tests and the worker are not copied
into new declarations or parallel source lists; the build uses the same files.
The GTK build intentionally compiles a private copy of `decoder-policy.vala` to
avoid exposing the internal `DecoderRoute` type through the installed Core ABI.

## Export responsibilities

New consumers use `ImageConverter` and `ConversionOptions`. The typed facade
translates once to the existing `EncoderRegistry` fidelity policy, preserving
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

Independent rendition-pair authoring has been removed from the runtime. ABI 2
entry points reject it explicitly; the worker does not stage a second rendition.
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
signals and API 2 GIR namespace remain unchanged. These splits do not create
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

- Keep public API 2, SONAME 2, GIR/VAPI and protocol 1 intact.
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
not behavior. Revalidate a configured Meson build, all Core and GTK ABI 2
baselines, generated GIR/VAPI, installed external consumers, worker protocol,
headless builds and the relevant test profiles on the release toolchain.
Historical benchmark figures remain evidence for their recorded revisions,
**not** measurements for this source layout. See [test procedures](TESTING.md)
and [the project README](../README.md).

## Bounded performance refinements (2.0.1)

**APNG/Glycin frame access.** A private `GlycinFrameCursor` holds one Glycin
image handle for a document's forward animation requests, preserving the loader's
next-frame position and a source-version stamp. `ImageDocument.open_frame()`
shares this cursor across subsequent frame documents. The cursor is claimed for
only one asynchronous request at a time; concurrent requests, unavailable source
stamps and backward seeks use the existing independent-loader path. A canceled,
failed or source-changed request invalidates its claimed cursor. No decoded-frame
history or process-wide decoder cache is introduced. The cursor's strong reference
is released with the owning document. This optimization does not apply to native
frame rendering or non-animated Glycin fallback, and the existing sandbox,
scheduler admission, color validation, timeout and source checks still apply.

**Worker admission.** `JobScheduler` now uses a `Gee.PriorityQueue` with a
monotonic per-ticket sequence for FIFO ordering within a priority. The shared
four-operation cap, reserved interactive slot, cancellation wakeups and the
existing four priority values are unchanged. Enqueueing no longer sorts the
entire waiting list, and removing the next admitted ticket no longer shifts the
front of an array. Cancellation can still search for its individual ticket.

**GTK viewer lifecycle.** Disposing an `ImageView` already cancels outstanding
tile and animation work, disconnects external output observers and releases the
current texture and document. It now also drops retained metadata and presentation
state immediately. There is deliberately no global texture budget or global tile
cache: shared-cache ownership and its GPU implications require hardware memory
measurements before such a change is warranted.

See [the performance closure evidence](verification/verification-performance-closure-v1.8.md)
for the added tests, benchmark registration and unverified platform checks.

### Encoder capability contract

`EncoderFormat` is the internal descriptor for the bounded set of supported
still-image export paths. Core and the worker compile the same policy;
`ExportOptions.validate()` resolves format aliases and checks the permitted
mode, depth and compression. `EncoderRegistry.installed_encoders()` is an
additive Facade operation: it obtains only availability facts through the
isolated worker, validates their version, shape and canonical identifiers,
and combines them with the shared format policy. The native worker checks
libvips/libheif availability for SDR and floating-point TIFF, uses mandatory
native EXR/JXL encoders for HDR, and checks the compiled libuhdr container
options separately. It revalidates availability before decoding pixels.

Source pinning and publication limits remain unchanged. Legacy export requests
retain version 1; version 2 gates explicit policies and version 3 gates
image selection. The `encoders` operation has no input file and uses the same
sandbox, scheduling, cancellation and bounded response handling as discovery.
No codec libraries are added to Core. The options snapshot is owned by the
asynchronous encode operation, preventing settings changes during publication.
This is a data-driven policy with a small closed family of encoder paths, not
an additional GoF Strategy hierarchy. New format support must add an actual
validated encoder path before being listed as implemented. The focused catalog
integration test checks installation flags and format validation without adding
performance workloads.


### Full-resolution cross-format export

`EncoderRegistry` retains its Facade role and delegates eligible source
fallback to the existing `GlycinFallback` adapter. The worker's version-1
error envelope now carries an optional export-source stage marker; legacy
failure categories are preserved. Only source codec/unsupported errors may
activate fallback, never an encoder failure or coefficient JPEG transform.
The source pin owns the descriptor across both workers and publication.
A private staged copy avoids passing a mutable source pathname to Glycin;
MIF1 remains the preview/region transport with its original limits.
Full-resolution export uses a separate private MIF2 file; `GlycinFallback`
reuses the conversion loop with a caller-owned output stream instead of a
complete converted-frame allocation. A small bounded sample is retained only
for the internal document's metadata and selection contract. The conversion
thread writes one row, with cancellation and a validated maximum file size.
The worker maps the completed file on demand and reuses the render and export
engine. Glycin's source frame remains bounded by its existing loader limit.

`export-staged` also binds the private original snapshot read-only, without
mounting any additional user directory. `FallbackMetadata` owns bounded
metadata selection, attachment and read-back verification; it never copies
source ICC or structural metadata into the normalized pixel representation.
A detected unverified ICC conversion fails before encoding; unknown source
color requires explicit profile selection. Metadata writes are restricted to
supported SDR containers, and unsupported retention requests fail before
publication. The original source pin remains owned by the export transaction.
No new Core codec dependency, public API or pattern hierarchy is needed.
Native encoding and legacy preview transports retain their prior behavior.

The encoder catalog grows by two explicit families, still GIF and JP2.
Availability is tied to the corresponding libvips saver, not arbitrary file
extensions or a generic image converter. The catalog schema stays version 1;
consumers enumerate the entries rather than assuming a fixed count.


### Explicit export policies

`ExportOptions` keeps additive range, alpha, and background properties; the
existing `hdr` boolean remains the legacy path. `EncoderFormat` is the single
mode/precision/profile/alpha capability policy used by both Core validation
and worker resolution. The descriptor resolves source-dependent requests to
an operation-local snapshot after source classification and before pixel
transforms. Legacy callers retain their original default range and alpha
behavior. Explicit HDR-to-SDR with a source-profile request selects sRGB;
HDR encoders expose only their implemented native color representations.

`ExportEngine` applies explicit alpha policy after resizing and tone mapping
using the existing lazy `FloatOps` operations. It blends straight samples in
linear light, checks opacity only when strict preservation targets an opaque
path, and never materializes a new full-resolution image in Core. Native and
transported pixels share the same engine. The background is expressed in sRGB
and converted once per export. Existing output limits, source stamps, pins,
cancellation, fallback eligibility and publication are unchanged. This is a
closed data-driven policy, not a new Strategy/Factory hierarchy. No codec
libraries or UI dependencies enter Core.

`WorkerRequest` uses version 2 for policies old workers cannot honor
(version 3 when image selection is also requested).
Version 1 retains the original defaults. The worker rejects a downgraded
request, and exports preserve their error category in the response. The
public encoder catalog stays version 1 with additive mode fields. Native
integration and protocol tests extend existing cases; no benchmark matrix
is added.

### Selected-image export

`EncoderRegistry.encode_document()` extends the existing Facade with an
additive API. The document supplies a private snapshot of its page/frame
index and source decode settings. Preview size, presentation tone mapping,
and RAW preview-only settings do not affect output. The source stamp is
checked before and after native pin acquisition and before publication. The
same export transaction owns the pin and output cleanup for both entry
points. The version-3 request carries an explicit selection kind and index;
the worker validates the selected-image type, bounds and original-pixel
policy before encoding, and removes page-stack/animation metadata. The
existing sequence count hint is reused for timed native decoders. APNG
selection routes through Glycin's compositing-aware adapter and the bounded
MIF1 transport rather than interpreting the PNG poster as a frame. No new
codec, GTK dependency, or decoder hierarchy is introduced. The selected-image
API deliberately does not promise animation encoding, unsupported fallback
page selection, or verification of custom decoder semantics. Existing public
names and versions 1/2 remain intact. Focused existing integration and
protocol tests cover the new contract; no benchmark is added.

### Typed rectangular crop (0.1 Priority 6)

`ImageCropView` captures one immutable `ImageCrop` in the headless core. The
snapshot owns the selected document, source rectangle and orthogonal orientation;
it has no reference to the widget. `ImageConverter.convert_crop()` delegates to
the same snapshot with no display rotation, eliminating a second construction
of the ordinary crop recipe. Typed `CropGuide` values are translated at the
legacy string API boundary. Geometry and pointer hit testing remain Vala-only;
`PixelRegion` is the shared overflow-safe containment check.

The existing verified-source worker route renders the snapshot with a positive
edge for preview or zero for exact pixels. Exact extraction validates the
`PixelBuffer` geometry budget before dispatch and verifies the returned size;
export instead uses the original-source encoder without materializing an
intermediate buffer. No new worker protocol, codec or color pipeline is needed.
The `ImageCrop` is a focused value-capturing facade, not a generic edit command
or undo object. GObject signals and composition remain the GTK boundaries.

During page loading the prior selection is retained but cannot be captured or
manipulated through pointer/keyboard input until the page is ready. A new
published document resets geometry; animation frames of the same dimensions
retain the rectangle. New constrained drags anchor the start corner instead
of centering the fitted rectangle. The existing ABI-compatible advanced editing
functions described below are outside the 0.1 scope.

### Legacy GTK crop surface (reference Priority 5)

`ImageCropView` composes one existing `ImageView` using GTK's bin layout. The
child owns decoding, presentation, tiles, cancellation and zoom/pan; the
parent owns selection geometry, overlay drawing and input. `CropRegion` is
an internal integer-edge value type, not a second rendering implementation.
The child shares its actual viewport origin, scale, and orientation through
internal viewport and orientation methods. Pre-rotation display mirrors are mapped to the
worker's post-rotation recipe mirrors. The parent disconnects child observers
and unparents the child during disposal. GTK GObject notifications and signals
provide the Observer boundary, not a new event bus.

The crop remains in oriented-source pixel coordinates, is reset for new or
unready sources, and is converted to a normalized `RenderOptions` snapshot
only on request. The existing worker and encoder execute the crop and final
transforms. No additional codec dependencies, worker operation names,
public symbol removals or pixel-copy paths are introduced. The neutral
contrast overlay is rendered with GTK snapshot primitives rather than
application-specific CSS.

Cycle 2 Priority 5 adds live arbitrary-angle preview using the child's
already retained presentation texture, rotated with the crop handles. The
parent inverse-maps drag positions through the same angle. Composition guides
follow the axis-aligned output; touch crop and viewer navigation are explicit
modes. Nonzero-angle preview intentionally reuses the bounded presentation
texture rather than adding arbitrary-angle tile culling or a render job per
pointer movement. Existing orthogonal tile behavior is retained.
`RenderOptions.straightened_size()` provides one shared mathematical policy
for the live output guide and worker's centered automatic crop; version-3
recipes use version-6 requests. The worker rotates linear premultiplied
samples for the new trim path and unpremultiplies after cropping. Existing
expanded rotation remains unchanged. `CropEdit` retains a selected document
and a private defensive recipe copy without retaining the widget. It composes
with the existing encoder Facade and source verification. Generation changes
reset geometry even for equal-sized replacement images. The existing GTK,
recipe and protocol suites check geometry, capture and compatibility. No new
benchmark is registered.

### GTK frame and page selector (Priority 6)

`ImageFrameSelector` uses composition: a single `ImageView` owns the existing
animation, tiles, presentation, and asynchronous decoding. A GTK resource
contains the declarative controls; the selector owns navigation policy, an
index-based timeline, and save requests. Native GObject notifications implement
the observer relationship. The view's new additive `selected_document` property
points to the already retained presented frame, or current page, with no new
pixel copies. Its original `document` contract is unchanged.

A trailing-edge 120 ms timeout coalesces slider changes; only one selector
operation is active at a time. The generation of the underlying viewer guards
queued and completed navigation against source replacement. The selector cancels
its work, disconnects the view observer, and unparents its layout at disposal.
Saving emits a strong document snapshot, leaving destination and export policy
to the host. The existing Core encoder verifies and re-decodes that selection.
No new decoder hierarchy, codec dependency, protocol change, or benchmark is
required. The existing GTK lifecycle integration test exercises the real timeline,
frame export, page navigation, cancellation, and source replacement.


### Animation and sequence export

`EncoderRegistry` remains the export Facade. The additive `encode_sequence()`
operation selects and publishes stills through `encode_document()`, with explicit
partial-completion semantics. The animation operation composes the same verified
selected-document export path with a focused worker-side `AnimationWriter`.
No parallel decoder hierarchy or codec-specific GUI behavior is introduced.

Core snapshots options, validates the range and runtime encoder capabilities,
retains the original native source pin, and stages one transformed, normalized
PNG at a time. The private IAS1 stream includes only timing, loop count and
bounded encoded samples. The worker parses the stream inside Bubblewrap,
checks the independent aggregate budgets, assembles a vertical image strip
with libvips, sets page height, delay and loop metadata, and encodes GIF/WebP.
It reopens the result to verify its timeline before Core publishes it. The
source stamp is checked throughout and the final source pin remains owned by
the animation transaction. Existing still exports retain their previous
request versions and code paths. Runtime animation discovery checks the actual
timed saver, its decoder and the PNG staging dependency; older catalog responses
remain readable but do not advertise animation.

The original bounded staging design favors existing full-resolution decoding,
color/alpha policy, and source protection over a second rendering pipeline.
Cycle 2, Priority 8 extends this path with indexed worker export and bounded
frame transfer, described below. No new benchmarks are
registered. The existing decoder, catalog, and worker-protocol tests cover
representative range, timing, pixels, batch and cancellation behavior.


### Required still-image codec coverage (second-cycle Priority 2)

`EncoderFormat` remains the shared descriptor for the closed encoder set.
The expanded catalog separates required baseline modes from installed facts.
`raster-codecs.c` adapts the mandatory ImageMagick 7 MagickWand API for five
explicit raster families. The adapter uses an allowlisted coder, bounded
header probing and selected image decode. `portable-codecs.c` adapts the
native libvips portable and Radiance operations, including linear normalization.
No arbitrary command invocation, Core codec dependency or new public C/Vala
API is introduced. All new parsing and writing remains in the existing worker
sandbox and uses the existing publication transaction. The format policy
requires explicit metadata removal where interoperable metadata is not
implemented. Native codec availability checks verify corresponding read/write
operations rather than accepting any registered extension. Debian dependencies
and existing catalog/round-trip tests establish the required still baseline;
there are no new benchmark workloads. See `format-scope.md` for ownership of
image-native sequences versus video-backed motion photos.


### Direct HDR representation and required gain-map profile

`EncoderFormat` centralizes range, transfer, precision, alpha and profile
policy. `ExportOptions` adds representation and absolute luminance settings;
version 5 preserves them across worker requests. The existing `ExportEngine`
invokes the native HDR adapter after the shared linear-light processing path.
`hdr-transfer.c` contains the pure reference-light conversion math;
`hdr-codecs.c` adapts libpng and libheif to that contract. PNG writes row-wise
with cICP; direct HEIF/AVIF uses bounded high-depth RGB(A) planes and NCLX,
then verifies the written header. Input PNG annotation and direct HEIF
normalization feed the existing decoder color pipeline. No duplicate public
encoder hierarchy, new Core codec dependency or video dependency is added.
The full build requires libuhdr container APIs, and runtime availability
checks its actual output-format selection and HEIF dependencies. Required
native gain-map round trips qualify the actual library, not just its headers.

### Frame selector completion (Cycle 2, Priority 6)

The selector composes its existing ImageView with three focused responsibilities:
`FrameFilmstrip` owns seven thumbnail slots and one cancellable decode lane;
`FrameTimeline` owns an immutable cumulative timing table; `SequenceSelection`
retains a source and validated range for the host. The Core document adds an
indexed-preview operation through the same decoder selection and source stamp
checks as ordinary indexed navigation. The new preview edge is independently
bounded, with no new decoder hierarchy or video dependency. Thumbnails use the
existing SDR presentation path; encoder output still decodes original pixels.
The time scan retains a verified integer boundary prefix, resumable in bounded
batches up to the manifest limit of 100,001 frames. A source-generation change
cancels both background paths and discards timing and selections; selector-owned
page loads preserve the selections. The filmstrip reuses seven slots and a
bounded 32-entry texture cache, draining canceled work before replacing its window. Preview rate and repeat policy are
owned by ImageView and consumed by its existing AnimationController timer,
without modifying encoder timing or loop metadata. Host export uses the existing
Facade and immutable captured range; no extra worker operation or protocol
version is required.


### Extended animation and multipage output (Cycle 2, Priority 7)

The export Facade delegates timed and multipage containers to one protected
transaction. New sequence timing controls are resolved in Core and represented
by actual IAS1 durations and repeat count, not duplicated in the worker.
Protocol 7 explicitly identifies normalized extended sequences; protocol 4
remains the GIF/WebP strip contract. `sequence-writer.c` is a focused native
container adapter: APNG emits full-canvas RGBA frames with independent zlib
streams and authoritative color chunks; AVIF uses libavif's timed encoder
with full-range identity matrix; TIFF uses libtiff scanlines and independent
directories with output ICC profiles. No additional Core codec library or
GUI dependency is introduced. A native reader recognizes the writer's bounded
full-canvas APNG profile; the existing Glycin compositing route is unchanged
for other layouts. The worker verifies timing and container structure before
Core publishes, with the existing aggregate budgets. The implementation is
not the incremental full-source decoding project planned for Priority 8.


### Incremental sequence export (Cycle 2, Priority 8)

`EncoderRegistry` retains the Facade and one transaction-wide source pin. The
native indexed operation `export-sequence-frame` renders the original pixels
once and returns the probe alongside the encoded image. This avoids a separate
preview decode and intermediate still publication. Remote sources are staged
once for container export. Composited APNG uses an export-owned Glycin forward
cursor on a single private snapshot; concurrent viewer navigation cannot mutate
that cursor. Source identity is rechecked between frames and before publication.
Fallback batch stills retain the selected-document fallback path; native batch
stills directly request their validated index.

The existing `worker-output-reader.c` pins and validates each encoded worker
result, then writes the IAS1 record header and payload into the private stream
in 256 KiB chunks on a GTask thread. The caller serializes appends, discards the
stream on any failure, and immediately cleans the frame worker directory. No
frame-sized Core heap buffer is required. The worker's APNG adapter compresses
libpng scanlines directly into independent frame streams; libtiff receives a
single page spool copied in bounded chunks and writes scanlines into the output
container. AVIF and GIF/WebP retain their existing conservative assembly limits
because those encoders may retain aggregate samples or image graphs. APNG/TIFF
have explicit 1,024-image, 512-Mi-pixel cumulative and 512-MiB staging budgets,
with unchanged individual and final-publication limits. The native writer
checks output size between frames and after finalization. Both sides retain
independent validation and no codec or sandbox dependencies are added.

The native indexed operation still launches one worker per frame, and the
native decoders may reopen or rescan their input. No persistent native decoding
session, concurrent producer/consumer writer, or direct destination streaming
is introduced in this pass. Assembly keeps the private IAS1 stream until the
worker completes and retains the existing CPU/wall-time/address-space limits.
The GObject progress signal is an Observer boundary: the host owns UI, the
cancellation token, and error presentation. Progress counts staged frames or
published batch stills, never speculative final-encoding work. No new benchmark
suite is required. Native build and runtime qualification remain required.


### Image/media interoperability (Priority 9)

The image/media boundary is a typed data Adapter, not an alternate video
pipeline. `MotionPhoto` retains source stamps and exact offsets/lengths;
`MediaClip` owns private extracted storage. The worker's `motion-photo.c`
inspector uses libxml2 only inside the existing sandbox and validates finite
JPEG/SEF/BMFF framing. The application mediates the relationship with the media
library and owns playback and pair validation. There is no dependency from Core
or GTK to a video backend. `MediaFrame` carries immutable canonical pixel data,
HDR classification and timing. `DecoderRegistry` and `EncoderRegistry` remain
Facades for processing and publication. New worker operations explicitly validate
media sample finiteness and alpha before reusing the existing MIF1 render/export
path. Older workers cannot silently accept these new operation names. No existing
request versions or public symbols are removed. See [the contract](media-interoperability.md).


### Extended still-raster and texture adapters

The `EncoderRegistry` Facade retains its existing source transaction. The
shared `EncoderFormat` descriptors define the required additional still modes;
`ImageInspector` selects explicit native signatures, including bounded text
and WBMP header probes for weak magic formats. The existing `raster-native`
worker Adapter delegates only allowlisted coders to MagickWand. Modern ICNS
PNG and JPEG 2000 entries use checked directory offsets and standard icon
dimensions. The focused `icon-jpeg2000.c` adapter uses bounded OpenJPEG memory
streams and validates component geometry, precision and alpha interpretation.
`texture-codecs.c` validates KTX/KTX2 level framing and color descriptions,
normalizes orientation, and delegates raw ASTC blocks to the required
astcenc library through `astc-codec.cpp`. The texture format modules have no
GTK, Vala, or video dependencies. These adapters retain the worker sandbox
and existing output publication; limits are per still and not whole collection
capabilities. Full codec availability is a required build/qualification fact,
not a reason to enable arbitrary Magick delegates.


### Extended HDR still encoding (third-cycle Priority 3)

`EncoderFormat` remains the representation policy authority. `ExportOptions`
adds explicit gamut/peak behavior and caller-authored static metadata; the
snapshot and worker protocol 8 preserve the options across the asynchronous
sandbox boundary. Older workers fail closed and the catalog advertises the
extended policy flag separately. The existing export Facade, source verification,
color processing, alpha policies and publication mechanism remain unchanged.

The shared transfer function uses Rec.2020 output math for direct still PNG,
TIFF, JPEG XL, HEIF and AVIF. TIFF uses scanline output through libtiff with an
ICC v4 CICP tag; JPEG XL uses its encoded color profile and a bounded native
integer reader. Both reopen the output for color and geometry verification.
The PNG static metadata adapter packs and scans only the bounded header
prefix. It does not estimate content-light statistics or copy arbitrary private
metadata. PNG chunk handling is tested independently against real PNG files.
The original C direct writer entry point and strict conversion helper remain.
No animation, media, GTK presentation or codec dependency changes are required.


### Animation codec expansion (Cycle 3, Priority 4)

The existing export Facade, IAS1 stream and protocol 7 sequence operation are
reused. No public API or recipe-version changes are required. The bounded native
container adapter delegates JPEG XL and HEIF codec-specific state to
`jxl-sequence.c` and `heif-sequence-writer.c`. They retain one codec context,
normalize color/precision using the existing PNG staging contract, append frames
with millisecond timing, and reopen completed output before publication.
JPEG XL coalescing exposes displayed frame timing and selected samples. HEIF
creates and reads only image-sequence tracks, not video tracks.

`apng-reader.c` parses bounded pre-IDAT controls and CRC-checked animation
chunks. A private per-rectangle PNG spool reuses libpng for filters, palette,
transparency and Adam7. One canvas and one rectangle suffice: unselected
PREVIOUS frames leave the canvas unchanged; BACKGROUND clears the rectangle.
OVER composition uses linear-light samples and the declared transfer, including
PQ and the HLG reference-display OOTF. The earlier independent-frame reader
remains the first path for normalized full-frame output. Unsupported SDR color
or descriptive metadata contracts retain the previous fallback. Unsupported HDR
composition fails explicitly. Persistent native decoding and aggregate encoder
memory reduction remain separate work. See `docs/animation-codecs.md` for scope
and native qualification limits.


### Independent image collections (Cycle 3, Priority 5)

The existing `EncoderRegistry` Facade retains source pinning, range selection,
progress, cancellation and protected publication. `EncoderFormat` is the policy
authority for separate still, animation and independent collection modes. TIFF
retains protocol 7; a new version 9 `collection` selection explicitly separates
untimed HEIF/AVIF items from timed image tracks. Version 13 extends the same
collection operation with explicit HDR policies. Older workers reject the
selection or extended policy. All new modes reuse the bounded IAS1 stream with zero loop and delay
fields; normalized PNG decoding shares the sequence raster adapter. EXR
stages normalized scanline EXR stills rather than converting through SDR.

The native collection assembler validates the common stream and delegates the
container-specific encoding contract to focused adapters. `heif-collection.c`
uses independent image items, never sequence tracks. It delegates mastering
conversion and read-back validation to the existing HEIF metadata adapter.
The same bounded primary-first item lookup serves pixel decoding and source
mastering reads, so page identity cannot diverge. `exr-collection.cpp` copies
scanline parts using OpenEXR with private temporary-file ownership and a shared
display-window contract. `texture-codecs.c` shares its texture header and layer
reader between stills and arrays; DDS DX10 routing does not replace the existing
Magick single-texture decoder. ICO/ICNS stream validated PNG entries and check
directory framing. The collection adapter is a domain-specific Adapter, not a
second public export service; no new public types or ABI migrations are needed.
See `image-collections.md` for resource limits and qualification status.


### Bounded still processing and forward native ranges (Cycle 3, Priority 6)

The existing `EncoderRegistry` Facade negotiates `apng-range` from the worker
catalog and selects a version-10 forward range transaction for native timed
APNG exports. `ApngRangeWriter` is a worker-local adapter, not a new public
scheduler. It reuses `EncoderFormat.sequence_still_settings`, `ImageProcessor`
and `ExportEngine` for the same transformations and encoding policy as indexed
exports. The APNG visitor retains compositing state until the range is finished,
validates source count/loop/HDR facts, and emits IAS1 with one encoded still on
disk at a time. The Core verifies the manifest and source identity before the
existing assembly and publication transaction. Failures or cancellation discard
the complete stage. No worker is kept alive between user requests. The existing
APNG writer streams the bounded encoded record directly into libpng and
compresses rows, and GIF/WebP staging avoids an encoded frame-sized allocation.

`MediaFrameSource` owns a private MIF2 sample snapshot with exact geometry and
EOF validation. The worker scans every sample using bounded storage, maps the
file, and reuses the existing lazy raster graph for crop, resize and export.
`MediaFrame` and `PixelBuffer` keep their original budgets and ABI. Native
Farbfeld uses checked exact framing, mapped big-endian RGBA16 samples and lazy
byte-order conversion, so regions do not require Magick's full decoded raster.
Its writer emits a native header and converts one scanline at a time, bounded
by the unchanged final publication limit. The 64 Mi-pixel mapped input limit
is independent of the 32 Mi-pixel output budget. No additional dependency or
benchmark is introduced. Full compiled integration and measured performance
qualification remain required.


### Format-aware source metadata (Cycle 3, Priority 7)

The export Facade retains source ownership and publication responsibility.
`FallbackMetadata` also serves native explicit privacy exports as the bounded
EXIF/IPTC/XMP Adapter. It transfers from the pinned original, not from an
already encoded file containing arbitrary inherited blobs, and verifies
retained values and unexpected nonstructural tags on read-back. Color identity
checks include orientation and ICC bytes. The pixel encoder accepts only
resolved preserve/remove-all metadata modes, not unresolved privacy policies.
Native ICC conversion retains validated RGB output-profile bytes rather than
serializing a potentially altered profile; CICP takes precedence when it
actually defines decoded samples. Glycin 1 cannot attest ICC conversion and
continues to fail closed, now also at the isolated staging boundary.

`native/tiff-metadata.c` scopes descriptive metadata to the selected IFD.
The adapter writes only bounded ASCII fields into a freshly encoded page and
verifies values. TIFF assembly conditionally transfers those fields; read-back
checks the per-page metadata/ICC fingerprint even for removal mode. PNG
mastering retention uses a streaming chunk copier in `hdr-metadata.c`, validates
CRCs and copies no old content-light values. The existing worker and output
transaction remain; protocol 11 adds explicit source metadata retention flags.
No separate service, public dependency, or metadata sidecar is introduced.

### GTK HDR presentation adapter (Cycle 3, Priority 8)

The GTK presentation policy remains the Strategy for selecting prepared pixels.
The native output-feedback Adapter observes compositor preferences without
replacing GDK's surface or renderer ownership. A shared display registry and
per-view feedback association bound protocol resource lifetime. The existing
view, animation controller and tile cache compose the same asynchronous texture
adapter, keeping the conversion policy in one location. Generation checks and
cache identity prevent publishing an obsolete pixel representation. A bounded
SDR still-preview cache permits fast downgrade. PQ, linear, HLG and
wide-gamut SDR preparation reuse native transfer and gamut conversion functions; no new worker operation or serialized
protocol is introduced. `HDR_SUBMITTED` is an additive status, not verified
scanout. See `docs/hdr-presentation.md` for the profile and remaining limits.


### Editing and navigation completion (Cycle 3, Priority 9)

`ImageCropView` and `ImageView` share the existing tile-rendering Adapter;
`TileBounds` inverts the additional straightening transform before coverage
planning. The source tile cache retains the existing HDR policy, geometry and
alpha masking. `CropEdit` is an immutable recipe Memento; its exact preview
uses `ImageDocument.render_edit()` and original selected-source verification.
`MediaEdit` is a separate Memento for validated in-memory/file-backed media
transports. `ImageCropView` coordinates asynchronous preview publication and
source generations; it neither owns a video decoder nor treats a scaled
presentation texture as a source. Media preview uses the shared presentation
policy and retains the original source for monitor changes and HDR export.

`FrameTimeline` retains a resumable verified prefix of frame boundaries;
`FrameFilmstrip` rebinds reusable GTK slots with a bounded LRU texture cache.
`ImageFrameSelector` coordinates foreground selection and both background lanes.
`SequenceSelection` retains consecutive range semantics, while `IndexedSelection`
captures distinct indices in order. The existing `EncoderRegistry` Facade
validates and exports separate stills using the same source pinning and safe
publication as consecutive exports. No worker protocol or codec change is
required. Per-frame metadata scans can still launch one worker per frame;
long sequence timing and thumbnails remain subject to decoder resource limits.


### Image/media boundary completion (Cycle 3, Priority 10)

The existing MotionPhoto Facade delegates metadata discovery to isolated native
adapters. The JPEG inspector reconstructs linked Extended XMP with bounded
coverage and digest checks; a libheif prefix-reader Adapter constrains primary
image metadata reads to bytes before the embedded movie. The Apple TIFF adapter
reads only the primary EXIF pointer chain and its MakerNote content identifier.
The indexed Samsung pointer path cross-checks range ownership and does not scan
arbitrary payload bytes. `MotionPhoto.pair_live_photo()` compares the independent
still-side identifier against the Media provider's result, retaining the existing
source stamps and private MediaClip lifetime. Media continues to own actual
QuickTime metadata, track validation, timing, decoding and playback. No new
worker request version is needed; the explicit motion-identifier operation is
additive and older workers fail rather than inventing a match. OpenSSL libcrypto
is used only for the legacy Adobe packet checksum in the native worker.

### HDR interoperability boundaries

The existing native codec adapters own container framing and metadata. JPEG XL
box extraction and ICC matrix arithmetic are bounded private functions, not new
public abstractions. APNG global metadata belongs to the sequence transaction;
the host negotiates the additive catalog fact before staging and retains the
existing publication and cancellation boundaries. No new GoF pattern is needed
for these fixed parsing and numerical operations.

### Alternate gain-map color spaces (Cycle 4, Priority 2)

The existing JPEG XL adapter owns alternate ICC bundle interpretation. It
selects a validated linear RGB math space once per image. Private matrix
functions map source samples into that space and back to working RGB without
clipping. The `icc-decode-budget` module adapts libjxl allocation callbacks to
a bounded, request-owned allocation budget; no new public color API or worker
protocol is introduced. Unsupported profiles fail at the adapter boundary.


### Gain-map authoring profiles (Cycle 4, Priority 2)

The existing JPEG XL codec adapter remains the sole owner of JXL container
encoding and gain-map bundle serialization. `gain-map.c` owns fixed rendition
math and metadata serialization, while `hdr-transfer.c` supplies shared
ST 2084 and HLG transfer functions. HLG-base authoring converts into Rec.2020
and uses the strict inverse reference-display OOTF. The writer selects base
transfer and map component count
once, then uses the same row-wise bounded raster pipeline and protected
publication transaction. No new Strategy hierarchy is necessary for the two
closed profile dimensions. The legacy writer delegates to the same adapter
with its unchanged SDR-base, scalar-map settings. The existing public Vala
property and native writer signatures remain compatible; protocols 14 and 15
and their separate installed capabilities distinguish the new string tokens
from earlier workers. The HLG-specific private entry point delegates to the
same codec adapter; no extra pattern abstraction is introduced. HLG gain-map
decoding derives system gamma from the source intensity target and rejects
unsupported targets, rather than using an unrelated default display.

### Retired rendition-pair boundary

The public compatibility methods return unsupported before staging or publication.
The worker rejects retired pair operations and extensions. Native reconstruction
and ordinary single-source gain-map generation are unchanged; native fixture
builders are compiled separately for decoder regression tests.

### Still-format variant adapters

The existing codec adapter selection remains the variation boundary. Focused
private helpers own Adobe composite preparation, DDS output framing checks,
legacy icon decoding and bounded JP2 codestream extraction. They are direct
helpers within the existing adapters, not new GoF pattern instances. KTX2
compression remains in the texture adapter. The additive encoder ID and
compression tokens require matched Core and worker installation; existing
defaults, protocol identities and public symbol names remain unchanged. The
worker retains ownership of temporary output and validation before publication.
DDS compressed arrays assemble verified per-layer BC payloads and share the
texture adapter’s native block decoder. KTX2 Zstandard compression owns a
bounded stream context; decoding validates the complete level while retaining
only the selected layer.

The exact-palette bitmap adapter delegates BMP row packet encoding to a
focused RLE helper; the existing adapter owns palette validation, headers,
output cleanup, and the worker transaction. KTX2 block output reuses the BC
payload encoder and selected-layer decoder used by DDS and KTX 1. Only the
container framing and format descriptor vary. These direct helpers do not
introduce new GoF pattern instances or public API types.

#### Shared BC data blocks and TIFF compression selection

The texture adapter owns the unsigned BC4/BC5 endpoint palette and block
encoding/decoding. Container-specific framing remains in the existing DDS,
KTX 1 and KTX2 adapters; the collection writer stages one bounded layer at
a time. This is shared implementation, not an additional public abstraction.
The TIFF compression adapter maps named options and existing HDR wire
selectors to configured libtiff codecs. Still and sequence writers use this
shared validation; catalog flags prevent unsupported worker requests.

### Extended texture layouts and indexed ICNS

The collection assembler resolves layout geometry separately from its
compression payload and delegates offsets to the texture adapter. Its
level-first input order is independent of DDS face-first storage and KTX2
level offsets. It reuses the existing bounded BC encoders and verifies the
completed surfaces before publication. The legacy icon adapter owns fixed
Macintosh palettes and masks, leaving codec selection and worker capability
negotiation at the existing boundaries. No new public type or worker
protocol version is needed for the additive mode tokens.

### Additional bounded texture and TIFF layouts

The existing texture collection adapter owns geometry and staging validation.
It delegates layer/face/mip header construction to the shared native texture
codec and reuses the existing BC encoders; KTX2 supercompression decorates the
encoded level bytes with a bounded zlib/Zstandard stream. This is a direct
codec composition, not an additional public pattern hierarchy. Float TIFF
layouts reuse the existing explicit layout adapter and linear RGB ICC profile
construction. Installed capability flags are additive and gate new requests
without changing old worker protocol numbers or default export behavior.

The advanced texture module owns bounded floating-point and BPTC container
I/O, including binary16 conversion, all-mode BPTC decoding, single-mode
block authoring, and checked assembly of normalized single-surface records. The raster adapter
bridges its normalized samples to the existing working color pipeline.
Explicit KTX2 ASTC HDR profiles delegate block operations to the existing
astcenc adapter. No new public type hierarchy or worker protocol version
is needed.

The advanced profile extension shares the existing texture adapter, using the
same on-disk representation for the fixed and balanced encoder strategies.
ASTC profiles are selected explicitly at the container adapter boundary.
OpenEXR source-channel copying is dispatched only on native source exports,
where it avoids the normalized RGBA boundary; ordinary tiled mip/rip output
uses the existing raster adapter and tile-based writer. No public type or
protocol-number changes are needed for these additive selections.

### Original-resolution geometry previews

The worker resolves normalized crops against the oriented source raster, then
applies quarter-turns, mirroring, linear-light straightening and optional centered
trim before preview resizing. The Glycin geometry adapter stages the original
selected rectangle using the private MIF2 transport; the worker consumes that
rectangle without cropping it again. This is a preview-only use of staging and
does not attest the source ICC conversion for strict fidelity exports. The SVG
region renderer uses the same integer crop rectangle and retains scalable region
rendering for orthogonal geometry.


### Source-stamped navigation and bounded timing (Priority 7)

The existing DecoderRegistry Facade and isolated worker remain the only native
image decoding routes. The additive `frame-timing` and `frame-timing-heif`
operations use the original request schema and emit a bounded JSON duration
array. The Core validates the count, duration types, exact integer range and
selected-frame timing, and checks the source before and after reading. The
FrameTimeline indexes a prefix of the returned table; unsupported routes keep
the earlier per-frame scan. Timing-only inspection does not validate compressed
pixel streams. APNG checks chunk framing, CRCs, geometry and ordering with fixed
scratch storage. AVIF uses track timing, HEIF uses the selected track and the
existing edit-list validator, and JPEG XL consumes frame timing events without
retaining a pixel canvas. GIF and WebP use native loader header delays.

An ImageDocument owns a source-stamped LRU keyed by index and exact preview edge
(16 entries, 64 MiB of preview data); cached children do not own nested caches.
Only a native bundled-worker route is eligible. A successful verified JPEG XL
open can pass its existing frame-count hint through the same request schema so
subsequent selected-frame decodes stop after the target canvas. The initial
open and encoder verification still traverse the complete sequence. The
AnimationController independently retains at most eight successfully prepared
textures within 32 MiB, including the charged source preview. It checks the
actual returned source object and output encoding before reuse, and clears the
cache on source or presentation replacement. The PreloadManager retains only
unchanged neighbors with matching source stamps and decode settings, prunes
before admitting misses, and keeps its existing four-neighbor/64 MiB limits.

No persistent native worker session or unbounded frame retention is introduced.
Large first-pass native sequences may still repeat prefix decoding and remain
subject to the existing pixel, memory, work, timeout and file-size limits.


### Stabilization Priority 5 — negotiated SDR gamut

The presentation Strategy selects distinct internal tone-mapped texture
encodings when a compatible wide-gamut preference is present. The Core retains
the original decode tone mode; the GTK texture adapter applies the same
luminance curve in the destination primaries on its existing cancellable
background conversion path. The worker still supplies conventional SDR
fallback pixels when the output is unknown or preparation fails. This keeps
preview, media, animation and tile preparation consistent without passing
monitor preferences into the encoder or modifying the worker protocol.


### Stabilization Priority 6 — bounded hot-path improvements

The existing presentation adapter retains immutable primary matrices and skips
compression work that cannot modify in-range samples. No transfer approximation
or precision reduction is introduced. The same source-validated indexed-page
route can reuse its own immutable preview for an exact current-page request.
The viewport plan shares its level key representation and access timestamp
across tiles while retaining its original grid, request order and budget. See
[the measured performance report](verification/verification-stabilization-priority6.md)
for paired native results and outstanding application qualification.

### Shared bounded codec primitives

Native fixed-width byte-order operations use `native/binary-fields.h` after
format-specific extent validation. The IAS1 staged-input reader shares header,
record and byte-budget checks between timed and untimed writers without owning
codec state or payload decoding. Static encoder descriptors are constructed by
identifier or alias; installed decoder capability detection remains independent.
The [Priority 2 consolidation report](verification/verification-final-priority2-consolidation.md)
records the source comparison and verification limits.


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
`AnimationController`, `TileCache` and output-presentation adapter. The new
private `ViewportTransform` value type centralizes quarter-turn/mirror/scale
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
existing pinned export transaction. Buffer metadata is absent, so the narrow
API omits descriptive tags; output color signaling remains independent. This
extends the existing Facade and Adapter boundaries without introducing a new
codec, native ABI, transport, worker operation or service. The format matrix,
HDR alpha tests, and wide-gamut sequence tests now exercise the typed facade.

## Priority 7 design decisions

`MutablePixelBuffer` owns a single packed allocation; `PixelFormat` describes
its fixed layout and `PixelStorage` privately translates to/from `PixelColor`.
A closed switch expresses the six layouts without per-pixel strategy objects.
Integer layouts use normalized sRGB, float layouts use linear sRGB, and
straight alpha is consistent throughout. `PixelBuffer` remains unchanged.
The canonical snapshot is an owned, immutable copy, not a Memento/undo system.
The existing converter and crop primitives are the only file export/import
paths; no additional worker messages or codec adapters are introduced.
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
Only the visible tile set is retained. Compact integer working-space textures
avoid canonical expansion; other output encodings prepare one bounded immutable
region at a time. Cancellation, buffer identity, tile identity and tile revision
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
