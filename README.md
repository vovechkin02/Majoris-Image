# Majoris-Image

**Product version:** 0.1.39 · **Installed API/ABI:** 4 (library version 4.2.0)  
**Platform:** Debian 13 (Trixie) / Majoris OS · **License:** GPL-3.0-or-later  
**Status:** Production qualification candidate; the Codex-tested 0.1.34 baseline (103 Meson regressions, 123 source-policy tests and 45 benchmarks) must be requalified after these changes.

Version 0.1.39 separates candidate application integration from publication, validates live library identities, and rechecks the raw matched performance evidence at final target qualification. See [consumer integration](docs/consumer-integration.md) and [target qualification](docs/target-qualification.md). Version 0.1.38 optimizes mutable snapshot transfer, native raster ownership and canvas dirty-tile scheduling, and expands matched performance qualification. See [performance and fidelity closure](docs/performance-fidelity.md). Version 0.1.37 improves selected-frame color and metadata fidelity. See [automatic fidelity](docs/automatic-fidelity.md). Version 0.1.36 preserves native APNG rational delays and provides source-aware ordinary parameter discovery using the actual conversion planner. See [conversion correctness](docs/conversion-correctness.md). Version 0.1.35 removes native JPEG XL tone authoring, configurable output luminance, and OpenEXR named-plane and generated resolution-level authoring. See [physical authoring retirement](docs/authoring-retirement.md). Version 0.1.34 adds independent candidate qualification and installed public metadata, PNG compression and introspection checks. Version 0.1.33 retains the 0.1.32 typed conversion parameters and adds bounded canvas scheduling improvements, avoids unused editable metadata staging, and extends optional worker memory diagnostics. See [performance and fidelity closure](docs/performance-fidelity.md) and [standard conversion options](docs/standard-conversion-options.md).

Majoris-Image is a reusable GTK4 image component with a headless GLib/GObject
core. It is intended for Photos, Files, Paintbrush, and other consumers that
need correct image display, conversion, rectangular crop, desktop thumbnails,
and mutable pixel access. The library is not an editor.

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

- GTK4 image viewing, pan, zoom, fit, basic orientation and native animation
  or page navigation; compatible SDR/HDR presentation and SDR fallback.
- Original-resolution rectangular crop selection, exact pixel extraction and typed export.
- Typed selected-image export directly from `ImageView.export_image()`, with
  view rotation and mirroring but independent of display presentation.
- Typed, fidelity-first conversion of selected stills and compatible complete
  documents. Source HDR is retained unless SDR conversion is explicitly requested.
- Color-managed SDR PNG thumbnails for all supported readers, through the
  direct library API and the registered desktop thumbnailer. Files and desktop
  consumers can reuse exact or larger standard desktop cache entries through `get_desktop()`
  or continue using their normal thumbnail infrastructure. The executable does not
  populate a duplicate private cache.
- Immutable canonical float32 linear-sRGB pixels, six mutable packed storage formats,
  validated region operations, dirty notifications, byte-budgeted large raster import
  and file-backed export, and sandboxed image processing. Color provenance
  is retained across decoded, editable and derived pixel buffers.
- GTK4 ImageCanvas with original-pixel input, mutable raster presentation, pixel-aligned
  zoom, transparency, optional grid, scale-aware bounded textures, and incremental visible-region updates.
- Shared automatic SDR tone-mapping kernel for previews, thumbnails, exports
  and wide-gamut GTK presentation; no display-dependent export decisions.
  HDR-to-SDR export maps in sRGB, Display P3, Rec.2020, Adobe RGB, ProPhoto
  RGB, or a validated compatible matrix ICC gamut according to the negotiated
  destination profile. Compatible LUT-based SDR output uses the actual ICC
  transform after luminance placement without preliminary sRGB clipping.
  See [conversion fidelity](docs/conversion-fidelity.md).

