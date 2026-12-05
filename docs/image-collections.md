# Independent image collection encoding

Cycle 3, Priority 5 extends `EncoderRegistry.encode_multipage()` without changing
its signature. It accepts a consecutive selection of two or more pages or
composited frames. Collections preserve selection order but do not carry
animation timing or repetition. They are still-image containers, not videos.
Cycle 4, Priority 2 extends the TIFF mode with transfer-coded HDR pages.

| Container | Normalized output | Geometry | Maximum images |
| --- | --- | --- | --- |
| TIFF | 8/16-bit SDR, 32-bit linear HDR, or 16-bit PQ/HLG | Independent page sizes | 1024 |
| ICO | 8-bit SDR, PNG-backed entries | Distinct sizes up to 256 × 256 | 128 |
| ICNS | 8-bit SDR, PNG-backed entries | Distinct square sizes 16/32/64/128/256/512/1024 | 7 |
| HEIF | 8/10/12-bit SDR; 10/12-bit PQ/HLG | Independent item sizes | 128 |
| AVIF | 8/10/12-bit SDR; 10/12-bit PQ/HLG | Independent item sizes | 128 |
| OpenEXR | 16-bit half or 32-bit float linear HDR | Equal display windows | 128 |
| DDS | DX10 RGBA8, BC1–BC3 sRGB or BC4/BC5 UNORM array | Equal layer sizes | 128 |
| KTX/KTX2 | RGBA8, BC1–BC3 sRGB or BC4/BC5 UNORM array | Equal layer sizes | 128 |

Set `metadata="remove-all"`. The same settings and rendering recipe apply to
every selected image, including resize, alpha policy, range conversion and
color output. There is no new per-page metadata or options API. Duplicate
icon sizes are rejected instead of silently selecting one. HEIF/AVIF items
use quality-controlled encoding; gain maps and explicit lossless item encoding
are not part of the new collection profile. Direct HDR requires explicit
`hdr_representation="pq"` or `"hlg"`, with the existing normalized transfer
policy. TIFF accepts explicit direct-HDR reference white, peak cap and gamut policies.
Direct HEIF/AVIF collections also accept extended HDR gamut policies and
explicit static mastering/content-light metadata for every item. With
`retain_hdr_mastering=true`, the source must be a native HDR APNG or native
HDR HEIF/AVIF collection; the selected source mastering payload is retained
per item. Content-light data is omitted unless explicitly supplied by the
caller for the new output. The native writer checks every staged PNG's exact
metadata, attaches it to the encoded item, and verifies the actual reopened
item. Missing or invalid metadata fails the whole transaction. Other
collection formats do not accept extended gamut policies or static HDR metadata.
OpenEXR uses `dynamic_range="hdr"`, linear-sRGB and
half/float output. The source's independent views are converted to named
RGB(A) scanline parts (`Page 1`, `Page 2`, etc.), not preserved as arbitrary
layer/channel/deep data. OpenEXR requires a common display window by format
specification; this adapter requires equal data windows as well rather than
silently padding or changing dimensions. Use explicit equal resizing if needed.
DDS/KTX/KTX2 arrays have one mip level and one face. KTX2 accepts
`compression="zlib"` or `"zstd"` for a streamed, losslessly supercompressed
RGBA8 level. DDS supports `bc1`, `bc2` and `bc3` lossy compressed DX10 arrays;
BC1 requires opaque staged samples, BC2 quantizes alpha to four bits, and BC3
uses interpolated alpha. Explicit preservation of alpha is incompatible with
BC1; lossless requests are rejected for all three block modes. KTX and KTX2 arrays accept the same three block selectors with explicit sRGB
GL or Vulkan formats. KTX2 BC output carries matching block descriptors and
required level alignment, without additional supercompression.
Signed BC4/BC5 arrays use `bc4-snorm` or `bc5-snorm`. The new
`cubemap`, `mip-chain`, and `cube-mip-chain` selectors write explicit RGBA8
layouts, optionally with a `-bc1`, `-bc2`, `-bc3`, `-bc4`, `-bc5`,
`-bc4-snorm`, or `-bc5-snorm` suffix. Cube order is +X, -X, +Y, -Y, +Z, -Z;
all faces at each level must be equal and square. A mip chain has 2–15
supplied levels, largest first, with each edge halved to a minimum of 1.
Combined chains use level-first, face-second page order, with 12–90 pages.
The extended selectors require `texture-layouts-v2`. For one source image,
use the still export selector `generate-mipmaps` (requires `generated-mipmaps`)
to generate uncompressed RGBA8 levels down to 1×1. The collection API rejects
this still-only selector. Appending a supported BC1–BC5 suffix selects
compressed generated mip levels (`generated-bc-mipmaps`), using normalized
numeric filtering for data channels. Cube arrays and combined
block/supercompression are not provided.
The native reader supports canonical RGBA8 and BC1–BC5 cube and mip layouts
within a total of 128 surfaces and 128 MiB decoded samples.

