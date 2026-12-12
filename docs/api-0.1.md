# Majoris-Image 0.1 public API

The Vala namespace is `ImageKit`, including the GTK widgets. Core remains
headless and exposes GI `ImageKit-4.0`; GTK exposes `ImageKitGtk-4.0`. The
installed pkg-config and VAPI names are unchanged, but SONAME 4 is an intentional incompatible migration. Rebuild consumers; see [scope](abi4-scope.md).

## Typed conversion

`ConversionOptions(ImageFormat)` requires an explicit output format. Its
format enum is the former internal encoder kind and is shared with the existing
registry. It contains all 34 encodable raster identifiers. SVG and camera RAW
are inputs only and are not output enum members. Aliases and destination
inference resolve through the existing `EncoderFormat` catalog. JPEG HDR
preservation may select Ultra HDR automatically; explicit Ultra HDR JPEG is
also available. APNG is a PNG sequence, not a separate output enum member.

`ConversionOptions.for_destination(File)` infers from the destination basename.
`validate()` rejects invalid request shapes, not all source-dependent failures.

| Property | Type and default |
| --- | --- |
| `format` | Construct-only `ImageFormat` |
| `dynamic_range` | `DynamicRangePolicy.PRESERVE` or `SDR` |
| `alpha_policy` | `AlphaPolicy.PRESERVE`, `COMPOSITE`, `DISCARD` |
| `metadata_policy` | `MetadataPolicy.PRESERVE` or `REMOVE` |
| `compression` | `CompressionPolicy.AUTOMATIC`, `LOSSLESS`, `LOSSY` |
| `color_space` | `ConversionColorSpace.SOURCE` or a supported standard SDR space |
| `sample_depth` | `SampleDepth.AUTOMATIC` or a supported explicit sample depth |
| `quality` | Integer 1–100 for supported lossy modes; -1 automatic |
| `compression_method` | `CompressionMethod.AUTOMATIC` or a supported ordinary method |
| `compression_level` | PNG only, -1 default or 0–9; 0 selects uncompressed Deflate blocks |
| `background` | `CompositeColor`, encoded sRGB, black by default; used only for `COMPOSITE` |

Color is automatically interpreted and preserved to compatible output by default.
Explicit standard SDR color spaces require a compatible destination and range. No
custom mastering, LUT authoring, layout, frame timing, or recipe options are
provided by this facade. `LOSSLESS` requests encoder losslessness, not a
promise of lossless representation changes (such as tone mapping or quantization).
Source-dependent fidelity or codec constraints can reject a conversion.

`ConversionOptions.supported_sample_depths(hdr)`, `supported_compression_policies(hdr)`,
`supports_quality()`, `supports_compression_level()` and `supported_compression_methods()`
report implemented ordinary choices without file access. `FormatRegistry.installed_outputs()`
returns `OutputFormatInfo` objects with installed still-range, quality, level, precision,
compression-method and policy queries, plus separate animation and multipage range queries.
These describe installed still encoders, not every cross-product of source-dependent settings.
`ImageConverter.supported_sample_depths(document, options, scope)`,
`supported_compression_methods`, `supported_compression_policies`, `supported_color_spaces`
and `supports_quality` query the same source-dependent policy used by `plan()`.
Each query changes only the parameter under consideration on an independent copy of the
request. Intersect these results with installed format capabilities. They perform no
additional source I/O and do not guarantee successful pixel-dependent encoding or timing.
For complete documents, the conversion plan and full staging validation remain authoritative. JPEG HDR negotiation uses
the separate Ultra HDR JPEG identity. KTX2 Zlib/Zstandard is offered for ordinary eight-bit
SDR output, not HDR texture block authoring. TIFF and BMP optional methods are filtered by
validated installation facts. Empty arrays mean that the requested still range is unavailable.

`ImageConverter` conversion operations are asynchronous, accept optional `GLib.Cancellable`,
throw errors, and publish through the existing protected encoder transaction:

