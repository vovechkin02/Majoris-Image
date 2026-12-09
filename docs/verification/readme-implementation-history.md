# Historical README implementation notes

These milestone notes describe earlier source revisions. Consult the current public API and release guide for supported behavior. Historical build directories are distributed separately as evidence.

### Independent HDR rendition authoring

`EncoderRegistry.encode_gain_map_pair()` accepts aligned linear SDR and HDR
`PixelBuffer` inputs and writes PNG or JPEG XL RGB gain maps with an sRGB, PQ,
or HLG base, or JPEG Ultra HDR, HEIF and AVIF gain maps with an sRGB base.
The destination extension explicitly selects the carrier. Both inputs use the
203-nit working-white convention. The latter three carriers require opaque
inputs and a compatible libuhdr encoder. The worker must advertise the
carrier-specific `*-gain-map-pair` capability; see [API documentation](../api-2.md).
AVIF sequence content-light authoring requires a successful encode/decode
configuration probe by default (see [HDR build requirements](../hdr-build.md)).

### Post-Codex regression closure

The restored rendition-pair API and its two public ABI symbols, guarded AVIF
sequence content-light implementation, texture-array catalog flags, and HEIF
frame limit are covered by the regression pass described in
[the current verification report](verification-post-codex-priority1.md).
The historical Codex logs in `build-qualification/logs` describe the input
revision, not a successful build of this updated source.

### Post-Codex still-format qualification

See [the Priority 2 verification report](verification-post-codex-priority2-still-formats.md) for the new format contracts and outstanding checks. The packages, source snapshot and logs in `build-closure/` and any earlier qualification directories describe the supplied Codex baseline, not binaries rebuilt from this revision.

### Additional legacy still-format profiles

The still export API accepts `compression="dib"` for 32-bit bitmap-backed ICO,
`compression="mono"` for exact binary-color and binary-alpha 16/32/48-pixel ICNS,
and `compression="rgb565"` for opaque, quantized BMP. ICNS decoding also recognizes
legacy one-bit icons and uses their masks when no matching eight-bit mask exists.
KTX2 collections accept `compression="zlib"` and stream one compressed level
without retaining all decoded layers. These profiles retain the existing defaults
and require a matching worker. See [format scope](../format-scope.md) and the
[verification report](verification-post-codex-priority2-legacy-variants.md)
for exact restrictions and qualification status.

### Compressed texture and JPEG 2000 icon profiles

DDS supports explicit BC1, BC2 and BC3 still and equal-sized array output.
KTX2 supports streamed Zstandard as well as zlib still and array output.
ICNS supports modern JPEG 2000-backed entries and explicit lossless RGBA8
`compression="jp2"` still output. Existing defaults remain unchanged. See the
[verification report](verification-post-codex-priority2-compressed-textures-jp2-icons.md)
for restrictions and qualification status.

### Exact indexed bitmaps and KTX 1 block compression

BMP and ICO stills accept `indexed1`, `indexed4`, and `indexed8` compression
selectors. The palette is exact, not automatically quantized; BMP requires
opaque samples and ICO accepts binary alpha. Transparent ICO RGB is normalized
to black for legacy mask compatibility. KTX 1 stills and arrays accept `bc1`,
`bc2`, and `bc3` with explicit sRGB signaling. BC1 requires opaque samples;
BC2 and BC3 are lossy. Existing defaults are unchanged. See the
[verification report](verification-post-codex-priority2-indexed-ktx.md).

### RLE bitmaps and KTX2 block compression

BMP stills accept exact opaque `rle4` and `rle8` palette output. KTX2 stills
and equal-size arrays accept `bc1`, `bc2`, and `bc3` with explicit sRGB
Vulkan formats, matching data-format descriptors, and checked level alignment.
The original uncompressed, zlib, and Zstandard modes remain unchanged.
See the [verification report](verification-post-codex-priority2-rle-ktx2.md)
for supported profiles and qualification limits.

### BC4/BC5 data textures and TIFF compression

