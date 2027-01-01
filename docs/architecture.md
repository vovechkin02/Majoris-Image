# Architecture

## Current implementation

Majoris Image is a reusable, viewing-only GTK4 control. Vala uses GLib/GObject/GIO
for ownership, state, cancellation, asynchronous input and subprocess transport;
GDK/GSK perform rendering. The private native worker uses libpng, libjpeg,
libtiff, libwebp and giflib, Little CMS, bounded BMP/QOI/TGA/PFM/RGBE and legacy bitmap readers, and adapters
for libavif, libheif, libjxl, OpenEXR and libultrahdr. OpenEXR uses its C++ API;
other native codec adapters use C. No native
codec is linked directly into the public library. No fixture tools are runtime
components.

```text
Host GTK application
    └── ImageView (GTK main context)
        ├── request token, state, ImageInfo, view geometry
        └── ImageLoader (bounded GIO input and transport)
            └── bubblewrap + prlimit
                └── majoris-image-decode (content dispatch and raster readers)
            ← validated immutable metadata and pixels
        └── Gdk.MemoryTexture → Gtk.Snapshot → GSK
```

Content dispatch is a direct selection inside the worker, not a generic plugin
registry. No filename or MIME hint selects a codec. TGA has no unique signature;
its supported header and payload are checked. Unknown or deferred representations
fail without producing a texture. The eight raster families are implemented for
ordinary static SDR viewing. PNG and TIFF retain 16-bit integer samples,
including TIFF palettes; BMP preserves bitfields up to 16 significant channel bits. JPEG,
TIFF and WebP apply supported orientation metadata. Untagged SDR assumes sRGB;
PNG gamma and QOI linear transfer are normalized to sRGB. Unprofiled CMYK uses
an approximate device-independent viewing conversion, not ICC color management.
Embedded ICC profiles in PNG, JPEG, TIFF, WebP, AVIF, HEIF and JPEG XL are
converted in the isolated worker to extended linear RGB where the representation
is supported. Relative colorimetric conversion preserves straight alpha; wide-gamut
samples can remain negative or above one. Source SDR classification is retained.
RGB, gray and profiled CMYK are supported, subject to codec-specific channel
limits. PNG cICP takes precedence over ICC, sRGB and calibrated tags. Custom
PNG chromaticities, Radiance primaries and EXR chromaticities use Little CMS;
TGA power gamma and cumulative Radiance exposure are interpreted. Calibrated TIFF transfer tables and RGB chromaticities, BMP embedded profiles
and calibrated RGB, and bounded TGA correction tables share the existing color path.
Linked BMP profiles are rejected. Associated TIFF and premultiplied TGA alpha are normalized.
Priority 11 supports selected displayed animation frames and TIFF directories.

The nine legacy bitmap families share the existing bounded worker and private
response, appending format identifiers without renumbering existing values.
PBM/PGM/PPM/PAM share decimal/header and sample normalization; binary raster
bytes are not treated as whitespace or comments. Non-power-of-two maxval is
scaled to native RGBA8 or RGBA16 with nearest integer rounding. In keeping with
the original untagged SDR fixture contract, PGM/PPM/PAM are interpreted as sRGB
rather than inferring a BT.709 transfer from an untagged file. PBM uses one for
black; WBMP and the XBM viewing convention used by the frozen Pillow references
use one for white. X10 XBM words include the historical per-row padding.
PCX validates the plane stride and complete RLE rows; embedded RGB palettes,
qualified historic CGA register palettes, standard default palettes and planar
RGB are supported. Indexed PCX preserves equal explicit palette entries;
versions 0 and 3 retain the historical defaults. Indices occupy the existing
RGBA output allocation until the last complete scanline, so a trailing palette
is recognized only by an exact 769-byte marker-and-palette trailer. That
palette overrides header colors or the grayscale hint for indexed images at
supported depths. Incomplete or unexpected trailing bytes are rejected; RGB
requires no trailer. XPM2/XPM3 are parsed as bounded text data, never compiled or
executed. Sorted symbol lookup rejects duplicates and undefined symbols; the
bundled X.Org named-color data avoids any X server or filesystem dependency.
Numeric colors preserve qualified high precision and `None` is transparent.
Farbfeld retains exact native-endian straight RGBA16. An exact type-zero WBMP
raster is preferred to a weak footerless TGA header; strong format signatures
remain first. The host checks the legacy formats' legal depths, alpha and
SDR color contract before making a texture. Unsupported XPM1 or other source
languages, arbitrary nonvisual PAM tuples, non-type-zero WBMP, uncommon PCX
plane layouts are rejected. Concatenated Netpbm images use bounded stream-order selection. No new runtime
codec dependencies or authoring capabilities are introduced.