| Method | Input and output |
| --- | --- |
| `convert(source, destination, options, cancel)` | Default still from `ImageSource` to `GLib.File` |
| `convert_document(document, destination, options, cancel)` | Selected original-resolution still/page/frame |
| `convert_complete_document(document, destination, options, cancel)` | Existing compatible complete document, never silent flattening |
| `convert_crop(document, destination, options, region, cancel)` | Original-image pixel rectangle, no viewport transform |
| `convert_source(source, destination, options, scope, cancel)` | Explicit selected or complete source; complete probes before export |
| `convert_pixels(pixels, dynamic_range, destination, options, cancel)` | Immutable canonical pixels; compatible editable snapshot metadata when present |
| `convert_media_source(frame, destination, options, cancel)` | Bounded file-backed canonical media raster |
| `plan(document, options, scope)` | Synchronous source-dependent policy inspection; no I/O or publication |

Options are translated into an independent request before the first yield.
The original document/source remains owned by the caller and is retained
for the operation. Preview pixels are never used as the implicit export source for a document.
`convert_pixels()` exports exactly the caller-supplied buffer, which is not necessarily
the full original resolution. It accepts `ImageDynamicRange.SDR` or `HDR` and
uses the existing isolated canonical-pixel transport. The caller declares the
range; no HDR is inferred from sample extrema. A caller-created pixel buffer has no descriptive metadata to preserve. Exact
snapshots of an imported editable raster carry its bounded retention context. Both immutable and mutable buffers expose the read-only
`color_provenance` property (`PixelColorProvenance`). Caller-supplied canonical
samples and native output use `CANONICAL`; fallback default color can use
`ASSUMED_SRGB`, uncertain source facts use `UNKNOWN`, and unattested ICC
conversion uses `UNVERIFIED_ICC`. Unverified ICC buffers are display/edit-only
and cannot be exported even with an explicit destination profile. Unknown
fallback color requires explicit output color selection. Mutable imports and
subsequent snapshots retain the least certain imported state. Native imports
also retain compatible SDR RGB ICC bytes and allowlisted descriptive tags.
`MetadataPolicy.REMOVE` removes optional descriptive metadata from the output,
not required color signaling. See [editable metadata](editable-metadata.md).

## GTK and geometry

`ImageView` retains its existing GTK4 properties, zoom, pan, fit, presentation,
rotation, animation and navigation operations. `set_playback(rate, mode)` uses
`PlaybackLoopMode` (`SOURCE`, `ONCE`, `REPEAT`) rather than string tokens.
`ImageCropView.get_region()` returns `PixelRegion` or throws if no selection is
available; `set_region(region)` checks bounds and the existing aspect constraint.
The region describes EXIF-oriented original image coordinates. `PixelRegion.is_within()`
is an overflow-safe bounds check, including positive dimensions. Widgets are
main-context affine. `constrain_ratio(0)` selects free cropping; positive
ratios use the nearest representable whole-pixel fit in the current oriented
viewport. `set_guide(CropGuide)` selects thirds, quarters, golden ratio or
center guides; `show_guides` controls visibility. Guides do not affect pixels.
Arrow keys move the crop by one pixel, Shift+arrows resize it, Ctrl+arrows pan,
Enter requests application, and Escape requests cancellation. Primary pointer
drags move, resize or create a selection; touch navigation remains explicit.

### Rectangular crop capture (Priority 6)

`ImageCropView.capture_crop()` pauses playback and retains the currently
selected original frame or page together with an immutable `ImageCrop`.
It includes quarter-turn rotation and display-axis mirrors, not pan, zoom,
monitor tone mapping, arbitrary straightening or application editing effects.
Legacy crop-widget straightening and media-preview editing have been removed. External presentation textures are not exportable image documents. A failed
or canceled page load retains the previous crop; successful page/source
replacement resets the rectangle to the full image fitted to the active ratio.

Headless clients can construct `ImageCrop(document, region, rotation, flip_x,
flip_y)`. The rotation defaults to `CropRotation.NONE`; the four values are
`NONE`, `CLOCKWISE_90`, `CLOCKWISE_180`, and `CLOCKWISE_270`. Mirror flags default
to false and are applied after rotation. `region`, `document`, `rotation`,
`flip_x`, `flip_y`, `width`, `height` and `dynamic_range` are read-only.

| Method | Contract |
| --- | --- |
| `render_preview(edge, cancel)` | Original-source crop scaled to a maximum edge of 1–4096, without implicit SDR conversion |
| `render_pixels(cancel)` | Exact canonical float32 linear RGBA, with source HDR range; no scaling |
| `render_region(region, cancel)` | Exact bounded rectangle in the rotated and mirrored crop output coordinates |
| `export_to(destination, options, cancel)` | Direct original-resolution export using `ConversionOptions` and the shared protected encoder |