DDS (DX10), KTX 1 and KTX2 accept `bc4` (R UNORM) and `bc5` (RG UNORM)
for single-level stills and equal-sized arrays. These lossy formats require
opaque samples and zero-valued omitted channels. The display adapter expands
missing channels to zero and alpha to one. These modes are not a substitute
for a color-managed RGB photographic export or an arbitrary raw GPU data API.
TIFF accepts lossless `packbits` and `zstd` in addition to `none`, `deflate`
and `lzw`, including direct PQ/HLG and linear floating-point output. The
worker advertises the additional TIFF modes only when their codecs are configured.

### Signed texture blocks and explicit texture layouts

DDS DX10, KTX 1 and KTX2 support `bc4-snorm` and `bc5-snorm` stills and
equal-sized arrays using the normalized data-channel adapter. Collection
export accepts `cubemap` (six square faces), `mip-chain` (supplied
levels), or `cube-mip-chain` (six faces per level). Each accepts uncompressed
RGBA8 or an explicit BC1–BC5 suffix, including signed BC4/BC5. The extended
layouts require the `texture-layouts-v2` worker capability. The native reader accepts bounded canonical
RGBA8 and BC1–BC5 cube and mip surfaces in level/layer/face order. See
[collection contracts](../image-collections.md) and the
[verification report](verification-post-codex-priority2-compressed-layouts-indexed-icns.md)
for restrictions and current qualification status.

Legacy ICNS still export also accepts `indexed4` and `indexed8` for exact
Macintosh fixed-palette colors at 16, 32 and 48 pixel square sizes, or
16×12 mini icons. Mini icons require binary alpha; square icons preserve
8-bit alpha. Out-of-palette colors fail explicitly.

### Generated mipmaps and additional raster sample layouts

For DDS, KTX and KTX2 still export, select `compression="generate-mipmaps"`
to retain the RGBA8 base image and generate a full uncompressed mip chain
using alpha-weighted linear-light area filtering. BMP adds opaque quantized
`rgb555` and straight-alpha `bgra` (top-down V4 bitfields). PAM adds exact
`grayscale` and `grayscale-alpha` tuples at 8 or 16 bits per sample. Existing
defaults remain unchanged. See the [verification report](verification-post-codex-priority2-mipmaps-raster-layouts.md)
for the new worker capability flags, test results and remaining scope.

### JPEG 2000 precision, TIFF sample layouts and compressed generated mipmaps

The explicit reversible JPEG 2000 path supports 10/12-bit RGB in JP2 and
raw J2K, and 8/10/12/16-bit `grayscale` in both containers. Boxed JP2 also
accepts `rgba` and `grayscale-alpha`. Select `lossless=true`, `metadata="remove-all"`
and the sRGB output contract. Lower-depth samples are quantized once to the
selected integer precision before reversible coding; raw J2K cannot carry
an interoperable alpha designation. TIFF SDR stills accept `grayscale`,
`grayscale-alpha`, `planar` or `tiled` as explicit lossless Deflate layout
selectors, at 8 or 16 bits. Use `generate-mipmaps-bc1` through
`generate-mipmaps-bc5` (including `bc4-snorm` and `bc5-snorm`) for compressed
DDS/KTX/KTX2 mip chains. Color levels use alpha-weighted linear-light filtering;
BC4/BC5 data channels use normalized numeric area filtering. These additions
require the matching worker capability flags and are not all integration-qualified.
See the [verification report](verification-post-codex-priority2-precision-layouts.md).

### Extended texture collections and linear TIFF layouts

The still-format parity continuation adds single-level cube arrays in DDS, KTX,
and KTX2, KTX2 BC block compression combined with zlib or Zstandard, and explicit
32-bit linear HDR TIFF planar and tiled still layouts. Existing export defaults
are unchanged. See [the collection contract](../image-collections.md),
[API details](../api-2.md), and the
[verification report](verification-post-codex-priority2-cube-arrays-linear-tiff.md)
for representation limits and current qualification status.

### Irreversible JPEG 2000 and explicit TIFF collections

The explicit TIFF sample layouts now include neutral linear HDR gray and
gray-alpha and SDR/linear HDR multipage assembly. Explicit opaque JPEG 2000
RGB/gray precision profiles include irreversible quality-target encoding.
See [API format options](../api-2.md) and
[the collection contract](../image-collections.md) for capability negotiation
and the supported representation limits. See the
[verification report](verification-post-codex-priority2-lossy-jp2-tiff-collections.md).

