# Public API — 0.1.40

The public surface describes the implemented source contract; native generation
and installed ABI verification remain outstanding.

| Surface | Identity |
| --- | --- |
| Vala namespace | `Majoris.Image` |
| Widget | `ImageView : Gtk.Widget` |
| Constructor | `public ImageView ()` |
| Expected GType | `ImageView` |
| Expected C constructor | `image_view_new()` |
| Header | `majoris-image/majoris-image.h` under the include directory |
| VAPI and dependency list | `majoris-image.vapi`, `majoris-image.deps` in `share/vala/vapi` |
| pkg-config | `majoris-image` |
| Introspection namespace/version | `MajorisImage`, `0.1` |
| GIR / typelib | `MajorisImage-0.1.gir` / `MajorisImage-0.1.typelib` |
| Shared library | `libmajoris-image.so.1` |
| Private runtime worker | `majoris-image-decode` under configured libexec directory |

Create and use widgets on the GTK main context. Normal GTK parenting and
floating-reference rules apply. Construction performs no image I/O. GtkBuilder
can construct the type after GType registration (e.g.
`typeof (Majoris.Image.ImageView).ensure ()`). The host controls layout,
application chrome and accessible descriptions.

## Loading and state

| Member | Contract |
| --- | --- |
| `load_async (GLib.File, GLib.Cancellable? = null)` | Open and asynchronously load a GIO file; throws `GLib.Error` on failure. |
| `load_stream_async (GLib.InputStream, GLib.Cancellable? = null)` | Load from current stream position; caller retains ownership, stream stays open. |
| `load_bytes_async (GLib.Bytes, GLib.Cancellable? = null)` | Load immutable encoded bytes; no filename required. |
| `clear ()` | Cancel active work and immediately clear pixels and metadata. |
| `load_state` | Read-only `LoadState`: `EMPTY`, `LOADING`, `READY`, `FAILED`. |
| `info` | Read-only nullable `ImageInfo`; non-null only when `READY`. |

All three load methods are asynchronous, return void on success, and support
Vala `yield` or `.begin`/`.end`. Starting a load clears the old presentation
and cancels the preceding request. `READY` publishes validated pixels and info;
`FAILED` clears both and the async completion returns an error. Caller
cancellation clears the current load to `EMPTY` and reports `IOError.CANCELLED`.
Superseded requests report cancellation without changing a newer state, unless
the deadline already expired first. A stale deadline cannot reclassify an
already-cancelled or superseded request.
Detaching the widget from its root cancels pending work; hiding it alone does
not. A ready image stays available through reparenting. Disposal cancels and
prevents subsequent publication. A never-rooted widget can be used for loading;
call `clear()` when the host no longer needs its outstanding request. GIO custom
streams must honor cancellation. No synchronous decoding API is provided.

`ImageInfo` contains read-only `format` (`PNG`, `JPEG`, `TIFF`, `WEBP`, `GIF`,
`BMP`, `QOI`, `TGA`, `ULTRA_HDR`, `AVIF`, `HEIF`, `JXL`, `EXR`, `RADIANCE`, `PFM`, `PBM`, `PGM`, `PPM`, `PAM`, `PCX`, `XBM`, `XPM`, `WBMP`, `FARBFELD`, `DDS`, `KTX`, `KTX2`, `ASTC`, `ICO`, `ICNS`, `JP2`, `J2K`, `PSD`, `PSB`, `SVG`, `SVGZ`, `RAW`), `width`, `height`, `bit_depth`, `has_alpha`, and `is_hdr`.
Dimensions describe the oriented image, depth describes the source sample or
index precision (packed BMP reports at least eight bits, or the maximum channel
mask width when larger), and `is_hdr` identifies qualified PQ/HLG or scene-linear HDR sources, not
merely increased bit depth.
PNG/TIFF 16-bit samples, TIFF 16-bit palette colors and BMP bitfields above eight
bits use a 16-bit GDK memory texture. The private storage precision is independent
of `bit_depth`; modern sources may use RGBA8, RGBA16 or float32 RGBA.
Legacy readers retain PBM/XBM/WBMP one-bit source depth, PCX index or channel
precision, PNM/PAM maxval precision, and XPM/Farbfeld color precision.
PGM/PPM/PAM above eight bits, high-precision XPM and Farbfeld use RGBA16.
All legacy sources are SDR and use the existing untagged sRGB policy.
Texture source depth describes component precision (BC6H and HDR ASTC report
16; other BC and LDR ASTC report 8). Qualified integer and float samples retain
source precision; linear SDR remains SDR. Texture and icon loading selects one
base mip or default largest qualified icon. JP2/J2K retain component precision;
PSD/PSB retain composite precision (32-bit float RGB/gray is HDR). SVG/SVGZ
report eight-bit raster precision. RAW reports the fixed sixteen-bit developed
output precision rather than a claimed camera ADC bit count; it is SDR with
BT.709-like LibRaw output transfer. SVG and Photoshop composite alpha flags
indicate actual nonopaque pixels in the rendered composite. No editing API is added. Marked RGB/gray Photoshop merged transparency uses the
conventional white-matte interpretation; otherwise indistinguishable third-party
straight-alpha composites are not separately qualified.
Qualified color primaries and transfer functions are retained privately in the
GDK texture. Scene-linear float sources assume 1.0 as reference white where
no absolute luminance calibration is available. Format identification is content
based. QOI channel declarations are informational; encoded alpha is retained.
Associated TIFF and premultiplied TGA alpha are normalized to straight alpha.
The widget fits and centers the image, preserves source alpha and has zero
minimum size with natural size based on the decoded image. Supported ICC sources
use extended linear RGB internally. Qualified HDR ICC sources use linear BT.2020.
At most two transient input/decode/fallback preparations run concurrently per
process. File opening and stream consumption occur only after admission.
Waiting is cancellable and counts toward the existing request deadline; a
request canceled while waiting leaves a caller-owned stream unread. This
private resource policy does not restrict the number of ready widgets or
memory retained by callers.

