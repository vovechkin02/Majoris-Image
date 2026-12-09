# Historical format implementation notes

This archived document records earlier implementation milestones. Later sections
superseded earlier restrictions. For the present contract see [format scope](../format-scope.md).

# Image and media format ownership

The [product scope](../product-scope.md) defines the current feature boundary.
The format contracts below describe existing conversion capabilities, not a
roadmap for professional authoring or editing.

## Current qualification status

The December 6, 2026 Codex parity build passed the full 63-target Meson suite,
including the mandatory specialist libraries, nine real RAW fixtures and Wayland,
and built and installed all five binary packages. The source TAR in
`build-parity-8c60706` matches the uploaded qualified baseline. See
`docs/verification/verification-post-codex-format-coverage.md` for the subsequent
coverage audit and the new tests that require a fresh run. The continuation
sections below describe the order in which representations were added; later
sections supersede earlier restrictions. Actual per-file limits still apply.

## Required still-image baseline

ImageKit owns ordinary raster reading and writing through its shared decoder,
render and encoder interfaces. The standard Debian/Majoris still profile
requires JPEG, PNG, TIFF, WebP, GIF, JPEG 2000, JPEG XL, HEIF/HEIC, AVIF,
OpenEXR, BMP, ICO, QOI, TGA, DDS, PBM, PGM, PPM/PNM, Radiance HDR, PFM,
PAM, PCX, XBM, XPM, ICNS, WBMP, Farbfeld, PSD, PSB, KTX, KTX2 and ASTC
in their implemented still modes. Missing installed baseline operations are
qualification failures. No arbitrary loader is promoted to a supported
encoder merely because its suffix is registered. The existing Ultra HDR
family is now required in the full profile, alongside HEIF/AVIF gain maps
and direct PQ/HLG PNG, TIFF, JPEG XL, HEIF and AVIF still output. Per-file format limits and unsupported representations must
be distinguished from an optional installed codec.

The expanded still profile uses bounded Magick coders, an ICNS
adapter and a native KTX/KTX2/ASTC texture adapter. Texture decoding and writing
remain still-image operations. Uncompressed DDS/KTX/KTX2 arrays are supported;
KTX2 also reads and writes zlib- and Zstandard-supercompressed single-level
RGBA8 arrays and still images. DDS offers explicit BC1/BC2/BC3 still and DX10
array compression. KTX 1 and KTX2 also support explicit sRGB BC1/BC2/BC3 still and
array compression; BC1 authoring requires opaque samples. BC4 and BC5 UNORM
stills and arrays are available in DDS DX10, KTX 1 and KTX2, with opaque
R/RG data and zero-valued omitted channels. Signed BC4/BC5 use explicit
`bc4-snorm` and `bc5-snorm` selectors. The native decoder also accepts bounded
canonical RGBA8 and BC1–BC5 cubemaps and mip chains. Collection export supports
uncompressed and BC1–BC5 single cubemaps, supplied mip chains and combined
cube/mip chains, including signed BC4/BC5. Still export can generate a complete
RGBA8 mip chain with `compression="generate-mipmaps"`. The base samples are
unchanged; lower levels use linear-light, alpha-weighted area filtering.
Automatic BC1–BC5 mip generation is available with explicit
`generate-mipmaps-<block>` selectors, including signed data blocks; data
channels are area averaged without an sRGB transfer curve. Cube arrays, mipmapped cube arrays, and KTX2 supercompressed cube/mip layouts are supported. The advanced still adapter
adds RGBA16F/RGBA32F and explicit BPTC profiles, as described below.
TIFF supports PackBits and Zstandard lossless compression when configured,
including transfer-coded HDR and floating-point pages. Explicit SDR TIFF
still layouts are grayscale, grayscale-alpha, separate RGB(A) planes and
64×64 RGB(A) tiles at 8/16 bits, using lossless Deflate and sRGB/gray ICC.
PSD/PSB output
supports transparent flattened composites using a generated layer, not layered
document authoring. ICNS supports legacy RGB/RLE with 8-bit masks, one-bit
mask fallback, and exact monochrome icons at 16, 32 and 48 pixels.
Legacy fixed-palette 4-bit and 8-bit icons support 16, 32 and 48 pixel squares
and 16×12 mini icons. Square indexed icons retain 8-bit alpha; mini icons
require binary alpha. Modern
JP2 entries support bounded RGB(A) or grayscale decoding; explicit JP2 still
output is lossless RGBA8. Select
`compression="mono"` only for binary grayscale and alpha. ICO offers explicit
32-bit DIB output (`compression="dib"`); BMP offers opaque RGB565 bitfields
(`compression="rgb565"`, lossy), opaque RGB555 (`rgb555`, lossy), and
straight-alpha top-down V4 BGRA8 (`bgra`). PAM accepts `grayscale` and
`grayscale-alpha` for exact neutral RGB samples at 8 or 16 bits. BMP and ICO offer exact indexed 1-, 4-, and
8-bit stills (`indexed1`, `indexed4`, `indexed8`). These modes reject palette
overflow and partial alpha; transparent ICO pixels use zero XOR color and a
one-bit AND mask. BMP also offers exact opaque `rle4` and `rle8` palette
compression. Default encodings are unchanged. Raw J2K is a distinct fixed-sRGB codestream export mode. Explicit
JP2/J2K profiles support 8/10/12/16-bit RGB or neutral gray, with straight
alpha layouts in boxed JP2 only. The existing baseline JP2/J2K defaults remain unchanged. See the API format matrix for supported depth,
alpha, color, and variant restrictions.