The immutable pixel budget is 16,384 pixels on either edge and 16,777,216 pixels
in total. Oversized exact materialization fails; direct crop export is not
limited by the materialized-buffer ceiling but remains subject to the worker
and format limits. The source is revalidated before and after rendering; a
changed or unverifiable source fails, even if a previously captured preview
still exists. No new worker operation or wire protocol is introduced.
`ImageConverter.convert_crop()` delegates to `ImageCrop` with source orientation.

## Thumbnailing

`ThumbnailGenerator.generate(source, edge, cancel)` returns a cached PNG for
arbitrary edges 1–1024. `generate_desktop(source, size, cancel)` produces an
uncached color-managed PNG at the standard bounding edge (`NORMAL=128`,
`LARGE=256`, `EXTRA_LARGE=512`, `DOUBLE_EXTRA_LARGE=1024`).
`generate_uncached(source, edge, cancel)` supports the desktop command's
arbitrary requested size. Invalid sizes fail. PNG bytes are immutable and
source changes are checked using available source stamps before returning.

The desktop command and direct API use the same `ThumbnailService` worker
and fallback implementation. `get_desktop(source, size, cancel)` additionally
reuses or publishes standard desktop cache entries. Exact hits take precedence;
larger valid entries may be reused unchanged or reduced by the sandboxed worker.
`lookup_desktop()` returns nullable `Bytes` from the exact tier without generating
on a miss. Hosts that own the cache may
continue using the uncached routes. See [desktop cache integration](desktop-cache.md).
No new cache service is introduced. Existing private cache generation remains
for arbitrary application previews. `ImageView`
serves full-resolution previews and native HDR rather than SDR thumbnails.

## Mutable pixel storage (Priority 7)

`MutablePixelBuffer(width, height, format, dynamic_range)` creates transparent
black for alpha layouts and opaque black otherwise. Width and height are fixed.
The existing `PixelBuffer` is unchanged and remains the canonical float32 RGBA
transport for the worker, presentation and converter; `PixelBuffer.get_pixel()`
reads its canonical sample without writable access.

| `PixelFormat` | Bytes/pixel | RGB representation | Alpha |
| --- | ---: | --- | --- |
| `RGB8` | 3 | sRGB unsigned normalized 8-bit | Implicit opaque |
| `RGBA8` | 4 | sRGB unsigned normalized 8-bit | Linear unsigned 8-bit |
| `RGB16` | 6 | Native-endian sRGB unsigned normalized 16-bit | Implicit opaque |
| `RGBA16` | 8 | Native-endian sRGB unsigned normalized 16-bit | Linear unsigned 16-bit |
| `RGBA16F` | 8 | Native-endian IEEE binary16 linear sRGB | Linear binary16 |
| `RGBA32F` | 16 | Native-endian IEEE binary32 linear sRGB | Linear binary32 |

`PixelColor` is always straight-alpha linear sRGB, independent of storage.
RGB can be extended or negative in float storage (including wide-gamut SDR);
alpha is finite and in [0, 1]. HDR uses the existing 203-nit reference white
and requires floating-point storage. Integer writes reject RGB outside [0, 1];
opaque layouts reject nonopaque samples. Floating writes reject nonfinite
samples and binary16 values outside its finite range. Precision reduction
rounds explicitly to the selected storage representation; no clipping,
compositing, gamut mapping or HDR-to-SDR conversion is implied. Use the shared
converter for intentional display or export conversion.

| Method | Contract |
| --- | --- |
| `from_pixels(pixels, format, dynamic_range, cancel)` | Copy canonical pixels into explicitly selected storage and range; revision starts at zero |
| `supports_storage(width, height, format)` | Check packed byte and staged geometry limits without allocation |
| `from_document(document, format, cancel)` / `from_crop(crop, format, cancel)` | Asynchronously import original-resolution selected pixels in bounded regions; revision starts at zero |
| `get_pixel(x, y)` / `set_pixel(x, y, color)` | Read or replace a single canonical sample |
| `read_region(region)` | Independent packed `GLib.Bytes`, no padding |
| `write_region(region, bytes, source_stride)` | Replace from matching native-endian packed storage; zero stride means tight rows, otherwise exact stride × height bytes |
| `write_region_if_current(region, bytes, expected_revision, source_stride)` | Same write, but reject if staged against an earlier revision |
| `fill_region(region, color)` / `clear_region(region)` | Fill with a sample or reset to initial black/alpha |
| `snapshot(cancel)` / `snapshot_region(region, cancel)` | Independent canonical `PixelBuffer`, with no display conversion |
| `sample_region(region, step, nearest, cancel)` | Reduced canonical snapshot using central nearest samples or premultiplied linear box filtering; partial edge blocks retained |

