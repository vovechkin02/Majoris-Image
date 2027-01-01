# Majoris Image

Majoris Image is a clean-slate GTK4 image-viewing library. `Majoris.Image.ImageView`
provides bounded asynchronous input, mandatory isolated decoding and interactive
GTK rendering for supported still, animated and multi-image formats. The fixture corpus covers
the full requested format inventory.

## Project metadata

| Item | Value |
| --- | --- |
| Product version | 0.1.39 |
| Milestone | Priority 14 — complete format and hardware qualification |
| Platform baseline | Debian 13 (Trixie), GTK 4.18, GLib 2.82 |
| Development environment | Debian under Windows 11 WSL; Windows HDR enabled |
| Public namespace | `Majoris.Image` (provisional 0.x API) |
| Shared library | `libmajoris-image.so.0` (ABI major 0) |
| License | Pending project-owner selection; see [LICENSE](LICENSE) |
| Status | Sequence Optimization Priority 2 passed native Debian 13 release compilation, all 29 mandatory tests, the foundation and strict gates, Debian packaging, installed-only qualification and the machine-isolated installed API autopkgtest. GIF mapped playback reached 41.3 ms on WSLg Wayland and 41.4 ms on Xvfb, with JPEG XL retaining its Priority 1 cadence. See [GIF optimization](docs/sequence-optimization-priority2.md), [JPEG XL optimization](docs/sequence-optimization-priority1.md) and [qualification](docs/qualification.md). The [automatic playback measurement correction](docs/sequence-measurement-priority1.md) passed native Debian 13 qualification. The event-driven probe measured patterned APNG at about 40.6 ms on WSLg Wayland and Xvfb with the existing decoder and renderer. [Playback tail reporting](docs/sequence-measurement-priority2.md) passed native Debian 13 qualification and reassessment of the retained Wayland and Xvfb reports. AVIF late-frame medians were about 66 ms on both displays. [AVIF bounded lookahead](docs/sequence-optimization-avif.md) passed native Debian 13 release, strict and installed package qualification. Late-frame medians reached about 40 ms on Wayland and Xvfb. Cold range starts still dominate the late-frame p95. Linear HDR Parser Correctness Priority 1 passed native Debian 13, strict fixture, Debian packaging and installed qualification. The restored zero-white-x bypass was detected by the new RGBE regression. Netpbm collection selection now validates every raster and materializes only the selected image. Netpbm delimiter correctness passed native Debian 13, strict fixture, Debian package and installed qualification. Matched worker measurements found no material regression against the preceding Netpbm optimization. Netpbm Collection Performance Evidence Priority 2 passed native Debian 13, strict and installed qualification. All measured collection selections improved in median elapsed and CPU time, and the native single-image controls showed no material regression. BMP fixed-byte decoding passed native Debian 13 release, strict and installed package qualification. Median BGRX elapsed time fell 37–39% in the matched native runs. XPM2 CRLF raster correctness passed native Debian 13 release, strict and installed package qualification. The native differential audit corrected 12 valid inputs and preserved the remaining 46 focused responses. PCX raw scanline access passed native Debian 13 release, strict and installed package qualification. Matched native measurements confirmed the raw scanline improvement and preserved exact output. PSD/PSB opaque RGB8 Priority 1 passed native Debian 13 release, strict and installed package qualification. Median opaque RGB8 elapsed time fell 51–61%, and native merged-alpha CPU time fell 6.7–7.3% against the original baseline. The [roadmap](docs/roadmap.md) reflects the latest native qualification and candidate status. GLib Priority 2 passed all 31 mandatory tests in release and NDEBUG on Xvfb and Wayland, and passed strict and installed Debian qualification. Event-driven admission improved queued file and stream completion. Physical HDR scanout remains unverified. |

## Contents