The new raster writers produce conventional, interoperable still subsets,
not every variant of each container. ICO and ICNS support independent icon collections; DDS supports
uncompressed and BC1–BC5 2D texture arrays; PNM output is PPM; PBM and grayscale conversions
are explicit. All new writers require explicit metadata removal. Raster
materialization is bounded to 32 Mi pixels and 256 image entries, ICO output
has a 256-pixel edge limit, and TGA has 16-bit dimension limits. Radiance RGBE
quantizes shared exponents; PFM uses float32. Direct PQ/HLG still output has a separate explicit Rec.2020 contract.
Fallback still export now uses row-wise disk transport with a separate 1 GiB
limit and bounded descriptive metadata retention. Arbitrary metadata and
verified ICC conversion for all fallback sources remain outstanding. APNG, AVIF, HEIF and JPEG XL direct HDR animation, bounded HDR delta-frame APNG
composition, and linear or transfer-coded multipage TIFF are implemented in
source. Full native qualification is still required. Vector authoring and synthetic camera
sensor RAW are distinct domain operations, not raster Save As encoders.

JPEG XL forward SDR-base and backward PQ/HLG-base gain maps have bounded
native source paths using ISO 21496-1 metadata and libjxl's `jhgm` bundle API.
The fixed authoring profiles cover SDR-base, PQ HDR-base and Rec.2020 HLG-base
output with one or three full-resolution gain components. HLG authoring uses
a 1000-nit reference display and rejects unrepresentable colors. Independent supplied rendition pairs are supported within the carrier-specific
contracts below. Structured alternate RGB primaries and bounded compressed ICC
profiles with explicit primaries or matrix colorants are supported. Nonlinear
base ICC LUTs use the bounded CMM path. Alternate profiles without an explicit
linear RGB basis cannot define a gain application space. The full build requires a successful bundle and compressed ICC
API link probe;
the Debian baseline codec must be upgraded or backported and qualified.
PNG supports the bounded Android/Skia carrier profile; this is not a claim of a finalized W3C extension.
PNG and JPEG XL recognize explicit HDR ICC CICP on original RGB integer samples,
including validated matrix colorants with unspecified primaries. APNG supports
explicit global mastering and content-light metadata and opt-in source mastering
retention; HEIF/AVIF also support independent frame HDR metadata and measurement. Compressed JPEG XL gain-map boxes are bounded to 32 MiB.

## ImageKit responsibility

- Still-image metadata, decode, color management, crop, transforms, render,
  still export and thumbnails.
- Image-native frame sequences: GIF, APNG, animated WebP, JPEG XL where
  supported, and HEIF/AVIF image sequences. Their frame timing, compositing,
  selection, extraction and image encoding remain image-library responsibilities.
- Multipage image documents and icon collections. Vector rasterization and
  developed camera RAW output remain image-library operations.

## Media-library responsibility

- Video/audio container demultiplexing, playback, seek, synchronization,
  decoding, hardware acceleration, video frame extraction and video export.
- The video component of Android/Samsung Motion Photos and Apple Live Photos.
  The primary still is decoded and edited through ImageKit. Embedded or paired
  video is handed to the media library by the application, which coordinates
  the relationship and save workflow. Media may return an individual decoded
  frame through an agreed pixel-buffer contract; ImageKit can then process
  and encode that still.

Priority 9 establishes the explicit interface described in
[Image and media interoperability](../media-interoperability.md). ImageKit performs
bounded metadata discovery and byte-range extraction for recognized JPEG XMP
(including linked Extended XMP), Samsung SEF and HEIF/AVIF mpvd layouts.
Cycle 3 Priority 10 adds still-side Apple ContentIdentifier extraction and
primary-item metadata cross-checks. The application or media library must
validate actual video tracks and video-side pair identifiers; no matching by filename is
performed. The typed `MediaFrame` contract allows still processing and export
without a dependency on video decoding, playback, audio, or hardware acceleration.


