# Standard conversion scope and public parameters

The component is pre-integration. There is no installed consumer compatibility
commitment that requires retaining obsolete specialist properties. Remove
obsolete public methods, properties, selectors and authoring-only code during
the dedicated API cleanup, updating generated bindings, packaging, examples
and required ABI checks together. Version 0.1.29 introduces ABI 4 and removes the low-level encoder and recipe types from the installed API. Existing decoder coverage, source interpretation and
ordinary conversion fidelity must remain.

The table describes the ordinary conversion contract of `ConversionOptions`. `supports_quality()` and `supported_compression_methods()` expose the implemented codec choices. Quality defaults to -1 (automatic); an explicit 1–100 value selects lossy encoding on a supported codec. PNG supports NONE/DEFLATE and level 0–9; TIFF supports NONE/DEFLATE/LZW/PACKBITS/ZSTD where installed. Other ordinary compression methods are listed below. Fixed or automatically negotiated methods are not separately exposed. The requested range and source may further restrict a choice. Use only meaningful, implemented controls for each output mode. The
common policies are format, preserve HDR or explicitly map to SDR, compatible
color space, alpha preservation or explicit compositing/discard, and compatible
metadata preservation/removal. Sample depth and compression are selectable only
where supported. Never expose a parameter that the encoder ignores.

| Output identity | Ordinary codec-specific parameters or automatic defaults |
| --- | --- |
| JPEG | Quality 1–100, ordinary sample depth where supported, standard lossy encoding; preserve source metadata/color when possible. |
| Ultra HDR JPEG | Quality, automatic gain-map encoding and source-derived HDR metadata. No independently authored gain maps. |
| PNG | Compatible sample depth, lossless compression method and Deflate level; automatically negotiate compatible HDR representation. |
| TIFF | Compatible sample depth and ordinary lossless compression method; automatic HDR and page preservation. |
| WebP | Quality for lossy, lossless choice, automatic compatible animation preservation. |
| GIF | Automatic palette and transparency quantization, source animation timing. No lossless-pixel promise. |
| AVIF | Quality for lossy, supported lossless choice and sample depth; automatic HDR representation. |
| HEIF | Quality for lossy, supported lossless choice and sample depth; automatic HDR representation. |
| JPEG XL | Quality for lossy, lossless choice and supported sample depth; automatic HDR representation. |
| JPEG 2000 (`jp2`) | Quality for lossy, lossless choice and supported sample depth. |
| JPEG 2000 codestream (`j2k`) | Quality for lossy, lossless choice and supported sample depth; respect codestream alpha/profile limits. |
| OpenEXR | Compatible floating-point precision; scanline NONE, ZIP (DEFLATE), RLE or PIZ; flattened color raster. |
| Radiance HDR (`hdr`) | Automatic RGBE representation; no arbitrary quality setting. |
| PFM | Automatic linear floating-point RGB/gray representation. |
| BMP | Automatic compatible RGB or RGBA raster and ordinary supported sample depth; RLE for an exact opaque palette of at most 256 colors. |
| QOI | Automatic lossless RGB/RGBA and color signaling. |
| TGA | Uncompressed or RLE, compatible alpha. |
| ICO | Compatible icon dimensions and ordinary raster encoding; preserve existing compatible icon collections. |
| ICNS | Compatible icon dimensions and ordinary raster encoding; preserve existing compatible icon collections. |
| DDS | Automatic compatible raster/texture encoding; no public cube/array/mip or block-mode selector. |
| KTX | Automatic compatible raster/texture encoding; no public cube/array/mip or block-mode selector. |
| KTX2 | Automatic compatible raster encoding; ordinary eight-bit SDR NONE/ZLIB/ZSTD container compression. No cube/array/mip or block-mode selector. |
| ASTC | Automatic compatible block representation, HDR where applicable; no block-mode authoring. |
| PBM | Automatic monochrome quantization. |
| PGM | Compatible grayscale sample depth. |
| PPM | Compatible RGB sample depth. |
| PAM | Compatible sample depth and automatic tuple selection. |
| PCX | Automatic compatible raster/palette encoding. |
| XBM | Automatic monochrome encoding. |
| XPM | Automatic compatible palette encoding. |
| WBMP | Automatic monochrome encoding. |
| Farbfeld | Fixed 16-bit RGBA. |
| PSD | Flattened compatible image, supported sample depth and NONE/RLE/ZIP (DEFLATE); no layer authoring. |
| PSB | Flattened compatible image, supported sample depth and NONE/RLE/ZIP (DEFLATE); no layer authoring. |

