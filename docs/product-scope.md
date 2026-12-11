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

## ABI 4 scope reduction

Version 0.1.29 intentionally breaks ABI 3 before application integration.
Core and GTK have SONAME 4 and GI namespace version 4.0. The low-level
`EncoderRegistry`, `ExportOptions`, and `RenderOptions` are no longer public.
Arbitrary-angle straightening, manual HLG display parameters and external ICC
authoring fields have been removed from the request path. Standard conversion
is provided by `ConversionOptions`, including applicable quality and typed
compression methods. See [ABI 4 scope](abi4-scope.md).
Private codec test contracts remain to qualify existing native formats and
source interpretation; specialist authoring-only worker code still requires
further reduction. No application should use those private contracts.

## Design rules

Use Vala for owned policy and orchestration; use C with GLib/GIO where necessary
for native APIs and validated kernels. Prefer enums, flags and existing types
for closed choices. A private encoder settings object carries typed policies through Core and the
worker. The compatibility adapter translates at the existing wire boundary. Version intentional public and private contract changes together; no obsolete public adapter is required.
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