Cycle 3, Priority 6 moves Farbfeld from the Magick adapter to a native mapped
RGBA16 reader and scanline writer. The explicit sRGB straight-alpha contract
is unchanged. The exact payload length is verified, and region capability is
advertised. Input is bounded to 67,108,863 pixels; output to 33,554,430 pixels
so its 16-byte header and 8-byte pixels fit the 256 MiB publication limit.
Other raster adapters retain their previous budgets.

### Independent HDR rendition pairs

JPEG XL and PNG accept independently supplied aligned SDR/HDR linear RGBA
renditions for signed RGB gain-map authoring with an sRGB, PQ or HLG base.
JPEG Ultra HDR, HEIF and AVIF accept opaque pairs with an sRGB base through
libuhdr. The destination suffix explicitly selects the container.
This is a source implementation pending full native codec qualification.
Explicitly signaled, bounded ICC.1 colorimetric LUTs and ICC.2 standard XYZ
matrix/CLUT transforms are implemented. Unrestricted iccMAX spectral, calculator
and custom-connection-condition transforms remain outside the supported contract.
PNG advertises the bounded Android/Skia carrier profile, not a finalized W3C extension.

### Cube-array and linear HDR layout continuation

DDS, KTX and KTX2 now include single-level cube-array authoring using uncompressed
RGBA8 or the existing seven BC1–BC5 profiles. KTX2 regular 2D stills and arrays
add BC/zlib and BC/Zstandard combinations. The block encoder, not the outer
stream, determines sample fidelity. Advanced floating-point and BPTC collections are provided by the separate
advanced texture path described below. Basis Universal and supercompressed cube/mip authoring are supported by the later specialist paths.

Linear HDR TIFF supports float32 neutral grayscale, grayscale-alpha, RGB/RGBA
separate-plane and tiled storage with Deflate. These explicit layouts also
support multipage output at SDR 8/16-bit and linear HDR 32-bit precision.
Transfer-coded PQ/HLG explicit layouts are supported by the later layout paths. Existing default TIFF
modes remain unchanged. Explicit JPEG 2000 RGB and gray precision profiles
support reversible or irreversible coding; explicit alpha remains reversible.

### Advanced HDR texture profiles

DDS DX10, KTX and KTX2 support explicit linear RGBA16F/RGBA32F still
authoring and bounded canonical level/layer/face decoding. The new lossy
BPTC selectors are `bc6h-ufloat-mode11`, `bc6h-sfloat-mode11` and
`bc7-mode6`. The decoder supports all standardized BC6H and BC7 block modes; the
encoder uses the named subset. BC6H is
opaque; BC7 is SDR sRGB. KTX2 HDR ASTC authoring and decoding use explicit
ASTC SFLOAT format identifiers and all 14 standardized 2D footprints.
The ASTC paths require the existing astcenc dependency; the native ASTC suite passed in the qualified parity baseline. Raw ASTC now recognizes identifiable HDR blocks; unsignaled LDR remains sRGB.
Advanced authoring includes stills and explicit arrays, cube and mip
layouts, including mipmapped cube arrays. Automatic advanced mip generation, advanced supercompression and Basis Universal are implemented by the later specialist paths.

### Specialist codec continuation

- JPEG: `bit_depth=12` with ordinary lossy compression uses the TurboJPEG
  multi-precision encoder. `compression="predictive"`, `lossless=true`, and
  explicit 8/12/16-bit precision select predictive lossless JPEG. Losslessness
  means exact samples on the chosen integer grid, not exact arbitrary float
  source values. Extended output is fixed sRGB, opaque, with metadata removed.
  Native extended JPEG decoding expands the original integer grid into 16-bit
  normalized samples; existing baseline JPEG and coefficient transforms are
  unchanged. Arbitrary CMYK and source orientation/metadata interoperability of
  the new extended reader remain to be qualified.
- OpenEXR: `tiled`, `grayscale`, `grayscale-alpha`, `tiled-grayscale`,
  `tiled-grayscale-alpha`, and `tiled-source-window` use linear half or float
  samples. Neutral grayscale requires exact R=G=B. Tiled output uses 64×64
  tiles; multipart copies compressed tiles or scanlines. Source-window output
  requires original EXR window metadata and unchanged geometry; it preserves
  data windows inside the normalized display canvas, not overscan outside it.
  Multipart parts must have a matching display window. Arbitrary named channels
  and multi-resolution EXR tiles are not authored by these selectors.
