# Architecture

Majoris-Image supplies image display, crop, orthogonal orientation, mutable pixels,
ordinary conversion, and thumbnail generation. The host owns editing tools,
application navigation, caching, video timing, and distribution qualification.

The headless Core contains source and document handling, pixel buffers, geometry,
format discovery, conversion policy, worker execution, and output transactions.
GTK provides ImageView, ImageCropView, and ImageCanvas. They share original-pixel
coordinates and the color/presentation contract. Encoding is not a viewer operation.
Native C and C++ adapters handle codec-specific layouts and color transformations;
Vala owns the main orchestration. No public custom decoder registration is supported.

The worker uses the current private version 32 request envelope. Matching worker
and library packages are required. Native parsing and encoding take place within
Bubblewrap isolation; input identity, checked allocation and transport limits,
cancellation, timeouts and atomic publication remain part of the correctness
contract. Host code must not treat decoded preview pixels as the original image.

Mutable storage has a 256 MiB packed allocation budget, with bounded snapshot and
strip transport. The canvas uses a 64 MiB retained texture-payload estimate, one
preparation in flight and revision checks on completion. This estimate excludes
renderer, transient and physical GPU allocations. The source decoder, converter
and presentation path use canonical straight-alpha linear RGBA pixels.

## Decoding and geometry

`DecodeOptions` is the sole decoder contract. The document and each worker request
own independent snapshots of caller preferences. The private decoder object carries
page, capability mask, region permission, preview size, SDR presentation and the
internal frame-count and source HDR hints. Required fields, types and bounds are
validated before decoding. RAW thumbnails try an embedded preview and fall back to
full development; viewing and conversion use the original RAW data.

Geometry consists of an optional integer `PixelRegion`, a typed quarter-turn and
two output-axis mirrors. Source bounds are checked without rounding or clamping.
Glycin and SVG use the exact integer source edges. Staged pixels clear an already
applied selection before orientation. Sampling is a presentation or codec-local
operation, not an editing policy.

## Conversion

`ImageConverter` provides the five public asynchronous encoding methods, using
`ConversionScope` for selected or complete documents and an optional region for
mutable pixels. Crop objects own geometry and pixel extraction only. Original-source
lossless JPEG coefficient conversion rejects incompatible requests rather than
falling back to lossy encoding.

`EncoderFormat` owns static precision, quality and compression rules. The worker
reports installed codec facts in a version 2 catalog, validated into one typed
Core snapshot. Discovery and preflight share this snapshot; source-aware queries
use the conversion planner without additional I/O. Explicitly incompatible requests
fail rather than silently changing format settings.

Requests resolve SDR or HDR, representation, alpha preservation/composition/discard
and compatible metadata retention before dispatch. Metadata transfer is bounded;
formats with native retention use that route when appropriate. Native HDR encoders
retain validated source mastering information and measure output light levels as
applicable. Color and source layout support are described in [formats](formats.md)
and [color management](color-management.md). The component does not offer specialist
layout or independent HDR rendition authoring.

## Worker execution

One shared export operation handles original sources, canonical and editable
rasters, fallback rasters, selected-image staging, complete documents and APNG
range staging. The input transport, selection and stage-frame flag identify the
specialized route. One frame-timing operation selects the HEIF adapter when needed.
Color probing and editable metadata capture have separate result contracts. Core
and worker validate route and attachment compatibility; only eligible ordinary
original-source conversion can trigger decoder fallback.

Native codec and protocol tests may use focused private implementation sources;
integration tests link the ordinary Core library. See [testing](testing.md) and
[release qualification](release.md) for verification rather than treating the
architecture description as evidence of a successful build.
