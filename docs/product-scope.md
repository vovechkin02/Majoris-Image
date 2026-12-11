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
| Desktop thumbnails | Shared desktop cache lookup/generation, uncached command and private previews |
| Mutable pixel buffer | Priority 7 six typed storage formats, pixel and region access, revision, dirty signal and snapshots |
| GTK `ImageCanvas` | Priority 8 visible-region presentation, viewport, contact and overlays |

## Excluded from the new API

Layers, masks, brushes, undo, filters, photographic adjustments, arbitrary
straightening/auto-trim, professional RAW development, ICC profile authoring,
creative HDR grading/mastering, independently authored gain-map renditions,
texture mipmap generation, layout/channel authoring, vector authoring, filmstrip
and timeline authoring controls, media pairing and video processing. Correct
interpretation of these representations in existing inputs is not excluded.
Compatible flattening, source-preserving sequence conversion and gain-map
construction from a single HDR image remain ordinary conversion.

## ABI 3 migration boundary

Version 0.1.10 deliberately breaks ABI 2. Core and GTK have SONAME 3 and GI
namespace version 3.0; Debian runtime packages are `libmajoris-image3` and
`libmajoris-image-gtk4-3`. The worker, libraries and consumers must be rebuilt
and installed together. See [migration](abi3-migration.md).

Removed: frame selector, filmstrip, timeline, multi-index/range UI snapshots,
media-edit and crop-edit wrappers, arbitrary straightening in the crop widget,
motion-photo pairing/extraction and disabled independent HDR rendition methods.
The old neutral photographic properties are absent. Serialized nonneutral
legacy effects are rejected at both recipe and worker boundaries.

The underlying codec-facing `ExportOptions` and `RenderOptions`, including
specialist layout and source interpretation settings, remain as compatibility interfaces. Ordinary encoder processing now uses
private typed settings, not the legacy export object. Retained documents and
worker execution likewise capture private typed decode snapshots. Legacy recipe
turn counts normalize to the existing `CropRotation` enum. These changes retire
legacy choices from ordinary processing, not from the installed ABI. This is
not complete removal of every low-level specialist API. Native decoding and ordinary conversion
remain necessary for fidelity and format coverage.

## Design rules

Use Vala for owned policy and orchestration; use C with GLib/GIO where necessary
for native APIs and validated kernels. Prefer enums, flags and existing types
for closed choices. A private encoder settings object carries typed policies through Core and the
worker. The compatibility adapter translates at the existing wire boundary. Do not alter public ABI or serialized identifiers silently.
The registry is the authority for format aliases, not a second format list.

The desktop thumbnail command writes only the requested output for host-managed
publication. Files can also use `ThumbnailGenerator.get_desktop()` and
`lookup_desktop()` for standard shared cache access. Arbitrary-size private
previews remain bounded. See [desktop cache](desktop-cache.md).

## Acceptance

New API entry points expose ordinary conversion only, with explicit alpha/range
policies. New code must not introduce any specialist authoring dependency.
Compilation, full format tests, native HDR display, ABI comparison and package
qualification are required before publication. See [0.1 API](api-0.1.md).

Earlier scope/ABI details are retained in [ABI 2 reference](api-2.md) and
[historical verification](verification/README.md).

Historical milestone notes are preserved in the companion documentation archive.