- KTX2: `basis-etc1s`, `basis-uastc`, `basis-uastc-zstd` select lossy sRGB
  RGBA8 Basis output. Prefix these with `cubemap-`, `cube-array-`, `mip-chain-`,
  `cube-mip-chain-`, `mip-array-`, or `cube-array-mip-chain-` for explicit
  collections. Regular arrays need no geometry prefix. Mipmapped arrays need a
  complete level chain in level/layer/face order. Transcoding validates the
  bounded container and returns straight sRGB RGBA8. Fixed compressor quality
  defaults are used; arbitrary Basis encoder tuning is not exposed.
- DDS/KTX/KTX2: generated advanced mip levels use area filtering in linear
  light, straight-alpha normalization and per-level encoding. BC6H keeps its
  mode-11 encoder and BC7 mode 6; all-mode decoding is unchanged. Existing
  128-surface/128 MiB budgets apply. Legacy RGBA8 and BC1–BC5 (including signed)
  mip arrays now use the same complete-chain collection ordering. KTX2 HDR ASTC
  generated mips use the existing required astcenc path.
- TIFF: PQ/HLG 16-bit RGB(A) `planar` and `tiled` still and multipage selectors
  reuse the lossless Deflate layout writer and authoritative CICP ICC profile.
  Direct HDR layout authoring has a 16 Mi-pixel bound. PQ/HLG gray layouts are
  implemented by the later explicit sample-layout continuation; existing SDR and linear grayscale paths remain unchanged.
- PFM: `compression="grayscale"` writes a bottom-up single-channel binary32
  little-endian `Pf` image with exact finite neutral RGB samples.

All new specialist selectors require the additive `priority2-specialist-layouts`
worker capability. The subsequent sample-layout and advanced-profile
continuations added signed/subsampled JPEG 2000, EXR source-channel preservation,
new FLOAT planes, advanced KTX2 supercompression, explicit ASTC profiles,
portable MAXVAL/tuple variants and legacy icon collections. The complete parity
baseline passed Codex qualification; the newest coverage-test additions remain
subject to a fresh build.

### Additional explicit sample-layout coverage

The current continuation adds centered signed JPEG 2000 component grids,
boxed subsampled sYCC, explicit portable MAXVAL grids and binary PAM tuples,
legacy ICO/ICNS collection assembly, direct HDR grayscale TIFF, and outer
zlib/Zstandard compression for canonical KTX2 mip and cube layouts. The
new contracts do not imply unrestricted arbitrary-channel authoring or
support for every legal external metadata arrangement. The advanced profile continuation adds explicit ASTC LDR transfer choices in
KTX/KTX2, identifiable raw HDR, multiresolution tiled OpenEXR and native
source-part copying with original channels and windows. Raw linear LDR cannot
be inferred without out-of-band interpretation. New FLOAT auxiliary channels can be authored from explicit grayscale source
planes using the named-channel collection contract. See the current
verification report for test status.

### Advanced profiles and source-preserving OpenEXR

`bc6h-ufloat-balanced` and `bc6h-sfloat-balanced` search direct mode-10
partitions in addition to mode 11; `bc7-balanced` compares modes 4 and 5 with four channel rotations
and both mode-4 index selections against mode 6. The selected block minimizes decoded sample
squared error among evaluated candidates; previous mode-specific selectors are
unchanged. The advanced KTX1 reader accepts both byte orders, including scalar
byte swapping and a stored base level with a zero mip count. Other bounded
container validation rules continue to apply.

Raw ASTC supports explicit sRGB and identifiable HDR output, using all 14
standard 2D footprints. KTX/KTX2 carry explicit linear and sRGB LDR profiles;
KTX2 also carries explicit HDR. Raw ASTC does not contain a transfer/profile
field. HDR output that cannot be distinguished from LDR is rejected rather
than silently interpreted incorrectly. Raw linear LDR requires external
profile knowledge and remains outside the raw automatic interpretation.

OpenEXR adds generated `tiled-mipmaps` and `tiled-ripmaps` and an explicit
`source-channels` operation that copies the selected native part without
flattening, preserving original channels, sample types, data/display windows,
and stored levels. New FLOAT extra-channel samples can also be assembled from independent
grayscale pages. Deep data and unrestricted typed-plane authoring are not
part of this normalized image contract.

### Priority 3 HDR interoperability continuation