All rectangles have positive extents and must be within the buffer. Every
successful write increments `revision` and synchronously emits `changed(region)`
once, including a write of identical bytes; failures make no changes and emit
nothing. The revision property notification precedes the dirty signal. Signal
handlers may inspect committed pixels, but nested writes fail with `IOError.BUSY`.
Caller owns signal connections. No raw writable alias is exposed: the safe
bulk mapping equivalent is to stage a copy of `read_region()` bytes in the
host, modify it, and commit with `write_region_if_current()`. This deliberately
avoids dangling pointers, stale writeback, and accidental mutation of GDK/worker
snapshots. Access must be serialized by one owning thread/context; this is not a
concurrent collection. Import/snapshot are cancellable at row boundaries.
Large synchronous operations belong off the GTK main thread using exclusively
owned storage; transfer immutable snapshots between threads. Packed mutable storage is independently bounded to 256 MiB, 16,384 per edge
and 67,108,863 pixels (the existing MIF2 transport limit). Canonical snapshots
still retain their 16,777,216 pixel limit; oversized snapshots fail before
allocation. A region operation allocates only the requested output. Allocation
failure at the system level is subject to GLib allocation behavior.

To import a selected original image, await `MutablePixelBuffer.from_document()`
or `from_crop()` with the desired storage format. These operations decode bounded
regions, preserve the selected range and validate source identity. For export use
`ImageConverter.convert_mutable(buffer, destination, options, cancel)` or
`convert_mutable_region(buffer, region, destination, options, cancel)`. Staging
writes a private MIF2 file in canonical strips and rejects concurrent mutations
with `IOError.BUSY`. Once staging succeeds, later edits do not change the saved
raster. Compatible imported metadata is retained independently of the source
file. Exact snapshots remain available for bounded independent copies. See [large raster limits](large-raster.md).
This is a raster, not a layer/brush/undo model.

## ImageCanvas (Priority 8)

`ImageCanvas` is a `Gtk.Widget` (`ImageKitCanvas` in GtkBuilder after
`ImageCanvas.register_type()`). Set its nullable `buffer` property to a
`MutablePixelBuffer` owned on the same GTK context. It retains the buffer,
observes committed `changed` rectangles, and disconnects on replacement or
release. Setting `buffer = null` clears it. No drawing tools are implemented.
Import original pixels with the bounded document/crop API above; export the
mutable raster through `ImageConverter.convert_mutable()`. Large synchronous
copies require exclusive ownership outside GTK's main loop.

| Property or method | Contract |
| --- | --- |
| `fit_to_view()` / `fit` | Fit entire raster and recenter; `fit` reports fit mode |
| `actual_size()` | One original pixel per physical display pixel; follows display scaling |
| `zoom_to(value, x, y)` / `zoom` | Logical units per pixel, explicit range 0.001–64; optional widget-space anchor |
| `pan_by(x, y)` | Logical-unit movement constrained to raster extent |
| `widget_to_image()` / `image_to_widget()` | Continuous original-pixel coordinate mapping; half-open source bounds, outside coordinates returned |
| `nearest_neighbor` | Default true; integer physical magnification aligns pixel edges |
| `show_transparency` / `show_pixel_grid` | Display-only checkerboard and optional grid at 8× physical magnification |
| `allow_navigation` | Control-wheel zoom, middle-button pan, arrow keys, +/−, 0 fit and 1 actual size |
| `presentation_policy` / `presentation_status` | Shared viewer policy and completed texture status; HDR submission is not proof of physical scanout |
| `presentation_sample_step` | Original pixels per selected texture sample; one is full resolution. |
| `error_message` / `refresh()` | Reports a failed preparation; explicit retry clears cached state |
| `transformed` / `region_presented` | Main-context viewport notification and completed rectangle notification |