**Scope boundary:** No drawing tools, layers, undo stack, filters, creative
adjustments, mastering, vector/RAW authoring, media playback or animation
construction in the new API. Mutable pixel storage and the GTK `ImageCanvas`
are implemented; the host application owns every drawing operation.
ABI 4 removes the public low-level encoder and geometry recipe interfaces,
manual HLG and external ICC authoring, and arbitrary-angle straightening.
Use `ConversionOptions` and `ImageConverter`, `ImageCrop`, and `ImageView.export_image()`.
Ordinary codec choices are documented in [standard conversion options](docs/standard-conversion-options.md).
Private codec test contracts still exercise existing native layouts; their
presence does not constitute an installed consumer API. See [scope](docs/product-scope.md).

## Supported image formats

Use `ImageKit.FormatRegistry` for typed discovery. `output_formats()` lists
all 34 defined output identities. `installed_outputs()` returns installed
SDR, HDR, direct HDR, gain-map, animation and collection capability flags.
`installed_inputs()` returns reader capabilities by MIME type, including
input-only RAW and vector sources. These are installed capabilities, not a
guarantee that a particular image can be converted without information loss.
`infer_output()` resolves destination aliases without accessing the file.
The low-level JSON catalogs remain available. Desktop
thumbnail registration uses the same validated reader capability records.


The full release retains the 34 existing export identifiers and all existing
readers, including historical and texture formats. The table summarizes ordinary
viewing and conversion; specialist storage-layout selectors are private codec operations. See the [format contract](docs/format-scope.md) for the complete
inventory, color, animation and collection support, and limitations.

| Format family | Read | Write / conversion | Image sequences |
| --- | --- | --- | --- |
| JPEG / Ultra HDR | Yes | JPEG, HDR gain map | Still |
| PNG / APNG | Yes | SDR, PQ, HLG, PNG gain map (still) | APNG |
| TIFF | Yes | SDR, linear, PQ, HLG | Pages |
| WebP / GIF | Yes | SDR | Timed |
| JPEG 2000 (JP2 / J2K) | Yes | Compatible integer samples | Still |
| JPEG XL | Yes | SDR, linear, PQ, HLG, gain map | Timed |
| HEIF / HEIC / AVIF | Yes | SDR, PQ, HLG, gain map | Timed, independent items |
| OpenEXR | Yes | Floating-point HDR | Multipart |
| Radiance HDR / PFM | Yes | Linear HDR | Still |
| BMP / QOI / TGA | Yes | Compatible SDR | Still |
| ICO / ICNS | Yes | Compatible icons | Collections |
| DDS / KTX / KTX2 / ASTC | Yes | Compatible texture output, including supported HDR profiles | DDS/KTX/KTX2 collections |
| PBM / PGM / PPM / PNM / PAM / Farbfeld | Yes | Compatible integer samples | Still |
| PCX / XBM / XPM / WBMP | Yes | Compatible SDR or monochrome | Still |
| PSD / PSB | Visible composite | Flattened composite | Still |
| SVG / SVGZ | Rasterization | Raster destinations only | Still |
| Camera RAW | Camera-dependent LibRaw development | Developed raster destinations | Still |

RAW families include DNG, CRW, CR2, CR3, NEF, NRW, ARW, SR2, RAF, RW2,
ORF, PEF, SRW and MRW. Decoder support is camera- and file-dependent.
The format catalog is not a guarantee of every possible variant. The standard
release requires the declared codec stack; diagnostic reduced builds are not
production releases. `FormatRegistry.installed_inputs()` and
`FormatRegistry.installed_outputs()` expose available capabilities;
`DecoderRegistry.inspect()` probes individual sources.