Example (equal-sized pages into a texture array):

```vala
var options = new ImageKit.ExportOptions ();
options.format = "ktx2";
options.dynamic_range = "sdr";
options.bit_depth = 8;
options.metadata = "remove-all";
options.profile = "srgb";
options.width = 256;
options.height = 256;
options.maintain_aspect = false;
yield encoder.encode_multipage (document, destination, 0, 2, options);
```

`installed_encoders()` reports `multipage.available`, `sdr-available`,
`hdr-available`, `max-pages`, `variable-page-size` and `incremental-output`.
Legacy TIFF modes remain compatible with previous workers. Direct HDR TIFF
requires the `extended-sequence-hdr` worker fact and `multipage.direct-hdr-available`.
Each staged HDR directory must carry matching full-range Rec.2020 CICP, and
reopening verifies the per-directory ICC checksum as well as geometry and depth. The new modes are
required baseline collection modes and use protocol 9 for legacy policies.
Extended HEIF/AVIF collection policies use version 13 and require
`heif-collection-static-hdr`; the per-format `multipage` facts expose
`static-hdr-metadata`, `source-mastering-retention` and `extended-hdr-policies`.
The IAS1 input is
bounded and has zero delay for every record and zero loop count. Each image
is staged by the existing source-pinned worker; collection assembly runs
inside the same sandbox and publishes only a verified complete output.
The native writer validates stage framing, sample precision, aggregate geometry
and container-specific constraints. It streams icons and textures, reopens
texture layers, and checks icon directory framing. HEIF/AVIF verifies
independent item count, dimensions, color, depth, alpha presence and
successful decoding; the selected supported NCLX SDR/PQ/HLG item is decoded
natively with primary-first ordering. Other external item profiles retain
existing managed paths, and mixed HDR/SDR source classification remains
subject to the common export policy. EXR copies compressed scanlines and
reopens the multipart directory for structural verification. New texture
arrays expose each layer as a page, preserving the existing KTX still paths
and other DDS decode routes. Staged frames and temporary files are cleaned up
on failure; Core retains original source validation and destination protection.

## Bounds and qualification

New collection modes use at most 128 images (ICNS: 7), 32 Mi pixels per image
and aggregate, 16,383 pixels per edge, 32 MiB per staged record, 128 MiB total
encoded stage and 256 MiB output (icons: 64 MiB). The texture array pixel
payload is bounded to 128 MiB. TIFF retains its existing incremental bounds.
These are safety/qualification limits rather than intrinsic format limits.
The adapters do not add codec dependencies; the required HEIF/AVIF encoder and
decoder plugins and OpenEXR development library are already in the full build
contract. HEIF/AVIF writer code compiles against the local libheif 1.19.8 item
API; actual encoding requires missing local plugins. The OpenEXR multipart
source is not compiled in this environment because development headers are
absent. No full native Vala/Meson/GTK build or integrated collection tests have
been run locally. See the verification report for completed checks.

Format references: [KTX 1](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html),
[KTX 2](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html),
[OpenEXR file layout](https://openexr.com/en/latest/OpenEXRFileLayout.html).

DDS, KTX and KTX2 collections also accept `bc4` and `bc5` with the
`bc-data-textures` capability. They are lossy unsigned single- and dual-channel
representations, requiring opaque pixels and zero-valued omitted channels.
TIFF pages accept `packbits` and `zstd` when advertised by the worker; the
assembler verifies compression, sample type, page order and metadata.

### Single-level cube arrays and block-supercompressed KTX2 arrays

`cube-array` accepts complete groups of six square faces (2–21 cubes) in DDS,
KTX and KTX2. Its optional BC1–BC5 (including signed BC4/BC5) suffixes reuse the
existing block encoders. Faces are selected in cube-major, canonical face order.
DDS uses the DX10 cube count; KTX and KTX2 describe cube faces and array layers
separately. Existing mip-chain and combined cube/mip selectors remain unchanged.
Mipmapped cube-array authoring is not included in this selector.

KTX2 regular 2D arrays and stills also accept BC block compression combined with
zlib or Zstandard. The outer stream preserves the encoded BC level bytes; it
never implies lossless source-image pixels. The decoder retains the selected
block layer, checks the decoded length, and decompresses its blocks. Combined
supercompression with cube/mip authoring is not included.


### Explicit TIFF sample layouts

Use `compression = "grayscale"`, `"grayscale-alpha"`, `"planar"` or
`"tiled"` with the corresponding `tiff-collection-layouts` worker capability.
These selectors use Deflate and support 8/16-bit SDR and 32-bit linear HDR.
Neutral-gray requirements, straight alpha, metadata removal and ICC generation
match the still writer. Staged pages may have different dimensions, within
the existing IAS1 limits. The assembler requires the exact requested layout
from each staged record and copies scanlines, planes or fixed 64 x 64 tiles
using bounded scratch storage. Transfer-coded explicit layouts and page-local
descriptive metadata retention are not supported by these new selectors.