### Advanced floating-point and BPTC texture profiles

DDS DX10, KTX and KTX2 now have native linear RGBA16F/RGBA32F still
and collection writers and bounded canonical array/mip readers. Select linear HDR,
`bit_depth=16` or `32`, and `compression="none"`. For lossy output,
`bc6h-ufloat-mode11` and `bc6h-sfloat-mode11` select opaque HDR BPTC;
`bc7-mode6` selects SDR sRGB BPTC. The writers use the named modes; the
decoders support all 14 BC6H modes (signed and unsigned) and all eight BC7
modes within the supported container profiles.
KTX2 also has explicit `astc-hdr-<width>x<height>` selectors for all 14
standard 2D ASTC footprints (implemented in source; astcenc integration
qualification outstanding). Raw ASTC remains LDR. See the
[verification report](verification-post-codex-priority2-advanced-hdr-textures.md)
for the precise test results and outstanding format limitations.


### Full BPTC decoding and advanced texture collections

Advanced DDS, KTX and KTX2 profiles support explicit arrays, cubemaps, mip
chains, cubemap mip chains, cube arrays, mip arrays and mipmapped cube arrays.
The assembler validates staged surfaces and copies their exact encoded payloads
without another quantization or block-encoding step. See the
[collection contract](../image-collections.md) and
[verification report](verification-post-codex-priority2-bptc-advanced-collections.md).

### Specialist still-image representations

The explicit still and collection options now include JPEG 12-bit DCT,
predictive 8/12/16-bit JPEG, KTX2 Basis ETC1S and UASTC (including UASTC with
Zstandard), tiled and neutral-gray OpenEXR, contained source-window OpenEXR,
RGBA16F/RGBA32F and BPTC generated mipmaps, legacy mipmapped texture arrays,
PQ/HLG RGB(A) planar/tiled TIFF and grayscale PFM. These selectors are additive;
existing defaults and the coefficient-preserving JPEG path remain unchanged.
The complete specialist-library and public-worker qualification must run in the
Codex build environment. The [format contract](../format-scope.md) records
which representations remain incomplete.

### Additional Priority 2 sample and collection layouts

Explicit JPEG 2000 signed/sYCC components, portable MAXVAL and binary PAM
layouts, legacy icon collections, PQ/HLG grayscale TIFF, and KTX2 per-level
supercompression extend the supported profiles. The updated worker capability
contract and exact selectors are documented in `docs/api-2.md` and
`docs/image-collections.md`. Full build and integration verification is
required; see `docs/verification/verification-post-codex-priority2-remaining-layouts.md`.

### Advanced profile continuation

Explicit ASTC sRGB/linear/HDR profiles, balanced BC6H/BC7 encoding,
big-endian advanced KTX1 input, OpenEXR generated tiled resolution levels and
native source-channel preservation extend the still-format parity contract.
See [API details](../api-2.md) and the
[verification report](verification-post-codex-priority2-advanced-profiles.md)
for selectors, limits and Codex qualification requirements.

### Priority 2 parity closure

The named FLOAT plane collection contract adds new OpenEXR auxiliary-channel
authoring. Linear BC7 storage, additional BC7 encoder candidates and bounded
external texture metadata handling extend the existing texture paths.
See [API details](../api-2.md) and the
[verification report](verification-post-codex-priority2-parity-closure.md)
for limits and current qualification status.

### HDR interoperability continuation

The explicit PNG gain-map profiles implement the Android/Skia embedded PNG
carrier convention alongside existing JPEG XL and JPEG/HEIF/AVIF gain-map
paths. ICC processing includes additional bounded colorimetric curves,
calculators and spectral CLUTs. Selected native HDR frame mastering data may
be retained without copying stale content-light measurements. See the
[Priority 3 continuation report](verification-post-codex-priority3-gain-map-icc-metadata.md)
for the precise contract and Codex qualification requirements.

### Fidelity-first Save As

For ordinary image conversion, omit the settings in
`EncoderRegistry.encode_document(document, destination)`; for captured crops,
use `CropEdit.export_still(destination)`. `ExportOptions.for_destination()`
creates an inspectable request from the filename, while `for_conversion(format)`
remains useful when a format is chosen explicitly. The Core chooses an
HDR-compatible representation and source-aware precision; unsupported HDR or
transparency loss requires an explicit caller decision. Legacy explicit options
and defaults are unchanged.
See [the Core API](../api-2.md) for the conversion planner and metadata limits.

