# Majoris Image API 2

The Vala namespace is `ImageKit`, the public C prefix is `image_kit_`,
and the GtkBuilder class is `ImageKitView`. Import `ImageKit-2.0` or
`ImageKitGtk-2.0` when using GObject Introspection.

The core and GTK4 libraries have SONAMEs `libmajoris-image.so.2` and
`libmajoris-image-gtk4.so.2`. Update and recompile API 1 consumers against
the API 2 development package before upgrading the runtime. The Debian
package names, pkg-config modules, Vala package IDs, and include paths
retain their distribution names.

Existing edit recipes and version 1 worker requests, manifests, errors, and
metadata retain their existing JSON field names and operation names. For
example, the API uses `nearest_neighbor` and `color_managed`, while saved
recipes and worker manifests use `nearest-neighbour` and `colour-managed`.

## Consumer scope and compatibility modes

For opening, displaying, cropping and converting an existing image, use the
ordinary document APIs with inferred destination settings, or
`ExportOptions.for_destination()` / `ExportOptions.for_conversion()`. The version-1
installed encoder catalog continues to describe every existing format, codec
and explicit layout. It is a compatibility catalog, not a suggested list of
controls for a Save As dialog. Advanced texture hierarchy generation, named
EXR channel assembly, independent HDR rendition-pair authoring and explicit
historical storage layouts are maintained for existing clients, not required
for the image control's normal workflows. Decoding and ordinary conversion of
the same format families remain supported. See [product scope](product-scope.md).

## Components

The [current architecture and design decisions](architecture.md) describe
backend routing, component ownership and cleanup. The current API includes additive export settings and a versioned worker
request for explicit export policies. The earlier
[structural refactoring record](verification/verification-structural-refactor.md)
is retained as historical verification evidence.

- `majoris-image-1` links the headless GObject API. Native format parsing,
  metadata extraction, orientation, ICC conversion, RAW processing and export
  run in the worker. The core receives bounded manifests and straight-alpha
  float32 RGBA buffers in linear sRGB. RGB values can exceed one or be negative.
  The GTK library gives that buffer to a GDK memory texture with a linear sRGB
  color state.
- `majoris-image-gtk4-1` links the GtkBuilder-compatible image view. It uses a
  scaled base preview and requests overlapped tiles at power-of-two resolutions
  for region-capable sources. The tile cache is scoped to the current document,
  page, and presentation. Temporary unmapping allows the active image request
  to complete while clearing viewport tiles and suspending timers. Mapping
  restores visible tiles, view transforms, and requested playback. Explicit
  pause, selection replacement, cancellation and disposal have independent
  effects. Glycin supplies composited animation frames through Bubblewrap.
- `majoris-image-thumbnailer` is a desktop thumbnail command. It accepts an
  input URI, caller-owned output file, and maximum pixel edge. The headless
  `ThumbnailService` is also available independently.

## Core usage

```vala
using ImageKit;

async ImageDocument open_file (File file, Cancellable cancel) throws Error {
    var registry = new DecoderRegistry ();
    return yield registry.open (new ImageSource (file), null, cancel);
}
```

Use `ImageSource.from_stream()` or `from_bytes()` for input without a
persistent filename. The core stages up to 1 GiB of input and retains the
staged file for the lifetime of the source. Use `ImageDocument.open_page()`
for an independent page and `render_region()` for pixel rectangles in the
EXIF-oriented source coordinate system. `PixelBuffer.bytes` owns its
storage and can outlive the originating document. A buffer's stride is
`width * 16`. Host-endian floats are suitable for direct GDK upload on the
machine that requested the decode.

`DecodeOptions` controls page selection, preview dimensions, required
capabilities, RAW quality and camera white balance. `raw_preview_only`
selects an embedded RAW preview explicitly. Full development returns a
separate RAW state. `bit_depth` reports effective decoded precision, including
8-bit JPEG previews and 16-bit developed RAW. `source_bit_depth` is the
source precision when known. For RAW, LibRaw's reported white level provides
an estimate; the raw metadata includes that estimate, sensor dimensions,
LibRaw flip and EXIF orientation. `pixel_buffer_bit_depth` is 32 for float
RGBA. Screen precision depends on the presentation environment.
`RenderOptions` describes non-destructive rotation,
crop, mirroring and straightening, plus source HLG interpretation. `EncoderRegistry.encode()` writes a
completed export to a separate destination using the chosen container,
quality, bit depth, color profile and metadata policy.

The ABI 2 photographic adjustment properties remain readable and writable
for binary and recipe compatibility only. A non-neutral value causes
`RenderOptions.validate()` and rendering/export to reject the request with
`ImageError.UNSUPPORTED` (malformed values can instead fail recipe validation).
The default neutral values continue to work. `copy()` retains valid legacy
values for inspection; it does not authorize rendering them. See
[product scope](product-scope.md) for migration guidance.

### Encoder capability discovery

Call `yield new EncoderRegistry ().installed_encoders ()` before building a
Save As format list. The method returns JSON schema version 1 with an
`encoders` array. Each entry contains a canonical `id`, preferred `extension`
(without a dot), `mime-type`, accepted `aliases`, `sdr` and `hdr` mode objects,
and `lossless-jpeg-transform`, plus an `animation` mode object. For example, `jpeg` accepts `jpg`, and `uhdr`
uses the `.jpg` extension. HEIF accepts the legacy `heic` identifier; HEIF
and HEIC share the HEVC export family, and the exact suffix is checked again
at export time.

Each mode has `implemented`, `available`, `bit-depths`, `quality-selectable`,
`lossless`, `compression-options`, `gain-map`, `continuous-alpha`,
`sample-type`, `profiles`, and `automatic-bit-depth`. Filter on `available` for
ordinary pixel exports. `implemented` distinguishes an unavailable
codec from an unsupported mode. `lossless` describes compression, not
preservation of all source samples after a transform or quantization; values
are `unsupported`, `selectable` and `intrinsic-compression`. An empty
`bit-depths` array for an available gain-map mode means codec-defined sample
precision, not a configurable depth. JPEG coefficient transforms have a
separate flag and source-specific restrictions (see the lossless JPEG section).

For legacy still variants, `compression="dib"` selects a 32-bit ICO bitmap
and AND mask; `compression="mono"` selects an ICNS one-bit image and mask
(16, 32, or 48 pixels, binary grayscale and alpha only); and
`compression="rgb565"` and `"rgb555"` select opaque 5:6:5 and 5:5:5 BMP
output. These modes are quantized, so `lossless=true` is rejected.
`compression="bgra"` writes top-down V4 bitfields with straight RGBA8 alpha.
The RGB555 and BGRA modes require `bmp-bitfield-variants`. The input bit-depth setting remains 8 bits per
channel, not the packed bitmap word size. KTX2 multipage output accepts
`compression="zlib"` or `"zstd"` when the corresponding
`multipage.zlib-compression` or `multipage.zstd-compression` capability is true.
DDS collections accept `bc1`, `bc2` or `bc3` when `multipage.block-compression`
is true. These are lossy modes; BC1 requires opaque staged samples.
All variants retain the existing default behavior and metadata policy.

The current export families are JPEG, PNG, TIFF, WebP, AVIF, HEIF/HEIC,
JPEG XL, OpenEXR, Ultra HDR JPEG, GIF, JPEG 2000 (JP2), BMP, ICO, QOI, TGA, DDS, PBM, PGM, PPM/PNM, Radiance HDR, PFM, PAM, PCX, XBM, XPM, ICNS, WBMP, Farbfeld, PSD, PSB, KTX, KTX2 and ASTC. OpenEXR and
Ultra HDR JPEG use their
existing HDR-mode contracts. HDR JPEG XL and OpenEXR accept 16- or 32-bit
floating-point requests; linear HDR TIFF accepts 32-bit only. Direct PQ/HLG
TIFF and JPEG XL use a separate 16-bit contract. SDR HEIF/AVIF accept
8, 10 or 12 bits; JPEG and WebP accept 8; SDR PNG, TIFF and JXL accept 8 or 16.
Gain-map JPEG/HEIF/AVIF require the mandatory full-profile container-capable libuhdr build.
The catalog reports installed encoder paths, not guarantees of successful
encoding for a particular source or every codec option. GIF and JP2 require
explicit installed libvips `gifsave` and `jp2ksave` paths. GIF is an 8-bit
sRGB palette output with reduced color and alpha fidelity, no selectable
lossless pixel guarantee, and no original metadata or ICC retention. JP2
accepts 8/16-bit SDR output and the codec's quality/lossless controls.
Arbitrary libvips savers are not exposed; timed and multipage modes have separate APIs. `sample-type` distinguishes `unsigned-integer`, `float`,
`palette`, `codec-defined`, and `none`. `continuous-alpha` is a conservative
capability for nonbinary alpha, not a promise of exact source sample values.
`profiles` lists accepted color-profile requests for each mode;
`automatic-bit-depth` is the maximum selectable depth or zero when the
codec defines precision.

`ExportOptions.validate()` checks the shared format/precision/compression
contract without launching a worker. The export worker checks installation
before decoding source pixels, then resolves source-dependent range requests
against the decoder classification. There is no extra discovery subprocess for
normal export. A codec that ignores a legacy quality/compression/lossless
field continues to accept the legacy default; clients should only present
controls that the catalog advertises. The catalog is a fresh snapshot and
may be queried again after codec installation changes. Discovery failures
and cancellation propagate; malformed or incompatible worker responses
raise `ImageError.INVALID_RESPONSE`.

### Required still-format baseline

### Additional required still-image modes

Third-cycle Priority 2 adds `pam`, `pcx`, `xbm`, `xpm`, `icns`, `wbmp`,
`farbfeld` (alias `ff`), `psd`, `psb`, `ktx`, `ktx2`, and `astc` to the
same closed catalog. Use `dynamic_range="sdr"` for SDR conversion and
`metadata="remove-all"`; these are fixed-sRGB output modes. PAM supports
RGB/RGBA 8/16-bit and Farbfeld requires 16-bit RGBA. PCX is RGB8, XBM and
WBMP are monochrome (depth 1), XPM is palette output. PSD and PSB decode the
merged composite and write RGB8/RGB16 or RGBA8/RGBA16. Transparent output
uses a generated straight-alpha layer and a white-matted merged preview;
this is not an editable-layer authoring API. Merged-preview quantization can
lose hidden RGB at zero alpha. Use explicit compositing or discarding for
opaque-only modes. Palette/monochrome/ASTC output is not advertised lossless.

ICNS reads PNG, JPEG 2000 and legacy RGB, indexed-color and monochrome icons.
With the `icns-indexed` worker capability, `compression="indexed4"` or
`"indexed8"` writes exact Macintosh fixed-palette colors at 16, 32, 48
pixel square sizes or 16×12. Colors outside the fixed palette are rejected.
Square indexed icons use an 8-bit mask; mini icons require binary alpha
and include an independently readable monochrome fallback entry. Legacy RGB supports
raw xRGB and planar RLE with eight-bit or fallback one-bit masks. Default
single-icon export accepts 16, 32, 48, 64, 128, 256, 512 and 1024 pixels;
48 uses a legacy raw RGB entry and mask, other sizes use PNG. Explicit
`compression="jp2"` writes a lossless boxed JPEG 2000 RGBA8 icon at a modern
standard size (not 48). The JP2 reader accepts unsigned full-resolution
RGB or grayscale samples up to 16 bits and explicitly signaled straight
alpha. Other component layouts and premultiplied alpha are rejected.
KTX and KTX2 read/write little-endian 2D sRGB RGBA8 with straight alpha.
KTX 1 and KTX2 additionally accept explicit `bc1`, `bc2`, and `bc3` stills and
single-level arrays with sRGB signaling. BC1 authoring requires opaque samples;
BC2 and BC3 preserve alpha with lossy quantization. All BC modes reject
lossless requests. KTX2 accepts `compression="zlib"` or `"zstd"` for stills and
single-level arrays. Use collection-only `cubemap`, `mip-chain` or
`cube-mip-chain` for explicit RGBA8 layouts, optionally followed by a BC1–BC5
compression suffix; see the image-collections contract. For still export,
`compression="generate-mipmaps"` generates RGBA8 levels down to 1×1, with
linear-light alpha-weighted area filtering and unchanged base samples. This
requires `generated-mipmaps`; it is not a collection selector. Appending a
BC1–BC5 suffix (including signed BC4/BC5) selects lossy compressed generated
levels and requires `generated-bc-mipmaps`. Data channels use normalized
area averaging; color channels retain alpha-weighted linear-light filtering.
BC6H and BC7 remain outside these collection and generated-mip modes;
restricted still profiles are described below.
PAM `compression="grayscale"` or `"grayscale-alpha"` selects exact neutral
8/16-bit gray samples, with or without straight alpha (`pam-gray` capability).
Non-neutral samples fail explicitly; no silent grayscale conversion is used.
BMP/ICO accept `compression="indexed1"`, `"indexed4"`, or `"indexed8"`
with normalized 8-bit input. The exact palette is limited to 2, 16, or 256
entries respectively; overflow fails rather than quantizing. BMP is opaque; ICO
accepts binary alpha and normalizes hidden RGB to zero. Indexed ICO is still-only.
BMP also accepts `rle4` and `rle8` with the same exact opaque palette limits.
KTX2 requires a matching canonical RGBSDA or BC descriptor and checked level
alignment and framing. The existing BC1–BC5 still and regular array profiles can additionally use
zlib or Zstandard; advanced BPTC profiles do not support supercompression.
Orientation metadata is checked; vertical flips are normalized.
Raw ASTC uses the required astcenc 5.2 library for 2D LDR sRGB, emits 4x4
blocks and rejects HDR/error blocks. Raw ASTC has no transfer or primaries
signaling, so LDR sRGB is an explicit assumption. Its compression is lossy.
These are bounded still-image modes, not GPU texture authoring APIs.

`installed_encoders()` retains its version-1 schema with 34 canonical families.
Each mode now includes `required-baseline`: true for required still modes,
false for unsupported modes; missing required gain-map/direct modes fail full-profile qualification.
`available` remains an actual installation fact. A required mode with
`available=false` is a deployment defect; do not fabricate capability flags.
Core and the worker must be installed together. The additive `j2k` format
selects a raw JPEG 2000 codestream, not a boxed JP2 alias. Its baseline
accepts 8/16-bit RGB SDR, explicit metadata removal, and no alpha or embedded
ICC. Quality and lossless options remain available for baseline JP2/J2K.
With `jp2-precision-layouts`, select `bit_depth=10` or `12` with `lossless=true`
for reversible RGB JP2/J2K. Select `compression="grayscale"` for neutral gray
JP2/J2K at 8/10/12/16 bits, or `rgba` / `grayscale-alpha` for boxed JP2 only.
All explicit profiles require metadata removal and use fixed sRGB samples.
The reversible guarantee is for the selected integer grid, not the original
floating-point working image. The header probe reports actual component depth.
These profiles are bounded to 8 Mi pixels and do not author subsampled or
signed components. With `tiff-sample-layouts`, select `compression="grayscale"`,
`"grayscale-alpha"`, `"planar"` or `"tiled"` for 8/16-bit SDR TIFF stills using
Deflate, explicit sample layout and matching standard ICC. The gray profiles
require neutral RGB. These four selectors also support float32 linear HDR stills and independently
staged multipage TIFF collections; see the layout capabilities below.

The new explicit raster paths use ImageMagick 7 MagickWand in the existing
isolated worker, not in Core. BMP, ICO, QOI, TGA and DDS write 8-bit sRGB
samples; DDS defaults to uncompressed single-image output; `compression="bc1"` (opaque), `"bc2"` (four-bit alpha) or `"bc3"` (interpolated alpha) selects lossy block compression, ICO is a single icon
(maximum 256 by 256), TGA uses its 16-bit dimension fields, and QOI uses its
standard RGB/RGBA layout. The bounded adapter accepts ordinary raster images
up to 33,554,432 aggregate decoded pixels and 256 entries; unusual variants
remain subject to the coder's capabilities. The adapter does not implement
general GPU-specific texture authoring or mipmap export. BMP output
is opaque; ICO, QOI, TGA and DDS expose alpha. For unprofiled legacy inputs,
sRGB is assumed and color verification is not claimed. Valid RGB ICC
profiles are retained for color conversion; incompatible profiles fail.

PBM writes one-bit monochrome (automatic depth or explicit `bit_depth=1`),
PGM writes 8/16-bit grayscale, and PPM writes 8/16-bit RGB. `pnm` is a
PPM output alias, not an ambiguous format selector. These are opaque
formats. Radiance `hdr` (`rgbe` alias) and `pfm` support linear HDR RGB,
using `bit_depth=0` or 32. PFM stores float32; RGBE uses shared-exponent
quantization, not exact float32 per-channel storage. The 32-bit request
selects the float processing path. Negative RGBE values are rejected;
PFM supports signed finite float values. Radiance/PFM assume linear working
sRGB when no color profile exists; direct transfer-coded HDR is available separately in PNG, HEIF and AVIF. Floating-point files are classified
as HDR even when all samples are within SDR reference white.