Priority 8 texture and icon decoding remains inside the existing isolated worker.
DDS and KTX share bounded uncompressed, packed and compressed surface handling.
Legacy luminance is replicated to RGB with independent alpha; legacy packed
RGB and RGBA layouts share the same checked mask normalization.
The KTX readers validate mip/subresource extents, byte order, orientation and
swizzle; KTX2 checks type size, descriptor model, block geometry, plane bytes,
sample bounds, datatype qualifiers and reference ranges, and ordinary
normalized/component and packed float channel positions against the existing
surface mapping. Explicit sRGB storage requires the sRGB transfer declaration.
Reference bounds describe the storage datatype; they do not clip HDR pixels. Older supercompressed files with an omitted first
plane size remain accepted. Universal texture validation is delegated to
libktx. KTX2 validates level indexes, inflates exact
zlib/Zstandard levels, and delegates LDR Basis transcoding to libktx. Signed
BC4/5, BC6H and BC7 use bcdec; ETC2/EAC use detex; ASTC uses astcenc.
The existing tested BC1–BC5 unsigned path is retained until equivalence with
bcdec can be established on the target; replacing it without that evidence
would risk changing frozen numerical results and legacy BC1 alpha inference. EAC's
11-bit normalized channels are retained as RGBA16 (signed channels mapped
across their declared range). Float textures retain scene-linear HDR; KTX2
also retains qualified integer PQ/HLG transfer metadata for GTK color tagging.
Nonlinear PQ/HLG encoded floating-point KTX2 samples are not qualified; the
float pipeline retains linear HDR samples.
R11G11B10 and RGB9E5 packed unsigned HDR samples expand directly to float32
RGBA, retaining source component depths of 11 and 9 respectively. ASTC block
inspection uses an HDR-capable context; LDR decode selects the declared linear
or sRGB profile, with sRGB assumed for raw LDR ASTC. The ambiguous GL linear
ASTC identifiers in KTX1 permit HDR inference but retain linear LDR semantics;
explicit sRGB KTX1 and LDR KTX2 reject HDR blocks. UASTC HDR 4x4 uses the
existing native ASTC decoder after checking its container representation.
No GPU rendering or compression engine is introduced.
ICO reuses the existing PNG/BMP decoder and applies the DIB AND mask. ICNS
selects a qualified PNG, JP2, tagged ARGB, classic RGB or indexed 1/4/8-bit
resource with its optional mask. Equal-resolution candidates prefer higher color
depth. The indexed reader uses the fixed Macintosh system palettes, including
rectangular mini icons; classic RGB can use a matching one-bit mask when its
eight-bit mask is absent. The two run-length variants share one bounded reader. OpenJPEG
decodes embedded JP2 and standalone JP2/J2K through the same bounded stream.
For arrays, cubemaps and volumes the default view is the first stored layer,
face or depth slice at base mip. One-dimensional textures use a one-row image.
Only one selected 2D image is returned; no volume rendering or 3D
inspection is added. Non-array KTX1 cubemap face extents and other complete
mip/subresource extents are checked; KTX2 validates the full level and inflates
it before selecting the requested surface. Priority 11 exposes the existing
2D representations in container order. Unsupported storage formats, UASTC HDR 6x6 intermediate Basis,
ambiguous color states and specialist icon resources are rejected. The
[qualification report](qualification.md) records native and sandboxed texture
results.