HDR uses a cached SDR fallback unless Wayland preferred surface feedback
reports PQ, HLG or extended-linear encoding with positive target headroom.
Fallback preparation runs asynchronously and observes the load cancellation token.
Native output remains subject to compositor and renderer qualification; physical
HDR scanout is not established by the preferred description alone. Unsupported color representations remain rejected; see [architecture](architecture.md).
Source orientation is applied during decoding. Priority 10 adds presentation
transforms; Priority 11 adds indexed viewing and timed playback.

## Viewing interactions

| Member | Contract |
| --- | --- |
| `fit_mode` | Read-only boolean, initially true; follows allocation and rotation. |
| `zoom` | Read-only effective scale in logical pixels per intrinsic image pixel; 1.0 is actual size. |
| `rotation` | Read-only clockwise view angle, 0/90/180/270 degrees, relative to decoded source orientation. |
| `fit_to_view ()` | Return to centered aspect-fit while retaining view rotation. |
| `zoom_to (double magnification)` | Select absolute zoom around the viewport center; exits fit. Use `1.0` for actual size. |
| `pan_by (double dx, double dy)` | Move the presentation in logical pixels; only overflowing axes move. |
| `rotate (int quarter_turns)` | Rotate by signed clockwise quarter turns; retain fit/manual zoom mode and recenter. |
| `flipped_horizontal`, `flipped_vertical` | Read-only reflection flags relative to the rotated presentation axes. |
| `flip_horizontal ()` | Mirror the current presentation left to right about its image center. |
| `flip_vertical ()` | Mirror the current presentation top to bottom about its image center. |

Flips retain zoom, pan, natural dimensions, metadata and source textures. Rotation
rotates the entire reflected presentation; odd quarter turns exchange the two
reflection flags. Fit, indexed selection, playback, vector refresh and reparenting
retain reflections. New loads, clear, failure and disposal reset both flags.
Hosts own flip controls; no additional keyboard shortcuts are reserved.

These methods are main-context operations and no-ops without a ready image.
Invalid/nonfinite zoom and pan inputs are ignored. Manual magnification clamps
between the lesser of 1/64 and the current fit scale, and the greater of 64 and
four times the fit scale; the fit scale itself is not capped. This retains the
existing ability to fit very small images without a discontinuity when zooming.
Manual scale remains constant on resize and rotation while within the new bounds;
otherwise it clamps immediately, before the next input event. Offsets clamp
against the new allocation.
Natural dimensions follow the view rotation without imposing a minimum on the
host. Load, clear and failure reset the view to centered fit with zero rotation;
ready view geometry survives detach/reparenting, subject to allocation clamping.

Wheel zoom is anchored at the last widget-local pointer location (center when
unavailable). Wheel detents change zoom by a factor of 1.2 per detent; smooth
surface scroll uses 40 logical pixels per equivalent detent. Both are bounded
to eight equivalent steps per event. Pinch zoom uses the gesture center and
incremental cumulative-scale changes. Primary drag pans the overflow.
The widget accepts focus; unmodified `+`/`-`, `0`, `1`, `r`/`R` and arrow keys
zoom, fit, show actual size, rotate clockwise/counterclockwise and pan.
Control/Alt/Super-modified keyboard shortcuts and arrow keys on nonpannable
axes are left to the host. No toolbar,
context menu, application navigation or editing API is included.