Explicit HDR PNG gain-map export/import supports the Android/Skia `gmAP` and
`gdAT` carrier profile, SDR/PQ/HLG bases, scalar/RGB gain samples, and bounded
resampled map dimensions. The default PNG representation remains direct PQ.
ICC.1/ICC.2 bounded colorimetric MPE validation includes curve sets, and ICC.2
adds sampled curves, packed extended/spectral CLUTs and straight-line
calculators, bounded branching and nested operations, explicit reversible
D50 connections and bounded spectral PCS projection, with request-local
calculator values. Refer to the current verification report for tested
versus unqualified behavior.

Independent PNG, JPEG XL, JPEG, HEIF and AVIF rendition-pair output uses the existing pair API. HEIF HDR
sequence output supports independently retained mastering descriptions and
explicit content-light values with native metadata round-trip validation.
The PNG carrier is an interoperable implementation profile rather than a
claim of a finalized W3C gain-map extension.


### Extended spectral and HDR collection contracts

HDR HEIF/AVIF independent collections support opt-in per-item content-light
measurement and output-property verification. PNG and JPEG XL gain-map reading supports
bounded SDR and HDR ICC LUT base conversion when the gain application space
has explicit linear RGB primaries. The ICC spectral projection additionally
supports rectangular affine suffix chains following a validated matrix or
CLUT expansion, as well as bounded nonlinear spectral suffixes using curve
sets, rectangular matrices, float CLUTs, and bounded channel-changing
calculators and packed rectangular CLUTs. Dense bispectral reflectance uses
an explicit Donaldson matrix with same or differing incident/outgoing grids
and observer/illuminant projection (ICC.2:2023 A.3.22). Terminal compact
sparse-matrix CLUTs project directly to XYZ, using all four ICC sparse storage
encodings and bounded sample ranges. Calculator values may be supplied
explicitly per isolated request; operating-system state is never exposed.
Explicit RGB, Gray, CMYK and standardized multi-ink material identification/
visualization links compose named channels, defaults and subset rules before
bounded CMM evaluation. Non-RGB TIFF supports original 8/16-bit device
samples, with separate unassociated alpha and explicit visualization
luminance. Dedicated multi-ink transport preserves up to 32 colorants in
explicit separated TIFF/BigTIFF strips or tiles, including separate planes.
The selected ICC signature, not merely the sample count, determines the
source device space. Other multi-ink carriers and unsupported sparse
intermediate spectral elements remain outside this contract. See the current
verification report for the distinction between implementation and tested
codec/CMM integration.


Independent PNG and JPEG XL rendition pairs also support explicit sRGB,
Display P3 and Rec.2020 linear RGB math spaces for SDR/PQ bases, and Rec.2020
for HLG. The three conventional D65 gamuts are also selectable for opaque
SDR-base JPEG Ultra HDR, HEIF and AVIF pairs. These are conventional D65
primary sets rather than unrestricted
ICC-profile authoring. The original five-carrier pair API remains compatible.

PNG and JPEG XL independent rendition pairs also support explicitly supplied
ICC.1 matrix-shaper RGB profiles with custom colorants, monotonic SDR curves,
and explicitly signaled PQ/HLG bases. Gain ratios use the quantized base
samples. JPEG XL includes a matching alternate ICC or structured alternate
color encoding. Supported reversible ICC.1 relative-colorimetric LUT pairs
with explicit conventional primaries also author SDR/PQ/HLG bases. Arbitrary
LUTs and custom ICC profiles in other pair carriers remain outside this
contract.
OpenEXR normalized still and multipart exports author the standard
whiteLuminance reference-white attribute. See the API and verification
report for exact constraints.


### Current SDR sequence color update

The common Rec.2020 SDR path covers APNG, JPEG XL, WebP, HEIF and AVIF timed
sequences and HEIF/AVIF independent items. TIFF can use managed RGB page
profiles. The native JPEG XL decoder accepts supported structured wide-gamut
color declarations and verified decoder-output RGB ICC transforms, rather
than relying on an unverified fallback. GIF and other fixed-profile collection
paths retain their existing color restrictions. No format or codec is removed.
These source changes require fresh native integration qualification.

## Practical sequence metadata and large-image consistency

Compatible animation export retains verified global descriptive metadata for APNG
and JPEG XL. Independent HEIF/AVIF collections preserve the compatible EXIF/XMP
subset of each staged item; primary-item tags are never substituted for another
item's tags. Existing TIFF page-local retention remains available. Metadata is
not arbitrary frame-local authoring. WebP animation, timed HEIF/AVIF metadata,
non-TIFF/HEIF collection metadata and opaque proprietary data retain their earlier
limitations. Fallback crop staging transports original-resolution selected rows,
without raising the full-frame resource bounds or accepting unverified ICC data.
