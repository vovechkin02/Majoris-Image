# Required format catalog

All entries below are required viewing targets, not a claim of support for
every representation or producer variant. The 0.1.39 native Debian 13 software
qualification passed 119 cases across all 37 required format families,
138 independent comparisons and 138 staged-install presentations. It
includes the twelve pinned real-camera RAW files. See
[qualification](qualification.md) for the observed results, the earlier
package qualification and the separate physical hardware limitations.

The eight standard raster families (JPEG, PNG, TIFF, WebP, GIF, BMP, QOI,
TGA) have static SDR readers with native numerical tests. Priority 5 adds
HDR PNG/TIFF and still Ultra HDR, AVIF, HEIF, JPEG XL, OpenEXR, RGBE and PFM
readers. Native codec and GTK qualification passed for the supported
representations. Priority 6 adds supported ICC conversion, calibrated color,
AVIF and HEIF gain maps, legacy Apple HDR reconstruction and conservative Wayland
surface feedback. Ordinary qualified HDR ICC sources share profile resolution
with the unified AVIF/HEIF float gain path. Custom matrix-shaper and CICP-defined ICC gain maps,
including native 16-bit gain samples and matching apertures, pass synthetic
numerical checks.
The strict gate includes the pinned HEVC cases. Undefined specialist profile
axes and ambiguous independent geometry are explicitly unsupported, not
planned additional Priority 6 features. Priority 11 adds indexed image
animation and collection viewing. See [architecture](architecture.md) for
current representation limits.
Priority 7 adds all nine legacy bitmap families listed below. Their 18 frozen
fixtures and focused analytical cases pass exact native pixel comparisons.
The supported representation boundary is documented in [architecture](architecture.md).
Priority 8 adds DDS, KTX, KTX2, ASTC, ICO and ICNS default still-image
readers. Base mip or largest qualified resolution is the default; Priority 11
adds alternate 2D representation selection. Native texture and strict tests
pass the qualified ASTC, complex BC and Basis adapter cases.
Default first stored 2D images of arrays, cubemaps and volumes are now decoded,
including packed RGB and qualified ETC/EAC surfaces, integer PQ/HLG KTX2 and
modern ARGB icons. The mandatory native texture suite also covers the
ETC/EAC and other upstream adapters within the supported layouts. Packed
R11G11B10/RGB9E5 HDR and classic indexed ICNS resources pass native tests. DDS legacy luminance/alpha and R3G3B2, and KTX1
luminance/alpha and packed RGBA4/RGB5_A1, also pass native tests. KTX2 checks
its descriptor against the selected storage layout, including datatype qualifiers
and reference bounds, and requires explicit sRGB transfer for sRGB storage. Linear KTX1 ASTC infers
HDR from block contents. ASTC-compatible UASTC HDR 4x4 is implemented
through the existing ASTC adapter; UASTC HDR 6x6 intermediate, unqualified GPU
storage/color encodings and specialist icon representations remain rejected.
Float KTX2 storage assumes linear HDR samples; nonlinear PQ/HLG float encodings
remain outside the qualified viewing boundary. The mapped GTK and sandbox
software tests passed. Priority 9 reuses OpenJPEG for standalone JP2/J2K,
decodes only stored Photoshop composites (marked RGB/gray merged transparency is interpreted
as conventionally white-matted), renders SVG/SVGZ with librsvg and develops supported
RAW sensor data with LibRaw. All nine frozen Priority 9 cases pass; the RAW
reference is reproduced at its original eight-bit comparison precision while
output retains sixteen bits. Static SVG renders at a bounded intrinsic viewport, resolving absolute physical
units at 96 DPI even when the other dimension is relative;
Priority 10 rerasterizes the same intrinsic viewport at bounded viewing density
without changing source metadata. RAW model support
requires actual camera-file verification and is bounded by the unchanged encoded,
geometry, memory and time limits. The twelve pinned camera files passed strict
qualification; other models are not implicitly qualified. The negative layer
count identifies merged transparency,
not a distinct matte encoding; third-party straight-alpha composites sharing the
same metadata cannot be reliably distinguished without heuristics. No such
heuristics are introduced. Writing is not in scope.