`pointer_input(phase, image_x, image_y, inside, pressure, modifiers, tool)`
uses `CanvasPointerPhase.HOVER`, `LEAVE`, `BEGIN`, `UPDATE`, `END`, `CANCEL`.
Primary contact starts inside the raster; subsequent coordinates are not
clamped. A canceled gesture, unmap or source replacement terminates an active
contact. Pressure is normalized to 0–1 using available GDK axes; devices
without pressure report one during contact and zero otherwise. `tool` is
`Gdk.DeviceToolType`, including an eraser when supplied by the input device.
Consumers decide whether/how to edit pixels and may call buffer mutation APIs
from input handlers. Keyboard navigation never edits the raster. No stylus
hardware qualification is implied by the mouse integration tests.

Rendering retains only tiles intersecting the viewport, one preparation in
flight, and independent immutable texture data. A power-of-two sample step
is chosen from physical zoom and a 64 MiB retained texture payload budget.
Tiles use a 256-pixel source core at full resolution and at most 512 original
pixels per edge when reduced, with one texture-sample margin. Nearest uses
central source samples; smooth reduction uses alpha-weighted linear box
filtering. Integer SDR working-space textures retain packed sRGB storage;
other encodings use a bounded canonical snapshot and the existing asynchronous
presentation conversion. In-memory HDR-to-SDR fallback uses the same tone
mapping kernel as viewing and export. Dirty tiles retain their previous texture
until a current replacement is ready. Stale source, encoding, region and
revision completions cannot publish. A fitted view retains reduced-resolution textures, not one full-resolution
texture for every source pixel. At exceptionally large physical viewports the
budget may select reduced sampling even at actual-size geometry; callers can
inspect `presentation_sample_step`, and the pixel grid is suppressed when
reduced. The budget covers current retained texture payload estimates, not
renderer allocations, transient preparation, or GPU memory. Unmap releases cached
textures. Physical HDR, pressure-device delivery, latency and memory budgets
still require target qualification.

## Compatibility and verification

For the incompatible transition and removed entry points, see [ABI 4 scope](abi4-scope.md). The [ABI 2 reference](api-2.md) is historical.
New APIs deliberately translate only at the existing encoder/worker boundary;
private worker tokens are not application interfaces. The current archive
requires compilation, tests and installed API/ABI comparison in the target
build environment. See [scope](product-scope.md) and [verification](TESTING.md).


## Typed format discovery (Priority 2)

`FormatRegistry.output_formats()` returns all defined output enum values in
stable order. `infer_output(File)` resolves filename aliases without opening a
file; `.jpg` means JPEG, while Ultra HDR JPEG is explicitly selectable by enum.
`installed_inputs(Cancellable?)` and `installed_outputs(Cancellable?)` are
asynchronous and return independent, read-only snapshots. Input MIME identities
are external strings; decoder flags represent the union across advertised
backends, not the capabilities of every individual file. Unknown flags are
not exposed. Output capabilities are separate from reader flags, with explicit
SDR, HDR, direct HDR, gain map, animation, multipage, and SDR continuous-alpha
bits. Unavailable encoders still appear with their actual available modes.
Source-specific negotiation remains the authority for precision, transparency,
color management and safe conversion. No raw encoder parameters are exposed.


## Color and HDR behavior (Priority 3)

`ConversionOptions.dynamic_range` defaults to `DynamicRangePolicy.PRESERVE`.
Use `DynamicRangePolicy.SDR` to explicitly permit HDR-to-SDR conversion. The
shared automatic tone curve operates on original-resolution working samples for
export, independent of display settings. The same mathematical kernel produces
SDR previews, thumbnails and target-gamut GTK presentation. Original HDR values
remain available for later export. `ToneMappingMode` recognizes the three
standard SDR presentation curves; decode configuration uses `DecodeOptions.tone_policy`. It is not a creative adjustment or mastering option.

## Focused ImageView (Priority 4)

Use `yield view.export_image(destination, options, cancel)` to save the selected
original frame or page, including quarter-turn rotation and mirroring. The
optional `ConversionOptions` defaults to destination-inferred fidelity-first
settings. Display tone mapping, zoom and pan do not affect the result.
The old `export_still()` entry point has been removed.