All ten new encoder families require `metadata="remove-all"` and supported
profile requests (`source` or `srgb` for SDR; `source` or `linear-srgb` for
HDR). `source` selects the normalized working representation for these
formats. This prevents silent claims of metadata or ICC preservation.
Legacy alpha policy composites opaque-only new formats against the configured
background (black by default); explicit preserve rejects meaningful alpha.
The source file remains unchanged. The raster adapter preserves valid ICC
information but does not carry all original metadata into later exports.

The still profile is distinct from the image-native animation profile and specialized
source authoring (SVG vectors and original camera RAW sensor data). See
[format scope](format-scope.md) for the image/media division and remaining
coverage obligations.

### Full-resolution cross-format export

`EncoderRegistry.encode()` selects the output independently of source format.
Native export keeps its existing full-resolution worker decode, including full
RAW development, and applies the render recipe before output resizing. A
native worker's source-stage `UNSUPPORTED` or `CODEC_MISSING` failure may
activate Glycin when installed. Output-codec errors, corrupt input, failed
color validation, cancellation and resource failures do not authorize this
retry. JPEG coefficient export remains source-specific and never falls back
to pixel re-encoding.

Glycin receives a private staged input read from the original retained native
source descriptor, or a bounded remote input. It decodes at original resolution
(not the displayed preview). Export-only MIF2 storage writes straight-alpha
linear-sRGB float32 RGBA samples one row at a time on the existing conversion
thread. The original source pin stays alive until destination publication.
The encoder maps the staged file read-only and evaluates it through libvips;
there is no second complete converted-frame heap allocation in Core. Preview
MIF1 and `PixelBuffer` retain the 16,777,216-pixel limit. Export staging allows
up to 67,108,863 pixels, 16,384 per dimension and 1 GiB including the header.
Glycin itself still decodes a full source frame and has a 64 Mi-pixel source
budget. Worker address-space, final output, and individual codec limits remain
in force; the larger staging contract does not guarantee every encoder can
process a file of that size. Temporary files are removed on success, failure,
and cancellation. Native export behavior is unchanged.

The export path preserves precision validation and the existing linear working
space. The color probe must complete successfully. Detected ICC-converted
Glycin frames are rejected because Glycin 1 cannot attest their output profile;
reusing their original ICC profile would be incorrect. `profile="source"`
requires readable source color information (or the validated QOI transfer
marker); otherwise callers must explicitly select an output profile. Untagged
input with a readable header retains the existing sRGB assumption. Explicit
profile conversion of an untagged or unknown-color source still relies on that
assumption, not a proof of source primaries. This pass does not add verified
ICC preservation for arbitrary Glycin-only formats or new HDR decoding.

The second sandbox receives the same private original snapshot on a separate
read-only mount. `metadata="remove-all"` does not parse or copy source tags.
For other policies, GExiv2 must successfully read the original metadata.
Supported descriptive EXIF, XMP and IPTC fields and GPS tags are copied to
compatible SDR JPEG, PNG, TIFF or WebP output, then reopened and compared.
The worker also compares the encoded sample layout, dimensions, and exact ICC
profile fingerprint before and after metadata editing. Structural tags such
as source orientation, old dimensions, thumbnails, offsets, and source color
space are omitted; the encoder owns the output structure and color profile.

`preserve` retains the supported tags; `remove-gps` omits structured EXIF/XMP
GPS tags; `remove-identifying` retains only explicitly allowlisted exposure
and other non-identifying capture settings, dropping source descriptive tags.
The GPS policy does not scrub arbitrary location references from free text.
Metadata retention is deliberately a bounded, fail-closed subset: at most
1,024 source tags and 1 MiB of retained text. Unrecognized tags under preserve
or remove-gps (including maker notes and opaque/private fields), unreadable
metadata, and unsupported destination modes cause an export failure rather
than silent omission. The allowlists are in `fallback-metadata.vala`. Generic
container-specific ancillary chunks and arbitrary private metadata are not
promised. Arbitrary direct HDR and gain-map descriptive metadata editing is not added. Callers may
choose `remove-all` explicitly if retention is not required. Native explicit privacy policies now use the same bounded adapter. Fallback still does not establish additional
HDR or animation capabilities beyond the existing Glycin adapter.

### Exporting selected frames and pages

`EncoderRegistry.encode_document()` exports exactly the page or animation
frame represented by an `ImageDocument`, using the original source rather
than its presentation-sized preview. For example:

```vala
var animation = yield new ImageKit.DecoderRegistry ().open (source);
var selected = yield animation.open_frame (1);
var settings = new ImageKit.ExportOptions ();
settings.format = "png";
settings.dynamic_range = "preserve";
settings.bit_depth = 0;
yield new ImageKit.EncoderRegistry ().encode_document (
    selected, destination, settings);
```

For multipage sources use `open_page(index)` instead. Both indices are
zero-based. GTK consumers may pass a snapshot of `ImageView.selected_document` after
seeking has completed; subsequent viewer navigation does not change the
selected export. `ImageView.document` retains the initial animation document
for decoder reuse, not necessarily the displayed frame. The render recipe and output settings are independently
snapshotted. A RAW document is developed rather than exporting its embedded
preview, and presentation tone mapping does not replace the original HDR
samples. The usual output range, alpha, crop, resize and metadata policies
apply. Native pages/frames use the built-in worker's selected-image decoder
(e.g. TIFF, multipart EXR, GIF, WebP, supported AVIF/HEIF sequences). APNG
frames, including index zero, use the native independent-frame profile when supported,
otherwise the compositing-aware Glycin loader; a native PNG poster is not
substituted. Native APNG handles supported delta-frame color profiles at original precision. Other SDR APNG layouts require Glycin and the export-only fallback pixel budget. Its supported original
metadata can be retained through the separately sandboxed metadata path. Other fallback-only multipage/animated sources
without verified indexed decoding are not supported. Timed sources exposing
only a still preview cannot be exported as a selected sequence frame.

The selected document must have a verifiable unchanged source stamp. A
changed source, unavailable decoder, invalid selection or canceled request
fails without publishing a new destination. Native source pins and the
existing publication transaction remain in effect; remote sources retain
GIO's existing identity and publication limitations. JPEG coefficient export
remains restricted to a single original JPEG. The output contains one image,
not an animation or a multipage document. Animation and
sequence export use separate APIs. For video-backed motion photos, use the
[media interoperability contract](media-interoperability.md).


### Image and media interoperability

`MotionPhoto.discover(ImageSource, Cancellable?)` returns an immutable embedded
companion descriptor or null when no recognized layout exists. `pair()` accepts
an explicit still/video association with application-verified matching identifiers.
`read_still_identifier()` extracts an Apple ContentIdentifier from JPEG or primary
HEIF/AVIF EXIF. `pair_live_photo()` independently compares the still identifier to
the identifier Media verified from the exact companion file. Embedded discovery
checks linked Extended XMP, primary-image XMP/`mpvd` agreement, and supported
indexed Samsung pointers. No video-side metadata is decoded by ImageKit.
`stage_video()` returns a `MediaClip` that owns its private, bounded encoded file.
Retain the clip while the media library uses that file. `verify_sources()` rejects
stale relationships. Structural discovery is not a guarantee of playable tracks.

`MediaFrame` retains a `PixelBuffer`, producer-declared HDR state and optional
microsecond timing. The producer supplies canonical, oriented linear-sRGB RGBA
samples. `DecoderRegistry.render_media_frame()` returns a new processed frame;
`EncoderRegistry.encode_media_frame()` writes a still using the normal encoder and
safe publication path. Use explicit metadata removal and the 203-nit reference
white for HDR exchange. The API does not embed video timing or metadata in the
exported image. `MediaFrameSource.from_stream()` accepts larger finite canonical
row streams into private MIF2 storage (up to 1 GiB). `render_media_source()`
returns a bounded preview; `encode_media_source()` processes the original
file-backed raster subject to the selected encoder and publication limits.
See [the full contract](media-interoperability.md) for examples,
ownership, resource limits, format subsets, security and error handling.

### Animation and sequence export

`EncoderRegistry.encode_animation()` accepts a zero-based consecutive range of
at least two frames, independent of the viewer's current selection. The
supported output containers are GIF, WebP, APNG (`format="png"` or `"apng"`),
AVIF, HEIF and JPEG XL. `encode_multipage()` creates independent image
collections from pages or frames, without carrying timing; its count must also
be at least two. Supported outputs are TIFF, ICO, ICNS, HEIF, AVIF, multipart
OpenEXR and DDS/KTX/KTX2 texture arrays. See [image collections](image-collections.md)
for the collection-specific profiles. All outputs use the existing source pin,
source-stamp checks, safe publication and cancellation contract.

| Output | SDR precision | HDR representation |
| --- | --- | --- |
| GIF | 8-bit palette | Tone-map to SDR |
| WebP | 8-bit | Tone-map to SDR |
| APNG | 8/16-bit | 16-bit Rec.2020 PQ or HLG |
| AVIF animation | 8/10/12-bit | 10/12-bit Rec.2020 PQ or HLG |
| HEIF animation | 8/10/12-bit | 10/12-bit Rec.2020 PQ or HLG |
| JPEG XL animation | 8/16-bit | 16-bit Rec.2020 PQ or HLG |
| Multipage TIFF | 8/16-bit | 32-bit linear sRGB float or 16-bit Rec.2020 PQ/HLG |

Use `metadata="compatible"` (the fidelity-first default) for global descriptive
metadata in APNG and JPEG XL animations and independent HEIF/AVIF item metadata.
APNG and JPEG XL also accept `remove-gps` and `remove-identifying` when the source
has a known global metadata scope. Timed HEIF/AVIF sources do not donate primary-item
tags to animations. Other sequence formats retain their existing metadata policies;
`remove-all` always omits descriptive metadata. The normalized profile is `srgb`
or compatible `rec2020-sdr` for SDR sequences, `rec2020` for direct HDR, and
`linear-srgb` for floating-point TIFF. See the current fidelity policy for managed
TIFF pages. HDR AVIF,
HEIF and JPEG XL require explicit `hdr_representation="pq"` or `"hlg"`; TIFF
uses these explicit values for transfer-coded pages and otherwise retains linear HDR. Gain-map sequences
are not implemented. High-precision AVIF quantizes 16-bit staged samples to
10/12 bits; HEIF also uses quality-controlled encoding. JPEG XL supports
lossless quantized samples. APNG is
lossless relative to its staged integer samples. For GIF, automatic alpha
composites, explicit continuous-alpha preservation is rejected, and palette
transparency follows the legacy policy. TIFF pages may differ in dimensions;
animated frames must have the same canvas. A mixed SDR/HDR source range must
choose an explicit uniform output range if preserving would produce mixed
representations. All transformations are applied before assembly.

```vala
var settings = new ImageKit.ExportOptions ();
settings.format = "png";
settings.dynamic_range = "hdr";
settings.hdr_representation = "pq";
settings.bit_depth = 16;
settings.profile = "rec2020";
settings.metadata = "remove-all";
settings.sequence_loop_count = 2;
settings.sequence_timing = "constant";
settings.sequence_duration_ms = 75;
yield encoder.encode_animation (document, destination, 1, 2, settings);
```

The default `sequence_timing="exact"` retains positive decoder-reported
whole-millisecond durations. GIF requires 10 ms increments; APNG reduces
milliseconds to a rational with 16-bit numerator/denominator; WebP, AVIF,
HEIF and JPEG XL use millisecond ticks. `nearest` rounds half upward to the target quantum
with at least one tick; `constant` requires a positive `sequence_duration_ms`
representable by the target. Durations that exceed the target range are
rejected. `sequence_loop_count=-1` inherits; 0 is infinite and 1–65535 is the
number of plays. Timing overrides are invalid for still and multipage output.

```vala
var pages = new ImageKit.ExportOptions ();
pages.format = "tiff";
pages.dynamic_range = "hdr";
pages.bit_depth = 32;
pages.profile = "linear-srgb";
pages.metadata = "remove-all";
yield encoder.encode_multipage (document, destination, 0, 2, pages);
```

The catalog's `animation` object reports implementation, availability,
required-baseline, SDR/HDR bit depths, direct-HDR availability and timebase.
`multipage` reports independent image collection support, with separate SDR/HDR
availability and variable-page-size facts. Direct TIFF page support requires
`multipage.direct-hdr-available` and `extended-sequence-hdr`. TIFF retains its
existing scanline writer;
other collection modes use worker protocol 9 and zero-delay IAS1 records.
Extended HEIF/AVIF HDR collection settings require protocol 13 and
`heif-collection-static-hdr`, with per-item static metadata verification.
See [image collections](image-collections.md). Reduced developer builds
may omit AVIF/HEIF, but the default and full Debian build require both.
JPEG XL sequence support is part of the mandatory libjxl dependency. APNG
writes complete SOURCE frames. The native reader handles offsets, SOURCE/OVER,
NONE/BACKGROUND/PREVIOUS disposal, split frame data and interlaced rectangles
for bounded sRGB and Rec.2020 PQ/HLG inputs. The independent-frame fast path
remains. Unsupported SDR color profiles and metadata-dependent inputs may use
Glycin; HDR inputs that cannot be composed natively fail instead of losing HDR.
HEIF writes image (`pict`) tracks only. Gain-map animation is not supplied.
See [animation codec scope](animation-codecs.md) for exact limits and
qualification status. Video-backed motion photos are handled by Media.

The worker reopens completed outputs and validates APNG chunk CRCs, frame
controls and color signaling; AVIF, JPEG XL and HEIF are decoded for timing, precision and
color checks; TIFF directories are verified for geometry, order and sample
type, ICC checksum and matching CICP for transfer-coded pages. Limits depend on the destination writer:

| Limit | APNG / multipage TIFF | GIF / WebP / AVIF / HEIF / JPEG XL |
| --- | --- | --- |
| Images per export | 1,024 | 128 |
| Cumulative source and output pixels (each) | 536,870,912 | 33,554,432 |
| Private encoded staging stream | 512 MiB | 128 MiB |
| Per-image pixels | 33,554,432 | 33,554,432 (HEIF reader/writer: 16,777,216) |
| Output canvas edge | 16,383 | 16,383 |
| Per staged image | 32 MiB | 32 MiB |
| Final publication | 256 MiB | 256 MiB |

Cumulative pixel limits are work budgets, not heap allocation targets. APNG
and TIFF encode and release successive rasters/pages without retaining the
whole decoded sequence. APNG compression now consumes normalized PNG scanlines
straight from bounded IAS1 file records; TIFF consumes scanlines and spools the
encoded page in 256 KiB chunks. GIF/WebP copy each staged PNG to disk in bounded
chunks instead of allocating an encoded-record-sized buffer. Native APNG timed
exports use a single forward range worker when the `apng-range` catalog flag
is present. It preserves compositing and disposal state, visits each selected
canvas in order, and writes each normalized still directly to the IAS1 stream.
The worker validates complete APNG chunk framing before returning a source
manifest. This range operation uses request version 10; older matched workers
retain the indexed path. Range progress is reported at entry and completion
of staging, rather than per frame. Other native codecs still open the source
for each selected frame; Glycin-routed APNG retains its forward cursor. This
is not a persistent playback session or a streaming-to-destination pipeline.
The private IAS1 file
is retained until assembly completes. The existing worker CPU, wall-time,
address-space and publication limits remain in force; long exports may still
fail within those bounds. A failure never publishes an incomplete container.

The encoder catalog advertises `incremental-sequence` at the root and
`incremental-output`, `max-frames`/`max-pages`, `max-total-pixels` and
`max-staging-bytes` for sequence modes. A worker without the new capability
retains the legacy catalog limits, and the updated container export API
requires a matched worker. The IAS1 schema and existing request versions are
unchanged; the new `export-sequence-frame` operation is explicit.

Connect `EncoderRegistry.sequence_progress` on the calling main context:

```vala
var encoder = new ImageKit.EncoderRegistry ();
var stop = new Cancellable ();
encoder.sequence_progress.connect ((target, completed, total, phase) => {
    // Update host progress UI; cancel with stop.cancel() if requested.
    // Only phase == "complete" indicates successful publication.
});
yield encoder.encode_animation (document, destination, 0, count, settings,
    null, stop);
```

For a container, `staging` reports 0 through the selected count, `encoding`
means the final isolated writer is active, `publishing` means the verified
container is being transferred, and `complete` is emitted only after successful
publication. Assembly is indeterminate; no invented per-frame encoding ETA is
reported. Cancel from a progress handler using the supplied `Cancellable`.
Failure/cancellation raises the operation error and does not emit `complete`.
Progress carries the destination (first destination for a batch); use a
separate registry for concurrent transactions to the same destination.