SVG/SVGZ and camera RAW remain input-only; conversion renders or develops
original pixels rather than synthesizing vector geometry or sensor data.
Preserve source sequence timing, source HDR metadata and compatible descriptive
metadata automatically. Do not expose mastering-display authoring, creative
HLG parameters, channel or texture layout authoring, custom palette authoring,
manual timeline authoring, independent HDR renditions, or arbitrary-angle
straightening. Internal decoding of such inputs remains necessary. When
compression or depth is fixed, omit the irrelevant control rather than
pretending it has an effect. Lossless encoding cannot undo a required lossy
representation change; incompatible requests must still fail explicitly.

Private codec regression requests still exercise specialist storage layouts. They are not installed public interfaces; further removal of authoring-only worker implementations is outstanding.

For 0.1.30, source-independent validation rejects explicit lossless requests
for JPEG, Ultra HDR JPEG, GIF, PBM, XBM, XPM, WBMP, ASTC and Radiance HDR.
The standard conversion matrix now checks actual JPEG quality differences,
PNG compression and TIFF compression tags through the ordinary public API,
including in both installed-package cycles. This does not prove that every
possible source-dependent combination is available, or that all private
specialist implementation paths have been removed.

Version 0.1.31 removes sequence timing overrides, loop overrides, and explicit JPEG XL tone metadata authoring from the conversion pipeline. Exact source timing remains the default and only supported timing policy; a destination that cannot represent the source timing must reject conversion. Native JPEG XL tone metadata decoding remains supported.

## 0.1.32 standard parameter qualification

The public typed queries distinguish format-defined choices from installed
still-encoder facts. They do not promise that every combination is valid for
a particular source, profile, alpha, HDR representation or sequence. The
conversion planner still resolves those constraints. PNG compression levels
travel through the existing bounded compression token and are applied by both
still writers and the final APNG writer. Explicit `NONE` requires level 0 or
automatic; explicit `DEFLATE` requires levels 1–9 or automatic. OpenEXR
compression uses scanlines and does not create channels, tiles or levels.
The Adobe and TGA adapter verifies the emitted compression identifier before
returning success; incompatible writer output is removed. The matrix tests
include lossy quality differences, exact lossless compression comparisons,
header identifiers and APNG source timing. Full compiled qualification of
these additions is outstanding.

Private specialist authoring code identified in 0.1.31 remains an unfinished
Priority 1 task. No new specialist authoring options are introduced here.

For 0.1.33, still PNG levels 1–3 select a single lossless Sub predictor to
avoid multiple filter trials. Level 0 has no filtering; levels 4–9 retain
adaptive filtering. The default level 6 is unchanged. APNG continues to use
the existing final sequence compressor and requested Deflate level. The
filter changes can affect file size and speed, not decoded sample values.

For 0.1.35, native JPEG XL tone authoring, configurable output reference white and
peak luminance, named-plane OpenEXR assembly, and generated OpenEXR mipmap/ripmap
output have been physically removed. Existing source metadata and image decoding
remain supported. New OpenEXR output uses the fixed 203-nit working white.
See [physical authoring retirement](authoring-retirement.md) for the remaining
private authoring paths and verification status.

Version 0.1.36 uses installed catalog precision and compression-token facts for the ordinary
still query, and adds source-aware parameter queries through `ImageConverter`. APNG preserves
positive native rational frame delays through staging and verifies the exact encoded control
fields. Millisecond-only writers retain exact-duration validation. See
[conversion correctness](conversion-correctness.md) for the remaining timebase limits.

Version 0.1.40 retires custom portable sample maxima and binary PAM authoring,
manual gamut selection, native generated mipmaps and custom cube/mip collection
requests. Ordinary compatible portable output, texture arrays and source
decoding remain. See [physical authoring retirement](authoring-retirement.md)
for the remaining private implementation limitations.

## Timed HEIF geometry

With the provisioned libheif x265 sequence plugin, a 32-pixel frame can decode
as a padded 64-pixel frame without an effective crop. The export verifies the
reopened dimensions and rejects that output before publication. The exact
1/60-second and 1/2000-second HEIF timing regression uses 64-pixel frames to
exercise the timebase within the plugin's supported geometry.