Priority 9 appends seven format identifiers without changing the worker header.
OpenJPEG shares its bounded stream and pixel converter between ICNS, JP2 and
J2K. Component extents, signed/unsigned sample ranges and precision are checked;
ordinary grayscale/RGB, aligned sYCC chroma sampling, straight/associated alpha,
CMYK and qualified ICC profiles use the common color path. Unspecified raw
codestreams assume gray/RGB with optional final alpha. Unqualified color spaces,
odd-origin subsampled chroma and specialist JPX representations remain outside
the supported subset. The ICNS-specific square/1024-pixel bound remains intact.

PSD and PSB share one stored-composite reader. Bounded section lengths skip
layer content entirely; only the negative merged-alpha indicator (including
qualified Lr16/Lr32 headers), color palette, ICC resource and merged-image
availability are interpreted. Raw planar, PackBits, zlib and row-local ZIP
prediction decode into the existing RGBA storage. Bitmap, indexed, grayscale,
RGB and CMYK are qualified; extra spot channels are not interpreted as alpha.
32-bit RGB/gray composites retain scene-linear HDR floats with finite sample
checks. Untagged CMYK uses the existing approximate viewing convention; profiled
CMYK with separate alpha, Lab, multichannel/duotone and unavailable merged
composites are unsupported. Stored composite colors are used as supplied;
producer-specific matte recovery or layer reconstruction is not attempted.
No layer model, adjustment effects or Photoshop editing features are present.

Librsvg renders static SVG to Cairo ARGB32 at 96 DPI using intrinsic dimensions,
viewBox-derived dimensions or a 300x150 default viewport. Premultiplied Cairo
pixels become straight RGBA8 in place. Gzip expansion is explicitly bounded to
32 MiB; truncated, concatenated or nested gzip members are rejected. The handle
is created from memory without a base URI, so external file/network references
are not resolved. Embedded data is permitted within the worker limits. Read-only
system fonts and fontconfig configuration are the only added sandbox resource
paths; the user home, user fonts, desktop sockets and arbitrary files remain
unavailable. Scripts and SVG animation are not executed. Priority 10 retains encoded SVG/SVGZ
bytes only for the ready vector image. One debounced current request uses private
worker arguments `--vector-size WIDTH HEIGHT` and the unchanged 60-byte response
header. The worker keeps the intrinsic CSS viewport and changes Cairo sampling
density, bounded by the existing side/pixel limits. The widget preserves original
metadata and replaces its raster texture only on a current valid response.
The same load transport, sandbox, resource caps and deadline policy apply; no
vector parser or drawing engine is introduced into the GTK process. On refresh
failure the last valid raster remains visible. Unmapping or a newer request
cancels outstanding refresh work.

Fit, manual zoom, panning and clockwise quarter-turn rotation are widget-local
presentation geometry. The source texture and HDR fallback share the same GSK
snapshot transform and viewport clip. Offset bounds derive from oriented image
size and logical allocation; small axes stay centered. Standard GTK gesture and
key controllers operate this same geometry; host applications own controls.
Manual zoom is re-clamped when allocation or orientation changes its bounds.
The GTK scroll unit distinguishes wheel detents from smooth surface pixels;
both use the same anchored zoom path.
No persistent editing state, pixel mutation, new renderer or viewing framework
is needed.

LibRaw identifies TIFF-based RAW before ordinary TIFF decoding and recognizes
other supported camera containers from bytes; no filename or camera extension
selects the codec. It develops the default sensor image, not an embedded JPEG
preview, with fixed bilinear demosaicing, no auto-brightening, sRGB primaries and
sixteen-bit output in the default BT.709-like transfer. The decoder handles
camera orientation and sensor calibration via LibRaw; it exposes no white
balance, exposure, demosaic or camera-profile controls. SDR classification is
retained; sensor samples are not treated as HDR just because they are deep.
Priority 12 raises only the recognized RAW input and sensor/developed pixel
allowances to 64 MiB and 32 Mi-pixels, respectively. The side limit remains 8192.
The processed image is independently owned; LibRaw's sensor and demosaic
allocations are released before allocating the RGBA16 response. Both the
24 and 30.72 megapixel synthetic DNGs pass the 768 MiB address-space and five
CPU-second native test budget. No unbounded fallback or thumbnail substitution
is introduced. Actual model support must be verified with the pinned real files.
The worker explicitly limits OpenMP and Rayon to one thread. Full sandbox and
system-font behavior require target qualification.

