# Post-Codex Priority 2: cube arrays, BC supercompression and linear TIFF

## Scope

Input: Majoris-Image 2.0.1, Post-Codex Priority 2 Precision Layouts.
This pass implements additional existing-format representations rather than
introducing new format families.

- DDS, KTX, KTX2: single-level cube arrays (2–21 cubes, six equal square faces
  per cube), uncompressed RGBA8 and seven existing block profiles. The existing
  128-surface and decoded-raster limits remain in force. Cube-array authoring
  is exposed using `cube-array` and its BC suffixes.
- KTX2: BC1–BC5 including signed BC4/BC5 combined with zlib or Zstandard, for
  stills and regular 2D arrays. Existing BC descriptors remain in use. The outer
  compression stream preserves encoded block bytes, not the original raster.
  The reader retains only the selected block layer and bounds both the encoded
  and decoded sizes. Existing standalone zlib/Zstandard paths are preserved.
- TIFF: float32 linear RGB/RGBA separate-plane and tiled still output, lossless
  Deflate, 64 x 64 tiles, straight alpha, finite extended-range samples, and
  a 16 Mi-pixel float-raster bound. The production adapter supplies a linear
  sRGB ICC profile. The writer verifies the resulting sample/layout tags and
  any supplied profile bytes. Direct PQ/HLG and multipage explicit layouts are
  not added by this change.
- Public selectors and catalog flags are additive. Older workers must not
  advertise these modes. Public signatures, ABI baselines, existing defaults,
  worker protocol numbers, and sandbox restrictions are retained.

## Verification on this revision

| Check | Result |
| --- | --- |
| Native texture collection suite | Passed: 96 geometry/profile combinations, including 24 new cube-array combinations, plus 28 new BC/supercompression still/array combinations |
| Native precision layout suite | Passed: 24 existing JPEG 2000 combinations, eight existing SDR TIFF layouts and four float TIFF layouts |
| Native texture layouts, BC data textures, KTX2 block layout, generated mipmaps, and still variants | Five additional suites passed |
| Python release unit tests | 68/68 passed |
| Declaration documentation | Passed |
| Full Meson/Vala/GTK/worker integration | Not run |
| Installed ABI/GIR, Debian package and consumer qualification | Not run |
| Formatter and Git-index mode checks | Not run |

The seven native suites were built with warnings as errors and UBSan. The
texture tests used the actual ImageMagick 7 HDRI backend and real staged PNGs.
Tests compare cube and array header fields, selected decoded samples, and
independently decompressed block bytes. They check invalid geometry, truncated
payloads, unsupported selectors and failed-output cleanup. Native TIFF tests
read exact float samples with libtiff, including negative values, highlights,
partial tiles and straight alpha; nonfinite color and out-of-range alpha are
rejected. The standalone TIFF suite does not exercise the Vips/ICC adapter.
Temporary abort-only link stubs were used for unrelated, uninvoked ASTC, HEIF
and OpenEXR routines during standalone testing. No stubs are shipped.
The previous Codex logs and packages are historical evidence only, not tests or
binaries rebuilt from this revision. The public integration cases for the new
selectors are registered but unexecuted locally.

## Outstanding Priority 2 requirements

Priority 2 is not fully complete. Higher-precision JPEG (local libjpeg-turbo
2.1.5 does not expose the newer multi-precision APIs), BC6H/BC7, HDR ASTC,
Basis Universal and expanded OpenEXR channel/data-window/tile authoring remain
implementation gaps. The required development interfaces are not available
locally and dependency repository access failed. Further signed/subsampled/lossy
JPEG 2000 profiles, transfer-coded and multipage TIFF sample layouts, specialized
portable formats, mipmapped cube arrays and BC-supercompressed cube/mip
combinations are not completed in this pass. Full updated integration and package
qualification also remain outstanding. These are not removed from the checklist
or represented as supported. No unrelated architecture changes are needed.

## Container specification references

- https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html
- https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html
- https://learn.microsoft.com/en-us/windows/win32/direct3ddds/dds-header-dxt10

## Archive and standards checks

The original 463 files are retained; 24 are modified and this
report is added. Original executable mode bits and historical reports are retained.
The v1.8 standards and both ABI baseline files match the supplied revision byte
for byte. Declaration documentation: 846 Vala, 281 Python, 251 native header
and 647 native implementation declarations, all documented (2,025 total).
Python syntax (29 files), XML/UI syntax (four files) and shell syntax (two
files) passed.