For batch still extraction, supply a distinct destination for each selected
frame or page. This accepts all compatible installed still encoders and their
normal options, including HDR and precision policies:

```vala
settings.format = "png";
settings.bit_depth = 16;
settings.dynamic_range = "preserve";
settings.lossless = false;
File[] targets = { first_destination, second_destination };
yield encoder.encode_sequence (document, 1, targets, settings);
```

For multipage documents, `first_index` identifies the first page instead of a
frame. Up to 1,024 consecutive stills may be exported per call. Native batch
stills skip preliminary preview rendering. Fallback batch stills retain the
selected-document fallback route, not the private container-export cursor.
The batch progress count represents published stills; the first target identifies
all events. Destinations are
snapshotted before asynchronous work, and duplicate GFile identities are
rejected; callers must supply distinct paths and avoid destination aliases.
Each file is independently published using the existing protected still-export
transaction. Cancellation or failure leaves earlier successful files intact;
the batch is not an all-or-nothing multi-file transaction. No timing is embedded
in the still images. Applications can use the selected documents' timing
properties to generate a separate manifest if needed.

### HDR export representations

`ExportOptions.hdr_representation` selects `pq`, `hlg`, `linear`, `gain-map`,
or `legacy` (default). The existing `hdr` and `dynamic_range` contracts
remain; explicit representations require HDR output. Legacy HEIF/AVIF HDR
continues to use gain maps and legacy PNG HDR selects PQ. The additive
`hdr-representations` catalog object describes each implemented mode with
separate availability, precision, metadata and alpha capabilities. The
existing `hdr` mode retains its legacy meaning for compatibility. New clients
should enumerate `hdr-representations`, not infer one mode from another.

| Representation | Containers | Sample depth |
| --- | --- | --- |
| PQ or HLG, Rec.2020 | PNG, JPEG XL, TIFF (still) | 16-bit unsigned |
| PQ or HLG, Rec.2020 | HEIF/HEIC, AVIF | 10 or 12-bit unsigned |
| Gain map | Ultra HDR JPEG, HEIF/HEIC, AVIF; JPEG XL with bundle API (SDR/PQ/HLG base, scalar/RGB maps) | Codec-defined |
| Linear | TIFF, JXL, EXR, PFM, RGBE | Existing format-specific float/shared-exponent contract |

JPEG XL gain-map output uses `hdr_representation="gain-map"`, HDR range,
`bit_depth=0`, `quality=90`, `lossless=false`, `profile="srgb"` (or `source`),
`metadata="remove-all"`, and default luminance, compression and gamut policies.
The default fixed profile writes a 16-bit sRGB base and lossless 16-bit
monochrome map; the HDR reconstruction is quantized, not lossless original
working pixels. Five additional fixed profiles use the following modes:

| `hdr_representation` | Base rendition | Gain-map components | SDR shoulder |
| --- | --- | --- | --- |
| `gain-map` | sRGB | 1 | Shared, hue preserving |
| `gain-map-hdr-base` | PQ, BT.709 primaries | 1 | Shared, hue preserving |
| `gain-map-rgb` | sRGB | 3 | Independent per channel |
| `gain-map-hdr-base-rgb` | PQ, BT.709 primaries | 3 | Independent per channel |
| `gain-map-hlg-base` | HLG, Rec.2020 primaries | 1 | Shared, hue preserving |
| `gain-map-hlg-base-rgb` | HLG, Rec.2020 primaries | 3 | Independent per channel |

All maps are full-resolution, lossless 16-bit data samples. A PQ base
uses ST 2084 with a 203-nit working white and a 10,000-nit channel limit;
its alternate rendition is SDR sRGB. An HLG base uses the BT.2100
reference-display OOTF (1000 nits, system gamma 1.2), with Rec.2020 primaries
and an SDR alternate using those same primaries and the sRGB transfer.
For HLG-base modes, select `profile = "rec2020"` or `"source"`; the
other gain-map settings are unchanged. Source linear working RGB is
converted to Rec.2020 before calculating gain. Channels above the display
peak, negative Rec.2020 samples beyond rounding tolerance, and colors whose
inverse HLG OOTF exceeds the scene-sample range are rejected. No implicit
highlight clipping or tone mapping is performed. RGB profiles use per-channel gain
rather than a shared gain; the independent SDR shoulder changes color
saturation relative to the default. These are fixed library-authored
renditions, not an API for supplying arbitrary independently edited SDR/HDR
images. Out-of-gamut negative, nonfinite or over-limit working samples are
rejected. Combined temporary authoring raster allocations are capped at
160 MiB, preserving the previous worst-case allocation; RGB-map exports
can reach this limit before the existing 16 Mi-pixel limit. Straight alpha
is copied into the base only. The worker reopens the encoded result before
publication. Check `hdr-representations.<mode>.available` in the installed
encoder catalog; the three SDR/PQ additions require the `jxl-gain-map-profiles`
capability and worker protocol 14. The two HLG-base modes require
`jxl-gain-map-hlg` and protocol 15. Older workers reject the newer wire version.
For example, set `format = "jxl"`, `dynamic_range = "hdr"`,
`hdr_representation = "gain-map-hlg-base-rgb"`, `bit_depth = 0`,
`metadata = "remove-all"`, and `profile = "rec2020"` before calling the
existing still or media-frame export methods.
Input supports forward SDR-base and backward PQ/HLG-base maps with one or
three gain components, unequal bounded base/alternate headrooms and rational
metadata. HLG-base decoding now uses the JPEG XL intensity target and
peak-derived system gamma within the existing supported gamma and luminance
bounds (1000 nits when no target is declared); unsupported targets fail.
The decoder reconstructs the higher-headroom rendition, using the
selected linear RGB math space (BT.709, Rec.2020, Display P3 or validated
custom matrix colorants). Compressed alternate ICC profiles support explicit
full-range RGB PQ/HLG CICP and conventional RGB matrix-shaper profiles without
CICP. The latter supply linear colorants only; their encoded curves are not
applied to the gain samples. Conflicting structured and ICC declarations,
unsupported LUT-only profiles, animation, orientation and out-of-budget layouts
fail rather than returning an SDR substitute. Compressed and expanded ICC
profiles are limited to 16 MiB each, with a 64 MiB live decoder-allocation budget.
A unique plain or Brotli-compressed `jhgm` box is accepted (compressed input
and expansion each limited to 32 MiB). Check
`hdr-representations.gain-map.available` for JXL before export. This availability
requires the libjxl bundle symbols at build time, not merely a version number.

For native still HLG sources, opt in to `RenderOptions.version=4` and set
`hlg_display_peak_nits` (100–10000) and `hlg_system_gamma` (1–2, or zero
for automatic peak-derived gamma within that range). Both settings
must be explicit in serialized version-four recipes and worker version 12.
Legacy recipes retain the 1000-nit, gamma-1.2 default for sources without an explicit
supported display intensity target.
This adjusts source HLG reconstruction, not the output encoding peak cap.
It requires original supported HLG code values; non-HLG, gain-map, sequence,
RAW, vector and already-linear inputs cannot use the override. The decoder
also recognizes supported full-range RGB PQ/HLG ICC CICP signaling in PNG and
original-profile JPEG XL. For explicitly signaled PQ/HLG with unspecified CICP
primaries (code 2), validated D50 matrix colorants are converted to linear sRGB.
HLG additionally requires Bradford D65 adaptation and uses the derived native
luminance weights. For explicitly signaled HDR ICC.1 LUT profiles with unspecified
primaries, the colorimetric PCS and a validated absolute luminance tag supply the
reference-white scale. ICC.2 uses the required iccDEV CMM for bounded standard
D50 XYZ matrix, CLUT and validated calculator pipelines. For HLG LUTs using
the standard reference-display OOTF, the explicit luminance tag identifies the
source display; a supported reference-display override re-targets its PCS
luminance factor without decoding HLG a second time. Bounded custom and
spectral PCS projection requires explicit viewing data. Unsupported profiles
and implicit transfer inference fail closed. Structured
HLG JPEG XL stills and animations honor a supported source intensity target;
explicit still-source recipe settings override that target.

