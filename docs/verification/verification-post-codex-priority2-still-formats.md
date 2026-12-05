# Post-Codex Priority 2 — still-image variant parity

## Baseline and scope

Input: `Majoris-Image(20261205-030832).zip`. The archived Codex logs record
47/47 Meson targets passing, installed consumers passing, and 293 Core / 77
GTK ABI symbols. These results and the retained packages and qualified source
snapshot describe the input revision only. This revision has not been built
with that complete toolchain. The Engineering Standards v1.8 file is unchanged.

## Changes

- PSD/PSB: 8/16-bit transparent composite writing through a generated straight
  RGBA layer and white-matted merged preview. Opaque behavior is retained.
  Merged preview RGB quantization is alpha-dependent; hidden RGB at zero alpha
  is not guaranteed in the merged preview. No editable-layer authoring API.
- ICNS: raw xRGB and planar RLE legacy RGB entries at 16, 32, 48 and 128 pixels,
  optional separate 8-bit masks, and legacy 48-pixel output. Existing PNG
  entries and collection output remain available. Malformed lengths and runs
  are rejected.
- JPEG 2000: distinct `j2k` encoder mode, bounded JP2 codestream extraction,
  raw stream identification, 8/16-bit RGB SDR, no embedded ICC or metadata.
  Existing JP2 output and defaults remain unchanged.
- DDS: explicit lossy BC1 (opaque) and BC3 (alpha) single-image compression,
  header and payload validation. Legacy uncompressed behavior is unchanged.
- KTX2: optional zlib single-level RGBA8 output, bounded exact-size zlib
  decoding including array layers. Compressed collection output is not added.

New format IDs and compression tokens require matching Core/worker deployment.
Existing public symbol baselines and sandbox policies are retained. The new
helpers extend existing codec adapters rather than introduce a new pattern
hierarchy. Resource limits and strict malformed-input failure remain in force.

## Verification of this revision

- Python release tests: 68/68 passed.
- Declaration documentation: Vala 837/837, Python 281/281, native headers
  209/209, native definitions 528/528 (1,855/1,855).
- Native `test-still-variants` compiled with `-Wall -Wextra -Werror` and UBSan,
  and passed using local ImageMagick 7 Q16 HDRI and zlib. Local standalone
  linking used stubs only for the uninvoked ASTC functions; no stubs are shipped.
  Checks include 8/16-bit PSD/PSB alpha and visible color, ICNS RLE truncation
  and overrun rejection and 48-pixel exact RGBA, DDS BC1/BC3 framing, KTX2
  exact round trips, compressed array layer reading, invalid lengths and
  trailing bytes, JP2 extended-size boxes and invalid markers.
- Independent Pillow/OpenJPEG fixtures: extracted raw codestreams from
  lossless 8-bit RGB and 16-bit grayscale JP2 decoded to exact samples.
- New Meson unit target and expanded public catalog/export integration tests
  are registered but full Meson/Vala/GTK compilation, the worker path, installed
  ABI/GIR and Debian package qualification were not run in this environment.
  Local full-build development dependencies are unavailable.

## Remaining scope

Priority 2 is not closed. Legacy ICO authoring, one-bit ICNS masks and JP2
icons, wider JPEG/JPEG 2000/TIFF/BMP and portable-format precision variants,
compressed texture arrays, additional block formats, mipmaps, cubemaps, HDR
textures and ASTC HDR remain incomplete. Full native integration and
independent interoperability qualification are necessary for the new paths.
No prior AVIF timed-metadata gate or unrelated HDR backlog is changed here.
