# Regression images

These fixtures come from Majoris Photos. The generated RGB gradients
`rgb8.png` and `rgb16.png`, original `vector.svg`, generated
`multipage.tiff`, and generated `multipart.exr` carry the archive's CC0-1.0
fixture license. `corrupt.bin` deliberately contains no image. The archive
contains no licensed camera RAW samples or its referenced download script.

The framework generates additional fixtures in the build directory,
including an animated GIF and a 200 MP tiled TIFF. Native tests generate
HDR reference images and compare numerical color and luminance values.

`avif-sequence.avif` is a generated CC0 fixture with solid red and green
8 × 8 frames. It was generated with Debian 13's `avifenc`:
`avifenc --speed 10 --timescale 1000 --duration 70 red.png --duration 160 green.png avif-sequence.avif`.
The regression checks the two decoded frames, microsecond timing and
infinite playback and accepts a diagnostic still preview when the optional
backend is disabled.

`avif-hdr-sequence.avif` uses the same source frames, generated with
`avifenc --depth 10 --yuv 444 --cicp 9/16/9 --timescale 1000 --duration 70 red.png --duration 160 green.png -o avif-hdr-sequence.avif`.
It covers 10-bit BT.2020 PQ frames and the SDR tone-mapping path.

`heic-sequence.heic` is a generated CC0 fixture from
`tests/support/make-heif-sequence.c` and the libheif x265 encoder. It contains two
solid-color HEVC images at 70 ms and 160 ms with two presentations.

`heic-multitrack.heic` adds a blue video track before the red/green image
track. Generate it with `make-heif-sequence heic-multitrack.heic multitrack`.
The test fixture generator derives infinite-repeat, edit-offset,
non-unit-rate and invalid-duration inputs from the original HEIC sequence.


The two pages in `multipage.tiff` carry `Creator 1` / `Creator 2` and
`Description 1` / `Description 2` in their separate TIFF directories for
page-local metadata selection and export tests. Original 16-bit pixel data
and dimensions are unchanged.

`mixed-profile-pages.tiff` is a synthetic CC0 two-page 8 × 8 RGB16 TIFF.
Both pages contain the same code values (8192, 32768, 4096). The first page
embeds a Little CMS sRGB profile with a normalized creation date and unspecified
profile ID; the second embeds `custom-rgb-gamma.icc`. Generated with tifffile
using separate TIFF directories and tag 34675 for each ICC payload. The fixture
checks exact independent ICC digests and reopened colors during complete TIFF
conversion; tifffile is not needed at build or test time.

`named-planes.tiff` is a generated CC0 four-page 4x3 grayscale TIFF for
named OpenEXR channel assembly. Reproduce using Pillow: create four mode L
images of size (4, 3) filled with 255, 0, 255 and 128, then save the first
with `save_all=True` and the other three as `append_images`.

`vector.svgz` is the deterministic gzip-compressed form of the existing CC0
`vector.svg` fixture (Python `gzip.compress` with `mtime=0`). The public
headless test compares source geometry, preview bytes and region samples for
both representations.

`hdr-light-pages.tiff` is a generated CC0 two-page neutral RGB TIFF for
independent HDR collection light-level regression. Reproduce with Pillow by
creating two mode RGB images of size (64, 64) filled with (64, 64, 64) and
(192, 192, 192), then saving the first with `save_all=True`, the second as
`append_images`, and `compression="tiff_deflate"`. The public test computes
its expected light levels independently using the sRGB and ST 2084 equations.


`custom-rgb-gamma.icc`: independent 600-byte ICC.1 v4 display matrix profile
created with the LittleCMS `cmsCreateRGBProfile` API. D65 white (0.3127,
0.3290), custom RGB primaries (0.67, 0.32), (0.27, 0.65), (0.15, 0.06),
and channel gamma values 1.8, 2.2, 2.4. Creation timestamp normalized to
2026-01-01 UTC; profile ID remains unspecified. This synthetic fixture is not
an external production profile. It verifies custom bases independently of
the component's profile handling.


`custom-rgb-pq.icc` and `custom-rgb-hlg.icc`: independent 25,220-byte ICC.1
v4.4 fixtures created from `custom-rgb-gamma.icc` with LittleCMS. Replace
each TRC with 4,096 uniformly spaced 16-bit samples of the normalized
ST 2084 EOTF (PQ) or inverse BT.2100 OETF (HLG). Set full-range RGB custom
CICP (2, 16/18, 0, 1), `lumi` Y to 10000/1000 respectively, and compute
the profile ID using LittleCMS. Preserve the original D65 custom colorants.
These are generated reference fixtures, not external production images.

`collection-pages.tiff` and `basis-pages.tiff` are independently sized CC0
regression inputs derived from `multipage.tiff` and `named-planes.tiff` using
nearest-neighbor sample replication (64 × 64 and 24 × 16 respectively).
`sequence-conversion.gif` contains three solid RGB frames at 64 × 64, with
100 ms delays and one loop. These inputs avoid export-resizing dependencies.