| Format | Required viewing target |
| --- | --- |
| JPEG | Baseline, progressive, grayscale, CMYK, orientation |
| PNG | Indexed, gray, RGB/RGBA, interlaced, high precision, HDR metadata, APNG |
| TIFF | Common strips/tiles, pages, color models and integer/float precision |
| WebP | Lossy/lossless, alpha, animation |
| GIF | Static/animated, transparency, frame disposal and timing |
| BMP | Indexed/RGB, bitfields, RLE and row orientation |
| QOI | RGB/RGBA |
| TGA | Uncompressed/RLE, origin and alpha |
| ICO | Embedded BMP/PNG, multiple resolutions |
| ICNS | Qualified embedded representations and resolutions |
| Ultra HDR JPEG | SDR base plus gain map, HDR reconstruction |
| AVIF | SDR/HDR, high bit depth, alpha and qualified sequences |
| HEIF | SDR/HDR, orientation, alpha and qualified image items; timed tracks unsupported by pinned API |
| JPEG XL | Lossy/lossless, alpha, high precision, HDR and animation |
| OpenEXR | Color channels, half/float, scanline/tiled and display windows |
| Radiance HDR | RGBE, qualified scanline encodings and orientation |
| PFM | Gray/RGB, byte order and float precision |
| DDS | Qualified uncompressed/BC surfaces, mip levels and HDR |
| KTX | Qualified compressed/uncompressed image surfaces |
| KTX2 | Qualified supercompression/transcoding and HDR surfaces |
| ASTC | Qualified LDR/HDR profiles and block sizes |
| PBM | ASCII/binary monochrome, row padding |
| PGM | ASCII/binary gray, 8/16-bit |
| PPM | ASCII/binary RGB, 8/16-bit |
| PAM | Gray/RGB and qualified alpha tuples |
| PCX | Indexed/planar/RGB and RLE |
| XBM | Monochrome and row padding |
| XPM | Indexed colors and transparency |
| WBMP | Monochrome and encoded dimensions |
| Farbfeld | Big-endian 16-bit RGBA |
| JPEG 2000 | JP2 container, lossy/lossless and precision |
| J2K | Raw JPEG 2000 codestream |
| PSD | Composite image and qualified color models/precision |
| PSB | Large-document composite image |
| SVG | Scalable rendering, transparency, safe resource policy |
| SVGZ | Compressed SVG and bounded decompression |
| Camera RAW | Actual qualified camera files and sensor/color/orientation handling |

RAW support is determined by the selected decoder version and tested camera
models; additional qualification must enumerate actual formats and models. Candidate
families include DNG, CRW/CR2/CR3, NEF/NRW, ARW/SRF/SR2, RAF, ORF, RW2, PEF,
SRW, RWL, X3F, 3FR/FFF, IIQ, DCR/KDC/DCS, MRW, ERF and MEF. This is not a
support guarantee. Texture and layered formats need ordinary 2D presentation,
not full 3D inspection or editing. Animated image sequences are in scope, but
embedded video is not. Maintain a qualified variant/fixture inventory as reader
implementations are added.

Viewing Priority 2 admits qualified full-resolution integer stills under
the existing byte and side limits. Reference ICC v2 and equivalent v4 sRGB
matrix-shaper encodings can retain their integer samples for JPEG, PNG, WebP,
BMP, RGB TIFF, JP2, RGB PSD/PSB, AVIF, HEIF and eligible JPEG XL.
Other profiles retain their bounded float conversion.
See [architecture](architecture.md) for the exact admission policy and
[Viewing Priority 2](viewing-priority2.md) for current qualification evidence.

The [baseline fixture catalog](../tests/fixtures/catalog.json) records the
original 100 frozen cases across all 37 listed families. The
[strict fixture catalog](../tests/fixtures-qualified/catalog.json) adds seven
full-toolchain variants, including HEVC HEIF, HDR KTX2, animated JPEG XL and
odd ASTC, and twelve checksum-pinned real-camera RAW files. The strict gate
passed on Debian 13; any new claim of qualification must rerun the existing
checks with the exact assets and SDK. Fixture-family coverage is not a
guarantee of every encoding variant or camera model.