Qualified CICP/NCLX RGB color states and float samples retain their HDR identity.
Ordinary embedded HDR ICC encodings use the same profile and transfer resolution
as gain-map sources; explicitly conflicting HDR encodings fail rather than silently
bypassing the profile. Qualified HDR ICC samples become extended linear BT.2020,
with no requirement for gain-map metadata. Relative SDR ICC sources use their
actual Little CMS device-to-PCS transform. Existing PNG cICP precedence is retained.
Ultra HDR JPEG uses libultrahdr. AVIF and native ISO HEIF share one floating-point
full-headroom reconstruction path. Named and qualified custom matrix-shaper
RGB axes, explicit CICP-qualified RGB profiles and native gain depths through
16 bits use the same interpolation and gain formula; the former intermediate PQ
representation and HEIF identity-YUV repacking are removed. Explicit PQ/HLG
encodings use their defined transfer functions. Little CMS handles SDR ICC
transforms and linear application-space transforms. CICP-qualified CLUT
profiles require a known equivalent application space. Custom-axis HLG is not
qualified. The float path preserves signed samples and straight alpha, applies
bounded center-aligned interpolation and converts the result to linear BT.2020.
The HDR base remains unchanged when its headroom is already the higher of the
two renditions. ISO HEIF tone-map items use ordered libheif references and bounded
version-zero gain metadata. A focused lookup resolves alternate NCLX or ICC
properties. Encoded NCLX takes precedence over a decoder's default RGB tag.
Associated alpha is normalized before reconstruction. Qualified matching
apertures on both inputs are applied before interpolation; base-only geometry
is applied to reconstructed pixel tuples. Mismatched or independent crops,
transforms on derived items, unknown profile axes or metadata versions fail
explicitly. No redundant multi-container fallback remains in the HEIF reader.
The strict corpus qualifies HEVC SDR, PQ, HLG and an HEVC collection.
Recognized legacy Apple HEIF auxiliaries use libheif decoding and the documented
MakerNote/XMP headroom formula. Reconstruction occurs in linear RGB with bounded
bilinear sampling, retains base alpha, and applies qualified source orientation.
Missing or ambiguous legacy metadata and independently cropped auxiliaries are rejected.
Unsupported auxiliary renditions, alpha/geometry combinations and unqualified
profiles remain rejected, not flattened to SDR.
PNG and HEIF mastering/light metadata and JPEG XL intensity targets are transported
where implemented; peak, frame-average and gain headroom contribute to the fallback
peak hint. Minimum luminance is validated, not used as a display black level.
A small private GDK bridge supplies the APIs absent from Vala 0.56 bindings.

The private `DecodedImage` owns `GLib.Bytes` and immutable `ImageInfo`. The
60-byte little-endian response prefix contains uint32 width, height, source
alpha (0/1), format, source sample bit depth, decoded storage depth (8, 16 or
32), HDR flag, RGB primaries and transfer function, then mastering maximum/minimum,
content-light maximum/frame average, intensity target (each in 0.0001 cd/m²) and
gain headroom (millistops). Zero means unspecified. Indexed requests use
`--image-index default|INDEX` and append four uint32 fields: presentation count,
selected index, frame duration in milliseconds and total plays (zero infinite).
The indexed header is 76 bytes; vector-resolution and standalone legacy test
requests keep the 60-byte prefix. The header is followed by tightly
packed straight top-down RGBA8, native-endian RGBA16 or native-endian IEEE
float32 RGBA. The worker rejects nonfinite float samples and invalid alpha.
The independent storage field retains TIFF palette and BMP bitfield precision
without conflating encoded source metadata with the GDK texture layout.
The host reads the fixed header first and validates dimensions, resource bounds,
alpha, format, legal source/storage-depth combination and qualified color codes
before allocating pixels. A fallible allocation provides exactly the validated
payload size, never more than 256 MiB. The receiver reads into that allocation
in pixel-aligned 1 MiB chunks, validates every float sample (finite IEEE values,
straight alpha in [0, 1], opaque when no alpha is declared), and checks
integer alpha bytes for full opacity when the header declares no alpha. These
checks use the existing chunks without allocating a second image. Cancellation
is checked between chunks. It requires exact EOF and successful worker exit
before transferring ownership to immutable GBytes. Trailing bytes are rejected
immediately; partial payloads never publish a texture. Negative finite RGB and
HDR headroom remain valid.
Exit 0 means success; 2 unsupported, 3 invalid, 4 resource limit, other exit or
signal decoder failure. The protocol is private and will only evolve as real
reader requirements justify changes. The color-state fields are private; no public color-management API is added.

