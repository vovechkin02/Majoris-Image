# Majoris Image

**Version:** 2.0.1 · **Public API/ABI:** 2 · **Worker protocol:** 1  
**Platform:** Debian 13 (Trixie) / Majoris OS · **License:** GPL-3.0-or-later

Majoris Image is an embeddable, sandboxed image-processing framework for
applications such as Majoris Photos and Files. **ImageKit** is its headless
GObject Core for probing, decoding, rendering, exporting and thumbnails;
**ImageKitGtk** supplies a reusable GTK4 image viewer (`ImageKitView`) and
non-destructive crop surface (`ImageKitCropView`).
Applications do not need to implement their own image decode pipelines.
ImageKit is a fidelity-first image control, not a photographic editor. Its
pixel operations are limited to presentation, format conversion and basic
geometry. Creative adjustments and filters are not supported. See the
[product scope](docs/product-scope.md) for the compatibility policy. See the
[release readiness guide](docs/RELEASE.md) for the current software,
package, physical-display and consumer qualification requirements. The
[historical verification index](docs/verification/README.md) retains earlier
implementation reports without treating them as current release evidence.

## Contents

- [Features](#features)
- [Supported image formats](#supported-image-formats)
- [Requirements and dependencies](#requirements-and-dependencies)
- [Building and installing](#building-and-installing)
- [Quick start](#quick-start)
- [Public API reference](#public-api-reference)
- [Architecture and source layout](#architecture-and-source-layout)
- [Security, resources and compatibility](#security-resources-and-compatibility)
- [Testing and release qualification](#testing-and-release-qualification)
- [Documentation and contribution](#documentation-and-contribution)
- [License](#license)

## Features

- Still images, multipage documents, animated images and supported RAW
  cameras, with capability negotiation per input file.
- High-depth and float RGBA processing; HDR input, ICC/CICP interpretation
  where supported, and color-managed SDR tone mapping.
- Source-precision checks that reconcile independent animation and color
  probe metadata before accepting Glycin fallback output.
- Region rendering, zoom, pan, rotation, flipping, progressive viewport
  tiles and a bounded cache in the optional GTK4 viewer.
- Built-in image thumbnailing and a freedesktop desktop thumbnailer.
- Non-destructive render recipes and image export, including optional Ultra
  HDR gain maps and **lossless JPEG quarter-turn export** in 2.0.1.
- Read-only isolated workers using Bubblewrap, bounded input/output and
  cancellation; compatible headless operation.

**Important:** The supported release requires its declared codec inventory. Decoder availability depends on the installed codec libraries,
Glycin loaders, and optional build features. An advertised format family does
not guarantee that every file variant or animation track can be decoded.

## Supported image formats

The following matrix summarizes the format families recorded in the worker
codec catalog and [the detailed API/format matrix](docs/api-2.md#hdr-and-format-coverage).
The standard still-image profile requires the read and write codecs in the
baseline rows below. A missing required codec is an installation or qualification
failure, not a supported reduced-feature configuration. Format-specific limits
(e.g. one-bit PBM, 256-pixel ICO, or unavailable HDR representations) remain.
Gain-map JPEG/HEIF/AVIF and direct PQ/HLG still output are required in the
standard HDR profile. Timed-sequence output remains a separate scope.
Inspect individual files for actual capabilities.

| Format / family | Decode | Animation / pages | Encoding and notes |
| --- | --- | --- | --- |
| JPEG | Native libvips | Still | JPEG; required gain-map JPEG; lossless 90° turns under strict constraints |
| PNG / APNG | Native PNG and composited APNG; Glycin for unsupported SDR profiles | Still and animation | PNG/APNG; 8/16-bit SDR and 16-bit Rec.2020 PQ/HLG HDR |
| GIF / WebP | libvips, optional Glycin | GIF and WebP animation | GIF/WebP still and timed output |
| TIFF | libvips; HDR ICC CICP | Multipage; regions | Still/multipage SDR, linear HDR and 16-bit PQ/HLG; explicit SDR gray, planar and tiled stills |
| JPEG 2000 (JP2 / J2K) | Native libvips | Still | 8/16-bit baseline; explicit reversible 8/10/12/16-bit RGB/gray layouts and boxed alpha |
| JPEG XL (JXL) | libvips / libjxl | Timed integer animation | Still SDR, linear HDR and 16-bit PQ/HLG; bounded gain maps with a compatible libjxl; SDR/PQ/HLG animation |
| HEIF / HEIC / AVIF | libvips, libheif and sequence codecs | Collections and timed tracks | Still SDR/HDR/gain maps; AVIF/HEIF animation SDR and direct PQ/HLG |
| OpenEXR | Native OpenEXR | Multipart; regions | OpenEXR floating-point HDR |
| SVG / SVGZ | librsvg | Rasterized still, scalable | No SVG encoder contract |
| Camera RAW | LibRaw (camera-dependent) | Embedded preview or development | Export developed pixels through supported encoders |
| Radiance HDR / RGBE | Native libvips | Still | Linear HDR output, shared-exponent precision |
| PNM/PBM/PGM/PPM | Native libvips family | Still | PBM 1-bit; PGM/PPM 8/16-bit; PNM writes PPM |
| PFM | Native libvips family | Still | Linear 32-bit float HDR |
| BMP / ICO / QOI / TGA / DDS | Required ImageMagick 7 raster adapter | Still; ICO image selection | 8-bit SDR; DDS BC1–BC5 and advanced still profiles below; explicit metadata removal |
| PAM / Farbfeld | MagickWand PAM; mapped native Farbfeld | Farbfeld regions | PAM 8/16-bit; Farbfeld scanline RGBA16 |
| PCX / XBM / XPM / WBMP | Required MagickWand raster adapter | Still | PCX 8-bit RGB; XBM/WBMP 1-bit; XPM palette |
| PSD / PSB | Required MagickWand raster adapter | Flattened composite | 8/16-bit RGB/RGBA SDR; no editable-layer authoring |
| ICNS | Native icon directory | Selected PNG, JP2 or legacy icon | Single standard-size icon output, including 48×48 legacy RGB/mask |
| KTX / KTX2 / ASTC | Native texture containers and required astcenc | Still 2D texture | KTX/KTX2 RGBA8, BC1–BC5 and advanced still profiles below; raw ASTC LDR 4x4 |
| Other recognized raster inputs | Installed decoders | Per-file | Outside the required read/write baseline |

- **RAW family examples:** DNG, CR2/CR3/CRW, NEF/NRW, ARW/SR2, RAF, RW2,
  ORF, PEF, SRW and MRW; decoding is contingent on camera support.
- **Color/HDR:** Source precision, actual color management, region support
  and gain maps are input-specific. `ImageCapabilities` and `ImageProbe`
  describe what was established for the file.
- **HDR output:** A floating-point texture does not prove HDR scanout. On
  GTK 4.18+ with Wayland color management enabled, the view can submit
  Rec.2100 PQ, compatible extended-linear and HLG textures. SDR wide-gamut
  content can use Display P3 or linear BT.2020. Unsupported HDR output uses
  SDR tone mapping, directly into a compatible wide-gamut SDR preference
  when available. Physical HDR scanout remains unverified.
  See [HDR presentation](docs/hdr-presentation.md).
- **Runtime discovery:** `DecoderRegistry.installed_codecs()` exposes a JSON
  catalog, `inspect()` probes a particular source, and
  `thumbnail_mime_types()` lists configured thumbnail families.
  `EncoderRegistry.installed_encoders()` returns the actual still-export catalog,
  including separate SDR/HDR availability and supported codec controls. Low-level
  saver discovery alone does not imply public export support.
- **Cross-format export:** `EncoderRegistry.encode()` uses original-resolution
  pixels with any compatible installed export encoder. Native sources retain
  the original worker route; eligible Glycin-only sources are decoded without
  preview scaling and passed to the sandboxed encoder through bounded linear
  RGBA transport. Export-only MIF2 storage converts one row at a time and
  supports up to 67,108,863 pixels, 16,384 pixels per dimension, and 1 GiB
  of staged data. Preview limits are unchanged. Supported descriptive
  metadata is copied and verified separately for SDR JPEG, PNG, TIFF, and
  WebP; unsupported retention requests fail rather than silently dropping
  tags. Glycin 1 cannot attest ICC-converted samples; detected embedded ICC
  inputs are rejected on this fallback export path, and unknown source color
  requires an explicit output profile. See [fallback export](docs/api-2.md#full-resolution-cross-format-export).
  `EncoderRegistry.encode_document()` exports the selected full-resolution
  page or composited animation frame as a still, subject to decoder support.
  Native APNG handles independent and partial frames, including 16-bit PQ/HLG; unsupported SDR profiles and metadata-dependent inputs retain the Glycin route.
- **Animation and sequence export:** `EncoderRegistry.encode_animation()` writes
  a consecutive, fully composited frame range as GIF, WebP, APNG, AVIF, HEIF or JPEG XL.
  APNG, AVIF, HEIF and JPEG XL support high-precision and direct PQ/HLG output. Timing may be
  preserved, rounded to the target timebase, or replaced with a constant delay;
  loop count is independently configurable. `encode_multipage()` creates an
  untimed TIFF, ICO/ICNS, HEIF/AVIF item collection, multipart OpenEXR, or
  DDS/KTX/KTX2 texture array. Collection modes have explicit dimension,
  precision, color and staging policies; see [image collections](docs/image-collections.md).
  The catalog exposes separate animation and multipage availability. APNG and
  TIFF support up to 1,024 images with bounded scanline encoding; GIF, WebP
  and AVIF retain the 128-frame assembly limit. Native indexed export avoids
  redundant previews, and Glycin-routed APNG container export reuses a private
  forward decoder. `sequence_progress` reports staging and publication.
  `encode_sequence()` extracts consecutive frames/pages to caller-provided still
  destinations; `encode_indexed_sequence()` extracts distinct indices in caller order.
  See [sequence export](docs/api-2.md#animation-and-sequence-export) for limits,
  color and metadata policies, and cancellation semantics.
- **Frame and page selection:** The reusable GTK `ImageFrameSelector` provides
  playback speed and repeat controls, independently browsable reusable thumbnail
  slots, resumable elapsed-time indexing, draggable range endpoints, and
  immutable consecutive or nonconsecutive still selections. The host supplies
  export settings and destinations.
- **Direct HDR output:** PNG, JPEG XL, TIFF, HEIF/HEIC and AVIF support
  Rec.2020 PQ and HLG still-image paths with explicit representation, reference
  white, output peak cap and gamut policies. PNG and HEIF/AVIF support explicit mastering
  display and content-light metadata (mDCV/cLLI); HEIF-family output verifies
  the requested item properties before publication. JPEG XL supports lossless
  coding of quantized HDR samples; TIFF and PNG store quantized samples losslessly.
  The fourth-cycle HDR update extends PQ/HLG and gamut policies to TIFF pages
  and timed direct-HDR exports. Gain-map JPEG, HEIF and AVIF remain available;
  JPEG XL has a bounded ISO 21496-1 gain-map authoring/reconstruction path when
  libjxl exposes the bundle API, including bounded compressed gain-map boxes,
  supported HDR-base renditions, structured alternate RGB color spaces and
  bounded compressed alternate RGB matrix ICC profiles. Authoring exposes
  six fixed profiles: SDR-base, PQ HDR-base and Rec.2020 HLG HDR-base,
  each with a monochrome or RGB gain map. PQ/RGB additions require protocol
  14; HLG-base additions require protocol 15 and a separate capability.
  HLG authoring uses a 1000-nit reference display and rejects unrepresentable
  samples. The original `gain-map` default is unchanged. RGB maps use an independent
  channel shoulder for the SDR rendition rather than the original shared
  hue-preserving shoulder.
  The full build requires the bundle API. Direct PQ/HLG APNG supports explicitly
  authored global static HDR metadata and opt-in source mastering retention.
  Direct HDR HEIF/AVIF collections accept caller-supplied static metadata per item
  and exact mastering retention from native HDR APNG frames or selected HEIF/AVIF
  items; stale source content-light measurements are never copied automatically.
  PNG/JPEG XL accept validated matrix ICC colorants with explicit HDR CICP,
  bounded colorimetric ICC.1 LUTs and standard-PCS ICC.2 matrix/CLUT profiles.
  PNG gain maps use the bounded Android/Skia carrier described below. Explicit HLG
  source-display settings are available in recipe version 4; native qualification
  is required for the new JPEG XL, TIFF and HLG paths.
  See [HDR export representations](docs/api-2.md#hdr-export-representations).
- **Export policies:** `ExportOptions.dynamic_range` selects source-range
  preservation, SDR, HDR, or the legacy `hdr` switch. `bit_depth=0` chooses
  the highest supported depth (codec-defined for gain maps). `alpha_mode`
  can preserve alpha, composite in linear light against a chosen sRGB
  background, discard alpha, or retain legacy codec behavior. The catalog
  describes sample types, profile choices and continuous-alpha support.
  See [export policies](docs/api-2.md#dynamic-range-precision-and-transparency).

The source-metadata profile adds exact RGB ICC-byte verification for native
SDR `profile="source"` output, explicit TIFF page-local metadata retention,
and direct HDR still mastering-display retention between PNG and HEIF/AVIF. Native privacy-filtered
still exports reuse the bounded metadata allowlist. Unverified Glycin ICC
output remains rejected rather than relabeled. See
[metadata preservation](docs/metadata-preservation.md) for format contracts,
limitations and worker protocols 11 and 13.

## Image and media ownership

ImageKit owns still rasters, vector rasterization, developed RAW images,
multipage image containers, image-native animation (GIF, APNG, WebP and timed
image sequences), image transformations and image encoding. A separate media
library owns audiovisual tracks, video containers and video-backed frame
extraction. Android/Samsung Motion Photos and Apple Live Photo image/video
pairs require application-level coordination: ImageKit handles the primary
still; Media handles embedded or paired video. `MotionPhoto.discover()` locates
recognized embedded byte ranges, including linked Extended XMP and validated
HEIF/AVIF `mpvd` directories. `MotionPhoto.read_still_identifier()` reads Apple's
still-side ContentIdentifier, `pair_live_photo()` compares it with Media's verified
video identifier, `pair()` accepts explicitly matched companions, and
`stage_video()` creates a private `MediaClip`. `MediaFrame`
exchanges decoded, color-managed still samples with ImageKit rendering and export.
`MediaFrameSource` stages larger canonical rows into private file-backed storage
(up to 1 GiB, including 8K UHD input) without increasing `PixelBuffer` limits.
No video decoder or playback dependency is added. See [format scope](docs/format-scope.md)
and [image/media interoperability](docs/media-interoperability.md).

## Requirements and dependencies

**Build target:** Debian 13, Meson **1.4 or later**, Vala, a C/C++ toolchain,
GLib/GIO, Gee, JSON-GLib and the dependencies declared in
[`debian/control`](debian/control) and [`meson.build`](meson.build).
Typical codec dependencies include libvips, OpenEXR, libjxl, LibRaw, libheif, astcenc 5.2,
libturbojpeg >= 3.1.2, libktx 4.4.2 (4.x API), libpng, libtiff, libxml2, OpenSSL libcrypto, zlib, libzstd, OpenJPEG 2.5+, gexiv2, librsvg and ImageMagick 7 MagickWand;
exact requirements are defined by Meson and the Debian build profile.
The specialist-codec continuation requires the multi-precision TurboJPEG 3.1.2
API and KTX-Software 4.4.2 with Basis encoding/transcoding and Zstandard enabled.
These are mandatory, not optional fallbacks. Where Debian 13 does not provide
these versions, provision the versioned development and runtime packages in the
Majoris build repository. `libktx-dev` is the Majoris development-package naming
contract for the upstream KTX-Software library; use a matching runtime package
and normal Debian shared-library dependency generation. Do not substitute an
older TurboJPEG or a transcoder-only libktx build. See the
[verification report](docs/verification/verification-post-codex-priority2-specialist-codecs.md).
The full build requires libuhdr >= 2.0.2 with HEIF/AVIF container support
(`UHDR_ENABLE_HEIF=ON` upstream), in addition to the native HEVC/AV1 plugins.
Glycin 1, libavif >= 1.1, libjxl >= 0.11 and libheif >= 1.23.7 with the
image-sequence API are required by their respective full profiles. Use current
Debian 13 security updates for libheif. See [animation codec scope](docs/animation-codecs.md).

**Runtime requirements:** Bubblewrap **0.10.0+**, `prlimit` (util-linux) and
the matching installed Majoris Image worker. GTK4 is needed only when
building or using `ImageKitGtk`; the headless Core does not depend on GTK.

The authoritative package dependency list is [`debian/control`](debian/control).
The Debian worker now requires both HEIF/AVIF decoder plugins and the x265/aomenc
encoder plugins. Glycin loaders are required by the Core package. The normal
catalog and cross-format integration tests fail on missing baseline still codecs.
The normal package requires all gain-map containers and direct HDR codecs.
The native and catalog tests check actual availability and fail on missing
required paths. Reduced developer builds are not release-qualified.

## Building and installing

### Full build (Core, worker, GTK viewer and examples)

```sh
meson setup build
meson compile -C build
meson test -C build --print-errorlogs
```

For installation into a chosen prefix:

```sh
meson setup build --prefix=/usr/local
meson compile -C build
meson install -C build
```

The commands use the project's feature defaults; Meson reports which optional
libraries were detected. `meson install` may require suitable permissions for
the chosen prefix. Build on a Linux filesystem when packaging for Debian.

### Headless Core

```sh
meson setup build-headless -Dgtk=false
meson compile -C build-headless
```

### Build options

| Option | Meaning |
| --- | --- |
| `-Dgtk=false` | Omit GTK viewer and examples |
| `-Dglycin=enabled\|disabled\|auto` | Require, omit or auto-detect Glycin fallback / APNG composition |
| `-Dsequence=enabled\|disabled\|auto` | Required AVIF/HEIF image sequences by default; reduced diagnostics may disable them |
| `-Dultrahdr=enabled\|disabled\|auto` | Required by default; reduced development profiles only may disable or auto-detect gain maps |
| `-Dintrospection=enabled\|disabled\|auto` | GI typelib generation |
| `-Dtests=true\|false` | Build verification targets |
| `-Dextended_tests=true` | Register longer lifecycle and scale checks |
| `-Dwayland_tests=true` | Register checks requiring a Wayland compositor |
| `-Draw_fixtures=/absolute/path` | External licensed camera RAW samples |
| `-Dworker_profiling=true` | Worker phase diagnostics |
| `-Dlibfuzzer=true` | Optional Clang libFuzzer harness |

### Debian packages

```sh
dpkg-buildpackage -us -uc -b
```

The packages include `libmajoris-image2`, `libmajoris-image-gtk4-2`,
`libmajoris-image-dev`, `majoris-image-worker` and
`majoris-image-thumbnailer`. The full profile needs a Majoris-provided or compatible Debian 13 backport
of libuhdr >= 2.0.2, built with HEIF/AVIF support; the Debian package index
lists that version in testing/unstable, not stock Trixie. Build/install the
backport development and runtime packages from a trusted repository before
building ImageKit. Do not mix unstable binary packages into Trixie.
See [HDR dependencies](docs/hdr-build.md). The normal package now enables
all gain-map codecs without a build-profile opt-in. The explicit
`pkg.majoris-image.nogainmap` profile exists only for stock-Debian diagnostic
CI and must not be shipped as a full Majoris release. The existing
`pkg.majoris-image.nosequence` profile is likewise reduced.

**Publication blocker:** The release owner must replace
`packages@majoris.invalid` with a monitored, authorized maintainer address
in `debian/control` and the current changelog entry before publishing.
The source release and package install/upgrade procedure are described in
[the test and release guide](docs/TESTING.md).

## Quick start

For ordinary Save As operations, use `EncoderRegistry.encode_document(document,
destination)` or `CropEdit.export_still(destination)`. Destination-based
fidelity defaults preserve HDR, precision, color and alpha where representable.
`ExportOptions.for_destination()` allows explicit SDR conversion, compositing
and other compatible settings. See [the public API](docs/api-2.md).

### Open an image from Vala (headless)

```vala
using GLib;
using ImageKit;

async ImageDocument open_image (File file, Cancellable? cancellable = null) throws Error {
    var registry = new DecoderRegistry ();
    var source = new ImageSource (file);
    return yield registry.open (source, null, cancellable);
}
```

Compile applications using the installed `majoris-image-1` Vala package and
`pkg-config` metadata. For input without a filename, use
`yield ImageSource.from_stream (...)` or `yield ImageSource.from_bytes (...)`.

### Convert or save an image

```vala
var encoder = new ImageKit.EncoderRegistry ();
var document = yield new ImageKit.DecoderRegistry ().open (
    new ImageKit.ImageSource (source_file));
// Save the selected still using the destination extension, preserving fidelity.
yield encoder.encode_document (document, destination);
// Alternatively, keep all animation frames or collection pages.
yield encoder.encode_complete_document (document, sequence_destination);
```

The destination extension is resolved against the existing encoder catalog.
Missing or unsupported extensions fail unless explicit export settings supply a
format. To intentionally convert HDR to SDR, create
`ExportOptions.for_destination(destination, true)`. To composite transparency,
call `settings.set_composite_background(red, green, blue)` with encoded sRGB
components in the range 0–1. Explicit `ExportOptions` retain their previous
behavior. No default conversion silently flattens a whole animation or drops HDR.

### Embed the GTK4 viewer

Register the type before loading a GtkBuilder XML definition:

```vala
ImageKit.ImageView.register_type ();
```

```xml
<object class="ImageKitView" id="viewer">
  <property name="fit-mode">contain</property>
  <property name="scroll-zoom-mode">control</property>
  <property name="allow-zoom">true</property>
  <property name="allow-pan">true</property>
</object>
```

Load through `yield view.load_file (file)` on the GTK main context. Files-like
scroll containers should use `ScrollZoomMode.CONTROL`; Photos-like viewing
can use the `ALWAYS` default. Use `set_document()` or `set_texture()` when
content has already been prepared. Use `yield view.export_still(destination)`
to save the presented frame or page with its rotation and mirroring, not the
screen texture. For cropping, capture the original-image selection and call
`yield edit.export_still(destination)` on the returned `CropEdit`.

**Uninstalled demo:** The worker is resolved from Meson's configured libexec
directory when installed. For an in-tree run, supply its absolute path:

```sh
MAJORIS_IMAGE_WORKER="$PWD/build/src/worker/majoris-image-worker" \
  build/examples/majoris-image-demo
```

Consult [`examples/`](examples/) and [the complete widget guide](docs/api-2.md)
for C, GtkBuilder, GI and Vala integration details, gestures and accessibility.

## Public API reference

The **Vala namespace is `ImageKit`**, the public C symbol prefix is
`image_kit_`, the Core GI namespace is `ImageKit-2.0`, and GTK introspection
uses `ImageKitGtk-2.0`. Public GObject types are exported through the
versioned development package; **do not use worker/internal classes** as an
application API. This is a human-oriented index of the current declared
public methods. For parameter and error contracts, consult
[the API 2 guide](docs/api-2.md) and installed generated headers, VAPI and GIR.

### Core: sources, decoding and documents

| Public type | Public operations | Role |
| --- | --- | --- |
| `ImageSource` | `ImageSource(File)`, `from_stream(InputStream, Cancellable?)`, `from_bytes(Bytes, Cancellable?)` | Own or stage image input (stream limit: 1 GiB) |
| `DecoderRegistry` | `register_backend(DecoderBackend)`, `installed_codecs(Cancellable?)`, `thumbnail_mime_types(Cancellable?)`, `inspect(ImageSource, Cancellable?)`, `open(ImageSource, DecodeOptions?, Cancellable?)`, `render(ImageSource, RenderOptions, int edge, ...)` | Select a decoder and inspect, open or directly render a source |
| `DecoderBackend` | `id`, `executable`, `capabilities`, `mime_types`, `accepts(string mime, Bytes signature)` | Extensible registered-worker selection contract (Strategy) |
| `ImageDocument` | `open_page(int, Cancellable?)`, `open_frame(int, Cancellable?)`, `render_preview(bool tone_map, Cancellable?)`, `render_region(int x, int y, int width, int height, int edge, ...)` | Image/page/frame navigation and float pixel processing |
| `ImageProbe` | Public properties, including dimensions, depth, `mime`, `loader`, `capabilities` and metadata flags | Result of `inspect()`; supports per-input capability negotiation |
| `PixelBuffer` | `PixelBuffer(int width, int height, Bytes bytes)`; `width`, `height`, `stride`, `bytes` | Linear-sRGB, straight-alpha float32 RGBA storage |
| `ImageMetadata` | `json` | Structured image metadata |
| `MotionPhoto` | `discover()`, `read_still_identifier()`, `pair_live_photo()`, `pair()`, `verify_sources()`, `stage_video()` | Source-stamped still and encoded companion relationship |
| `MediaClip` | `file`, `length` | Lifetime-owned private companion file for Media |
| `MediaFrame` | `MediaFrame(PixelBuffer, bool hdr, int64 timestamp_us, int64 duration_us)` | Canonical decoded still with source timing and dynamic range |
| `MediaFrameSource` | `from_stream(InputStream, int width, int height, bool hdr, ...)` | File-backed canonical frame, bounded to 1 GiB including header |
| `DecoderRegistry` | `render_media_frame()`, `render_media_source()` | Process a decoded still or render a bounded file-backed preview |

`ImageDocument` additionally exposes `preview`, `metadata`, frame and page
counts, RAW status, decoder identity, HDR/color-management diagnostics and
capabilities. `PixelBuffer` has **16 bytes per pixel** (four 32-bit floats),
so its tightly packed stride is `width × 16`.

### Core: options, export, thumbnails and preloading

| Public type | Public operations | Role |
| --- | --- | --- |
| `DecodeOptions` | `copy()`; page, preview, RAW, region and required-capability properties | Request decoder behavior |
| `RenderOptions` | `validate()`, `serialize()`, `deserialize(string)`, `copy()` | Non-destructive image recipe and transformations |
| `ExportOptions` | `for_conversion(format)`, `for_destination(File, bool convert_to_sdr=false)`, `set_composite_background(red, green, blue)`, `validate()`; format, dimensions, bit depth, dynamic range, alpha mode, background RGB, quality, profile, metadata and lossless properties | Export policy |
| `EncoderRegistry` | `installed_encoders(Cancellable?)`, `encode(ImageSource, File destination, ExportOptions?, RenderOptions?, Cancellable?)`, `encode_document(ImageDocument, File, ExportOptions?, RenderOptions?, Cancellable?)` | Discover installed export capabilities, validate and publish a still output |
| `EncoderRegistry` | `encode_complete_document(ImageDocument, File, ExportOptions?, Cancellable?)` | Preserve an entire still, animation or multipage collection; never silently flatten |
| `EncoderRegistry` | `encode_animation(ImageDocument, File, int first_frame, int frame_count, ExportOptions?, RenderOptions?, Cancellable?)`, `encode_sequence(ImageDocument, int first_index, File[], ExportOptions, RenderOptions?, Cancellable?)` | Timed GIF/WebP/APNG/AVIF/HEIF/JPEG XL conversion and consecutive still extraction |
| `EncoderRegistry` | `encode_multipage(ImageDocument, File, int first_index, int page_count, ExportOptions?, RenderOptions?, Cancellable?)` | Assemble independent image collections |
| `EncoderRegistry` | `sequence_progress(File, int completed, int total, string phase)` | Track range staging and successful publication |
| `EncoderRegistry` | `encode_media_frame()`, `encode_media_source()` | Export an in-memory or file-backed decoded media frame using the still-image pipeline |
| `ThumbnailService` | `generate(ImageSource, int edge, Cancellable?)`, `generate_page(ImageSource, int edge, int page, Cancellable?)` | Cached PNG thumbnails, maximum edge 1024 |
| `PreloadManager` | Constructors (default or `with_registry`), `open(ImageSource, DecodeOptions?, Cancellable?)`, `preload(ImageSource[], DecodeOptions?)`, `clear()` | Bounded adjacent-image previews |

The public `ImageCapabilities` flags include `STILL`, `ANIMATION`,
`MULTI_IMAGE`, `HIGH_DEPTH`, `HDR`, `REGION`, `THUMBNAIL`,
`EMBEDDED_PREVIEW`, `METADATA`, `ENCODE`, `VECTOR`, `GAIN_MAP` and
`COLOR_MANAGED`. `RawState` describes RAW preview/development states.

**Lossless JPEG:** `ExportOptions.format = "jpeg"` and `lossless = true`
request a TurboJPEG coefficient-domain quarter-turn. Only compatible
`RenderOptions.turns` transformations are accepted; incompatible options,
untransformable edge blocks and metadata changes are rejected rather than
silently using a lossy fallback. See
[2.0.1 lossless-JPEG verification](docs/verification/verification-files-lossless-jpeg.md).

### GTK: image viewer, crop surface, and frame selector

| Public type | Public operations | Role |
| --- | --- | --- |
| `ImageView` | `register_type()`, `load_file()`, `load_source()`, `set_document()`, `set_texture()`, `clear()` | Create and update the reusable image widget |
| `ImageView` | `set_page()`, `play()`, `pause()`, `step_frame()`, `seek_frame()` | Pages and animations |
| `ImageView` | `zoom_to()`, `zoom_in()`, `zoom_out()`, `fit_to_view()`, `actual_size()`, `pan_by()` | Viewport and scale |
| `ImageView` | `rotate_clockwise()`, `rotate_counterclockwise()`, `flip_horizontal()`, `flip_vertical()`, `reset_view()` | Non-destructive view transforms |
| `ImageView` | `export_still()` | Save the displayed frame/page with view orientation from original pixels |
| `ImageView` | `transformed` signal | Notifies hosts of transform changes |
| `ImageCropView` | `register_type()`, `image_view`, `get_crop()`, `set_crop()` | Reusable pixel-accurate crop surface |
| `ImageCropView` | `constrain_ratio()`, `constrain_original_ratio()`, `reset_crop()` | Aspect-ratio constraints and reset |
| `ImageCropView` | `set_straightening()`, `set_auto_trim()`, `get_output_size()` | Live rotation and safe, ratio-preserving output trimming |
| `ImageCropView` | `set_guide_mode()`, `show_guides`, `touch_navigation` | Composition guides and touch crop/navigation modes |
| `ImageCropView` | `capture_edit()`, `create_recipe()`, `cancel_edit()` | Non-destructive selected-document capture and recipe creation |
| `CropEdit` | `document`, `create_recipe()`, `render_preview()`, `export_still()` | Retained frame/page and exact-recipe preview/export |
| `ImageDocument` | `render_edit()` | Original-source bounded edit preview |
| `ImageCropView` | `load_media_frame()`, `load_media_source()`, `cancel_media_load()`, `capture_media_edit()` | Crop a validated media frame in original pixel coordinates |
| `MediaEdit` | `create_recipe()`, `render_preview()`, `export_still()` | Retained original media transport and recipe |
| `ImageCropView` | `crop_changed`, `apply_requested`, `cancel_requested` | Host workflow and change notifications |
| `ImageFrameSelector` | `register_type()`, `image_view`, `selected_document` | Frame/page selector with bounded filmstrip |
| `ImageFrameSelector` | `select_index()`, `cancel_selection()`, `request_save()` | Async navigation and captured save requests |
| `ImageFrameSelector` | `prepare_timeline()`, `extend_timeline()`, `seek_timestamp()`, `indexed_frame_count`, `indexed_duration_us` | Resumable decoder-timed elapsed navigation |
| `ImageFrameSelector` | `browse_index()`, `thumbnail_index` | Independently browse bounded thumbnail slots |
| `ImageFrameSelector` | `set_index_selected()`, `clear_indices()`, `capture_indices()`, `request_indices_save()` | Independent still selection in inclusion order |
| `IndexedSelection` | `get_index()`, `count`, `export_stills()` | Immutable independent still selection |
| `EncoderRegistry` | `encode_indexed_sequence()` | Export independent stills in explicit order |
| `ImageFrameSelector` | `set_range()`, `capture_range()`, `request_range_save()` | Inclusive range selection and export requests |
| `ImageFrameSelector` | `save_requested(ImageDocument)`, `range_save_requested(SequenceSelection)` | Host-owned still and range workflows |
| `SequenceSelection` | `document`, `first_index`, `count`, `animated` | Immutable range snapshot |
| `ImageView` | `configure_playback()`, `playback_rate`, `playback_loop` | Preview-only speed and repeat preferences |

Key properties include `state`, `document`, `selected_document`, dimensions, current page/frame,
`metadata`, `decoder`, `warning`, `error_message`, `hdr_source`,
`presentation_policy`, `presentation_status`, `presentation_diagnostic`,
`animated`, `playing`, `fit_mode`, `scroll_zoom_mode`, `zoom`,
`accessible_description`, `allow_zoom`, `allow_pan`, `nearest_neighbor`,
`minimum_zoom` and `maximum_zoom`.

For animations, `ImageView.document` remains the initial document;
`ImageView.selected_document` follows the frame actually presented. Save the
captured selection through `EncoderRegistry.encode_document()`, or call
`ImageView.export_still()` while the intended frame is displayed. Neither
operation saves the initial animation document in place of that selection. See [the API guide](docs/api-2.md#frame-and-page-selection-surface)
for the reusable selector, cancellation, and save integration.

Relevant enum types are `ViewState`, `FitMode`, `ScrollZoomMode`,
`PresentationPolicy` and `PresentationStatus`. The public type names and enum
values remain stable despite declaration-file reorganizations.

**Compatibility:** Core and GTK use SONAME 2. ABI 1 consumers need their
original matching worker/package set or a coordinated upgrade. Worker
requests retain existing wire keys, including legacy British-spelled
identifiers where already standardized. Legacy requests use version 1;
explicit export policies use version 2 and selected-image exports use
version 3. Timed animation assembly uses version 4, explicit HDR policies use
version 5, version-3 crop recipes use version 6, and extended sequence assembly uses version 7; extended HDR policies use version 8. Older workers fail closed
instead of ignoring these settings. Install Core and worker together.

## Performance and animation

Glycin-routed APNG playback uses an optional document-owned forward cursor
when available; rewinds, concurrent requests and source changes use a safe
independent decode. Worker admissions use a stable priority queue while retaining
the four-job cap and interactive reservation. See
[`docs/architecture.md`](docs/architecture.md) and the
[performance closure report](docs/verification/verification-performance-closure-v1.8.md)
for design constraints and validation requirements.

## Architecture and source layout

| Directory | Purpose |
| --- | --- |
| `src/core/` | Headless image model and shared policy |
| `src/core/decoding/` | Decoder selection, probing and Glycin conversion |
| `src/core/execution/` | Worker IPC, scheduling and validated outputs |
| `src/core/export/` | Encoding and secure native/remote publication |
| `src/core/interop/` | Motion-photo descriptors and decoded frame exchange |
| `src/core/thumbnail/` | Thumbnail generation and validation |
| `src/gtk/` | GTK view, presentation, tile cache and animations |
| `src/worker/` | Sandboxed worker operations |
| `native/` | Native codec and pixel/color bridge |
| `src/thumbnail/` | Desktop thumbnailer executable |
| `tests/` | Isolated unit, integration, security, benchmarks and release qualification |
| `docs/verification/` | Historical verification evidence |

See [architecture and GoF design decisions](docs/architecture.md). The
architecture uses Strategy for registered worker selection, Facade for
consumer operations, GObject Observer signals and component composition. It
does not introduce additional GoF object hierarchies where they would add no
substitutability or lifecycle benefit.

## Security, resources and compatibility

- Source files and remote inputs are treated as untrusted. Decoding runs in
  short-lived, Bubblewrap-isolated workers with bounded execution and output.
- Images are decoded into linear-sRGB float32 RGBA; the GTK widget retains
  references to documents and textures until replaced, cleared or destroyed.
- Worker output uses validated descriptor-based bounded reads; native exports
  protect source/destination identity. Remote publication uses a complete,
  validated encoded buffer for compatibility with GIO backends.
- Per-instance tile caches, preloads, jobs and thumbnails have documented
  resource budgets. Multiple viewers have separate widget state.
- Cancellation, source freshness and error domains are described in
  [the API guide](docs/api-2.md); see actual API and tests before relying on
  a backend-specific guarantee such as remote rollback.

## Testing and release qualification

```sh
meson test -C build --print-errorlogs
python3 tests/release/qualify.py build --variant full
```

Additional profiles include headless Core, optional codecs disabled, and
release/installed-consumer checks. Real RAW fixtures use `-Draw_fixtures`.
For independent installed-consumer verification, see
[`tests/release/installed_consumers.py`](tests/release/installed_consumers.py).
For a full source and Debian package qualification, follow [docs/RELEASE.md](docs/RELEASE.md).
Follow [docs/TESTING.md](docs/TESTING.md) for supported commands and suite
registration, including sanitizer, GTK/Wayland and benchmark requirements.

For a matched Debian 13 qualification of the previous and current revisions,
use `python3 tests/release/qualify_matched.py --baseline-archive OLD.zip
--source . --workdir /tmp/majoris-image-matched-RUN --output /tmp/majoris-image-report.json`.
The workflow builds both Glycin profiles and rejects missing baseline evidence;
optional `--raw-fixtures /absolute/path` verifies the nine licensed camera
inputs, and `--require-gpu` requires measured GPU memory on the actual Majoris
desktop. See the [platform qualification guide](docs/TESTING.md#matched-debian-and-physical-gpu-qualification-v18).

**Do not interpret included historical verification reports as passing tests
for a newly reorganized source archive.** Build, ABI baseline comparison,
GIR/VAPI checks and installed-consumer verification must be repeated against
this revision. Formal release still requires an authorized Debian maintainer
contact and any applicable target-platform qualification.

## Documentation and contribution

- [Detailed public API and format capabilities](docs/api-2.md)
- [Architecture and GoF design record](docs/architecture.md)
- [Tests, fixtures, benchmarks and release procedures](docs/TESTING.md)
- [Historical verification reports](docs/verification/README.md)
- [Majoris engineering standards v1.8](docs/engineering-standards-v1.8.md)
- [Contributing guidelines](CONTRIBUTING.md)

Contribute according to the shared standards. Follow the Vala `var` inference
policy, keep public ABI and protocol stable, avoid stylistic rewrites of
unrelated code, and verify any source moves in all Meson targets.

### Performance qualification for Glycin/APNG and GTK lifecycles

The optional Glycin path has deterministic 10-, 50-, and 100-frame APNG
workloads plus a larger 512 × 384 partially updated, composited animation.
Every APNG frame contributes its geometry, timing and pixels to one output
fingerprint. The performance suite also measures cancellation-heavy scheduler
queues and **eight simultaneously loaded ImageView instances**, in both a
small-preview workload and a high-resolution tiled-TIFF workload, followed by
normal reference-release and host-memory quiescence. The lifecycle benchmark
also checks that weak references to all eight viewer objects clear after
normal release; stable process RSS is not accepted as proof of finalization.
A completed build or a successful benchmark command is not a performance pass: the qualification
gate requires independently collected results from a matched earlier source.

First prepare the previous source with the **identical benchmark harness**
(without modifying its production code), then capture its baseline:

```sh
python3 tests/release/prepare_baseline.py \
  --archive /path/to/Majoris-Image\(20261119-051853\).zip \
  --candidate . --destination /tmp/majoris-image-reference \
  --report /tmp/majoris-reference-setup.json
python3 tests/release/qualify_performance.py \
  --source /tmp/majoris-image-reference \
  --workdir /tmp/majoris-image-reference-build \
  --record-baseline /tmp/majoris-image-baseline.json \
  --output /tmp/majoris-image-reference-status.json
```

Run the candidate against that baseline on the **same machine and toolchain**:

```sh
python3 tests/release/qualify_performance.py \
  --source . --workdir /tmp/majoris-image-candidate-build \
  --baseline /tmp/majoris-image-baseline.json \
  --output /tmp/majoris-image-candidate-status.json
```

Baseline capture records `baseline_recorded`, **not** `passed`. A missing,
unmatched or noisy baseline cannot pass. The default gate allows no more than
15% median timing/live-RSS regression, 20% measurement-variability fraction,
64 MiB additional settled viewer RSS and 128 MiB additional live viewer RSS.
For memory, the median, p95 and maximum must *each* satisfy the appropriate
budget. The gate measures Linux `VmHWM` separately from sampled live RSS in
both preview and tiled-viewer workloads, so temporary decoding peaks cannot
be hidden between samples. Peak RSS uses the live-memory growth budgets.
The gate recomputes reported timing **and** memory statistics from independent
samples and rejects unstable samples or inconsistent summaries as inconclusive;
all limits are explicit in the comparison report. The gate rejects missing tiled-viewer
results, missing APNG frame fingerprints, mismatched units and changed
collector/fixture methodology. Host RSS is not physical GPU memory.
The gate also records separate APNG color-probe/source-stamp costs, output
fingerprints and scheduler queue/cancellation/drain timing. It never silently
changes ICC validation or source freshness to improve benchmark scores.

See [the raw-timing and process-VmHWM qualification correction](docs/verification/verification-performance-evidence-v1.8.md),
[the memory high-water and viewer-finalization hardening](docs/verification/verification-memory-high-water-v1.8.md),
[the previous qualification gate corrections](docs/verification/verification-performance-gates-v1.8.md),
[the next-pass qualification contract](docs/verification/verification-performance-next-pass-v1.8.md)
and the [earlier qualification implementation](docs/verification/verification-performance-qualification-v1.8.md).
Host RSS under Xvfb does not measure physical GPU memory.
For extended investigation of elevated post-release tiled-viewer RSS, use
`tests/benchmarks/diagnose_viewer_memory.py` with a compiled GTK benchmark and
`--cycles 20 --viewers 8 --mode tiled --xvfb`, or enable
`--diagnose-viewer-memory` with the matched qualification command. This writes
per-cycle `/proc/self/status`, `/proc/self/smaps_rollup`, texture-node counts,
and weak-viewer lifetime evidence without changing the production renderer.
High RSS is not automatically evidence of a leak; `VmHWM` anomalies are
reported explicitly and cannot qualify the matched peak-RSS gate. The GPU
profiler has bounded output, timeout and subprocess-group cleanup safeguards.
See [the extended memory investigation](docs/TESTING.md#extended-tiled-viewer-memory-investigation).

For hardware-supported NVIDIA GPU-memory measurements in an actual desktop
session, use `tests/benchmarks/measure_gpu_memory.py` with the compiled
`benchmark-viewer-lifecycle` executable and the generated `large.tiff` fixture.
The profiler now passes its `--mode tiled` setting to the benchmark by default.
Unsupported drivers and unavailable
per-process counters are reported as `not_measured`, not as passing results.

## License

**GPL-3.0-or-later**; see [LICENSE](LICENSE) and
[Debian copyright](debian/copyright). Code adapted from Majoris Photos retains
its recorded author and licensing history. Generated regression image fixtures
identified in [tests/fixtures/README.md](tests/fixtures/README.md) are
CC0-1.0. Consumers should assess GPL distribution obligations for their
particular combination and distribution model.
