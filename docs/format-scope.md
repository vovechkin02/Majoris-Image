# Image and media format ownership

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

The expanded still profile uses bounded Magick coders, a PNG-backed ICNS
adapter and a native KTX/KTX2/ASTC texture adapter. Texture decoding and writing
remain still-image operations; uncompressed DDS/KTX/KTX2 arrays are supported; compressed texture collections
and mipmap generation are not included. PSD/PSB output is opaque flattened RGB,
not layered document authoring. See the API format matrix for supported depth,
alpha, color, and variant restrictions.

The new raster writers produce conventional, interoperable still subsets,
not every variant of each container. ICO and ICNS support independent icon collections; DDS supports
uncompressed 2D texture arrays; PNM output is PPM; PBM and grayscale conversions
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
a 1000-nit reference display and rejects unrepresentable colors. Arbitrary
supplied rendition pairs and arbitrary gain-map ICC authoring remain outside
these fixed profiles. Structured alternate RGB primaries and bounded compressed alternate matrix
ICC profiles are supported in source. LUT-only alternate profiles remain
unsupported. The full build requires a successful bundle and compressed ICC
API link probe;
the Debian baseline codec must be upgraded or backported and qualified.
PNG gain-map support and LUT-based HDR ICC transforms remain outstanding.
PNG and JPEG XL recognize explicit HDR ICC CICP on original RGB integer samples,
including validated matrix colorants with unspecified primaries. APNG supports
explicit global mastering and content-light metadata and opt-in source mastering
retention; other sequence containers remain outstanding. Compressed JPEG XL gain-map boxes are bounded to 32 MiB.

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
[Image and media interoperability](media-interoperability.md). ImageKit performs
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

JPEG XL additionally accepts independently supplied aligned SDR/HDR linear
RGBA renditions for signed RGB gain-map authoring with an sRGB, PQ or HLG base.
This is a source implementation pending full native codec qualification.
Arbitrary LUT-based HDR ICC and iccMAX transformations are not advertised.
PNG gain-map interoperability is not advertised because no finalized interoperable
PNG gain-map representation is available in the reviewed specification.
