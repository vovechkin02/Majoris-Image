# Supported formats

The full codec catalog contains 34 encoder identities. Actual installed support
and valid options are determined by FormatRegistry. A format identity does not
imply support for every possible storage representation or dynamic range.
Installed discovery reports the ordinary choices of each installed encoder; the
same format descriptor supplies the source-aware conversion planner. Optional
codec dependencies are checked separately from static format policy.

| Family | Encoder identities | Ordinary output |
| --- | --- | --- |
| JPEG | jpeg, uhdr | SDR JPEG or HDR gain map |
| PNG | png | SDR or compatible direct HDR; APNG for animation |
| TIFF | tiff | SDR/HDR RGB/RGBA strips; compatible pages |
| WebP, GIF | webp, gif | SDR stills and animations |
| JPEG 2000 | jp2, j2k | Compatible unsigned integer samples |
| JPEG XL | jxl | SDR/HDR stills or compatible animation |
| HEIF, AVIF | heif, avif | SDR/HDR, compatible items and sequences |
| OpenEXR | exr | RGB/RGBA half/full float scanlines |
| Radiance, PFM | hdr, pfm | RGBE or linear RGB floatmap |
| BMP, QOI, TGA | bmp, qoi, tga | Ordinary SDR raster |
| Icons | ico, icns | Single compatible icon raster |
| Textures | dds, ktx, ktx2, astc | Selected raster; compatible HDR where supported |
| Portable | pbm, pgm, ppm, pam | Monochrome, grayscale or compatible RGB/alpha |
| Legacy | pcx, xbm, xpm, wbmp | Compatible RGB, palette or monochrome |
| Farbfeld | farbfeld | 16-bit RGBA |
| PSD, PSB | psd, psb | Flattened visible image |

SVG/SVGZ and supported camera RAW formats are input-only. Existing specialist
source layouts (multichannel EXR, texture mipmaps, cube faces, indexed icons,
flattened PSD composites and embedded gain maps) retain their decoding paths.
Ordinary output is not a promise to recreate the internal source hierarchy. ICO, ICNS, DDS, KTX and KTX2 collections remain readable; only selected-image output is supported. Ordinary TIFF uses contiguous RGB/RGBA strips; specialist TIFF source decoding remains. Standard icon output chooses its storage automatically.
PNG, JPEG XL, HEIF and AVIF gain-map carriers are decoded, not authored; direct HDR output
remains available. Conversion preserves original geometry unless explicitly
cropped or rotated. Thumbnail generation retains proportional resizing.

Quality applies only to compatible lossy encoders. PNG compression levels are
0–9; TIFF and EXR offer applicable ordinary compression methods. Lossless means
encoder losslessness, not that tone mapping, sample quantization or a palette
conversion can preserve every source sample. Alpha and precision restrictions
are checked by the conversion planner and actual writer.

Complete ordinary sequences retain compatible source timing and loop metadata.
APNG uses rational delays; GIF and WebP have centisecond and millisecond
restrictions. JPEG XL and HEIF/AVIF negotiate compatible rational clocks.
Unsupported timing and geometry must fail rather than silently change output.
Current limitations include zero-duration frames, extreme timebases, limited
independent timed HEIF/AVIF descriptive metadata, and common destination profile
negotiation. Small HEIF sequence geometry remains a codec qualification concern.

Provision the full codec dependencies in `debian/control` and any required
backports documented in `debian/dependencies/`. A reduced diagnostic build is
not evidence of complete encoder coverage.

Texture conversion uses ordinary selected-raster output: DDS and KTX/KTX2 use
RGBA SDR or floating-point HDR; KTX2 supports ordinary SDR lossless outer
compression. Raw ASTC uses fixed 4x4 encoding. Basis and BC profile selection
are not export options; existing compressed textures remain readable.