Native HDR and wide-gamut texture submission depend on GTK and compositor
capabilities; physical display accuracy requires target qualification.
Original-resolution export is independent of monitor tone mapping. Compatible
SDR sequences can negotiate Rec.2020 staging; compatible TIFF page exports
retain independent source profiles. Selected collection items retain metadata
independently where supported. Generic Glycin ICC fallback
without verified decoded color state is rejected for strict fidelity export.
See [HDR presentation](docs/hdr-presentation.md), [metadata preservation](docs/metadata-preservation.md)
and [the detailed API](docs/api-2.md).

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
Glycin 1 (required by default), libavif >= 1.1, libjxl >= 0.11 and libheif >= 1.23.7 with the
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

The full build requires Glycin, the native codec inventory, gain maps, and image
sequences by default. Reduced diagnostic configurations are not full releases. `meson install` may require suitable permissions for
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

Debian uses epoch `1:0.1.39` so upgrades from the reference 2.0.1 package remain
monotonic. The source product version is `0.1.39`. The packages include `libmajoris-image4`, `libmajoris-image-gtk4-4`,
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
Set the authorized contact before qualification, since changing it changes the
source fingerprint. The source and package procedure is described in
[release readiness](docs/RELEASE.md).

## Quick start

These are Vala snippets for asynchronous consumer methods. Use `ImageKit`
for both Core and GTK Vala types. All I/O and conversion methods propagate
errors and accept `GLib.Cancellable`; GTK controls belong to the GTK main context.

### View an image

```vala
var view = new ImageKit.ImageView ();
yield view.load_file (source_file, null, cancellable);
view.fit_to_view ();
```

Use `load_stream()`, `load_bytes()` or `load_document()` for other inputs.
The stream is read from its current position and remains caller-owned. A newer
load supersedes older staging, decoding and presentation requests. For native
animation, use `frame_count`, `seek_frame()`, `set_playback()` and the typed
`playback_loop_mode`; for collections, use `page_count` and `set_page()`.
Invalid or canceled page selection retains the prior image if the new page
has not been committed. `widget_to_image()` and `image_to_widget()` map pixel
edges through the same zoom, pan and orientation geometry as rendering.
ImageView contains no application toolbar or file dialogs. HDR submission
status remains distinct from verified physical HDR scanout.

### Convert or save an image

```vala
var source = new ImageKit.ImageSource (source_file);
var options = new ImageKit.ConversionOptions (ImageKit.ImageFormat.JPEG_XL);
var converter = new ImageKit.ImageConverter ();
yield converter.convert (source, destination_file, options, cancellable);

// Explicitly permit HDR-to-SDR mapping for an SDR output.
var sdr = new ImageKit.ConversionOptions (ImageKit.ImageFormat.PNG);
sdr.dynamic_range = ImageKit.DynamicRangePolicy.SDR;
yield converter.convert (source, sdr_destination_file, sdr, cancellable);
```

Use `convert_document()` for the selected frame/page, or
`convert_complete_document()` for a compatible entire sequence/collection.
`convert_source(source, destination, options, ConversionScope.COMPLETE)` probes
and converts a complete source without requiring an existing document.
`plan(document, options, scope)` returns the negotiated format, range, sample
depth and image count without publishing. It is not an installed-codec or
pixel-fidelity guarantee. `convert_pixels()` saves canonical immutable pixels. Exact snapshots of an imported
mutable raster retain its compatible source metadata; caller-created pixels do not.
The same retention policy applies to `convert_mutable()` and
`convert_mutable_region()`. Set `MetadataPolicy.REMOVE` to omit descriptive tags
without removing required color signaling. See [editable metadata](docs/editable-metadata.md).

For explicit SDR color conversion, set `color_space` to a supported standard
space such as `ConversionColorSpace.SRGB` or `DISPLAY_P3`. The default `SOURCE`
negotiates a compatible source-aware profile; it does not promise identical ICC
bytes. `CompressionPolicy.LOSSY` requests an ordinary quality-controlled lossy
mode; `LOSSLESS` requests encoder losslessness, not reversible color conversion.
`ConversionOptions.for_destination()` resolves supported filename aliases;
Ultra HDR JPEG can be selected explicitly. Unsupported fidelity requirements
fail before publication rather than silently discarding HDR or alpha.

