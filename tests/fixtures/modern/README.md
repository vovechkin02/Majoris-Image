# Focused Priority 5 reader regressions

These seven small cases are test-only and do not change the Priority 2 baseline
catalog. `catalog.json` records the image and oracle hashes, geometry, precision,
color identity, tolerances and provenance. Ordinary tests need no encoder.

- JPEG XL: lossless 16-bit RGBA, lossy XYB RGB with a decoded reference, and
  16-bit PQ/HLG RGB, generated using FFmpeg with libjxl. The decoded reference
  is a codec integration oracle, not an independent codec implementation.
- HEIF: libheif uncompressed RGBA with varying alpha and nonsquare dimensions.
- OpenEXR: one half-float tile with Y and associated alpha, negative data-window
  offset, signed HDR samples and transparent display-window padding. A small
  specification-based test generator supplies exact channel and geometry oracles.
- Ultra HDR JPEG: a nonsquare constant base and gain map with EXIF orientation 6,
  using the existing MPF/XMP generator and analytic linear reference.

Regenerate from the repository root with:

```sh
python3 -B tests/support/make_modern_regressions.py
```

Requires the existing fixture-development tools (Pillow, FFmpeg with libjxl and
libheif's `heif-enc`). No new production dependencies or writing API are added.
The worker and GTK tests require every case. The installed strict release gate
also exercises the three full-toolchain HEVC cases through ImageView.