The widget offers GIO file, caller-owned stream and immutable bytes loading.
The current request token is the identity of its own `GCancellable`. Replacement,
clear, explicit disposal or detachment from a root cancel pending work. Unmapping
suspends vector refresh and indexed advancement but does not cancel an initial load. A stale request cannot publish pixels or overwrite state. Each
request has a 20-second cooperative deadline, including GIO reads; the decoder
is forcibly stopped and reaped on cancellation or transport failure. The deadline
only cancels the still-current, uncancelled request. A caller cancellation and
deadline preserve the first recorded cause, even while cleanup is pending.
The public load and selection methods use a private C bridge to create GLib
tasks with automatic finish-time cancellation disabled. Each task carries the
originating public async function as its source tag. Finish methods check both
the source widget and the operation tag before consuming a result.
Vala owns the request
processing and explicit classification, including notification reentrancy.
A caller's
custom input stream must honor GIO cancellation. File streams opened by the
library are closed asynchronously; caller streams remain open. Async calls keep
the widget alive through completion, so hosts with an unrooted widget that is no
longer needed should call `clear()` to stop pending work immediately. GTK
state and texture creation occur on the calling GTK main context.

## Isolation and resource policy

The Debian runtime requires `/usr/bin/bwrap` and `/usr/bin/prlimit` and a kernel
that permits the requested namespaces. The private installed worker path is
configured from Meson's prefix and libexec directory. The non-installed
loading test executable compiles the same Vala sources with
`IMAGEVIEW_TEST` defined, enabling its trusted absolute test-worker override.
The production library does not compile that override. Installed-consumer
qualification sets the override to an absent executable to prove it is ignored.
All worker invocations still require the sandbox. GLib 2.82 or later supplies
the documented GSubprocess SIGPIPE behavior for broken worker pipes; Debian 13
provides GLib 2.84.

The launcher clears the environment, requires a user namespace, disables nested
user namespaces, unshares the other supported namespaces including network and
PID, drops capabilities and creates a separate session with parent-death cleanup.
It binds only system library trees, system font directories/configuration, the
resource-limit executable and the selected worker read-only; the root is remounted read-only. No host home, procfs, desktop
socket or image filename is passed into the sandbox. Input and output use pipes;
no unrestricted fallback is permitted. Worker failure returns an error without
content. Priority 12 adds kernel-limit, no-new-privileges, network-interface,
read-only root and hidden desktop-environment assertions to the existing sandbox
integration test. Root mount flags are checked directly using `statvfs()` and
`ST_RDONLY`, in addition to the write probe. These assertions must run in the actual target sandbox; the
native resource test alone is not isolation evidence.

| Limit | Current policy |
| --- | --- |
| Encoded bytes per request | 32 MiB ordinary; 64 MiB recognized RAW only |
| SVGZ inflated content | 32 MiB (unchanged) |
| Image dimension | 8192 pixels per side |
| Pixel count | 16,777,216 ordinary; 33,554,432 RAW and eligible integer stills; 67,108,864 simple RGBA8 SDR JPEG/PNG/QOI |
| Decoded response | At most 76-byte header plus 256 MiB pixels |
| Presentations per collection | 4096 |
| Worker virtual address space | 768 MiB |
| Worker CPU | 5 seconds |
| Worker file size / core dump | 0 bytes |
| Worker descriptors / process limit | 64 / 1 (kernel enforcement applies) |
| Request wall-clock deadline | 20 seconds, cooperative for GIO; forced worker termination |