For direct HDR choose `profile="rec2020"` (or `source`, which selects
Rec.2020 in this mode) and `metadata="remove-all"`. The direct native paths
write authoritative cICP (PNG), ICC CICP (TIFF), native JPEG XL color encoding,
or NCLX (HEIF/AVIF) color signaling rather
than copying a conflicting source profile. They retain straight alpha when
requested. PNG stores quantized samples with lossless compression; the
HEIF/AVIF direct paths use quality-controlled lossy encoding, not an exact
lossless pixel promise. PNG supports `none` or `deflate` compression.
`bit_depth=0` selects 16 bits for PNG/JPEG XL/TIFF or 12 bits for HEIF/AVIF.
JPEG XL supports `lossless=true` for exact **quantized transfer-coded** samples;
this is not lossless recovery of the original floating-point working pixels.
TIFF supports `none`, `deflate`, `lzw`, `packbits` and `zstd`; both TIFF and
PNG use lossless storage. Check the installed catalog's `tiff-packbits` and
`tiff-zstd` flags before selecting the additional TIFF modes. These modes
apply to SDR, linear HDR and PQ/HLG TIFF, including multipage export.
The TIFF matrix/TRC ICC fallback maps PQ to normalized luminance and HLG to
scene-linear samples. ICC CICP-aware readers (including ImageKit's TIFF path)
apply the correct absolute display reconstruction; generic ICC-only readers may
not reproduce the same HDR display appearance.

One linear working reference-white unit represents 203 nits by default.
`reference_white_nits` explicitly changes the luminance assigned during
encoding. PQ uses ST 2084, with `peak_luminance_nits=0` selecting 10,000 nits;
a nonzero peak sets the channel-luminance cap between the selected white and
10,000 nits. HLG uses the existing 1,000-nit reference-display model with gamma
1.2; a nonzero cap may be lower than 1,000 but cannot exceed it. This is an
encoding constraint, not a change to the reference display or mastering metadata.
`hdr_gamut_policy` selects `reject` (default; preserves strict behavior), `clip`
(independent channel limits) or `compress` (desaturate toward a luminance-matched
neutral for negative channels and proportionally reduce over-peak channels;
HLG additionally fits the inverse-OOTF scene range). Nonfinite samples always
fail. Compression here is an explicit gamut/peak operation, not a perceptual
tone-mapping guarantee. Tiny matrix rounding excursions are bounded. Negative linear
working RGB may be representable in Rec.2020; only the converted gamut is
checked. Linear and gain-map modes retain their previous reference-white
contract and reject nondefault luminance settings. Decoder normalization
continues to use 203 nits per working unit, so changing the reference white
changes decoded absolute luminance intentionally.

```vala
var settings = new ImageKit.ExportOptions ();
settings.format = "avif";
settings.dynamic_range = "hdr";
settings.hdr_representation = "pq";
settings.bit_depth = 10;
settings.profile = "rec2020";
settings.reference_white_nits = 203;
settings.peak_luminance_nits = 1000;
settings.alpha_mode = "preserve";
settings.metadata = "remove-all";
yield encoder.encode (source, destination, settings);
```

The worker annotates PNG cICP and TIFF ICC CICP before linearization, reads
original-profile RGB PQ/HLG JPEG XL stills using libjxl, and decodes primary
direct HDR HEIF/AVIF via libheif with explicit sample normalization. JPEG XL
native reading covers nonanimated, integer RGB(A) with Rec.2020/D65 original
color encoding and straight alpha, not arbitrary ICC/XYB or extra-channel files.
The new native paths have a 32 Mi-pixel bound; HEIF/AVIF and JPEG XL can
materialize bounded planes, while PNG/TIFF encoding processes rows. Existing
preview, source-pinning and publication limits remain. TIFF and JPEG XL
writers reopen their outputs to verify signaling and geometry. PNG reopens
its bounded header to verify metadata payloads and CRCs. Gain-map writes must
reopen as a gain map. Native codec qualification remains required.

#### Static HDR metadata and gamut policies

These additive fields are snapshotted and versioned in worker protocol 8.
Static metadata authoring targets direct HDR still PNG, TIFF, HEIF/HEIC and AVIF,
and direct PQ/HLG APNG. HEIF-family support requires the `heif-static-hdr`
worker fact; APNG requires `apng-static-hdr`; TIFF requires `tiff-icc-static-hdr`.

- `mastering_display`: `none` (default), `rec2020`, `display-p3`, `srgb`.
  Presets use D65; specify `mastering_min_nits` and `mastering_max_nits` explicitly.
- `max_cll_nits` and `max_fall_nits`: both zero to omit, or positive integer
  nits with MaxFALL no greater than MaxCLL. Set both to `-1` to request
  measurement on supported output paths; explicit positive values are not
  inferred from the peak cap. Mastering and content-light
  fields may be supplied independently.
- PNG emits standard mDCV and cLLI chunks before IDAT, with CRC validation.
  HEIF/AVIF attach the corresponding item properties with integer-nit content
  light fields and reopen the staged file to verify retention.
  The reader exposes decoded chromaticities and luminance in `image-details`
  (`hdr-mastering-red-x`, `hdr-mastering-min-nits`, `hdr-max-cll-nits`, etc.).
  Original private metadata is still omitted by `metadata="remove-all"`;
  explicit newly authored HDR metadata is not copied source metadata.

```vala
settings.format = "png";
settings.dynamic_range = "hdr";
settings.hdr_representation = "pq";
settings.bit_depth = 16;
settings.profile = "rec2020";
settings.metadata = "remove-all";
settings.hdr_gamut_policy = "compress";
settings.peak_luminance_nits = 1000;
settings.mastering_display = "display-p3";
settings.mastering_min_nits = 0.0005;
settings.mastering_max_nits = 1000;
settings.max_cll_nits = 800;
settings.max_fall_nits = 200;
```

Cycle 4 Priority 2 extends gamut and peak policies to direct-HDR animations
and TIFF page exports. The host checks `extended-sequence-hdr` before staging;
extended APNG inputs use individual frame staging. APNG accepts explicit
sequence-wide mastering and content-light values, writes them before acTL,
and verifies their CRCs and payloads before publication. AVIF also supports
explicit sequence-wide content-light values and independent frame metadata
with its qualified dependency; HEIF supports independent frame metadata.
JPEG XL uses its own native tone-mapping fields rather than CTA metadata. `retain_hdr_mastering=true` additionally
supports direct HDR APNG export from a native HDR APNG source. The staged
frames must carry the same valid mastering payload; explicit mastering
presets are incompatible with retention. Source content-light measurements
are omitted unless replaced by explicit output measurements. Linear TIFF
behavior is unchanged. TIFF and JPEG XL still decoding accepts structured
BT.709, Rec.2020 and Display P3 PQ/HLG RGB; HLG uses the declared primaries for
its reference-display luminance calculation. Bounded PNG gain-map interoperability
is implemented; unrestricted ICC.2 processing and additional timed metadata
carriers remain outside the implemented contract. See the gain-map
rendition-pair and colorimetric ICC sections for the implemented paths.
PNG, TIFF and HEIF/AVIF support explicit mastering retention between their
direct HDR still representations. Direct PQ/HLG TIFF stills and multipage
outputs support explicit mastering, content-light metadata and automatic
measurement (`max_cll_nits = max_fall_nits = -1`). TIFF uses the registered
ICC dictionary `MDCV` and `CLL` entries in the embedded profile; `tiff-icc-static-hdr`
is negotiated before staging. Each page receives its own measurements. Retained
mastering metadata must match one of the supported H.273/D65 mastering presets
when written to TIFF; otherwise the transaction fails rather than changing
chromaticities. Final TIFF assembly preserves the staged profiles and verifies
their fingerprints, while stale content-light measurements are not retained.
See [PNG 3 HDR metadata](https://www.w3.org/TR/png/#11cICP) and
[ICC v4 specifications](https://www.color.org/v4spec/).

### Dynamic range, precision and transparency

New applications can request output policies explicitly while existing callers
can continue using the previous properties and defaults.

| `dynamic_range` | Contract |
| --- | --- |
| `legacy` (default) | Use the existing `hdr` boolean. |
| `preserve` | Retain the decoder-reported source range; reject a destination that cannot encode it. |
| `sdr` | Tone-map HDR input before encoding; leave ordinary SDR input in its working range. |
| `hdr` | Use the available HDR encoding path, keeping extended samples without synthesizing highlights. |
| `fidelity` | Core negotiates an HDR-preserving destination, precision, color and metadata contract. |
| `fidelity-sdr` | Same negotiation with explicitly permitted SDR conversion. |

### Ordinary fidelity-first conversion

Omit settings when calling a single-destination ordinary encoder, or use
`ExportOptions.for_destination(destination)` to inspect or customize the
request. This resolves the case-insensitive filename extension against the
existing format identifiers and aliases (`apng` selects the PNG encoder).
Unknown extensions, empty extensions and names with no extension fail without
accessing the destination. A caller supplying explicit settings controls the
format independently of the filename, as before. `ExportOptions.for_conversion(format)`
remains available for explicit format selection. Existing `new ExportOptions()`
defaults remain ABI-compatible. These fidelity factories request
original dimensions, continuous alpha, automatic precision, lossless encoding
where the ordinary codec supports it, and compatible descriptive metadata.
For known SDR still-source precision, automatic selection chooses the smallest
ordinary supported depth at least as high as the source, or the destination
maximum if it cannot represent that precision. Ordinary JPEG remains eight-bit.
Unknown precision, HDR and heterogeneous sequences retain conservative defaults.
It does not mutate the request during export.

```vala
// Selected still, page or frame:
yield encoder.encode_document (document, destination);
// Whole source, preserving sequence membership and timing where supported:
yield encoder.encode_complete_document (document, sequence_destination);
// Inspect or customize before saving:
var settings = ImageKit.ExportOptions.for_destination (destination);
var plan = encoder.plan_conversion (document, settings);
yield encoder.encode_document (document, destination, settings, crop_recipe);
```

| Destination | Automatic HDR path |
| --- | --- |
| JPEG | JPEG Ultra HDR gain map |
| PNG, AVIF, HEIF | Direct PQ, at the highest supported depth |
| TIFF, OpenEXR | Linear floating-point stills |
| JPEG XL | Direct PQ for explicitly signaled HDR stills and animations; linear floating point for other HDR stills |
| PFM, Radiance | Linear, subject to destination precision and alpha capabilities |
| SDR-only formats | Reject HDR rather than silently tone-map |

Use `ExportOptions.for_destination(destination, true)` for an intentional
HDR-to-SDR conversion, or set the existing `dynamic_range = "fidelity-sdr"`
policy. If an opaque target cannot preserve transparency, call
`settings.set_composite_background(red, green, blue)` with encoded-sRGB
components in the range 0–1; the worker composites in linear light. Invalid
components do not change the request. Explicit `alpha_mode = "discard"` remains
available for callers that intentionally discard transparency. The worker checks actual pixels rather than
assuming an alpha-bearing source contains nonopaque pixels. Use explicit
`bit_depth`, `profile`, `lossless`, `quality`, or `hdr_representation` settings
when a particular encoding is needed; incompatible choices fail instead of
being silently overwritten. HDR-capable destinations may still reject colors
or luminance outside their representable range. The HDR gain-map JPEG path
requires an available Ultra HDR encoder and cannot retain transparency.

`EncoderRegistry.plan_conversion(document, settings)` returns a concrete
still-image settings snapshot for a selected document. This is useful for a
save dialog to explain the selected output representation and precision;
it is not an assurance that a codec is installed or that the actual pixels
and metadata can be encoded. Use the original fidelity request for export so
source identity and source-dependent planning are verified again. Sequence
exports negotiate the existing sequence writer contracts, whose SDR staging
is sRGB and whose per-frame metadata support is limited. `encode_complete_document()`
chooses the existing animation, multipage or still route from the document,
with no implicit conversion to a single still. A destination that cannot
represent the source sequence, or a timed preview without indexed access,
fails without publication. Explicit frame-range and collection-range calls
remain available. Multi-destination batches still require explicit settings;
there is no implicit mixture of per-file policies.

`metadata="compatible"` preserves bounded descriptive EXIF/IPTC/XMP fields
on supported SDR JPEG/PNG/TIFF/WebP paths; unrecognized structural or private
fields are omitted. It selects the existing native preservation or
metadata-free path on other targets, including direct HDR writers that do not
yet support descriptive metadata. ICC and HDR color signaling are independent
of descriptive metadata. Exact source ICC retention is attempted on compatible
RGB paths, and recognized CICP primaries receive named output profiles;
`rec2020-sdr` is a Rec.2020 profile with the BT.2020 transfer function.
Unsupported tagged Glycin fallback conversions still fail rather than
mislabeling decoded pixels. Explicit strict metadata/mastering retention
options remain available under their documented codec restrictions.

The explicit range property takes precedence over `hdr`. Source classification
is the existing decoder contract, not a guarantee of actual display luminance;
for example, OpenEXR is classified as HDR even when its values lie within SDR
reference white. SDR-to-HDR encoding preserves existing linear samples rather
than inventing highlight detail. This is not a new inverse-tone-mapping algorithm.
HDR-to-SDR conversion uses `tone_mode` (`automatic`, `highlights`, or `bright`)
and the existing luminance-preserving mapper. With explicit HDR-to-SDR output,
`profile="source"` selects sRGB instead of reusing a potentially HDR source
ICC profile. Other supported SDR profile names are `srgb`, `display-p3`,
`adobe-rgb`, and `prophoto` (GIF is limited to sRGB). HDR floating-point output
uses linear sRGB (`source` or `linear-srgb`); gain-map encoding uses the native
Rec.2020 HDR input representation (`source` or `rec2020`), with the base image
handled by the codec. Unsupported explicit profile combinations fail validation.

`bit_depth` still defaults to 16. Set it to zero to choose the highest supported
selectable depth of the resolved output mode. This is a target-format choice,
not source-bit-depth detection or added detail. A nonzero value must match the
mode's advertised selectable depths. Explicit gain-map requests require zero
because their precision is codec-defined; legacy gain-map requests continue to
accept the old depth field. Integer SDR, half/float HDR, and palette depths are
distinct representations, not equivalent measures of dynamic range. Existing
source-decoder precision checks and encoder range limits still apply.

| `alpha_mode` | Contract |
| --- | --- |
| `legacy` (default) | Keep existing codec-specific alpha behavior. |
| `automatic` | Preserve alpha on continuous-alpha paths; composite otherwise. |
| `preserve` | Preserve continuous alpha; reject meaningful transparency on opaque or palette-only paths. Entirely opaque transported alpha is accepted. |
| `composite` | Composite over `background_red`, `background_green`, and `background_blue`, then remove alpha. |
| `discard` | Remove alpha without blending; underlying RGB may become visible. |

Background values are finite encoded-sRGB components in [0, 1], with black
as the default. They are converted to linear light before compositing. White
is one SDR reference-white unit even for HDR output. Alpha is straight and
normalized; the operation follows resizing and tone mapping so the selected
background is not tone-mapped again. Explicit preservation on a format without
continuous alpha checks opacity (within a 0.000001 float tolerance) and rejects
fractional or binary transparency. The conservative JP2 contract does not
promise continuous alpha; GIF's legacy palette route is unchanged. Alpha
preservation is subject to target sample quantization and codec limitations.

```vala
var settings = new ImageKit.ExportOptions ();
settings.format = "jpeg";
settings.dynamic_range = "sdr";
settings.bit_depth = 0;
settings.alpha_mode = "composite";
settings.background_red = 1;
settings.background_green = 1;
settings.background_blue = 1;
yield new ImageKit.EncoderRegistry ().encode (source, destination, settings);
```

A source-dependent range request can pass static validation but fail after
probing the source. It never silently changes to the other range. Both native
and fallback exports share this policy. Incompatible settings and transparency
errors use `ImageError.EXPORT` and leave the destination unpublished. JPEG
coefficient transforms remain a separate legacy-range/legacy-alpha operation;
explicit range or alpha policy is incompatible with that transform.


`DecoderRegistry.render()` compares the existing source metadata stamp before
native decoding and after validated pixels are read. A detectable modification,
replacement, or deletion raises `ImageError.SOURCE_CHANGED`; the result is
discarded and the worker job is cleaned. Cancellation retains its GIO error,
and only unsupported or missing codecs permit Glycin fallback. Metadata stamps
detect observable changes; they do not provide an immutable file snapshot.

The encoded worker output must be a nonempty regular file of at most 256 MiB.
Core rejects an identical source and destination. For two native files, it also
rejects paths, symlinks, and hard links that refer to the same source inode.
For every native source, Core pins the inode before worker execution and
Bubblewrap binds it read-only for encoding. Before publication, Core checks
the pinned descriptor and the original pathname
against the regular file's preflight device, inode, size, and nanosecond mtime
and ctime. Detected changes and missing or invalid paths return
`G_IO_ERROR_BUSY`. Other metadata-query failures retain their mapped GIO
error. Reads can update atime without invalidating an export.

Other processes can still write to the pinned inode. Detection depends on
metadata the filesystem exposes, including timestamp resolution. Writes that
leave indistinguishable metadata, or that occur after the final checks, can
escape detection.

For a native destination, Core copies the encoded bytes through a buffer of at
most 256 KiB into private staging on the destination filesystem. It follows
destination symlinks to their referent, including a dangling final link. It
rechecks the resolved directory, link chain, and destination entry before
publishing, and fails if it detects a change. Creation uses an atomic no-clobber
rename and requires filesystem support for that operation. Replacement of an
existing file uses a descriptor-relative rename. Linux performs that rename
atomically but provides no inode-conditioned replacement, so a competing
directory entry change can still occur between the final check and the rename.
Other hard links to a replaced inode retain their previous contents.

A replacement requires write access to the existing file as well as permission
to stage and rename in its directory. Core preserves owner, group, ordinary
mode bits, and the Linux POSIX access ACL, and fails before publication if it
cannot apply required metadata. Replacement drops set-user-ID, set-group-ID,
and sticky bits. It discards old `user.*` attributes, file capabilities, and
security labels. The new inode uses filesystem-assigned security metadata.
New files use the process umask or the
directory's default ACL under the filesystem's usual creation rules.

Core synchronizes the staged file and checks its close before the rename.
Cancellation before publication discards staging. Cancellation after the
rename leaves the successful export in place. The rename provides atomic
visibility where supported. Synchronization covers the staged file. The directory
entry can still be lost after sudden power loss.

For other `GFile` backends, Core validates the complete encoded payload in
memory and rechecks the native source, if present, before opening an
asynchronous GIO replacement with no expected ETag or backup. It writes all
bytes and awaits the stream's close. Open, write, and close errors
propagate to the caller. A successful close confirms completion according to
the backend's contract. Later cancellation leaves that result valid.

The source can change while the asynchronous replacement is in progress.
GIO provides no universal abort or rollback for a replacement stream.
The backend controls visibility, atomicity, and durability. A transport error
or cancellation during finalization can occur after the server published the
file, so the destination state may be uncertain. A write failure can also leave
partial data on backends that publish buffered bytes during cleanup. Core makes
one replacement attempt. See the [non-native export verification](verification/verification-non-native-export.md)
for WebDAV results and backend limits.

Use `DecoderRegistry.inspect()` for the actual source format and
capabilities. `installed_codecs()` returns the runtime libvips operation
catalog. Its suffixes are discovery information. Decoder availability for
an individual input still depends on signatures and installed plugins. To
extend the worker stack, install an appropriate libvips plugin, or register
an implementation of `DecoderBackend` with an absolute worker executable and
a signature predicate. The core checks required capability flags when
selecting registered workers and again against the decoded manifest.

When a native decoder reports an unavailable or unsupported format, a
headless Glycin adapter negotiates the source signature and MIME aliases against
executable loader configurations across the XDG data directories. Glycin
starts its own Bubblewrap sandbox. The worker probes source metadata separately
and the fallback validates geometry, stride, precision and alpha. Tagged RGB
can use Glycin 1's Little CMS conversion, whose output color state is
unavailable through its public C API. An explicit source transfer the adapter
cannot interpret or an invalid ICC profile yields `COLOR_PROFILE`. Untagged
integer previews use an sRGB default. Applications can request
`ImageCapabilities.COLOR_MANAGED` to require a verified interpretation.
Glycin 1 can satisfy it for PNG carrying a validated sRGB declaration and
no competing ICC or CICP declaration, and for QOI that declares sRGB.
Linear QOI preserves the stored transfer and assumes sRGB primaries. Its
metadata reports that assumption and strict requests require declared
primaries. The PNG samples follow the loader's
sRGB contract. Tagged ICC previews rely on Glycin's internal Little CMS
conversion and carry an unverified provenance. The framework never
re-applies the source profile to those pixels. Assumed and unknown source
states remain separate in the metadata. Glycin 2.2 publishes frame color
metadata under a separate, unstable API, while this build targets Glycin 1.
Inspect `color_managed` and `color_diagnostic` on probes or documents.

Fallback previews use linear-light area filtering with premultiplied alpha.
`RenderOptions.nearest_neighbor` selects pixel sampling explicitly.
`render_region()` can re-decode a fallback input and crop at the requested
edge. The `REGION` flag identifies decoders that can read spatial regions
directly. `DecoderRegistry.render()` uses the same decoder negotiation.

`PreloadManager` considers up to four adjacent sources and retains at most
64 MiB of preview pixels. It uses ordinary decoder selection, including
registered workers, capability checks and Glycin fallback. Use
`new PreloadManager.with_registry(registry)` when foreground navigation
uses a configured registry. Both native and Glycin preload jobs enter
the shared scheduler below foreground opens, visible tiles and
thumbnails.

Use one manager per navigation session on the consumer's main context.
Starting a new batch or calling `clear()` cancels superseded work and
releases cached documents. Cache identity includes the source stamp and
serialized decode options, including page, preview size, HDR and required
capabilities. Foreground `open()` checks the current identity and uses
ordinary decoding on a miss. A failed preload is never cached.

## GtkBuilder

Register the type before loading a builder file or preparing a composite
template:

```xml
<object class="ImageKitView" id="viewer">
  <property name="fit-mode">contain</property>
  <property name="allow-zoom">true</property>
  <property name="allow-pan">true</property>
</object>
```

In Vala, call `ImageKit.ImageView.register_type()` and use
`yield view.load_file(file, options, cancellable)`. `load_file()` reports
observable loading, preview, ready and failure states. Stage a stream or
bytes with `ImageSource.from_stream()` or `from_bytes()` and pass it to
`load_source()`. Bounded consumers can set `DecodeOptions.allow_regions=false`
to suppress automatic GTK tile decoding and choose a small `preview_size`. A newer load cancels
an earlier one. Use `set_document()` or `set_texture()` when an application
already has suitable content. The viewer owns references to its current
document and texture until cleared or destroyed.

In C, include `majoris-image-gtk4.h`, call
`g_type_ensure (IMAGE_KIT_TYPE_IMAGE_VIEW)`, and use
`image_kit_image_view_load_file()` with
`image_kit_image_view_load_file_finish()`. Build the standalone C example:

```sh
cc builder.c $(pkg-config --cflags --libs majoris-image-gtk4-1) -o builder
```

For Vala, use the installed `majoris-image-gtk4-1.vapi` and
`majoris-image-gtk4-1.deps`. The XML demo can be built after installation:

```sh
glib-compile-resources --generate-source --target=demo-resources.c demo.gresource.xml
valac --pkg majoris-image-gtk4-1 demo.vala demo-resources.c -o majoris-image-demo
```

Observe `state`, `error-message`, `warning`, `current-page`,
`presentation-status` and `presentation-diagnostic` to provide surrounding
application controls. Use the UI thread for GTK properties and operations.
`actual_size()` targets one source pixel per surface pixel, including
fractional device scaling. The widget uses the application's GTK theme.

### Interactive crop surface

`ImageKit.ImageCropView` is a compositional GTK widget in ImageKitGtk 2.0.
It owns an `ImageView`, exposes it as the read-only `image_view` property,
and draws the selection over the existing HDR/SDR and tiled presentation.
Register `ImageCropView.register_type()` before constructing it through
GtkBuilder (`<object class="ImageKitCropView" id="crop"/>`).

```vala
var crop = new ImageKit.ImageCropView ();
yield crop.image_view.load_file (source_file);
crop.constrain_ratio (4.0 / 3.0);
crop.set_guide_mode ("thirds");
crop.set_auto_trim (true);
crop.set_straightening (12);
// Capture before opening a host save dialog.
var edit = crop.capture_edit ();
yield edit.export_still (destination);
```

`capture_edit(base_recipe)` pauses playback and captures the actual
`ImageView.selected_document`, not the initial animation document. A
`CropEdit` retains that immutable frame/page identity and a private recipe
copy. `create_recipe()` on the snapshot returns a new independent copy.
`export_still(destination, options?, cancel?)` delegates to the same original-pixel
encoder without requiring the host to pass the document and recipe separately.
`ImageView.export_still()` captures the currently displayed frame or page and
view rotation/mirroring at invocation; presentation scale, pan and monitor tone
mapping do not affect the output. It rejects empty, external-texture and
undeveloped preview states. Later navigation, crop changes or modifications to a returned recipe do not
change the captured edit. The encoder still verifies the source identity
and decodes original pixels at export time. A texture without a source,
undeveloped RAW, or a timed preview without an actual indexed selection
cannot be captured for export. The old `ImageCropView.create_recipe()` API
remains available for hosts managing document identity themselves.

`CropEdit.render_preview(edge=4096, tone_map=false)` renders the captured
recipe from the original selected pixels via `ImageDocument.render_edit()`,
with source identity checks and a bounded output edge. The live straightening
overlay shares the view's tiled renderer, including its alpha-safe tile masks
and SDR/PQ presentation state. Visible tile bounds are inverse-mapped through
the arbitrary angle as well as the quarter-turn and mirror transforms. The
live overlay is a geometric editing view, not a claim of pixel-exact export
resampling; the captured recipe preview uses the worker's export transform.

For media frames, use `yield crop.load_media_frame(frame, preview_edge)` or
`yield crop.load_media_source(frame_source, preview_edge)` and then
`crop.capture_media_edit()`. The preview uses the shared worker-validated HDR/SDR presentation policy,
and selection coordinates always refer to the original oriented frame.
`MediaEdit` retains the original transport and private recipe, preserving HDR
and source timing through `render_preview()` and original-pixel `export_still()`.
Omitted options infer fidelity settings from the destination basename; the
existing media export metadata and 203-nit reference-white policy applies.
`cancel_media_load()` cancels pending preview preparation; a replaced source
cannot receive obsolete results. An arbitrary external GDK texture remains
non-exportable. Media previews are bounded and may use HDR textures; they are not live video or full-resolution tiles.

The selection uses **integer pixel edges of the EXIF-oriented original image**.
`get_crop()` returns `false` when no image is ready; `set_crop(x, y, width,
height)` rejects invalid or incompatible geometry. Embedded RAW previews do
not enable cropping until full development is ready. An external texture can
be cropped geometrically but does not supply an exportable source document.
`constrain_ratio(0)` releases the aspect constraint; callers can pass `1`,
`4.0 / 3.0`, `3.0 / 2.0`, `16.0 / 9.0`, or any supported positive ratio.
`constrain_original_ratio()` uses the current oriented image dimensions.
Ratios are rounded to whole pixels. Constraints are measured before optional
arbitrary-angle straightening; automatic trim retains that pre-rotation ratio
within whole-pixel rounding. Rotation through 90 degrees refits a constrained
selection inside its previous bounds; zoom and pan never change the recipe.
A newly loaded source or page resets the crop, even at identical dimensions;
frame navigation with unchanged dimensions retains the crop geometry.

- Primary drag: move the selection, resize an edge or corner, or draw a new
  selection in the dimmed area.
- Touch crop mode (default): one-finger drag moves, resizes or draws a crop,
  with a larger hit region and larger visible handles after touch input.
  Set `touch_navigation=true` to delegate touch pan and pinch zoom to the
  existing viewer. The host may expose a mode toggle. Simultaneous crop and
  pinch is not promised while crop mode owns the touch gesture.
- Middle-button drag or Ctrl+arrow: pan. Scroll, plus/minus, and zero retain
  zoom and fit controls (subject to the child view's interaction flags).
- Arrow keys: move by one image pixel along the crop axes; Shift+arrow
  resizes the corresponding right or bottom source edge by one pixel.
- Enter emits `apply_requested`; Escape clears crop, ratio and orientation
  and emits `cancel_requested`. The host decides whether to close or save.
- `show_guides` toggles the grid. `set_guide_mode()` selects `thirds`,
  `quarters`, `golden-ratio` or `center`. Guides are aligned to the output.
  `crop_changed` reports changed pixel bounds, orientation or straightening
  policy. Host controls can bind to `has_selection`, `aspect_ratio`,
  `straighten_angle`, `guide_mode`, `auto_trim` and `touch_navigation`.

`create_recipe(base_recipe)` returns an independent `RenderOptions` snapshot,
retaining source interpretation and sampling settings but replacing crop, quarter turns,
mirrors and straightening. The worker applies these operations in that order.
`set_straightening()` accepts -45 to +45 degrees. At nonzero angles the
widget rotates the existing presentation texture around the image center;
source handles follow the angle and pointer positions are inverse-rotated
before modifying source geometry. The axis-aligned output guide shows the
rotated bounding rectangle, or the centered trimmed rectangle when
`auto_trim` is enabled. The dimmed area distinguishes removed pixels.
Live arbitrary-angle mode uses the existing preview texture (including its
HDR/SDR presentation decision), not full-resolution tiles. Orthogonal mode
keeps tiled rendering. Preview raster sampling and viewport clipping are not
pixel-exact predictions of the exported image. The worker performs the final
full-resolution rotation.

Automatic trimming is opt-in. `get_output_size()` reports exact pre-resize
output dimensions for an auto-trim crop or a zero angle; for nonzero angles
without trimming it returns false. Version-3 `RenderOptions` carries the
`straighten_crop` flag. The shared `RenderOptions.straightened_size()`
calculation uses the inverse rotation inequalities for a centered inscribed
rectangle, preserving the initial oriented crop ratio up to integer
rounding. It includes a conservative two-pixel source-edge inset to allow
rotation raster rounding and interpolation. Too-small selections are rejected
rather than silently producing an invalid crop. The worker converts to linear
light before interpolation and relies on libvips affine rotation to premultiply
and restore straight alpha exactly once. Optional trimming then crops the centered
interior. This does not remove existing transparent source content.
Legacy version-1/2 recipes retain their existing expanded rotation behavior.
Processed fallback geometry previews stage the selected original-resolution
rectangle in private file-backed storage, apply rotation and trim, and then
downsample. They do not depend on the document thumbnail dimensions. SVG region
previews retain scalable rendering for orthogonal geometry; arbitrary-angle
rotation uses the nominal source raster before downsampling. Full-resolution
export uses the source dimensions. Legacy normalized crop rounding is retained.
The widget never writes files or creates a full-resolution pixel copy while
selecting. The application owns save dialogs, aspect-preset controls, pixel
entry fields and final export decisions. Use all GTK calls on the main context.

### Frame and page selection surface

`ImageKit.ImageFrameSelector` composes an existing `ImageView` with native GTK
playback, first/previous/next/last navigation, an index timeline, an exact
numeric entry, a filmstrip, elapsed-time navigation, repeat preferences, range
controls, and selected-image/range save actions. The UI uses one-based image
numbers; API indices are zero-based. Animation-only controls are hidden for
still and multipage sources. Unavailable sequence previews cannot be saved as
selected frames.

Register `ImageFrameSelector.register_type()` before using GtkBuilder
(`<object class="ImageKitFrameSelector" id="selector"/>`). For example:

```vala
var selector = new ImageKit.ImageFrameSelector ();
yield selector.image_view.load_file (source_file);
yield selector.select_index (1); // Second frame or page.
var selection = selector.selected_document;
if (selection != null) {
    var options = new ImageKit.ExportOptions ();
    options.format = "png";
    yield new ImageKit.EncoderRegistry ().encode_document (
        selection, destination, options);
}
```

The filmstrip reuses at most seven 128-pixel-edge thumbnail slots and a
32-entry least-recently-used texture cache. A separate browse scale and
`browse_index(index)` move the window without decoding a foreground image.
`thumbnail_index` is the zero-based requested center, clamped for the actual
window; navigating to an image resumes following the presentation. One decode
lane drains canceled requests before starting the next window. Source replacement
and unmapping clear the cache; foreground selection and playback pause loading.
HDR thumbnails are tone-mapped for SDR preview only. The decoder may still
need to materialize source frames internally; the bound applies to retained
preview textures, not the entire codec process. `ImageDocument.open_preview_index()`
provides the same source-verified indexed preview contract to other consumers:
request an edge from 1 to 256 pixels. Original geometry and selected index are
retained, but its preview is deliberately small. Export the document through
`EncoderRegistry` to recover the original-resolution pixels.
Native indexed results may be reused for identical source-stamped index and
preview-edge requests (up to 16 entries and 64 MiB of preview bytes per owning
document). The source is checked before a cache hit. A retained child does not
recursively retain another indexed cache. Custom and Glycin cursor paths
retain their existing decoding behavior. These caches do not alter exports.

#### Time navigation and playback

The time scale becomes available after indexing any verified prefix. **Build time
 timeline** and **Index more frames** scan at most 64 additional frames per click.
`extend_timeline(frames=64)` accepts 1–1,024 additional frames, while
`prepare_timeline()` completes the entire index on explicit request. Both resume
from the last verified boundary, pause playback, and preserve completed entries
on cancellation. Source replacement discards the table. The table permits the
manifest maximum of 100,001 frames (about 800 KiB of integer boundaries), but
codec limits may be lower. For supported native APNG, GIF, WebP, JPEG XL,
AVIF and HEIF routes, `ImageDocument.read_frame_durations()` reads a bounded,
source-verified container timing table in one isolated operation, without
materializing a raster for each frame. It checks the frame count and the
currently opened frame's timing against the decoder manifest. The result is a
copy of the source-stamped timing table; it does not certify all compressed
raster data. Unsupported routes continue to use one-pixel source-verified
previews. The table sums positive durations in microseconds and rejects known
discontinuities exceeding 1 ms. `indexed_frame_count` and `indexed_duration_us`
describe the indexed timing prefix; `timeline_ready` and
`total_duration_us` describe completion, with total duration -1 until complete.
`position_us` returns the start of the displayed frame if indexed, otherwise -1.
Total duration excludes repeats. The timestamp API uses half-open intervals:

```vala
yield selector.prepare_timeline ();
yield selector.seek_timestamp (40000); // Frame containing 40 milliseconds.
selector.image_view.configure_playback (0.5, "repeat");
```

`seek_timestamp()` extends the index only until the target is covered or the
sequence ends, and rejects a timestamp outside `[0, total_duration_us)`. The
partial time slider selects within the verified prefix; its far-right endpoint
selects the final indexed frame. `configure_playback()` accepts rates from 0.25 to 4 and repeat modes
`source`, `once`, and `repeat`. Defaults preserve the source repeat behavior and
normal speed. Changing repeat mode starts a new repeat count from the current
frame. Preview playback uses the existing minimum 10 ms timer delay and may
stall when decoding cannot keep up. These preferences do not alter source
frame durations, loop metadata, or encoded output.

#### Captured ranges and save integration

Use `set_index_selected(index, true/false)` or **Include current** to maintain
an independent still selection (at most 1,024 distinct images, in inclusion
order). `capture_indices()` returns an immutable `IndexedSelection` with
`document`, `count`, and `get_index(position)`. The separate
`indices_save_requested` signal carries the capture, and `export_stills()`
forwards it to `EncoderRegistry.encode_indexed_sequence()`. Indices and
corresponding destinations are validated before publication; completed stills
remain published if a later one fails. Independent selections do not modify
range endpoints and do not synthesize new animation timing or collection order.


Connect `save_requested(ImageDocument selection)` to a host save workflow.
`request_save()` pauses playback and emits that signal with the displayed
selection captured before opening any dialog. It returns false while a
selection is pending or no eligible source document is displayed. Retain the
signal argument through the save dialog; later navigation does not change it.

Start and end entries and separate draggable GTK scales select an inclusive range, with markers on the index
and time scales. `set_range(first, last)` uses zero-based inclusive endpoints;
`capture_range()` returns a `SequenceSelection` holding the original document,
`first_index`, `count`, and `animated` independently of subsequent navigation.
A new source resets the range to the full sequence, while selector-owned page
navigation preserves the range. `request_range_save()` pauses playback and emits
`range_save_requested(SequenceSelection)` for a stable selection. The host
chooses animation export or batch still extraction. For example:

```vala
selector.set_range (1, 2);
var range = selector.capture_range ();
var settings = new ImageKit.ExportOptions ();
settings.format = "webp";
settings.dynamic_range = "sdr";
settings.bit_depth = 8;
settings.profile = "srgb";
settings.metadata = "remove-all";
yield new ImageKit.EncoderRegistry ().encode_animation (
    range.document, destination, range.first_index, range.count, settings);
```

For page ranges or still extraction use `encode_sequence(range.document,
range.first_index, destinations, settings)` with one destination per image.
Range selection does not bypass encoder restrictions: the current animation
API requires at least two frames. APNG, multipage TIFF and batch extraction
allow up to 1,024 images per call; GIF, WebP, AVIF, HEIF and JPEG XL retain 128. The application
owns destination selection, codec settings and error presentation, and may use
the registry's `sequence_progress` signal. ImageKit still verifies the original
source before export, and a stale capture is rejected. No export is started by
the widget itself. Video-backed motion-photo playback and frame extraction
belong to the media library.

`select_index()` is asynchronous and validates index bounds. Concurrent
selector requests return `IOError.PENDING`; `cancel_selection()` cancels
selector-owned navigation and time scans. Slider/spin changes are coalesced for
120 ms, and navigation is disabled during an active selection or timing scan.
Source replacements discard queued requests and time tables. Page navigation
inherits `ImageView.set_page()` state/error behavior. Use all calls and
notifications on the GTK main context. The host must not initiate competing
navigation through the child while a selector request is in progress.

### Input and accessibility

The wheel policy is local to each view. `ScrollZoomMode.ALWAYS` is the
default. Use `CONTROL` inside a scrolling pane, or `DISABLED` to give
the surrounding UI every wheel event. Plain and horizontal scroll,
unrelated modifier combinations, and attempts to zoom past a limit propagate
when the viewer does not handle them. GTK pinch gestures remain available
in all three modes. `allow_zoom` controls interactive wheel, pinch, and
keyboard zoom.

```xml
<object class="ImageKitView" id="preview">
  <property name="scroll-zoom-mode">control</property>
  <accessibility>
    <property name="label" translatable="yes">Image preview</property>
  </accessibility>
</object>
```

The view exposes GTK's image accessibility role and the standard busy
state during loading. The host can supply a persistent label using GTK
accessibility properties, and a per-image description using
`accessible_description`. Source replacement and `clear()` retire the
old description. A description configured while the viewer is empty
applies to its first image. Page changes retain the description.
The generic description is “Image preview” when content is displayed.
The view does not derive descriptions from file paths or EXIF fields.

```vala
view.scroll_zoom_mode = ImageKit.ScrollZoomMode.CONTROL;
yield view.load_file (selected_file);
view.accessible_description = description_for_selected_image;
```

Use Tab or click to focus the viewport. `+` and `=` zoom in, `-` zooms out,
`0` fits the image, and the arrows pan. The keypad zoom and fit equivalents
also work. Disabled actions, arrows at a pan limit, and unrelated shortcuts
propagate. Applications can observe `state`, `warning` and `error-message`
to provide status UI. Test screen-reader announcements and physical pinch
gestures with the target desktop session.

### High-resolution viewport tiles

The view draws its base preview while tiles arrive. It enumerates the
complete visible source rectangle, including rotated and flipped views
at fractional zoom or device scale. It queues visible tiles nearest the
center first, followed by up to two neighboring tiles. Each view runs
at most two tile jobs, including jobs that are still winding down after
cancellation. Replaced sources and presentation generations cannot
publish stale tiles.

The cache reserves a square float32 RGBA allocation for every tile,
including overlap. It charges up to 256 MiB for the usual warm cache
and expands its visible working set to a 704 MiB limit for large
viewports. It evicts unused textures before evicting visible work.
The workspace admits up to 256 tile entries. When estimated padding
and the requested pyramid level would exceed either budget, the
planner first tries display-scale sampling, then coarsens the level
until the entire viewport fits. The limits apply to cache allocations.
Worker buffers, the base preview and renderer-owned resources are
accounted for separately. Ordinary 5K and 8K raster viewports fit the
full-resolution grid. Overlap, clipping and the existing preview mask
preserve transparent compositing during progressive rendering.

### Animation and external textures

Playback requires a confirmed multi-frame document. The viewer decodes
GIF, WebP, AVIF, HEIF and JPEG XL frames with `ImageDocument.open_frame()`. APNG uses
Glycin's composited buffers through that same API, from its first frame.
When Glycin cannot provide a compatible frame, the view retains the still
preview with an animation diagnostic. The viewer has no separate streaming
GDK texture path. Frame presentation uses the same float buffer, HDR policy,
texture factory, and generation checks as still images. Indexed APNG
requests may replay earlier source frames inside Glycin. The viewer keeps
one prefetched frame and cancels obsolete requests.

`set_texture()` retains the original GDK texture and its declared color
state. An sRGB texture reports SDR. Linear sRGB, Rec. 2100 PQ, linear Rec. 2100,
and other color states are reported as `EXTERNAL_UNVERIFIED`. Rec. 2100 tags
set `hdr_source` and describe the input encoding. The actual HDR range and
monitor output remain unverified. GTK draws the original texture using its
color state. The view needs an `ImageDocument` for its own tone mapping and
source-resolution tiles.

The internal explicit-state constructor accepts prepared straight-alpha
float32 RGBA and the GDK color state describing those samples. SDR textures retain the linear-sRGB fallback. A cancellable background
conversion prepares PQ, reference-relative linear BT.2020, reference-display
HLG, or Display P3 samples before creating the matching GDK texture. No
linear sample is merely retagged.

## HDR and format coverage

The worker converts source ICC or known CICP color descriptions into linear
sRGB, using 203 nits as reference white for PQ and the reference 1,000-nit
HLG OOTF. Reinhard luminance compression and gamut mapping produce SDR
presentation. With GTK 4.18 or later, `GDK_DEBUG=color-mgmt` set before GTK
initialization, and a compatible Wayland compositor, the view observes the
surface's preferred color description. Complete compatible parametric feedback permits `AUTOMATIC` and
`HDR_PREFERRED` to submit PQ, extended-linear or HLG HDR textures. SDR sources
can use a wide-gamut output encoding when compatible feedback is available.
HDR-to-SDR presentation also maps directly into negotiated P3 or BT.2020
rather than first compressing colors into sRGB. The additive read-only
`ImageDocument.tone_mode` property reports the retained decode setting; it
keeps preview, animation and tile tone mapping consistent. These settings
do not alter original source pixels or the export policy.
`HDR_SUBMITTED` indicates successful submission to GTK, not measured scanout.
`SDR` forces tone mapping. Without the required feedback, `AUTOMATIC` reports
`SDR_TONE_MAPPED` and `HDR_PREFERRED` reports `HDR_UNAVAILABLE`, with both using
SDR pixels. `NATIVE_HDR` remains reserved for an independently verified path.

The view retains the extended-range document. `ImageDocument.render_preview()`
can tone-map the retained float pixels in the worker without reopening the source.
Base preview, animation frames, tiles and media crop previews share one conversion and color policy.
Material mode changes cancel obsolete conversions, invalidate incompatible tiles,
and publish the replacement preview and tile policy together. Equivalent policies
reuse existing pixels; a bounded SDR still preview can be reused on downgrade.
Monitor changes, preferred-description changes and remapping re-evaluate output.
See [HDR presentation](hdr-presentation.md) for the supported profile and limits.

Use `open_frame()` or `ImageView.seek_frame()` for indexed frames.
`frame_timestamp_us` and `frame_duration_us` expose the native track timeline.
A loop count of zero means indefinite playback. A count of one plays once. GIF and WebP use the existing native decoders. Native APNG supports bounded
composited sRGB and Rec.2020 PQ/HLG frames; Glycin handles other supported SDR
profiles. JPEG XL uses libjxl coalescing for supported integer animation
profiles. The full build requires libavif 1.1+ and compatible libheif 1.23
sequence APIs and plugins. HEIF selects only image-sequence tracks, never
video tracks. The public frame count and timestamps describe one
presentation cycle, and the GTK scheduler applies whole-cycle repeats.
Bounded unit-rate edit lists can trim and reassemble media intervals,
including transparent empty intervals. A finite repeat of the complete
media timeline can end in a clipped cycle when movie and track timescales
agree. Nonzero composition offsets, non-unit rates and incompatible repeat
patterns return a timeline diagnostic. Libheif handles frame emission and
duration within the supported cycle. Track scans, frame sizes and queued
previews are bounded. An HEIF input without a compatible track backend may
supply a still preview with a diagnostic.

| Format | Decode backend | Still | Animation / pages | Precision and HDR | ICC | Region | Thumbnail | Encode |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| JPEG | libvips JPEG | Yes | — | SDR; libuhdr gain map | Yes | — | Yes | JPEG, required gain map |
| PNG / APNG | libvips PNG, native composited frames, Glycin | Yes | APNG native/fallback | 8/16-bit SDR; 16-bit direct PQ/HLG HDR | ICC or cICP | — | Yes | PNG/APNG SDR and direct HDR |
| GIF / WebP | libvips | Required | GIF and WebP | SDR | WebP where present | — | Yes | Required still encoding; timed output |
| TIFF | libvips TIFF | Yes | Pages | 16-bit and float HDR | Yes | Tiled | Yes | TIFF |
| JPEG 2000 | libvips JPEG 2000 loader | Required | — | High depth | Loader-dependent | — | Yes | Required 8/16-bit baseline; explicit reversible 10/12-bit and gray/boxed alpha layouts |
| JPEG XL | libvips and libjxl | Required | Coalesced integer animation | Float-aware still HDR; PQ/HLG animation | Native ICC for stills | — | Yes | JPEG XL still and animation |
| HEIF / HEIC / AVIF | libvips, required libheif plugins; sequence extensions | Required | Timed tracks; still collections where decoded | High depth, PQ/HLG and gain maps | ICC or NCLX | — | Yes | Required SDR, direct PQ/HLG and gain-map still output; SDR/PQ/HLG image sequences |
| OpenEXR | Native OpenEXR | Yes | Multipart | Float HDR | Native chromaticities | Yes | Yes | OpenEXR |
| SVG / SVGZ | librsvg | Yes | — | Rasterized SDR | — | Yes | Yes | — |
| RAW families | LibRaw | Camera-dependent | — | Embedded preview or 16-bit development | Camera profile and native workflow | — | Camera-dependent | Developed image to installed savers |
| Radiance HDR / RGBE | libvips Radiance loader | Required | — | Shared-exponent HDR | Working RGB assumption | — | Yes | Required HDR RGBE writer |
| PFM | libvips portable loader | Required | — | Float32 HDR | Working RGB assumption | — | Yes | Required float32 PFM writer |
| PBM / PGM / PPM / PNM | libvips portable loader | Required | — | 1/8/16-bit SDR | Assumed RGB/gray | — | Yes | Required portable writers |
| BMP, ICO, QOI, TGA, DDS | Required MagickWand raster adapter | Required | ICO image selection | Integer SDR | Valid RGB ICC or assumed sRGB | Crop via re-decode | Yes | Required 8-bit SDR writers |
| PAM, Farbfeld | Required MagickWand raster adapter | Required | Still | 8/16-bit SDR; Farbfeld 16-bit RGBA | sRGB output | Crop via re-decode | Yes | Required still writers |
| PCX, XBM, XPM, WBMP | Required MagickWand raster adapter | Required | Still | Monochrome, palette or RGB8 | Assumed sRGB | Crop via re-decode | Yes | Required still writers |
| PSD, PSB | Required MagickWand raster adapter | Required | Flattened composite | 8/16-bit SDR | Valid RGB ICC or assumed sRGB | Crop via re-decode | Yes | Required RGB/RGBA composite writers |
| ICNS | Native icon directory | Required | PNG and legacy RGB entry selection | 8-bit SDR output | Valid RGB ICC or assumed sRGB | Crop via re-decode | Yes | Required single-icon writer |
| KTX, KTX2, ASTC | Native texture adapter / astcenc | Required | Single 2D level | RGBA8 SDR | sRGB | Crop via re-decode | Yes | Required single-level writers; KTX2 optional zlib/Zstandard |
| Other recognized raster families | Installed decoders | Per-file | Per-file | Decoder-specific | Decoder-specific | Per-file | Per-file | Outside baseline |

Conditional entries require the named installed backend and a compatible input.
`installed_codecs()` reports backend potential and `thumbnail_mime_types()`
lists configured thumbnail families. Inspect each file for actual capabilities.

### Physical HDR validation

On a Wayland compositor and monitor with HDR enabled, start the application
with `GDK_DEBUG=color-mgmt` before initializing GTK. Open the 10-bit PQ AVIF
and OpenEXR fixtures. Compare automatic, SDR and HDR-preferred policies, zoom
into tiles, move the window to an SDR monitor and back, and remap the window.
The software result is `HDR_SUBMITTED` for compatible PQ feedback, otherwise
SDR fallback. Set `IMAGEKIT_REQUIRE_HDR_SUBMISSION=1` when executing the existing
Wayland view lifecycle test on a known compatible HDR session to require the PQ
path. Independently confirm the compositor's active surface color description,
transfer, monitor mode and measured luminance patches before claiming physical
HDR scanout. The hardware portion requires a suitable real Wayland session.

### Independent consumers

`examples/files-preview.vala` loads staged streams and bounded previews while
independently reading metadata and requesting thumbnails. It tests rapid
selection changes, cancellation, remapping and an unsupported selection.
`examples/photos-viewer.vala` exercises full-quality document loading,
zoom/pan, regions from a 200 MP TIFF, HDR page navigation and PNG export.
Both compile using the installed public VAPI:

```sh
valac --pkg majoris-image-gtk4-1 files-preview.vala -o files-preview
valac --pkg majoris-image-gtk4-1 photos-viewer.vala -o photos-viewer
./files-preview rgb16.png multipart.exr [camera.raw]
./photos-viewer large.tiff multipart.exr exported.png [camera.raw]
```

Run `python3 tests/release/installed_consumers.py /absolute/build/tests/large.tiff` with
the five installed packages, Xvfb,
Vala and Python GI. For the Photos workflow, place the generated
`build/tests/large.tiff` in the external fixture directory beside the other
inputs. The optional RAW input uses the same public viewer API.

## Thumbnail cache

Request 1–1024 pixels on the long edge, using the desired device-pixel size for
high-DPI clients. `generate_page()` includes the page in the cache key.
All applications share `$XDG_CACHE_HOME/majoris-image/thumbnails-v2`. Keys
use URI, file identity, ETag, size, modification and change times. Writes
use a private, same-directory staging file, flush it, rename it atomically,
and flush the directory. Corrupt PNG chunk CRCs trigger regeneration.
A cancellable advisory lock coordinates cache misses across processes.
4,096 stable lock stripes bound lock-file growth, with unrelated hashes
normally able to proceed in parallel. A lock holder rechecks the cache and
source stamp before generation and publication. Lock release on process exit
allows retries, and eviction respects active locks and reaps unpublished
staging files.

The desktop entry invokes the same service with `%u %o %s`. For sources that
provide modification timestamps, generated PNGs include the URI and mtime.
The desktop thumbnail manager owns placement and validation in its shared
thumbnail directories. The Debian package generates one system descriptor from the native
catalog plus the installed system Glycin loaders. File triggers on loader
configurations, decoder plugin directories and shared MIME definitions
refresh it during package transactions. Removal cleans up the generated
file. Standalone Meson installs ship a reproducible JPEG, PNG, TIFF and
OpenEXR baseline. The direct API also considers the current user's
Glycin configurations. A MIME entry describes a decoder family. The
thumbnailer validates the actual input, camera and color profile before
publication.
See the [Freedesktop Thumbnail Managing Standard](https://specifications.freedesktop.org/thumbnail/latest/).

## Worker protocol and security

Only register worker executables from trusted software. Format parsing is
untrusted and always takes place in Bubblewrap. The parent mounts the source
read-only, isolates the network and process namespaces, limits address space,
CPU time, file size and open descriptors, and kills the sandbox on timeout or
cancellation. It stages remote input privately, validates fixed pixel geometry
and byte count, and removes work directories. Sandbox startup errors are
observable and fail closed.

The executable receives `OPERATION SOURCE OUTPUT REQUEST EDGE`. The JSON
request contains `version`, `transform`, and `options`. Version 1 remains
valid for legacy requests; version 2 is required when new export policies or
automatic depth are used, so a mismatched older worker cannot silently ignore
those settings. Version 3 is required for selected-image exports; it includes
an explicit `export-selection` (frame or page) and zero-based `options.page`.
Version 4 uses `export-selection: "animation"` for the `export-animation`
operation and a private normalized IAS1 frame stream. The stream is big-endian:
32-bit magic `0x49415331`, frame count, loop count, then one positive delay in
milliseconds, PNG byte length, and exact PNG payload per frame. Both sides
bound sizes and canvas geometry; the worker requires a default transform and
normalized output settings. Older workers reject version 4.
Version 5 carries representation and luminance settings, including selected
image exports and PNG HDR/preserve requests. Use a matched Core and worker;
older PNG preserve requests must be migrated to the matched request version.
Version 6 requires a version-3 crop recipe and an explicit boolean
`straighten-crop` field; it composes with selected-image and HDR policies.
The older request versions cannot silently ignore the automatic trim policy.
The catalog and manifest schemas remain version 1.
Relevant operations
include `probe`, `decode`, `tile`, `thumbnail`, `export`, `export-buffer`,
`export-animation`, `export-staged`, `render-buffer`, `codecs` and `encoders`. Probe
writes a UTF-8 manifest with `protocol-version: 1`; decode also writes
`/job/image.json`. Float output has a four-byte `MIF1` magic, big-endian
32-bit width and height, then exact-length native-endian float32 RGBA. The
parent bounds output size and accepts regular files only. Worker errors
are one JSON diagnostic with `kind` and `message` on standard error. An
optional `stage: "export-source"` marker distinguishes eligible export input
failures. `kind: "export-failure"` preserves the export error category for
encoding/policy failures, rather than triggering decoder fallback. The `export-buffer`
operation reads validated MIF1 pixels and invokes the same export engine.
The additive `export-staged` operation accepts MIF2 only, with the same
12-byte header and native-endian RGBA layout as MIF1 but a separate 1 GiB
export-only limit. It requires `/metadata-source`, a read-only private source
snapshot, and original-pixel request settings. Older workers cannot handle this
operation; use matched Core and worker builds. Existing request versions 1–5
remain unchanged for legacy recipes; version 6 adds automatic trim. Version 7 uses `export-selection="sequence"` with the existing `export-animation` operation for normalized APNG/AVIF/TIFF IAS1 streams. TIFF records carry zero delay and loop count. Older workers reject version 7. Version 8 adds the extended HDR still policies,
including direct JPEG XL/TIFF, gamut mapping, HLG output caps and static metadata.
Run `meson test` for failure, cancellation, response validation and
source-protection coverage.

## Consumer migrations

Photos can use `RenderOptions` and `EncoderRegistry` for view and export
processing, and keep its edit history, thumbnail display, and catalog in the
application. Files can embed the view for its preview pane, pass a cancellable
per selection, and use the headless thumbnail and probe APIs from list views.
Headless consumers can link just the core and install the worker.

## Regression tests and measurements

`meson test -C build --print-errorlogs` runs native numerical color and EXR
checks, public headless and GTK consumers, and worker fault injection.
The 200 MP TIFF is generated at build time from an equivalent Photos
regression and exercises preview memory limits and a corner-region read.
The GUI tests use Xvfb when available. Native orientation tests use
asymmetric images with all eight EXIF orientations. For RAW coverage,
configure `-Draw_fixtures=/absolute/path/to/raw-only-directory` with licensed
camera inputs. The optional test checks preview and developed precision,
process options, thumbnails and the original file checksum. The
[raw.pixls.us catalog](https://raw.pixls.us/) supplies CC0 samples.
Physical HDR output and additional HEIF track codecs require external validation.

For repeatable local measurements, build the benchmark and use a local image:

```sh
export MAJORIS_IMAGE_WORKER="$PWD/build/src/worker/majoris-image-worker"
/usr/bin/time -v build/tests/benchmarks/majoris-image-benchmark open tests/fixtures/rgb16.png
/usr/bin/time -v build/tests/benchmarks/majoris-image-benchmark tile build/tests/large.tiff
```

Benchmark modes are `open`, `full` (up to a 4096-pixel edge), `tile`,
`thumbnail`, `hdr-sdr`, `raw-preview` and `raw-develop`.
Use a fresh `XDG_CACHE_HOME` for uncached thumbnail measurement. For zoom and
pan, use the GTK demo with the generated 200 MP TIFF and profile compositor
frame times through Sysprof on the target desktop.

See the [test guide](TESTING.md) for fixture staging, test suites, and release qualification.

## Lossless JPEG export (2.0.1)

`EncoderRegistry.encode()` with JPEG format and `ExportOptions.lossless=true`
performs a perfect TurboJPEG coefficient transform in the isolated worker.
Only `RenderOptions.turns` may differ from defaults. Scale, dimensions, HDR,
profile conversion and metadata filtering are rejected. The source profile and
metadata are retained; orientation is normalized and stale EXIF thumbnails are
removed. Unaligned edges that cannot be transformed perfectly raise
`ImageError.UNSUPPORTED`; no crop or re-encode fallback occurs. Explicitly
setting `lossless=false` selects ordinary encoding, which can lose quality.
The existing source pin, identity checks, cancellation and separate-destination
publication apply to both paths. Hosts must obtain consent before falling back
to JPEG re-encoding. Quality and bit-depth settings do not quantize coefficients
in the lossless path. The worker bounds compressed input and output to 256 MiB;
its address-space and CPU limits also apply to coefficient storage.


### Source metadata retention (worker protocol 11)

`ExportOptions.retain_page_metadata` and `retain_hdr_mastering` default to
false. They opt into source-dependent retention rather than silently copying
container-wide tags. TIFF-to-TIFF selected still and multipage output may use
`retain_page_metadata=true` with `metadata="preserve"`, `"remove-gps"`, or
`"remove-identifying"`; `remove-all` with this flag is invalid. Descriptive
fields and supported source RGB ICC are page-local. The selected TIFF page
metadata is exposed in `page-descriptive` with `page-index` for multipage TIFF.
`retain_hdr_mastering=true` with direct HDR still PNG, HEIF/HEIC or AVIF and
`metadata="remove-all"` retains validated source mastering coordinates and
luminance across these containers; the caller must not also set a mastering
preset. HEIF/AVIF require the `heif-static-hdr` worker fact. Source cLLI is not carried forward; new explicit content-light
values can be supplied. Direct HDR APNG-to-APNG sequences additionally require
the `apng-source-mastering` worker fact. Other animation/collection metadata
policies remain unchanged. The encoder catalog exposes `source-metadata`, `page-metadata-retention`
and `source-mastering-retention` facts for the compatible worker. See
[metadata preservation](metadata-preservation.md) for the allowlist, ICC and
privacy contract and remaining limitations.

## Independent HDR rendition pairs

Use `EncoderRegistry.encode_gain_map_pair(sdr, hdr, destination, base_transfer, cancel)`
with two aligned linear sRGB RGBA `PixelBuffer` instances. Both buffers use
203 nits per working-light unit; SDR RGB samples must be in [0, 1] and HDR
samples must be nonnegative and within the selected representation. Alpha must
match exactly. The `base_transfer` argument is `srgb` (default), `pq`, or `hlg`
(Rec.2020, 1,000 nits, system gamma 1.2). The signed three-channel gain map
supports channels that become darker as well as brighter. Inputs are not tone
mapped, resized, or metadata-transferred. The 160 MiB combined encoded-raster
budget applies before container assembly. Nonfinite, invalid, or out-of-range
samples fail rather than clip. The old six generated-rendition profiles are
unchanged. The destination extension is case-insensitive: `.png` and `.jxl` select the
PNG and JPEG XL carriers with protocol 14/15 validation. `.jpg`/`.jpeg`,
`.heif`/`.heic`, and `.avif` select the libuhdr carrier with the existing
protocol 5 representation contract. These three carriers require `srgb`,
fully opaque samples, aligned dimensions of 8–8192 pixels per axis, at most
160 MiB / 32 pixels, and HDR samples no greater than 10000/203 working units.
The separate source renditions are passed to the raw-pair encoder; the base
and map are lossy and decoded values are approximate. Each carrier requires
its corresponding `png-gain-map-pair`, `jxl-gain-map-pair`,
`uhdr-gain-map-pair`, `heif-gain-map-pair`, or `avif-gain-map-pair` catalog
flag. Unknown extensions fail instead of implicitly producing JPEG XL.
All operations run in the existing worker sandbox and reopen the staged
output before publication.

For AVIF timed HDR sequences, explicit `max_cll_nits` and `max_fall_nits`
are accepted only when the installed worker advertises
`avif-sequence-content-light`. Mastering-display authoring and source content-light
copying are not supported in that path. See the dependency qualification gate.

#### BC4 and BC5 data textures

`compression="bc4"` and `compression="bc5"` select unsigned R and RG block
textures in DDS DX10, KTX 1 and KTX2 stills and equal-sized arrays. They require
`lossless=false`, 8-bit SDR samples, and `bc-data-textures` in the installed
worker catalog. Unless alpha is explicitly composited or discarded, meaningful
transparency is rejected. Nonzero omitted color channels are rejected. The
existing display/export pipeline normalizes source images before native block
encoding; it does not promise bit-exact numerical data preservation.

#### Signed data blocks and explicit texture layouts

`bc4-snorm` and `bc5-snorm` require `bc-signed-textures` in the installed
worker catalog. The normalized 8-bit visual data adapter maps 0 to -1 and
255 to +1; signed endpoint -128 is clamped to -127 for normalized decoding.
Omitted channels must be zero and alpha opaque. Block compression is lossy.

For `encode_multipage`, `compression="cubemap"` accepts six equal square
images in +X, -X, +Y, -Y, +Z, -Z order. `compression="mip-chain"`
accepts already supplied levels from largest to smallest, each halving each
edge (minimum 1); explicit resizing is rejected for mip layouts.
`compression="cube-mip-chain"` accepts six faces per level, largest first,
with the same face order. Append `-bc1`, `-bc2`, `-bc3`, `-bc4`, `-bc5`,
`-bc4-snorm`, or `-bc5-snorm` for block compression. These modes require SDR
8-bit output and removed metadata. The original uncompressed modes require
`texture-layouts`; combined and compressed modes require `texture-layouts-v2`. These
selectors are not valid for still export. The decoder exposes surfaces in
level-major, layer-major, face-major order, with each surface independently
selectable. This is a normalized image interface, not a raw GPU-data API.

### Cube arrays, BC supercompression, and linear TIFF still layouts

For `encode_multipage`, set `format` to `dds`, `ktx`, or `ktx2` and `compression`
to `cube-array` or append one of `-bc1`, `-bc2`, `-bc3`, `-bc4`, `-bc5`,
`-bc4-snorm`, and `-bc5-snorm`. Supply 12 to 126 images in groups of six equal
square faces, ordered by cube and then +X, -X, +Y, -Y, +Z, -Z. Only a single
mip level is authored by this selector. Existing channel and alpha policies apply.
Compressed profiles require `lossless = false`. Geometry and resource checks
apply before output publication. The worker must advertise `texture-cube-arrays`.

For a KTX2 still or regular 2D array, append `-zlib` or `-zstd` to any of the
seven BC selectors above (for example, `bc3-zstd`). Supercompression is lossless
with respect to the already encoded BC blocks, not the original image samples;
`lossless` must still be false. The selected layer is retained during bounded
stream decompression and then decoded with the same native BC implementation.
The worker must advertise `ktx2-bc-supercompression`.

For a linear HDR TIFF still, use `format = "tiff"`, `dynamic_range = "hdr"`,
`hdr_representation = "linear"`, `profile = "linear-srgb"`, `bit_depth = 32`,
`metadata = "remove-all"`, and `compression = "planar"` or `"tiled"`.
The selector uses lossless Deflate, float32 RGB or straight-alpha RGBA and an
explicit linear sRGB ICC profile. Tiled output uses 64 x 64 tiles. Finite negative
and extended-range color samples are retained; alpha must remain in [0, 1].
The float layout writer limits input to 16 Mi pixels. The worker must advertise
`tiff-linear-sample-layouts`. Linear neutral gray and gray-alpha use
`tiff-linear-gray-layouts`. Explicit multipage layouts require
`tiff-collection-layouts`. PQ/HLG explicit layout selections remain outside
this contract. Source-preserving range requests with these layout
selectors also require the new capability, so older workers cannot silently
handle an HDR request as an older SDR layout.


### Irreversible precision and TIFF collection layouts

Explicit opaque RGB and neutral-gray JP2/J2K profiles can use
`lossless = false` with `quality = 1..100`, including 10- and 12-bit samples.
The native OpenJPEG writer selects irreversible 9/7 coding and a 20–60 dB
quality target; this is not a guaranteed PSNR or byte-size bound. Boxed
alpha profiles still require reversible coding; raw J2K does not author alpha.
The `jp2-lossy-precision-layouts` capability is required for this path.
Existing default 8/16-bit paths and reversible output remain unchanged.

The `tiff-collection-layouts` capability permits `grayscale`,
`grayscale-alpha`, `planar`, and `tiled` selections on `encode_multipage()`
for 8/16-bit SDR and 32-bit linear HDR. Every page is staged using the
corresponding still layout. The assembler copies decoded scanlines, separate
planes or 64 x 64 tiles, validates page geometry and sample layout, preserves
the generated ICC bytes, and verifies directory order and layout after encoding.
These selectors require `metadata = "remove-all"` and use lossless Deflate.
Float gray must have identical R/G/B and finite samples; gray without alpha
requires opacity, while gray-alpha preserves straight alpha or synthesizes 1.
The generated linear D50 gray ICC contract is converted to neutral working RGB
without clipping finite negative and extended-range samples. General gray ICC
profiles and transfer-coded PQ/HLG explicit layouts are not newly supported.

### Advanced texture still profiles

The `advanced-still-textures` worker capability gates the following
explicit profiles for DDS, KTX and KTX2. Existing defaults are unchanged.
For RGBA16F or RGBA32F choose `dynamic_range="hdr"`,
`hdr_representation="linear"`, `profile="linear-srgb"`,
`metadata="remove-all"`, `compression="none"`, and `bit_depth=16` or
`32`. Only the float32 path is lossless with respect to normalized float32
samples; the half-float path rounds to nearest-even and rejects overflow.
Finite negative values and extended-range highlights are retained.

For opaque HDR output, `compression="bc6h-ufloat-mode11"` or
`"bc6h-sfloat-mode11"` uses 16-bit precision and requires `lossless=false`.
The unsigned profile rejects negative samples. For SDR sRGB,
`compression="bc7-mode6"` selects lossy BC7 with continuous alpha.
The BPTC encoders use the named block modes. The `bptc-all-mode-decode`
worker capability indicates support for all 14 standardized BC6H modes
for each signedness, and all eight BC7 modes in the supported sRGB container
profiles. Reserved block codes fail explicitly.

KTX2 adds `astc-hdr-4x4`, `astc-hdr-5x4`, `astc-hdr-5x5`,
`astc-hdr-6x5`, `astc-hdr-6x6`, `astc-hdr-8x5`, `astc-hdr-8x6`,
`astc-hdr-8x8`, `astc-hdr-10x5`, `astc-hdr-10x6`, `astc-hdr-10x8`,
`astc-hdr-10x10`, `astc-hdr-12x10`, and `astc-hdr-12x12`. These require
16-bit HDR precision and lossy output; RGB is nonnegative and finite,
with normalized straight alpha. Raw ASTC HDR is not inferred from
unsignaled raw blocks. The new ASTC adapter is implemented but has not
yet been qualified using the required library.

Advanced still writers produce one surface, with an 8 Mi-pixel maximum.
Native readers check canonical headers, aggregate resource bounds, and
page selection in level/layer/face order. The `advanced-texture-collections`
capability adds explicit advanced collection encoding; see the collection
contract for geometry, ordering and resource limits. Advanced automatic
mipmap generation and advanced supercompression remain unsupported.

### Explicit component grids and outer level compression

JPEG 2000 accepts `signed-rgb` and `signed-gray` at 8, 10, 12, or 16 bits.
These selectors center the selected normalized unsigned grid at the signed
midpoint; they do not reinterpret arbitrary source integers. Boxed JP2 accepts
lossy `ycbcr422` and `ycbcr420` with full-range sYCC components and averaged
chroma, including partial edge groups. These profiles require opaque samples.

PGM, PPM, and PAM accept `maxval-N` for canonical decimal N in 1–65535.
PAM additionally accepts `gray-maxval-N`, `gray-alpha-maxval-N`,
`blackandwhite`, and `blackandwhite-alpha`. Exact grids are checked when
lossless output is requested; binary tuples always require exact binary values.
The normalized raster staging limit is 8 Mi pixels for these explicit grids.

For KTX2, append `-zstd` or `-zlib` to an explicit non-Basis payload selector
or supported geometry selector, including generated mipmap selectors.
Examples: `bc7-mode6-zstd`, `generate-mipmaps-zlib`,
`cube-array-mip-chain-bc6h-sfloat-mode11-zstd`, and `mip-array-bc4-zlib`.
For uncompressed HDR payloads use `none-zstd` or `none-zlib` with the
selected 16/32-bit linear representation. Outer compression preserves the
encoded level bytes; it does not make a lossy block codec lossless. Existing
Basis selectors retain their own compression semantics.

Direct PQ/HLG TIFF grayscale and grayscale-alpha layouts require neutral
samples in the normalized working image. The embedded gray ICC profile carries
a tabulated transfer curve and luminance rather than the RGB-only CICP tag.
HLG uses the 1000-nit reference display, gamma 1.2. Recognition is intentionally
limited to the exact supported curve and luminance contract.

The additive worker capability `priority2-final-layouts` gates these modes
and the legacy icon collection profiles; the protocol version is unchanged.

### Advanced ASTC, BPTC and OpenEXR profiles

The additive `priority2-advanced-profiles` capability gates the following
selectors. For ASTC (raw), `compression="astc-srgb-<footprint>"` with 8-bit
SDR or `"astc-hdr-<footprint>"` with 16-bit linear HDR selects one of
`4x4`, `5x4`, `5x5`, `6x5`, `6x6`, `8x5`, `8x6`, `8x8`, `10x5`, `10x6`,
`10x8`, `10x10`, `12x10`, `12x12`. Raw HDR requires identifiable HDR blocks.
Raw unsignaled LDR retains the established sRGB interpretation. KTX/KTX2 also
accept `astc-linear-<footprint>` for linear storage of SDR samples, converting
back to sRGB on normalized image decode. The KTX2 HDR selectors are retained.
All ASTC encoding is lossy. Explicit container ASTC supports the existing
advanced collection and generated mip selectors; raw ASTC is a single surface.

DDS/KTX/KTX2 `bc6h-ufloat-balanced`, `bc6h-sfloat-balanced` and `bc7-balanced`
are optional encoder-effort selections, not new on-disk formats. They choose
between existing valid modes by decoded squared sample error. The earlier
mode-specific selectors retain their exact behavior. Balanced modes compose
with existing collection and generated-mip selectors.

For OpenEXR, `tiled-mipmaps` or `tiled-ripmaps` generates a bounded hierarchy
with 64x64 tiles, round-down dimensions and alpha-aware filtering, at 16-bit
half or 32-bit float precision. The `source-channels` selector instead requires
an original native OpenEXR source, HDR or source-preserving range, automatic
bit depth (`0`), `lossless=true`, `profile="source"`, `metadata="remove-all"`,
legacy alpha handling, unchanged geometry, no transform and no metadata
retention options. It copies the selected source part, including all original
named channels, overscan and stored resolutions, but does not carry arbitrary
descriptive metadata. This is a source-preservation operation, not a new
arbitrary-channel authoring or deep-image API. It does not accept staged or
buffer export.

### Named FLOAT channels and linear BC7

The additive `priority2-parity-closure` capability introduces `bc7-linear`
for DDS, KTX and KTX2 (including explicit collections, generated mipmaps and
KTX2 supercompression). Use SDR, 8-bit normalized source precision, `lossless
= false`, and the existing texture profile policy. The encoder converts sRGB
color samples to linear storage; the decoder returns normalized color using
the explicit container transfer information. Alpha is not transfer encoded.
The existing `bc7-balanced` selector also evaluates mode 4 alongside modes 5
and 6 without changing the fixed-mode selector.

OpenEXR collection export accepts `compression="channels:R,G,B,depth.Z"`
(or a Y-based tuple such as `channels:Y,A,depth.Z`). Use one equal-size,
neutral grayscale source page per name, in order, through `encode_multipage`.
Use `dynamic_range="hdr"`, `bit_depth=32`, `profile="linear-srgb"`,
`metadata="remove-all"`, `lossless=true`, default linear HDR interpretation,
legacy alpha handling, and unchanged geometry. The reference white must be
203 nits, with no peak override, extra HDR metadata or transform. Names must
be unique, contain 1–32 ASCII letters, digits, underscores or dots, and
include R/G/B or Y (not both). Two to sixteen channels are permitted. Source
pages go through the existing normalized grayscale conversion; the assembler
preserves their staged FLOAT values, including finite extended-range samples.
A named A plane must be within [0,1]. The result is one scanline EXR part, not
one part per channel. The combined budget is 32 Mi samples; dimensions must
match and be at most 16,383 pixels per axis. The `named-float-channels`
collection capability advertises this operation. Native source-part copying
continues to preserve original windows, levels and original sample types;
new arbitrary UINT/HALF planes and deep data are not authored by this API.

Advanced texture input additionally accepts explicit horizontal orientation,
RGBA/constant swizzles and premultiplied/opaque alpha declarations within the
validated container profiles. Unsupported or ambiguous combinations fail
rather than silently discard information. Existing encoder defaults remain
unchanged.

### PNG embedded ISO gain maps

The explicit PNG HDR representations `gain-map`, `gain-map-rgb`,
`gain-map-hdr-base`, `gain-map-hdr-base-rgb`, `gain-map-hlg-base`, and
`gain-map-hlg-base-rgb` author the Android/Skia embedded PNG interoperability
profile (`gmAP`/`gdAT`, ISO 21496-1 version-zero metadata). They are distinct
from the default direct PQ PNG export. Use automatic bit depth (0), quality
90, `deflate`, `metadata=remove-all`, 203-nit reference white, no explicit peak
or mastering override, and the default reject gamut policy. Profile `source`
or `srgb` applies to SDR/PQ-base exports; `source` or `rec2020` applies to HLG
base. Straight alpha remains independent of the gain. HLG authoring uses the
1000-nit reference display. The generated base and map are 16-bit; the reader
also accepts bounded 8-bit base/map carriers, shared metadata with distinct RGB
map samples, and lower-resolution maps. It reconstructs the full HDR rendition
into the existing linear working space. The worker advertises `png-gain-map`;
unsupported or malformed carrier metadata fails explicitly. This is the
published Android/Skia interoperability convention, not a claim of a finalized
W3C PNG gain-map extension. The public independent rendition-pair API selects
PNG when the destination ends in `.png` (case-insensitive).

### Expanded HDR ICC processing

In addition to the existing matrix and floating CLUT paths, colorimetric
multiprocess pipelines accept bounded segmented curve sets, ICC.2 sampled
curves, extended CLUT storage encodings, standard-condition emission and
reflectance CLUTs, and bounded calculator arithmetic with statically validated stack and channel
access, including conditional branches, selection and nested sub-elements. The ICC.2 CMM remains the implementation
of spectral integration and calculator evaluation; no approximate replacement
is used. Explicit reversible matrix connections to D50 and bounded spectral PCS
projection are supported within the validated contracts, including different-grid
dense fluorescence and terminal sparse-matrix LUTs. Request-local calculator
values are supported by the explicit environment option below; unsupported
spectral elements and unvalidated connection conditions are rejected. The existing explicit HDR luminance and
D50-relative PCS contract remains unchanged. Full CMM execution tests are
required before release qualification.

### Independent HEIF sequence HDR metadata

PQ and HLG HEIF sequence export accepts explicit mastering-display and
content-light values and can retain the mastering metadata of each selected
source frame. The `heif-sequence-static-hdr` capability is required. The writer
creates a visual sample description for each frame in the generated file;
media bytes and timing are unchanged. Reopening must verify each frame's
metadata before publication. Source content-light measurements are not copied
automatically; use explicit output values when they remain valid. The
implementation is restricted to the library's generated, unfragmented image
sequence layout, not arbitrary third-party track rewriting.

### Measured HDR content light

Set both `max_cll_nits` and `max_fall_nits` to `-1` to measure the final
quantized RGB input of a direct PQ/HLG PNG, HEIF or AVIF export. Both fields
must request measurement together. Zero continues to omit metadata; positive
values retain the explicit authoring policy. The worker capability
`measured-hdr-light` guards this additive option semantics. For APNG, measure
all staged frames and write the maximum peak and maximum frame average in
the standard global chunks. For HEIF and AVIF animations, measure each
quantized frame independently. The AVIF visual-sample profile additionally
requires `avif-sequence-frame-hdr`. Sequence metadata is verified before
publication. See metadata-preservation.md for measurement and container limits.


### Independent collection measurement and extended ICC gain maps

For direct PQ/HLG HEIF and AVIF collections, setting both light-level options
to `-1` requests independent per-item measurements. The worker must advertise
`measured-hdr-items`. Each staged item must omit source content-light values;
its mastering display may be retained under the existing per-item contract.
Measurements are taken from the same quantized RGB grid supplied to the
encoder, not from an unedited source or the collection's first image. Black
items omit content-light properties. The native writer reopens the collection
and checks the expected item properties before publication.

PNG gain-map decoding supports bounded relative-colorimetric ICC.1 SDR LUTs
and validated HDR LUT transforms on the base image. The CMM converts base
samples to the linear working space before the gain map is applied. Gain
application uses the linear RGB primaries of the explicitly selected base
or alternate color space (ISO 21496-1); arbitrary LUTs do not by themselves
define linear RGB primaries. If the selected space has no identifiable RGB
basis, the request fails instead of guessing a basis. Profiles with only
perceptual input transforms do not silently substitute a relative transform.

Spectral PCS projection supports a validated three-channel MPE prefix, a
matrix or CLUT expansion into spectral samples, and a bounded chain of
rectangular affine spectral matrices, including offsets. The suffix is
folded into the observer/illuminant projection before CMM execution. The
validated custom colorimetric PCS path also permits bounded calculators.
For bounded nonlinear spectral chains, the adapter retains the original
ordered matrix, curve-set and floating CLUT elements and appends the explicit
observer/illuminant projection as an XYZ matrix. ICC.2 intermediate channel
counts must be continuous and within 128 samples; CLUT dimensions, storage and
worst-case interpolation work are bounded. ICC.1 remains three-channel.
Dense fluorescence and compact sparse-matrix LUTs support different incident
and outgoing wavelength grids under the explicit viewing-condition contract.
Explicit Gray, RGB, CMYK and standardized multi-ink material identification/
visualization links are supported under the bounded device contracts below.
Unconstrained spectral elements remain unsupported.


### Request-local ICC.2 calculator environments

`DecodeOptions.icc_environment` is an optional string of at most 32 unique
hexadecimal four-byte signatures and decimal values, separated by semicolons.
For example, `6c65766c=0.5;61626364=-2` defines `levl` and `abcd`. Values must
be finite and between -128 and 128, with up to three integral digits and
nine decimal digits; the entire string is limited to 1024 bytes. The reserved
`true` and `ndef` signatures cannot be overridden. With an explicit nonempty
configuration, an unprovided signature returns zero and an undefined flag;
without it, the previous fail-closed behavior is preserved.

The decoder snapshots the option and transmits it in worker envelope 16,
retaining its underlying protocol version and validation. An isolated worker
installs the configuration once, replaces calculator environment operations
with explicit constants in a private validated MPE, and rewrites conditional
branch extents before executing the CMM. No operating-system environment is
exposed. This policy is supported by the native bounded ICC.2 HDR CMM path;
Glycin fallback cannot attest it and is therefore rejected rather than
silently ignoring it.

### Explicit wide-gamut independent rendition pairs

`EncoderRegistry.encode_gain_map_pair_with_primaries(sdr, hdr, destination,
base_transfer, primaries, cancel)` selects `srgb`, `display-p3`, or `rec2020`
D65 linear RGB math space for all five independent rendition-pair carriers.
PNG and JPEG XL support all three for sRGB-transfer and PQ bases; HLG
remains Rec.2020 at its existing 1,000-nit reference display. JPEG Ultra
HDR, HEIF and AVIF accept all three conventional gamuts with opaque
sRGB-transfer base renditions only. The original `encode_gain_map_pair`
method retains its previous validation and defaults for all five carriers.
The explicit method accepts extended linear-BT.709 working samples when
both renditions are representable in the selected RGB space. Out-of-gamut
samples fail instead of clipping; only negligible matrix-rounding noise is
bounded to the representable range. Alpha must match. PNG signals the base
with cICP where necessary; JPEG XL signals matching structured primaries in
the base and alternate rendition. Worker envelope 17 requires the matching
base version and carrier-specific `*-gain-map-pair-primaries` capability.
Worker envelope 21 carries explicit conventional primaries for the Ultra
HDR carriers over base schema 5, requiring each carrier's corresponding
`*-gain-map-pair-primaries` capability. The libuhdr raw input gamut is
selected explicitly for both renditions; the decoder uses its returned
RGB gamut rather than assuming an sRGB base. Arbitrary ICC authoring
spaces are not inferred from these conventional-primary options.

### Explicit ICC.2 material visualization

Set `DecodeOptions.icc_visualization_profile` to canonical base64 of an
ICC.2 material visualization profile (maximum 1 MiB decoded). The option is
snapshotted with `icc_environment` and transmitted in worker envelope 18.
The native RGB material identification path requires an embedded `mid ` or
`scnr` profile with RGB input, explicit PQ/HLG CICP, named MCS channels and
an `A2M0` transform. The supplied `mvis` profile must provide compatible
named material channels and an `M2B1` relative-colorimetric or `M2S1` spectral
visualization, plus explicit reference luminance. The link matches UTF-8
channel identifiers case-sensitively, applies both subset flags and reads
standard default values for missing destination channels. Missing optional
defaults are zero. Each channel set is limited to 32. The private composed
profile is validated and evaluated through the existing bounded ICC.2 CMM
and spectral projection, never installed as a system profile or written
back into the source. Native RGB PNG/TIFF inputs remain supported. Native 8- and 16-bit Gray,
CMYK and explicitly separated multi-ink TIFF inputs additionally accept material
identification profiles without RGB CICP signaling. The visualization must declare a reference luminance
from 100 to 10,000 nits. Original device samples enter the CMM without a
preliminary RGB conversion; an optional alpha channel is carried separately
from the material samples. The composed profile retains the device input
signature and transforms to XYZ before conversion to working RGB. Non-RGB
material inputs do not acquire invented PQ/HLG transfer declarations.
Unsupported sources, missing visualization, incompatible channels, and
coefficient-copy operations fail rather than ignoring the option.

For separated multi-ink TIFF, device signatures `CMY `, `1CLR` through `FCLR`,
and ICC.2 binary `nc` channel counts from 1 through 32 are supported. The
original TIFF directory must explicitly declare `InkSet=2`, `NumberOfInks`,
and the matching `SamplesPerPixel`; any extra sample must be a single
unassociated alpha channel. The reader checks the original directory because
libtiff may synthesize extra-sample declarations. Lossless stripped and tiled
layouts, contiguous and separate planes, both byte orders, classic TIFF and
BigTIFF are supported. A selected main IFD is decoded within the existing
16 Mi-pixel raster budget, with a 128 MiB device-raster limit, 16 MiB profile
limit and 1024-page main-chain limit. Device samples are normalized to working
RGB by the selected visualization before ordinary editing and presentation.
The original signature and channel count remain provenance, not a claim of
non-RGB export. Associated alpha, ambiguous ink declarations, unsupported
sample representations, other multichannel carriers, and widths above the
material budget are rejected. Sparse-matrix LUTs remain typed through their
terminal spectral projection; arbitrary operations on their packed internal
representations are not supported.

### Custom ICC independent rendition pairs

`EncoderRegistry.encode_gain_map_pair_with_icc(sdr, hdr, destination, profile,
cancel)` authors PNG or JPEG XL independent SDR-base rendition pairs. The
additive `encode_gain_map_pair_with_icc_transfer(sdr, hdr, destination,
base_transfer, profile, cancel)` also accepts `pq` and `hlg`.

The profile must be a bounded ICC.1 v2/v4 display-class RGB/XYZ matrix-shaper
profile (at most 1 MiB), with invertible colorants and finite monotonic full-range
curves, or a supported reversible colorimetric LUT as specified below.
Matrix-shaper SDR uses the supplied curves. Matrix-shaper PQ and HLG require
explicit full-range RGB custom-primary CICP signaling, matching fallback
curves and consistent luminance tags when present. HLG uses the 1000-nit D65
reference display. All 65,536 codes per channel are validated. Gain ratios
use the decoded quantized base rather than an unquantized approximation.
Invalid samples, out-of-gamut values and mismatched alpha are rejected.

Reversible ICC.1 v2/v4 display-class RGB LUT authoring requires an explicit
relative-colorimetric A2B1 and B2A1 pair (mft1/mft2 or mAB/mBA), full-range
CICP identifying sRGB, Display P3 or Rec.2020 primaries and the selected
transfer, and consistent reference luminance. The inverse CMM encodes the
base; the forward CMM must reproduce the requested light after quantization,
within the bounded numerical tolerance, before gain ratios are authored.
Missing inverses, unspecified primaries, floating-point D2B/B2D alternatives,
and non-reproducible samples are rejected rather than falling back to
perceptual intent or clipping.

PNG embeds the profile in iCCP without conflicting cICP. JPEG XL retains the
base ICC and writes a compressed alternate ICC with the same colorants and
appropriate alternate transfer for matrix-shaper profiles, or explicitly
structured matching alternate primaries for the reversible LUT path. Separate `png/jxl-gain-map-pair-icc` and
`png/jxl-gain-map-pair-icc-hdr` capabilities guard the operation. SDR uses
worker envelope 19; custom HDR uses envelope 20 over the existing 14/15
representation schemas. The original conventional-primary and five-carrier
APIs remain compatible. Arbitrary nonlinear LUTs without a supported inverse
and custom ICC authoring in JPEG Ultra HDR, HEIF and AVIF are not claimed.

### OpenEXR reference-white authoring

For normalized linear HDR OpenEXR still or independent collection export,
`ExportOptions.reference_white_nits` (1–10000 nits) writes the standard
`whiteLuminance` attribute, with 203 retained as the default. The stored
reference-relative samples are unchanged; reopening into working light
scales RGB by the authored white divided by 203. Alpha is unchanged.
Multipart assembly preserves each staged part's luminance attribute.
The `exr-reference-white` worker capability is required for nondefault
values. Source-channel copying and named FLOAT channel authoring retain
their existing exact-sample contracts and do not accept a white override.
White luminance is not MaxCLL, MaxFALL, or a mastering-display peak.


### JPEG XL native HDR tone-mapping authoring

`ExportOptions.jxl_min_nits`, `jxl_linear_below` and
`jxl_relative_to_max_display` are additive controls for linear, PQ and HLG
JPEG XL still output and direct PQ/HLG JPEG XL animations. Their defaults
are zero, zero and false. Nondefault settings require the negotiated
`jxl-tone-metadata` worker capability and envelope 22; previous wire
schemas retain their defaults. The threshold is in nits unless the
relative flag is true, when it must be in the inclusive range 0–1.
The minimum must not exceed the intensity target or the luminance of
any normalized RGB sample, and a positive minimum requires lossless
output (explicit 32-bit FLOAT for linear stills). Animation controls are
global to the codestream; every staged frame is checked before encoding.
Thresholds that exceed the transfer-defined or derived target are rejected.

The intensity target retains the existing native transfer contract: 10000
nits for PQ, 1000 for reference-display HLG, and the existing measured peak
policy for linear stills. These controls do not alter the reference-white
scaling, gamut policy, gain maps, or pixel transfer function. The output
basic header is reopened and checked, including native field quantization.
These are JPEG XL tone-mapping hints, not CTA MaxCLL, MaxFALL or mastering
metadata, and are not silently copied from a source after editing.
For example, setting `jxl_linear_below = 0.25` and
`jxl_relative_to_max_display = true` requests the relative threshold.
As with the existing direct HDR writer, select HDR output and
`metadata = "remove-all"` when authoring new codec-native metadata.

The Ultra HDR adapter validates the probed and returned dimensions, packed
sample format, plane presence, stride and byte extents before reading a
codec-owned raster. Nonfinite reconstructed samples and invalid alpha
are rejected. The compressed gain-map input/output limit is 256 MiB,
consistent with the other bounded native gain-map paths; the existing
64 Mi-pixel decoded-canvas limit is retained, including its padded row
extent. Invalid encoder format, quality, geometry and alpha are rejected.


### Consumer lifetime and fidelity integration

Use the document or captured edit returned by the control rather than its
presentation texture when exporting. A host may replace the image from a GTK
notification; a superseded asynchronous load reports `IOError.CANCELLED` and
must not overwrite the newer image state. Keep `CropEdit`, `MediaEdit`, or
`IndexedSelection` for an asynchronous Save As request even if the viewer
subsequently navigates elsewhere. Use `ExportOptions.for_conversion()` to
retain dynamic range by default, `fidelity-sdr` only for intentional tone
mapping, and a compatible format for alpha and precision. See the shared
consumer regression in `tests/release/test-installed-workflow.vala`.


## Fidelity-first SDR sequence color

Ordinary complete-document conversion selects a shared Rec.2020 SDR output
space for wide-gamut or unknown-color animations when the destination supports
it (APNG, JPEG XL, WebP, HEIF and AVIF), and for compatible HEIF, AVIF and TIFF
collections. Explicit sRGB remains available. Native TIFF staging retains the
page-level ICC mechanism; other supported destinations use a common profile.
APNG and HEIF/AVIF use explicit BT.2020 SDR color signaling; JPEG XL and WebP
carry the corresponding ICC profile. The normalized input profile is checked
before writing. This does not promise unrestricted out-of-Rec.2020 color
preservation or change the limitations of the destination codec. The
`sdr-profiles` capability array describes the new choices without replacing
the legacy `profile` capability field. Generic Glycin 1 ICC fallback remains
unverified and strict conversion still rejects uncertain pixels.

### Original-resolution fallback crop transport

For verified fallback exports, the normalized crop is selected before the private
linear pixel stream is written. The worker applies remaining rotation, mirroring,
straightening and encoding without applying the crop again. Preview resolution does
not determine export resolution. A selected rectangle may fit the 16,384-pixel
transport edge limit even if the uncropped source does not. Decoder input limits,
full-frame transport limits and unverified ICC restrictions remain in force.