See the [Stabilization Priority 3 report](verification-stabilization-priority3.md)
for source-aware precision, explicitly signaled HDR JPEG XL conversion and
the remaining color and sequence qualification requirements.


## Pre-publication README format details (historical)

### Previous format overview

The following matrix summarizes the format families recorded in the worker
codec catalog and [the detailed API/format matrix](../api-2.md#hdr-and-format-coverage).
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
  See [HDR presentation](../hdr-presentation.md).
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
  requires an explicit output profile. See [fallback export](../api-2.md#full-resolution-cross-format-export).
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
  precision, color and staging policies; see [image collections](../image-collections.md).
  The catalog exposes separate animation and multipage availability. APNG and
  TIFF support up to 1,024 images with bounded scanline encoding; GIF, WebP
  and AVIF retain the 128-frame assembly limit. Native indexed export avoids
  redundant previews, and Glycin-routed APNG container export reuses a private
  forward decoder. `sequence_progress` reports staging and publication.
  `encode_sequence()` extracts consecutive frames/pages to caller-provided still
  destinations; `encode_indexed_sequence()` extracts distinct indices in caller order.
  See [sequence export](../api-2.md#animation-and-sequence-export) for limits,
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
  See [HDR export representations](../api-2.md#hdr-export-representations).
- **Export policies:** `ExportOptions.dynamic_range` selects source-range
  preservation, SDR, HDR, or the legacy `hdr` switch. `bit_depth=0` chooses
  the highest supported depth (codec-defined for gain maps). `alpha_mode`
  can preserve alpha, composite in linear light against a chosen sRGB
  background, discard alpha, or retain legacy codec behavior. The catalog
  describes sample types, profile choices and continuous-alpha support.
  See [export policies](../api-2.md#dynamic-range-precision-and-transparency).

The source-metadata profile adds exact RGB ICC-byte verification for native
SDR `profile="source"` output, explicit TIFF page-local metadata retention,
and direct HDR still mastering-display retention between PNG and HEIF/AVIF. Native privacy-filtered
still exports reuse the bounded metadata allowlist. Unverified Glycin ICC
output remains rejected rather than relabeled. See
[metadata preservation](../metadata-preservation.md) for format contracts,
limitations and worker protocols 11 and 13.



## Pre-publication README benchmark notes (historical)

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

See [the raw-timing and process-VmHWM qualification correction](../verification/verification-performance-evidence-v1.8.md),
[the memory high-water and viewer-finalization hardening](../verification/verification-memory-high-water-v1.8.md),
[the previous qualification gate corrections](../verification/verification-performance-gates-v1.8.md),
[the next-pass qualification contract](../verification/verification-performance-next-pass-v1.8.md)
and the [earlier qualification implementation](../verification/verification-performance-qualification-v1.8.md).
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
See [the extended memory investigation](../TESTING.md#extended-tiled-viewer-memory-investigation).

For hardware-supported NVIDIA GPU-memory measurements in an actual desktop
session, use `tests/benchmarks/measure_gpu_memory.py` with the compiled
`benchmark-viewer-lifecycle` executable and the generated `large.tiff` fixture.
The profiler now passes its `--mode tiled` setting to the benchmark by default.
Unsupported drivers and unavailable
per-process counters are reported as `not_measured`, not as passing results.



## Pre-publication README scope notes (historical)

### Color-fidelity stabilization update

Wide-gamut SDR sequence conversion now negotiates a common Rec.2020 SDR
profile where supported, with container-specific color signaling and
normalized-pixel validation. See [the current verification report](verification-priority1-wide-gamut-sequences.md)
for coverage and remaining fallback limits.

### Practical scope reduction

The existing viewing and conversion format inventory is retained. Legacy
capability parsing and BC texture identifiers are consolidated without changing
pixel processing or the consumer Save As policy. Specialist authoring remains
compatibility-only under ABI 2. See the
[verification report](verification-priority2-practical-scope-reduction.md)
for the source reduction, native checks, and remaining integration qualification.