The absolute encoded ceiling permits an isolated LibRaw recognition attempt for
inputs above the ordinary limit; other content remains rejected. The larger RAW
pixel allowance uses only RGBA16, so it does not expand the host payload bound.
Viewing Priority 2 permits up to 64 Mi-pixels for simple RGBA8 SDR still JPEG,
PNG and QOI; PNG with custom chromaticities or HDR retains the appropriate
smaller limit. Up to 32 Mi-pixels are permitted for other qualified integer
stills: TIFF, WebP, GIF, AVIF, HEIF, JPEG XL, BMP, TGA, JP2/J2K, PSD/PSB stored
composites, PBM/PGM/PAM single-image streams, PCX, XBM, XPM, WBMP, and
single-surface DDS/KTX/KTX2/ASTC. The encoded byte ceiling still prevents
some uncompressed layouts from reaching the decoded ceiling. PPM cannot
exceed the ordinary pixel allowance within the encoded-byte ceiling.
Large JPEG, PNG, WebP, BMP, RGB TIFF, JPEG 2000, RGB PSD/PSB, AVIF,
HEIF and eligible JPEG XL stills with reference ICC v2 or equivalent v4
Little CMS sRGB matrix-shaper encodings retain integer storage. The native reader verifies the required profile color-transform
tags byte for byte against the actual Little CMS sRGB reference before
allocating the larger response. Known v4 minor revisions through 4.4,
informational descriptions, tag ordering and omission of the optional
chromaticity tag do not require float conversion; if that tag is present
it must match. ICC v2.1 through 2.4 require exact color tags from the
serialized Little CMS v2 reference, including its sampled curves; merely
changing the version header does not qualify. Unknown color tags, LUTs,
nonmatching transforms and other profile versions retain the ordinary
conversion policy. AVIF and HEIF do not take the direct ICC path for
conflicting PQ/HLG color metadata or gain maps. JPEG XL compares its
actual decoded data profile, not the original profile. Other profiles,
calibrated color conversion, gain maps,
floating-point HDR and collections retain the ordinary limit. The PCX row
expansion guard permits only the larger of the ordinary row budget and the
actual RGBA8 payload, rather than allowing arbitrary padded rows. JPEG XL animations retain the ordinary limit,
including one-frame animated streams. Each reader checks its own geometry and
representation; the worker independently checks the final response, and the
host independently checks format, presentation count, geometry, storage and
payload size. The 8192 side limit, encoded byte limit, 256 MiB response limit,
worker address-space and CPU limits remain unchanged. No implicit downsampling
is used: metadata and actual-size viewing retain full decoded dimensions.
The HDR
integer fallback allows at most 32 Mi-pixels (256 MiB RGBA16 output); float
fallback retains 16 Mi-pixels. A large
progressive or interlaced image may still exceed the worker resource budget.
The standalone resource test uses controlled fixtures under the same AS/CPU
limits, without pretending to reproduce bubblewrap. Production loads always
use the sandbox. Full-library virtual memory consumption, actual camera files,
aggregate memory across multiple widgets and full sandbox/runtime verification
require target measurements. The worker reads into a fallibly allocated 64 KiB
buffer that grows geometrically only on additional input, up to the existing
64 MiB ceiling. An exact-capacity input does not trigger growth. An oversized
input is rejected after probing one extra byte, and no partial buffer is passed
to a codec. The two admitted preparation pipelines now cover file opening and
stream acquisition, worker lifetime, response allocation, GDK texture
construction and asynchronous SDR fallback. Initial loads, indexed selections
and vector refreshes use the same path. The host reader acquires encoded storage using fallible growth up to
the per-request ceiling, reads directly into bounded slices, uses a one-byte
EOF/limit probe at capacity, and transfers the same allocation into immutable
GBytes. Bulk input allocation failure reports RESOURCE_LIMIT to the caller;
small GLib object and async bookkeeping allocations retain GLib's ordinary
policy. A canceled pipeline retains its slot until cleanup completes;
waiting requests suspend on a disarmed timeout source and resume on capacity
release or cancellation, on the initiating context. Registration rechecks capacity
under the same lock as release. Notifications never reserve a slot; each resumed
request checks cancellation and attempts admission in its owning coroutine.
There is no separate worker service or queue of decoding jobs. The
limit is a process-local transient preparation policy, not an aggregate memory
cap: ready textures, caller-owned buffers, vector/collection source bytes, and
a prepared animation frame waiting for presentation can remain resident.
The decoder releases its input reference when the pipe write completes.
Library-acquired still-image bytes are released before native texture and
SDR fallback preparation. Test-only backing-storage destruction counters
verify ownership rather than inferring release from a null local reference.
Caller-owned streams are never closed; library-opened file streams begin
asynchronous closure as soon as acquisition completes. Fair scheduling and
end-to-end memory measurements remain target qualification requirements.


