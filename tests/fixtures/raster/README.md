# Supplemental standard raster regressions

These small generated inputs and decoded oracles serve the existing Priority 4
native and GTK tests. They are not additional format families or a separate
fixture framework. The original catalog and its source-pattern references are
unchanged. Ordinary tests consume these checked-in bytes offline.

Regenerate with `python3 -B tests/support/make_raster_regressions.py` from the
source root, using the existing fixture development dependencies. This revision
was generated with Pillow 12.3.0, NumPy 2.3.5 and tifffile 2026.5.15. All 17
generated files reproduced byte-for-byte with that toolchain. Tool upgrades may
change encoded bytes or rounding; review changes before updating references.

- The seven `jpeg-*.rgba` / `webp-lossy.rgba` files are oriented RGBA8 decoded
  references from Pillow, not the original encoding source patterns. Pillow may
  use the same underlying codecs as the worker; these references cross-check
  the integration and orientation, not independent codec implementations.
- TIFF palette, inverted gray and associated-alpha files are generated from
  explicit integer arrays by tifffile. Palette values are recorded as little-endian
  RGBA16, not scaled to eight bits. Associated alpha uses the same expected
  straight RGBA8 values as the TGA case.
- WebP orientation and interlaced GIF use Pillow with explicit source pixels;
  expected pixels are computed directly in `tests/unit/test_decode_worker.py`.
- The BMP and TGA inputs are constructed from explicit format fields and pixels.
  Their numerical oracles are calculated from those source values, not the worker.
- QOI informational-channel and TGA indexed regressions use small inline inputs.

All supplemental content is generated for this project or derived from its existing
synthetic fixtures; no new third-party image assets are introduced.