Raster/HDR textures are never resampled into new source pixels for these
operations. GTK snapshot transforms and clipping apply equally to SDR and HDR
presentation. SVG/SVGZ retain their bounded encoded source while ready. At the
current logical zoom multiplied by GTK's integer device scale, the widget
requests a bounded raster of the same intrinsic CSS viewport through the
existing isolated worker. Refreshes are debounced, cancellable and committed only
if still current. Unmap, new load, clear and disposal cancel obsolete work;
remapping schedules the current density again. A failed refresh keeps the last
valid texture and READY state. `ImageInfo` stays intrinsic (including the
intrinsic raster's alpha flag); view rotation and vector raster resolution never
rewrite source metadata. No direct vector rendering/authoring API is exposed.
Actual GUI, scale-factor and physical input qualification remain pending.

`ImageError` distinguishes `UNSUPPORTED`, `INVALID_DATA`, `RESOURCE_LIMIT`,
`DECODER_FAILED`, and `TIMED_OUT`. GIO input and cancellation errors retain
GLib/GIO domains. The worker protocol is private; never call it as a production
API. See [architecture](architecture.md) for the sandbox and resource limits.
No source writing or encoding, image editing, or video functionality is exposed.

## Compatibility

The initial API and ABI may evolve deliberately during 0.x development. Record
changes to namespace, GType, public members, installed paths and SONAME in this
contract and its tests. Version 0.1.40 deliberately migrates native naming
and increases the SONAME from 0 to 1. The Vala and GIR namespace, public
member names, property names and behavior remain unchanged.

- C consumers must replace the former namespace-prefixed types and calls
  with `ImageView`, `ImageInfo`, `ImageFormat`, `ImageError`, `LoadState`
  and their responsibility-prefixed functions (e.g. `image_view_new()`).
  The type-check macros use the concise generated names (e.g. `IMAGE_VIEW`
  and `TYPE_IMAGE_VIEW`).
- GtkBuilder markup must use `class="ImageView"`, after type registration.
- Recompile and relink C and Vala consumers; never load both ABI generations
  in the same process. The GType names and error-domain quark are changed,
  including `image-error-quark`. Do not register conflicting GType names.
- No old C symbols or alias GTypes are exported. The worker protocol and
  package discovery identities remain unchanged.

Only the public API is exported; private implementation and test hooks are
not part of the ABI. See [packaging](packaging.md). ABI 1 passed native and installed binding
qualification with C, Vala and PyGObject consumers. [Qualification record](qualification.md)


## Animation and multi-image viewing

| Member | Contract |
| --- | --- |
| `ImageInfo.image_count` | Number of selectable presentations, from 1 through 4096. |
| `ImageInfo.image_index` | Zero-based index of the displayed presentation. |
| `ImageInfo.frame_duration_ms` | Frame delay in milliseconds, or zero for independent stills. |
| `ImageInfo.play_count` | Total animation plays; zero is infinite; independent stills use one. |
| `ImageInfo.is_animated` | True for a timed collection with more than one presentation. |
| `ImageView.playing` | Requested playback state; unmapped views suspend advancement. |
| `play ()` | Start from the current frame with a fresh repetition budget. |
| `pause ()` | Stop advancement without clearing the last good frame. |
| `select_image_async (int index, Cancellable? cancellable = null)` | Pause playback and select one presentation; retain the last good image on failure. |

Loading an animation starts playback when mapped. Delays below 20 ms are clamped
for display. Each advance uses the isolated decoder; preparation can begin up
to 100 ms before the next display deadline. A prepared frame is not presented
early; decoding latency may still extend the displayed duration. No realtime/video timing guarantee is made. Finite
animations stop at the last frame. A canceled wrap does not consume a play.
Manual selection preserves view rotation and
fit/manual zoom mode, subject to the selected image's bounds. A newer playback
or selection action issued synchronously by a playing-property observer
supersedes the interrupted manual selection, including a selection of the
already displayed frame. Caller cancellation is checked after notifications
even when no decode is needed. Selection cancellation and deadline errors use
the same first-cause policy as initial loads; failed selections retain the last
good image. Clearing, loading
another source, detaching or disposal cancels obsolete selections. The widget
retains encoded bytes only for multi-image sources and vectors, not a cache of
decoded frames. Host applications own playback and selection controls.

APNG, GIF, WebP, AVIF and JPEG XL use displayed frame order. TIFF uses directory
order; HEIF uses top-level item order and defaults to the primary item. ICO and
ICNS use supported directory/resource order and default to the best resolution.
Netpbm uses stream order. DDS uses stored array/face, mip and depth order; KTX
and KTX2 use level, layer, face and depth order. These indices are ordinary 2D
presentations, not a 3D editing interface. Timed HEIF tracks, animated SVG and
motion-photo video are not implemented. The pinned libheif API exposes still
items, not timed track decoding. No new encoder or video dependency is added.