- [Features](#features)
- [Supported formats](#supported-formats)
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

The source includes 100 encoded fixture cases covering all 37 format
families at a baseline level, 116 selection pixel oracles, and three ICC-to-sRGB
reference payloads. Twelve real-camera release files are SHA-256 pinned for
explicit acquisition but are not bundled. Three licensed PngSuite cases with
independent Go pixel oracles are bundled. HEVC, HDR KTX2, JXL animation and
additional ASTC generation require the full development toolchain. These are test inputs, not readers.

The widget provides asynchronous file, stream and byte loading, cancellation,
read-only state and source metadata, clearing, and centered aspect-fit rendering.
Priority 10 adds fit and actual-size viewing, bounded magnification, pointer-anchored
wheel/pinch zoom (smooth scroll normalized by GTK unit), clamped panning, focused
keyboard shortcuts and view-only
quarter-turn rotation and horizontal/vertical presentation flipping. Host applications own all toolbar/menu controls. Raster
textures remain immutable; SVG/SVGZ refresh their raster at bounded device sampling
density through the same sandbox, keeping intrinsic dimensions and the last good
presentation until a current refresh succeeds.
The private worker decodes JPEG, PNG, TIFF, WebP, GIF, BMP, QOI and
TGA, retaining 16-bit integer samples where implemented. Source orientation,
transparency and ordinary SDR transfer interpretation are handled within the
bounded pipeline. Priority 5 adds high-precision HDR PNG/TIFF, Ultra HDR JPEG,
AVIF, HEIF, JPEG XL, OpenEXR, Radiance RGBE and PFM. The existing transport
retains integer and float precision plus qualified RGB color-state identifiers.
Priority 6 adds Little CMS profile conversion, AVIF gain-map reconstruction,
source luminance hints, calibrated BMP/TIFF color, TGA correction tables and a cached SDR fallback.
Recognized legacy Apple HEIF gain maps use the documented headroom and auxiliary
image reconstruction, with bounded metadata and geometry validation.
AVIF and native ISO HEIF share one floating-point full-headroom reconstruction
path using native codec samples and Little CMS. Named and qualified custom
matrix-shaper RGB axes, CICP-qualified RGB CLUT profiles and explicitly encoded
HDR ICC sources are handled consistently. Ordinary HDR ICC sources use the
same profile resolution and linear BT.2020 output without gain metadata.
HEIF retains native gain samples through 16 bits, transparency and qualified
base or matching paired geometry. A bounded alternate color-property lookup
supplies information unavailable through the libheif item API. Undefined
profile axes, ambiguous independent crops and transformations on the derived
tone-map item itself are rejected. HEIF uses the native ISO or legacy Apple
path; libultrahdr remains the Ultra HDR JPEG decoder. Read-only Wayland surface
feedback selects tagged HDR for explicit PQ, HLG or extended-linear preferences
with reported positive target luminance headroom. Unknown or SDR destinations
use a cached SDR texture prepared asynchronously through GIO. This is not proof of physical HDR scanout. See
[qualification and remaining limitations](docs/qualification.md). Priority 7 adds PBM, PGM, PPM, PAM, PCX, XBM, XPM, WBMP and Farbfeld
readers without new runtime dependencies. Priority 8 adds DDS, KTX, KTX2, ASTC, ICO
and ICNS base-level or largest-resolution viewing. DDS/KTX luminance and packed
color layouts share the surface reader; KTX1 linear ASTC infers HDR from blocks
and KTX2 rejects contradictory storage descriptors, datatype reference bounds and
missing sRGB transfer declarations. The native texture tests exercise complex
block codecs and Basis transcoding. Priority 9 adds
standalone JP2/J2K, stored PSD/PSB composites, SVG/SVGZ and LibRaw camera
sensor development. Marked merged RGB/gray Photoshop composites follow the
conventional white-matte removal policy; producer-specific straight-alpha
composites with indistinguishable metadata are not independently supported.
Vector documents render at their bounded intrinsic viewport, including mixed
absolute and relative dimensions at 96 DPI;
Priority 10 rerasterizes them at the current bounded viewing density.
No external SVG resources are resolved; embedded resources and system fonts
are available. RAW uses a fixed 16-bit SDR development policy and the existing
resource limits. Priority 12 allows recognized RAW inputs through 64 MiB and
32 Mi-pixels without increasing the 256 MiB decoded-payload cap. Synthetic
24 and 30.72 megapixel DNGs pass the measured native resource tests; larger
files and actual camera models remain subject to qualification. Viewing Priority 2
allows simple 8-bit SDR JPEG, PNG and QOI images up to 64 Mi-pixels and
other eligible integer stills up to 32 Mi-pixels at full resolution, including
PSD/PSB composites, JPEG 2000, legacy rasters and single-surface textures.
The 8192-pixel side, 256 MiB response and other resource ceilings are unchanged.
Larger JPEG, PNG, WebP, BMP, RGB TIFF, JPEG 2000, RGB PSD/PSB, AVIF,
HEIF and eligible JPEG XL stills with reference ICC v2 or equivalent v4
Little CMS sRGB matrix-shaper encodings can retain their integer samples.
The required color-transform tags must match exactly; modern codec HDR
and gain-map paths retain their original policy.
Other ICC/calibrated conversions, gain maps, floating-point HDR and
multi-presentation sources retain the ordinary policy. Priority 11 adds indexed viewing of APNG, GIF, WebP, AVIF and JPEG XL
animations, TIFF pages, HEIF items, ICO/ICNS representations, Netpbm streams
and DDS/KTX/KTX2 subresources. Small opaque sRGB AVIF animations may retain a
bounded window of adjacent decoded pixels; all other selections remain
on-demand. Playback prepares at most one next texture shortly
before its presentation deadline, never presents it early, and suspends while
unmapped. Initial JPEG XL loads validate all displayed frames; subsequent indexed
requests on the same retained immutable bytes skip irrelevant frame output and
stop after producing the selected coalesced presentation. Validated GIF selections
skip compressed frames before the latest safe opaque full-canvas restart and
stop after the selected frame. New sources always
undergo ordinary displayed-frame decoding before validation can be reused. Priority 12 also skips irrelevant APNG canvas history at independent
SOURCE frames. HDR fallback conversion uses bounded strips and a single
image-wide highlight peak. At most two input/decode/fallback preparations run at
once per process; queued file and stream requests do not acquire encoded data
until admitted. Host encoded storage grows fallibly, reads directly into its
bounded allocation, and transfers ownership without copying. Newly acquired
still-image bytes are released before texture and fallback preparation. The isolated worker grows its input allocation from
64 KiB to at most 64 MiB rather than reserving the full ceiling for every image.
Waiting requests retain their existing cancellation and deadline behavior.
This is a transient-work limit, not a limit on caller-owned bytes or resident
images across widgets. See [Viewing Priority 1](docs/viewing-priority1.md) for
the implementation and qualification status. [Viewing Priority 3](docs/viewing-priority3.md)
adds bounded renderer-stage measurements and exact repeated-color reuse in HDR fallback.
No new image formats, controls or resource policies are introduced. APNG OVER uses linear light, including HDR and
profiled frames; canceled wraps do not consume a playback repetition. Timed HEIF tracks are unsupported by the pinned
libheif item API. No editing, export or thumbnail API exists.

## Supported formats

| Format | Current still-image source coverage |
| --- | --- |
| JPEG | Baseline, progressive, grayscale, CMYK including supported embedded ICC, EXIF orientation |
| PNG | Gray, indexed, RGB/RGBA, transparency, Adam7, 8/16-bit output |
| TIFF | Common integer strips/tiles, planar layouts, RGB/gray/palette/CMYK, 16-bit palette colors, alpha, orientation, 8-bit YCbCr |
| WebP | Lossy/lossless, alpha, EXIF orientation |
| GIF | Indexed images, interlacing, transparency, timed frames and disposal |
| BMP | Core/Windows headers, indexed/RGB, bitfields up to 16 significant channel bits, RLE4/RLE8, row orientation |
| QOI | RGB/RGBA, sRGB and linear transfer |
| TGA | Common raw/RLE indexed, gray and true-color representations, origins, straight and premultiplied alpha |
| HDR PNG/TIFF | PQ/HLG PNG; ordinary half/float RGB or grayscale TIFF |
| Ultra HDR JPEG | libultrahdr gain-map reconstruction at full headroom |
| AVIF | Static 8/10/12-bit, alpha, clean aperture, orientation, supported CICP/ICC and gain maps with qualified named/custom RGB profiles, alpha and orientation |
| HEIF | Static HEVC SDR, PQ and HLG, HEVC collections, uncompressed images, alpha, orientation and supported NCLX/ICC. Tests also cover legacy Apple and ISO gain maps, high-precision alpha and native 16-bit gain samples. |
| JPEG XL | Static integer or floating-point RGB/gray, alpha, supported encoded RGB profile |
| OpenEXR | Single-part RGB/gray with half/float samples, alpha, data/display windows |
| Radiance HDR | RGBE, legacy and planar RLE scanlines, axis orientation |
| PFM | RGB/gray float, both byte orders, signed scale |
| PBM | Plain P1 and packed P4, comments, row padding |
| PGM/PPM | Plain P2/P3 and binary P5/P6; maxval 1–65535 with source precision preserved |
| PAM | Ordinary grayscale, black/white, RGB and alpha tuples, up to 16 bits |
| PCX | 1/2/4-bit packed or indexed planes, 8-bit indexed/gray and planar RGB, raw/RLE scanlines, header and appended indexed palettes |
| XBM | X11 bytes and X10 words, LSB-first, row padding |
| XPM | XPM2/XPM3, multicharacter symbols, X11 names, numeric RGB, transparency, 16-bit colors |
| WBMP | Type zero, multibyte dimensions, packed monochrome |
| Farbfeld | Exact big-endian RGBA16, straight alpha |
| DDS | Packed and component-wise integer/float (including R11G11B10 and RGB9E5), BC1–7, selectable mip/layer/face/slice |
| KTX | Integer/float and packed RGB including unsigned packed HDR, BC, ETC/EAC and ASTC; byte order, swizzle and orientation |
| KTX2 | Qualified integer/float and packed RGB, BC/ETC/EAC/ASTC, zlib/Zstandard, LDR Basis transcoding and ASTC-compatible UASTC HDR 4x4; selectable subresources and PQ/HLG metadata |
| ASTC | Qualified 2D LDR/HDR blocks through astcenc |
| ICO | Selectable PNG or DIB with AND mask; defaults to largest |
| ICNS | Largest qualified PNG, JPEG 2000, tagged ARGB, classic RGB, or 1/4/8-bit indexed resources and masks |
| JPEG 2000 / J2K | JP2 and raw codestream, lossy/lossless, gray/RGB/alpha, qualified sYCC/CMYK, 1–16-bit samples and ICC |
| PSD / PSB | Stored bitmap, indexed, gray, RGB or CMYK composite; raw, PackBits, ZIP and ZIP prediction; qualified 1/8/16/32-bit samples and ICC |
| SVG / SVGZ | Static librsvg rendering, transparent output, intrinsic viewport/viewBox, bounded gzip, embedded resources |
| Camera RAW | LibRaw 0.21+ sensor development and oriented 16-bit SDR RGB. Twelve pinned camera files and the synthetic DNG passed qualification. |

The complete codec build and end-to-end GTK execution passed native and strict
qualification on Debian 13. See [format requirements](docs/formats.md) for the complete required
catalog and [architecture](docs/architecture.md) for explicit representation limits.
Unsupported color and container representations remain rejected; timed HEIF
tracks are not decoded. No silent loss of precision or presentation-relevant
metadata is intended.
Writing is outside the viewing-only library.

## Requirements and dependencies

The authoritative build constraints are in [meson.build](meson.build).
Meson 1.3+, Ninja, GNU11 C and C++17 compilers, Vala 0.56+, pkg-config, GLib,
GObject and GIO 2.82+, GTK 4.18+, and Python 3.11+ are required. Debian 13 is
the intended development and deployment baseline. GLib 2.82 is required for
the documented GSubprocess broken-pipe signal behavior; Debian 13 provides
GLib 2.84. The private worker also
requires Little CMS 2.14+, libpng 1.6+, zlib, libjpeg, libtiff 4.5+, libwebp and its demux library,
giflib, libavif 1.2+, libheif 1.19+ with HEVC decoding, libjxl 0.11+,
OpenEXR 3.1+, libultrahdr 2.0.1+ (pkg-config `libuhdr`), bubblewrap and
util-linux prlimit, Zstandard, OpenJPEG 2.5+, astcenc 5.2, KTX-Software 4.4.2,
detex 0.1.2 (ETC/EAC), the upstream bcdec header for signed BC4/5 and BC6H/BC7,
LibRaw 0.21+, librsvg 2.54+, Cairo, system fonts and a kernel
permitting its sandbox namespaces. The offline source-color tests additionally require Pillow, NumPy, the Ghostscript
reference profiles and `cjxl`. Regenerating the corpus or running independent comparisons
requires the development-only tools listed in [testing](docs/TESTING.md).
Python, PyGObject and those tools are not library runtime dependencies.
GObject introspection tooling and GTK GIR development metadata are required
for the build. PyGObject is required only for the installed binding test.

## Building and installing

From the root of the extracted source archive on Debian 13:

```sh
sudo apt install build-essential meson ninja-build valac pkg-config \
  libglib2.0-dev libgtk-4-dev liblcms2-dev libpng-dev zlib1g-dev libjpeg-dev \
  libtiff-dev libwebp-dev libgif-dev bubblewrap util-linux \
  libavif-dev libheif-dev libheif-plugin-libde265 libjxl-dev libopenexr-dev \
  libwayland-dev libwayland-bin wayland-protocols python3 binutils \
  gobject-introspection gir1.2-gtk-4.0-dev gir1.2-freedesktop-dev python3-gi \
  python3-pil python3-numpy python3-tifffile libgs-common libjxl-tools libheif-plugin-aomenc \
  libheif-plugin-dav1d libheif-plugin-x265 \
  libzstd-dev libopenjp2-7-dev libastcenc-dev astcenc \
  libraw-dev librsvg2-dev libcairo2-dev fontconfig fonts-dejavu-core
# Install KTX-Software 4.4.2 development library and toktx, detex and bcdec (below).
# Install libultrahdr >=2.0.1 under /usr before configuring (see below).
meson setup build --prefix=/usr
meson compile -C build
meson test -C build --print-errorlogs
DESTDIR="$PWD/stage" meson install -C build
```

The texture adapters use the CPU-only upstream [KTX-Software 4.4.2](https://github.com/KhronosGroup/KTX-Software/releases/tag/v4.4.2)
SDK (headers, libktx and `toktx`) and [bcdec](https://github.com/iOrange/bcdec)
header at commit `80859ed3b7afb1c527a2a99d70c61457bea72d0c`.
Install these from the upstream releases/source with their license notices under
`/usr`, including `bcdec.h` in `/usr/include`; Meson never downloads code.
For ETC/EAC, install the upstream [detex](https://github.com/hglm/detex)
0.1.2 library and `detex.h` from commit `cab11584d9be140602a66fd9a88ef0b99f08a97a`.
Use the upstream static library configuration (`LIBRARY_CONFIGURATION=STATIC`)
and install the library and header into the target compiler's standard search
paths (for example `/usr/lib` and `/usr/include`). Only the library is needed;
the upstream viewer and conversion programs are not required. Meson links it
only into the isolated worker and does not acquire or build dependencies.
UASTC HDR 4x4 stores ordinary ASTC HDR blocks and uses the existing ASTC
decoder, with explicit linear profile, block geometry and opaque-alpha checks.
The pinned SDK does not support the distinct UASTC HDR 6x6 intermediate
transcoding path; it remains explicitly unsupported rather than converted
to SDR. No prerelease SDK or extra transcoder is introduced.
`astcenc` and `toktx` executables are required only for the qualification tests.
The private worker uses astcenc's standard shared CPU library (including
`astcenc_get_block_info`, not a library compiled with `ASTCENC_DECOMPRESS_ONLY`).
Decoder contexts use the decompression-only runtime flag; no GPU context is
required.

Debian 13 does not provide all required libultrahdr development packages in
the base repository. Install the upstream [libultrahdr](https://github.com/google/libultrahdr)
release (including its `libuhdr.pc`) into `/usr` using its documented CMake
build/install instructions, or an equivalent Debian package. Require `UHDR_ENABLE_HEIF=ON`
and a compatible installed libheif build. For installation use
`-DUHDR_BUILD_DEPS=OFF -DUHDR_ENABLE_HEIF=ON -DUHDR_ENABLE_INSTALL=ON`;
avoid a second incompatible libheif in the same worker.
For the pinned libheif 1.23.6 and libultrahdr 2.0.2 SDK, apply the documented
threading, ISO gain-map API, and feature-probe patches in
[packaging](docs/packaging.md) and verify HEIF support is enabled.
HEVC encoding and decoding plugins are required for the mandatory ISO gain-map test.
Wayland protocols 1.41+ and wayland-scanner generate the standard client bindings. Libraries and HEVC
plugins must be in the sandbox-visible system library tree. Confirm
`pkg-config --modversion libuhdr` before Meson configuration.

The first command is environment setup only; Meson does not download or install
packages. The staged installation does not require root. To install into the
configured prefix after verification, use `sudo meson install -C build`.
There are no optional codec switches or a headless build variant. A display
and working bubblewrap namespaces are required for GTK loading integration
tests. A missing sandbox fails loading; there is no unsandboxed fallback.
Priority 13 generates and installs GIR/typelib metadata and supplies private
Debian package recipes. The independent installed C, Vala and GI consumers
use public interfaces only; detailed private instrumentation remains in the
build-tree suite. See [packaging](docs/packaging.md) for prerequisites, package
layout, build and installed qualification. Public distribution is blocked by
the pending license decision.

## Quick start

After installation, create the control on the GTK main context. The host may
start an asynchronous load and observe `load-state` and `info`. For example,
within a host application's asynchronous function:

```vala
var view = new Majoris.Image.ImageView ();
view.hexpand = true;
view.vexpand = true;
window.child = view;
try {
    yield view.load_async (File.new_for_path ("/path/to/plain-sdr.png"));
} catch (Error error) {
    warning ("Image load failed: %s", error.message);
}
```

The host owns the window and GTK main loop. This illustrates the public loading
contract, not a standalone viewer application. Build Vala consumers using the
installed `majoris-image` VAPI and pkg-config package; for example
`valac --pkg majoris-image consumer.vala -o consumer` after installing to a
standard prefix. The generated interfaces passed installed C, Vala and
PyGObject consumer checks on Debian 13.

## Public API reference

See [API contract](docs/api.md) for the public types, loading and viewing methods,
state, errors, ownership requirements and installation identities. API/ABI are provisional until qualified.

## Architecture and source layout

See [architecture](docs/architecture.md) for the current dependency direction
and future boundaries. `src/core/` implements metadata and bounded GIO loading;
`src/worker/` contains the isolated raster and modern decoders; `src/gtk/` defines the widget
and library build; `tests/` contains native foundation and loading tests, an offline fixture corpus, acquisition
and generation helpers, and parameterized fixture/oracle regression tests;
`tools/` contains the documentation checker; `docs/` contains requirements,
standards and qualification evidence. Empty speculative modules are omitted.

## Security, resources and compatibility

The library reads encoded input through GIO, launches a read-only isolated
worker with resource limits, validates the response header before allocating
an exact pixel payload, and validates float samples in cancellable chunks.
GTK state and texture publication remain on the main context. The current per-request limits and failure policy
are documented in [architecture](docs/architecture.md). No untrusted decoding
is retried in-process. The sandbox and complete GUI path require native
qualification. HDR source identification and tagged high-precision textures are implemented;
compositor adaptation and physical presentation remain separate qualification
requirements.
Windows HDR being enabled does not establish WSLg HDR output.

## Testing and release qualification

Run `meson test -C build --print-errorlogs` after compiling. The unit suite
includes the headless GType test, documentation checks and native worker oracle
comparisons; the integration suite checks construction, GtkBuilder, asynchronous
loading, rendering, cancellation, sandbox failure and malformed responses. An
unavailable graphical display returns skip status 77, not a successful GUI
qualification. For an offscreen
SDR test environment, install `xvfb` and `xauth` explicitly and run
`xvfb-run -a meson test -C build --suite integration --print-errorlogs`.

For the native and fixture release gate (fresh build, mandatory results, temporary
installation, C/Vala consumer compilation and execution, SONAME and exported
symbols), run in a graphical session or use a virtual SDR display:

```sh
git lfs pull --include='tests/fixtures-qualified/**'
xvfb-run -a python3 -B tests/release/check_qualification.py \
    --catalog tests/fixtures-qualified/catalog.json \
    --evidence-dir build/release-evidence
```

The gate installs into a temporary prefix, requires every mandatory test to
pass, and runs fresh independent fixture validation. The retained release
corpus includes the frozen baseline, generated variants and pinned camera
assets. See [testing](docs/TESTING.md) for the reproducible generation and
import commands. Use `--foundation-only` for the native baseline tests and
installed consumers. The strict gate checks the pinned real-camera files
through the installed worker; missing or resource-limited files do not count as
qualified. It additionally requires every frozen case and reference to remain unchanged,
checks every selected presentation through the installed widget, and records
maximum-size HDR and concurrent HDR preparation resource observations. Use
`--evidence-dir build/release-evidence` (a new directory) to retain actual logs. Failures retain the private
build tree, logs and any generated comparison report. A virtual display does not
establish HDR output.

The independent development checks are also executable without GTK:

```sh
python3 -B tools/check_documentation.py .
python3 -B tests/test_documentation.py
python3 -B tests/test_qualification.py
python3 -B tests/unit/test_fixtures.py
python3 -B tests/support/verify_fixtures.py
```

For strict fixture readiness, hydrate the qualified corpus and check its
catalog. The offline baseline alone does not satisfy the strict inventory:

```sh
git lfs pull --include='tests/fixtures-qualified/**'
python3 -B tests/support/verify_fixtures.py --require-all \
    --catalog tests/fixtures-qualified/catalog.json
```

Regeneration, independent decoding comparisons, and external reference
acquisition are described in [testing](docs/TESTING.md) and the dedicated
[fixture dependency guide](docs/fixture-dependencies.md).

See [testing](docs/TESTING.md) for fixture and hardware requirements and
[qualification](docs/qualification.md) for the actual 0.1.39 results.

## Documentation and contribution

Follow [CONTRIBUTING.md](CONTRIBUTING.md) and the supplied
[Engineering Standards v1.9](docs/engineering-standards.md). See the
[implementation roadmap](docs/roadmap.md) for the ordered milestones.

## License

A project-wide license has not been approved. [LICENSE](LICENSE) records the
pending decision. LGPL-2.1-or-later is a candidate, not an adopted license.
The supplied engineering standards retain their existing terms. Third-party
codec code and reference assets must retain their own verified provenance and
license terms. Do not publish the project before resolving this decision.