## Design decisions

| Decision | Rationale / verification |
| --- | --- |
| Direct GTK inheritance | A widget is a genuine GTK subtype; standard allocation and snapshot apply. |
| Narrow public facade | ImageView exposes loading and state while private GIO transport and native decoding remain hidden. |
| Content dispatch | A direct content selection is sufficient for these readers; no plugin hierarchy. |
| Native adapter | The private worker adapts the raster codecs to a bounded pixel response; errors and resources remain within its process. |
| GObject observation | Read-only properties and native notifications, no separate event bus. |
| Vala first | The public API, request lifecycle and GTK snapshot renderer are Vala; the small private GDK color bridge fills the binding gap. |
| No inherited compatibility | Start with this project's requirements; version published interfaces deliberately. |
| No format feature toggles in official builds | Required formats remain release obligations; unsupported representations are explicit. |

## Later milestones and platform qualification

The host owns menus, toolbars, file navigation and application policy. Viewing
interactions, static/animated/vector images and independently viewable pages
or representations belong in the control as qualified. File editing, format
writing, cropping, painting, thumbnail generation, metadata editing, texture
or HDR authoring, and video playback are outside ImageView.

Source dynamic range, presentation path and verified physical output are
separate concepts. SDR stays SDR on HDR displays. HDR must remain high precision
and use native presentation when supported, otherwise a documented color-managed
SDR rendition or tone map. Bit depth or extension alone is not HDR classification.
Scene-linear formats assume reference white at 1.0 where no absolute calibration
exists. Bounded GTK linear RGB strip downloads feed a smooth SDR highlight shoulder
and cached 16-bit sRGB texture. The first pass measures the global visible
peak; the second maps using the same peak for every strip. Each strip uses a
zero-copy GBytes slice of the original decoded source and its GDK color state;
conversion is delegated to GDK, not a replacement color transform. The explicit
linear sample payload is at most 1 MiB per admitted fallback (excluding GDK
padding and internal allocations). At maximum ordinary image size, float HDR
source plus SDR output plus explicit linear scratch is 385 MiB rather than
640 MiB if the former full linear download was independently allocated. This
is an allocation bound, not measured process RSS; original pixels and SDR output
are still retained and GDK can have additional allocations. Two passes trade
additional color-conversion work for bounded scratch. Equal-luminance gamut compression prevents
independent channel clipping of out-of-gamut HDR highlights. SDR sources do not
receive the HDR shoulder. Immutable memory-texture download and tone mapping
run in a GIO task on the existing worker pool, checking the request token before
each strip, before allocating the final output, and between tone-mapping rows. The initiating context commits the
source and cached fallback together only if the request is still current.
On Wayland, read-only preferred surface feedback selects native tagged textures
for explicit PQ, HLG or extended-linear encoding with reported positive target
luminance headroom, not the theoretical transfer-function peak. Unknown or
ICC-only descriptions, X11 and SDR destinations select the fallback. Changes
queue a redraw without re-decoding. GTK remains responsible for rendering and
output negotiation; the feedback is not proof of native scanout. Debian 13 / GTK 4.18 remains the target. Windows 11 WSL has a physical
HDR monitor with Windows HDR enabled; WSLg native HDR output is not established.
Headless and SDR tests cannot prove native HDR scanout. Do not add a Windows
renderer to compensate for unverified compositor behavior.


## Indexed viewing