### Crop an image

```vala
var crop = new ImageKit.ImageCropView ();
yield crop.image_view.load_file (source_file, null, cancellable);
crop.set_guide (ImageKit.CropGuide.THIRDS);
crop.set_region (ImageKit.PixelRegion (0, 0, 64, 64));
var selection = crop.capture_crop ();
var options = new ImageKit.ConversionOptions (ImageKit.ImageFormat.PNG);
yield selection.export_to (destination_file, options, cancellable);
```

The example requires an image at least 64 pixels in both dimensions. The
rectangle uses EXIF-oriented original-image pixel edges; capture includes the
view's quarter-turn and mirror orientation, not zoom, pan, or display HDR
fallback. The captured selection retains the original frame or page. Use
`selection.render_pixels()` for exact canonical pixels, or
`selection.render_preview(edge)` for a bounded preview. Exact materialization
is limited to 16,384 pixels per edge and 16,777,216 total pixels; larger
selections can use bounded `render_region()`, `MutablePixelBuffer.from_crop()`
or direct export, subject to codec and worker limits.
Headless consumers can construct `ImageCrop(document, region)` or use
`ImageConverter.convert_crop()` without creating a GTK widget. The crop widget no longer exposes straightening, auto-trim or media-edit methods.

### Manipulate pixels and export

```vala
var buffer = new ImageKit.MutablePixelBuffer (640, 480,
    ImageKit.PixelFormat.RGBA8, ImageKit.ImageDynamicRange.SDR);
var red = ImageKit.PixelColor (1.0f, 0.0f, 0.0f, 1.0f);
buffer.fill_region (ImageKit.PixelRegion (20, 20, 100, 60), red);
var options = new ImageKit.ConversionOptions (ImageKit.ImageFormat.PNG);
yield new ImageKit.ImageConverter ().convert_mutable (buffer,
    destination_file, options, cancellable);
```

`MutablePixelBuffer` supports RGB8, RGBA8, RGB16, RGBA16, RGBA16F and
RGBA32F. Integer RGB uses sRGB transfer encoding; floating-point RGB and
`PixelColor` use linear sRGB. Alpha is straight and linear. HDR requires
floating-point storage and an explicit HDR range; no tone mapping happens
in mutable storage. `read_region()` returns immutable packed bytes;
`write_region()` commits a validated rectangular replacement, with optional
row padding. `write_region_if_current()` rejects stale staged writes.
`snapshot_region()` produces canonical pixels for a dirty tile without copying
the whole raster. `changed` reports committed rectangles. All mutable access
is single-owner/context; direct writes and snapshots are synchronous. Import
original pixels with `yield MutablePixelBuffer.from_document(document, format)`
or `from_crop()`. Packed storage is bounded to 256 MiB and the existing staged
worker geometry; immutable snapshots retain their independent 16.78 MP limit.
`convert_mutable()` and `convert_mutable_region()` stage canonical strips in a
private file and reject edits during staging. See [large raster limits](docs/large-raster.md). Native raster import now decodes once per selection and packs bounded strips; the standard-only conversion scope is recorded in [codec options](docs/standard-conversion-options.md).
Large synchronous copies must not block GTK's main loop. See [mutable pixel API](docs/api-0.1.md#mutable-pixel-storage-priority-7).

### Display a mutable image canvas

```vala
var canvas = new ImageKit.ImageCanvas ();
canvas.buffer = buffer;
canvas.show_pixel_grid = true;
canvas.pointer_input.connect ((phase, x, y, inside, pressure, modifiers, tool) => {
    if (inside && phase == ImageKit.CanvasPointerPhase.BEGIN) {
        // The host decides which operation to apply to these original-pixel coordinates.
    }
});
```

