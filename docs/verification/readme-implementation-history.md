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