`ImageView` is a sealed `Gtk.Widget`; applications own their menus, toolbars,
file selection, playback controls and error UI. All widget operations run on
its GTK main context. `load_file(File)`, `load_source(ImageSource)`,
`load_stream(InputStream)`, `load_bytes(Bytes)` and `load_document(ImageDocument)`
are asynchronous; all accept a cancellable and propagate errors. The encoded
input methods also accept `DecodeOptions`. Stream staging reads from the
current position, uses the existing 1 GiB source bound and does not close the
caller-owned stream. The staged file remains alive through the document's
source reference. The legacy `set_document()` delegates to `load_document()`
and exposes errors through the view state. A newer source, clear or disposal
invalidates earlier work, including staging.

| API | Contract |
| --- | --- |
| `frame_count` | Native animation frame count, zero for nonanimated sources |
| `playback_loop_mode` | Read-only typed repeat policy; legacy string property is synchronized |
| `set_playback(rate, mode)` | Validated speed and repeat policy, without editing source timing |
| `set_page(index, cancel)` | Zero-based page selection; invalid index is rejected before changing view state |
| `seek_frame(index, cancel)` | Zero-based animation selection; superseded requests fail with cancellation |
| `widget_to_image(x, y, out image_x, out image_y)` | GTK logical coordinates to original oriented-decoder pixel edges; false outside half-open image bounds |
| `image_to_widget(image_x, image_y, out x, out y)` | Inverse projection; accepts the closed source rectangle, including right and bottom edges |

Coordinate mapping includes quarter turns, mirroring, fit scale, and pan. It
returns false with zero outputs for absent or invalid geometry. For finite
points outside the image, the widget-to-image mapping still reports the
unclamped image position for drag handling. A valid image point can project
outside the visible allocation. Use floor to select a pixel index after a
successful hit test. Mapping is independent of monitor device scale except for
actual-size fitting. No drawing tool is implemented.

Page navigation retains the previous texture and selection data until a new
page is ready. While loading, `selected_document` is null; failure or
cancellation before publication restores its previous ready/preview state.
Playback stops for a page request. Canceled or superseded frame work cannot
publish an obsolete selection. Cancellation triggered synchronously by a
notification after a new selection was committed does not roll it back.

`PresentationPolicy` controls decoded document output and retains the existing
SDR fallback. External `Gdk.Texture` input remains caller-prepared: its color
state is described, not reinterpreted as original HDR pixels. It cannot provide
original-resolution document export or guaranteed HDR-to-SDR conversion.
Native HDR submission is reported as `HDR_SUBMITTED`; physical scanout remains
unverified unless independently qualified. The viewer never uses a tone-mapped
preview as the original document for conversion. See [HDR presentation](hdr-presentation.md).

## Unified conversion (Priority 5)

`ConversionPlan` is an immutable projection of the encoder policy used by
export. `format` may differ from the requested identity (JPEG to Ultra HDR
JPEG); `dynamic_range` is the negotiated range, `sample_depth` is the negotiated
precision (`AUTOMATIC` denotes codec-defined gain-map precision), `scope` and
`image_count` describe the selection. The plan does not probe installation,
inspect all source samples, promise successful encoding, or reserve the source
or destination. Execution revalidates the source and policy. Complete sequence
constraints, actual alpha, gamut, timing and codec availability may still fail.

`ConversionColorSpace` supports `SOURCE`, `SRGB`, `DISPLAY_P3`, `ADOBE_RGB`,
`PROPHOTO_RGB`, and `REC_2020_SDR`. SOURCE selects a compatible output, not
necessarily the original ICC bytes. Explicit profiles are checked by the existing
format policy; they do not authorize implicit HDR-to-SDR conversion. No custom
ICC authoring or mastering controls are added. Use `DynamicRangePolicy.SDR`
for explicit SDR conversion. Linear-only destinations and gain-map-only
representations may not accept the SDR request.

`CompressionPolicy.LOSSY` selects the quality-controlled lossy mode of JPEG,
WebP, AVIF, HEIF, JPEG XL, JPEG 2000, its codestream, or Ultra HDR JPEG, subject
to range/precision/sequence constraints. Other formats reject that option.
`AUTOMATIC` retains the existing source-aware defaults, which are lossless for
some codecs. Lossless encoding cannot undo representation changes.