Priority 11 uses one on-demand indexed request across animation and independent
still collections. PNG frame rectangles reuse the existing PNG reader, then
apply source/over and disposal to one canvas. GIF streams its frames, retaining
only the canvas and bounded restore state. WebP uses its animation decoder;
AVIF and JPEG XL use codec frame APIs. Initial and ordinary indexed JPEG XL
requests retain the selected output and one reusable scratch buffer while
validating and counting all displayed frames. Only an already validated,
retained immutable JPEG XL animation source may use the private count-bearing
indexed request. libjxl skips earlier displayed frame output while resolving
required dependencies, and the worker stops after the selected coalesced
frame. The count is bounded but trusted from initial displayed-frame decoding,
not independently recounted per optimized selection. This does not extend the
ordinary libjxl acceptance boundary to arbitrary trailing bytes. The source and
metadata are published together; replacing or clearing the image discards that
validation. Each selection still uses a new isolated
worker and the same pixel/color/resource checks. TIFF selects a directory,
HEIF selects a top-level item (not auxiliary gain-map items), and icon and
texture readers reuse their existing representation decoders. Netpbm validates
every bounded raster but materializes only the selected image. Unselected packed
PBM and full-range binary samples need only span validation; plain and
restricted-range samples still require token or range validation. For a binary
raster delimiter of CR followed by LF, an exact remaining raster length or a
complete adjacent Netpbm magic at the CR-only raster end identifies LF as
data. Otherwise the existing CRLF preference is retained, including genuinely
ambiguous inter-image gaps. No raster scanning or backtracking is used. Except
for the explicitly bounded automatic AVIF lookahead below, no decoded-frame cache
is introduced. No new codec
library is introduced. A later frame's compressed payload may only be checked
when selected or admitted into that lookahead window. APNG OVER blends straight alpha in linear light. SDR uses the
source transfer (sRGB when untagged, BT.709, linear or declared gamma) and
returns to the original integer precision; ICC-managed samples already use
linear float. Named PQ/HLG is converted using the existing HDR color path to
extended linear BT.2020 before compositing. Source operations retain the
original SDR sample tuples; frozen source-only frame references are unchanged.
Image-wide color properties after IDAT are rejected.

Automatic AVIF playback may request up to eight adjacent frames in one isolated
worker, using the same libavif decoder to avoid replaying dependent samples for
every frame. The window never crosses a wrap, and is limited to four MiB of
opaque sRGB RGBA8 pixels checked before allocation by the worker and host.
All complete indexed responses must validate and the worker must exit
successfully before publishing any of the batch. Only one texture is prepared
at a time; the extra immutable pixel responses are retained by the current
selection owner. Pause, manual selection, unmap, replacement, failure and
disposal discard the window. An ineligible window (including a failed future
frame) selects the current presentation using the ordinary request once,
then disables lookahead for that source. This fallback requires an unsupported
exit before the worker emits any response bytes. Once a range emits data,
an unsupported exit is invalid, including after a complete range.
Malformed transport is not retried. High precision, alpha, ICC, gain maps and larger animations keep ordinary
one-shot decoding. See [AVIF sequence optimization](sequence-optimization-avif.md).

The GTK widget uses one timer and one cancellable selection. It keeps the last
ready texture until the current request succeeds, preserves view transforms,
and suspends advancement on unmap. Only a successfully displayed wrap spends
a repetition; canceling a pending wrap does not. Priority 12 uses the existing
one-shot timer to begin preparation up to 100 ms before the next display
deadline. One decoded next presentation may wait for that deadline; cancellation
wakes its wait on the originating context. Late decoding extends the current
frame rather than dropping frames or shortening the next delay. The terminal
frame retains its full display delay. APNG identifies the latest independent
full-canvas SOURCE restart (excluding an intermediate restore-previous frame),
checks all container controls and CRCs, and decompresses only the needed canvas
history. Irrelevant compressed payloads are checked when selected or needed,
not on every request. This is image animation, not a realtime multimedia player.
The per-request resource budgets apply. Timed HEIF tracks are outside the pinned libheif item
API; no additional movie decoding stack is introduced.