The canvas subscribes to `MutablePixelBuffer.changed`; writes automatically
invalidate intersecting visible textures. It supports fit, physical actual size,
explicit zoom, pan, pixel hit testing, alpha visualization, keyboard and
middle-button navigation, and primary mouse/touch/stylus contact. GTK/GDK device
tool and pressure information is delivered when available. Fitted views use reduced textures with a 64 MiB retained-payload budget; `presentation_sample_step` reports the selected sampling resolution. Original coordinates and full-resolution exports are independent of that choice. Canvas display
policy does not change original pixels or export. Use `ImageConverter.convert_mutable()` to save, as in the preceding example,
or `convert_mutable_region()` to save a rectangle without a full float snapshot.
The `majoris-image-canvas-example` build target demonstrates host-controlled pixel
replacement. See the [canvas API](docs/api-0.1.md#imagecanvas-priority-8) for input, lifetime,
resource and rendering contracts.

### Generate desktop thumbnails

```vala
var generator = new ImageKit.ThumbnailGenerator ();
var png = yield generator.get_desktop (
    new ImageKit.ImageSource (source_file), ImageKit.ThumbnailSize.LARGE,
    cancellable);
```

`png` is immutable `GLib.Bytes`. `get_desktop()` reuses or publishes a validated
standard thumbnail. On an exact-tier miss it tries the nearest valid larger
entry, reusing already-fitting PNGs or reducing larger ones in the sandbox.
`lookup_desktop()` only looks up an existing valid exact-tier entry
and returns null on a cache miss. `generate_desktop()` remains uncached for hosts
that own cache publication. For an arbitrary-size private application preview,
call `generate(source, edge)`. See [desktop cache integration](docs/desktop-cache.md)
for freshness, concurrency and permission contracts.
The registered command `majoris-image-thumbnailer INPUT OUTPUT EDGE` produces
an uncached PNG at the caller-provided output path. `ImageView` is used for
full-size, potentially HDR previews rather than the SDR thumbnail cache.

## Public API reference

| Type | Responsibility |
| --- | --- |
| `ImageSource`, `DecoderRegistry`, `ImageDocument` | Open, inspect and navigate existing images |
| `ImageView` | GTK viewing and presentation |
| `ImageCanvas`, `CanvasPointerPhase` | Interactive mutable-raster presentation and typed pointer contact |
| `ImageCropView`, `ImageCrop`, `PixelRegion`, `CropRotation`, `CropGuide` | Original-pixel rectangular crop capture, preview, extraction and export |
| `ImageConverter`, `ConversionOptions`, `ConversionPlan` | Typed still, crop, pixel and whole-document conversion |
| `ImageFormat`, `DynamicRangePolicy`, `AlphaPolicy`, `MetadataPolicy`, `CompressionPolicy`, `SampleDepth`, `ConversionColorSpace`, `ConversionScope`, `ImageDynamicRange` | Closed sets of options |
| `PixelBuffer` | Immutable float32 RGBA linear-sRGB samples |
| `MutablePixelBuffer`, `PixelFormat`, `PixelColor` | Typed pixel storage, access, mutation and independent snapshots |
| `ThumbnailGenerator`, `ThumbnailSize` | Bounded PNG thumbnails and desktop size presets |
| `PlaybackLoopMode`, `FitMode`, `PresentationPolicy`, `PresentationStatus` | Typed GTK behavior and presentation |

Vala namespace `ImageKit`; C prefix `image_kit_`; pkg-config and VAPI names
`majoris-image-1`, `majoris-image-gtk4-1`; headers `majoris-image.h` and
`majoris-image-gtk4.h`. GI namespaces are `ImageKit-4.0` and `ImageKitGtk-4.0`.
The development package installs headers, VAPI and GIR; runtime packages install
SONAME 4 libraries and generated typelibs when introspection is enabled.
See [0.1 API](docs/api-0.1.md) for new code and the
[scope-reduction guide](docs/abi4-scope.md) for removed interfaces and rebuild requirements.

## Architecture and source layout

The Vala worker decodes operation identities once at the command boundary. The
Vala desktop MIME registration shares the validated decoder catalog and the
Glycin loader discovery implementation with Core, retaining reproducible baseline
and installed plugin modes. The native Glycin functions remain thin ABI adapters.
Project-owned native storage uses GLib allocation; the two remaining production
libc releases belong to external POSIX and libjxl allocators. Native code remains
for codec bindings, bounded binary parsers, pixel kernels, and security-sensitive
Linux file operations. See the [native ownership and migration record](docs/native-boundaries.md) for contracts and qualification status.

| Path | Responsibility |
| --- | --- |
| `src/core/` | Headless sources, documents, pixel model, typed conversion, thumbnailing |
| `src/gtk/` | Image presentation, crop and canvas interaction, viewport and animation |
| `src/worker/` | Isolated decoding, encoding and pixel processing |
| `src/thumbnail/` | Desktop thumbnailer and MIME registration |
| `native/`, `vapi/` | Native codec integration and Vala bindings |
| `tests/`, `examples/` | Verification and representative consumers |
| `docs/`, `debian/` | Current contracts, historical evidence, and package definitions |

Core has no GTK dependency. New orchestration uses Vala; necessary handwritten
C must follow GLib conventions. The native codec implementations are retained
from the reference until measured, equivalent replacements are qualified.
See [architecture](docs/architecture.md) and [shared build boundaries](docs/build-boundaries.md).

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
  [the API guide](docs/api-0.1.md); see actual API and tests before relying on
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
For source and Debian package qualification, follow [docs/RELEASE.md](docs/RELEASE.md).
The `--candidate` package runner checks the complete locally executable software
profile with two installation cycles, without requiring licensed external fixtures
or an authorized publication identity. Candidate evidence cannot qualify publication.
The final publication checker verifies the exact tested source TAR and ZIP, five package
archives, both installation-cycle logs, mandatory test log, fresh benchmark log and target evidence. It does not publish artifacts.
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
this revision. Installed checks now exercise the typed Core API, all four shared
desktop thumbnail cache sizes, cross-process larger-tier reuse and invalidation,
the 24 MP mutable-raster round trip, and ImageCanvas at normal and HiDPI scales.
The release benchmark suite records three isolated samples of each of nine raster
phases, including application-process peak RSS, and four desktop cache phases,
including sandbox start counts. These measurements are not matched-performance
acceptance. Actual Paintbrush and stylus tests are required for
target qualification, alongside Photos, Files and Media. Formal release still requires an authorized Debian maintainer
contact and any applicable target-platform qualification.

## Documentation and contribution

- [0.1 API and scope](docs/api-0.1.md)
- [Product scope and migration](docs/product-scope.md)
- [Format contract](docs/format-scope.md)
- [Consumer integration](docs/consumer-integration.md)
- [Architecture and GoF design record](docs/architecture.md)
- [Tests and qualification](docs/TESTING.md)
- [Engineering standards v1.8](docs/engineering-standards-v1.8.md)
- [Contributing guidelines](CONTRIBUTING.md)
- [Engineering cleanup and remaining qualification](docs/engineering-cleanup.md)
- [Historical verification reports](docs/verification/README.md)

Follow the Vala `var` policy, GLib conventions, declaration-level documentation,
American English and the responsibility-based GoF policy. Do not expand the
new API to cover specialist authoring or add duplicative codec pipelines.

## License

**GPL-3.0-or-later**; see [LICENSE](LICENSE) and
[Debian copyright](debian/copyright). Code adapted from Majoris Photos retains
its recorded author and licensing history. Generated regression image fixtures
identified in [tests/fixtures/README.md](tests/fixtures/README.md) are
CC0-1.0. Consumers should assess GPL distribution obligations for their
particular combination and distribution model.

For the current physical scope-reduction work and remaining limitations, see [Authoring retirement](docs/authoring-retirement.md).
