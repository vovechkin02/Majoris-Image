# Post-Codex Priority 2 — BMP RLE and KTX2 block compression

## Changes and contracts

Input: `Majoris-Image-2.0.1-Post-Codex-Priority2-Indexed-Bitmaps-KTX(1).zip`.
The archived Codex 47/47 results and packages qualify an earlier revision.

- BMP supports explicit `rle4` and `rle8` lossless palette output. The existing
  two-pass palette validation rejects excess colors and nonopaque samples
  before opening output. The row encoder emits bounded encoded and absolute
  packets, including alternating RLE4 nibbles, word padding, end-of-row markers
  and an end-of-bitmap marker. The writer patches exact file and image sizes.
  Existing uncompressed indexed BMP and ICO modes retain their behavior.
- KTX2 supports BC1 RGBA sRGB, BC2 sRGB and BC3 sRGB still and array output
  and selected-layer decoding. Vulkan formats 134/136/138 use canonical
  Khronos basic descriptors, 4-by-4 texel blocks and 8-/16-byte level alignment.
  The existing shared BC payload encoder and decoder are reused. The single
  level, single face, 128-layer, and 128 MiB decoded level bounds remain;
  additional supercompression of BC levels is not supported. BC1 requires
  opaque input; BC2/BC3 have lossy alpha. Lossless BC requests fail.
- Additive worker capabilities (`bmp-rle`, `ktx2-bc`) are validated and filtered
  from the public catalog for older workers; still and collection preflight
  checks reject unavailable operations. No public ABI or protocol version
  changes, default behavior changes, or security-limit relaxations.

Format reference: https://github.khronos.org/KTX-Specification/ktxspec.v2.html
and Khronos dfdutils `createdfd.c` / `KHR/khr_df.h` for descriptor fields.

## Verification performed on this revision

- Python release tests: 68/68 passed.
- Declaration documentation: Vala 837/837, Python 281/281, native headers
  228/228, native definitions 587/587.
- `test-bmp-rle` passed with GCC `-Wall -Wextra -Werror` and UBSan. Independent
  packet decoding checks all rows of length 1–257, long rows, runs, literals,
  invalid depths and indices. A separate temporary fixture harness assembled
  complete RLE4/RLE8 BMP files from the production row writer and independent
  headers and palettes; the installed ImageMagick CLI decoded exact RGB bytes.
- `test-ktx2-block-layout` passed with the same compiler flags and UBSan.
  It writes headers and independently supplies known BC blocks for two
  odd-sized layers of each format, checks descriptor fields and level offsets,
  validates decoded colors and alpha, rejects invalid layers, altered
  descriptors, nonzero padding and truncated payloads.
- Native texture and collection modules compiled with warnings as errors.
  Existing KTX, KTX2, KTX2-zlib and KTX2-zstd still round trips passed using
  standalone production code. Temporary fail-only link stubs for the unused
  ASTC and BC encoder entry points were necessary for local texture tests;
  the stubs were never invoked and are not shipped.
- The full Magick-backed still-variant tests (including the new actual BMP
  writer and KTX2 BC encoder) and Vala worker/catalog/collection cases are
  registered but NOT run locally. The necessary MagickWand, GTK, Vala, Vips
  and ASTC development toolchain is unavailable here. Full build, full
  integrated tests, installed ABI/GIR, Debian package build, and formatter
  qualification were not run. Historical package artifacts remain unchanged.
- The engineering standards and original ABI baseline files are unchanged.

## Outstanding Priority 2 work

This is a partial implementation, not full format parity. Remaining: higher
precision JPEG; additional JPEG 2000 sample/component variants; TIFF sample
layouts and compression modes; additional BMP layouts; legacy indexed ICNS;
BC4–BC7 and other GPU block codecs; KTX2 Basis and combined block/supercompressed
profiles; cubemaps and mipmaps; explicitly color-managed HDR GPU textures and
ASTC; OpenEXR additional channels and tiled output; portable format sample and
precision extensions; full integration qualification of all preceding Priority 2
changes. No unsupported representation is reported as qualified.
