# Image and media format ownership

The [product scope](product-scope.md) defines ImageKit as a display, conversion,
and crop control, not a professional authoring package. Existing codec and
format coverage is retained. The tables describe source implementation; see
[release readiness](RELEASE.md) for qualification status.

## Required still-image baseline

The full profile requires all 34 export identifiers below. Filename aliases
are not additional encoders. Every ordinary viewing and conversion family is
retained. Read and write support refers to compatible representations, not every
possible container variant, storage layout or private metadata field.

| Family | Encoder identifiers | Ordinary output and constraints |
| --- | --- | --- |
| JPEG, Ultra HDR | `jpeg`, `uhdr` | SDR JPEG or HDR gain map; compatible alpha policy required |
| PNG | `png` | SDR 8/16-bit, direct PQ/HLG, bounded Android/Skia gain map |
| TIFF | `tiff` | SDR, linear HDR, PQ/HLG; compatible pages |
| WebP, GIF | `webp`, `gif` | SDR; GIF palette and binary alpha limits |
| JPEG 2000 | `jp2`, `j2k` | Compatible integer RGB/gray, boxed alpha where supported |
| JPEG XL | `jxl` | SDR, linear, PQ/HLG, bounded gain maps |
| HEIF/HEIC, AVIF | `heif`, `avif` | SDR, PQ/HLG, gain maps; HEIF codec-specific constraints |
| OpenEXR | `exr` | Floating-point linear, still and multipart |
| Radiance HDR, PFM | `hdr`, `pfm` | Linear HDR; RGBE shared exponent or float samples |
| BMP, QOI, TGA | `bmp`, `qoi`, `tga` | Compatible SDR rasters |
| ICO, ICNS | `ico`, `icns` | Compatible icon sizes and collections |
| DDS, KTX, KTX2, ASTC | `dds`, `ktx`, `ktx2`, `astc` | Supported compressed/uncompressed textures; HDR where identifiable |
| PBM, PGM, PPM/PNM, PAM | `pbm`, `pgm`, `ppm`, `pam` | Monochrome, gray, RGB and supported tuples; PNM is a PPM alias |
| PCX, XBM, XPM, WBMP | `pcx`, `xbm`, `xpm`, `wbmp` | Compatible RGB, palette or monochrome samples |
| Farbfeld | `farbfeld` | 16-bit RGBA, native scanline and region support |
| PSD, PSB | `psd`, `psb` | Visible flattened composite, not editable layers |

SVG/SVGZ are rendered into raster output; ImageKit does not author SVG. LibRaw
supports developed raster output from camera-dependent DNG, CRW, CR2, CR3,
NEF, NRW, ARW, SR2, RAF, RW2, ORF, PEF, SRW and MRW. It does not synthesize RAW
sensor data. Other installed decoder routes may recognize additional input;
this does not establish a public encoder contract.

The standard release requires its declared codec versions, including the vendor
HDR and sequence dependencies described in [HDR build](hdr-build.md). Reduced
profiles are diagnostic only. Consult [the API format matrix](api-2.md#hdr-and-format-coverage)
for exact bit-depth, compression, alpha, metadata and compatibility contracts.

## Image sequences and collections

| Operation | Formats | Color and metadata |
| --- | --- | --- |
| Timed animation | GIF, WebP, APNG, JPEG XL, HEIF, AVIF | GIF fixed SDR; compatible Rec.2020 SDR for the other five; direct PQ/HLG for APNG, JXL, HEIF, AVIF |
| Independent collection | TIFF, ICO, ICNS, HEIF, AVIF, OpenEXR, DDS, KTX, KTX2 | Destination-specific layout constraints; managed TIFF pages and Rec.2020 HEIF/AVIF items |
| Frame or page extraction | Supported indexed sources | Original-resolution still output subject to decoder and destination limits |

APNG, JPEG XL and WebP retain compatible global descriptive metadata (WebP supports EXIF/XMP). HEIF/AVIF
collections retain compatible item-local EXIF/XMP; TIFF retains page-local
metadata. Timed HEIF/AVIF descriptive metadata remains limited. See [animation codecs](animation-codecs.md), [collections](image-collections.md)
and [metadata preservation](metadata-preservation.md).

## Color, HDR and resource boundaries

The ordinary fidelity policy negotiates output precision, profile, alpha and
HDR representation rather than reproducing the source storage layout. Gain-map
reconstruction and generation for conversion remain required. Explicit
HDR-to-SDR or alpha-loss requests are necessary when a destination cannot
preserve the source. Display P3/Rec.2020, ICC/CICP and supported native ICC.2
interpretation remain available; unverified generic Glycin 1 ICC output cannot
be treated as verified source color. Typed conversion rejects such a fallback document even for an explicit
output profile; the staged-export boundary independently rejects tagged or
unverified-transfer fallback pixels. Immutable and mutable buffer exports
retain and enforce the same color interpretation evidence.
HDR-to-SDR export maps within sRGB, Display P3, Rec.2020, Adobe RGB, ProPhoto
RGB or a validated compatible matrix ICC gamut, without clipping wide working
samples back to sRGB. Compatible non-matrix SDR ICC output defers gamut
mapping to the actual relative-colorimetric LUT after luminance placement;
it does not promise a general perceptual gamut-boundary solver.
Ordinary source-preserving SDR TIFF page conversion
retains compatible page-local ICC profiles; common Rec.2020 staging for other
sequences does not promise preservation of arbitrary colors outside that gamut
or independent timed-frame profiles. Native HDR texture submission is not proof of physical HDR output.

Fallback export uses bounded transport, up to 67,108,863 pixels, 32,768 pixels
per staged dimension and 1 GiB. Crops stage selected original-resolution rows
without raising full-frame decoder limits. Per-format limits and worker
publication budgets remain enforced; wide rows are transported in blocks of at most 256 KiB; see [the API](api-2.md).

## ImageKit responsibility

ImageKit owns still-image interpretation, display, crop, basic geometry,
thumbnailing, raster conversion and native image-animation playback and
conversion. Independent rendition-pair authoring and automatic texture mipmap generation
are retired; their former selectors and capability flags are explicitly rejected
or disabled. Other specialist layout contracts remain compatibility-only and
are not ordinary Save As controls. Do not expand those contracts as product
features. Retain decoding needed for existing images, including cube faces,
mip levels, multichannel color and flattened composites.

## Media-library responsibility

Media owns video/audio container demultiplexing, playback, decoding, seek,
video frame extraction and export. Media discovers embedded or paired Motion Photo/Live Photo companions. ImageKit
processes still images or decoded frames supplied by Media. The host coordinates pairing and save workflows;
filename matching alone is not proof of a pair. See [interoperability](media-interoperability.md).

## Compatibility references

The [historical format implementation notes](verification/format-scope-implementation-history.md)
retain the earlier detailed specialist layout milestones. The current
[public API](api-2.md) and source capability catalog govern exact supported
selectors; historical limits must not override newer source contracts.
