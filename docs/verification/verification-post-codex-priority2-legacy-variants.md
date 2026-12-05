# Post-Codex Priority 2 — legacy raster and compressed collection variants

## Baseline

Input: `Majoris-Image-2.0.1-Post-Codex-Priority2-Still-Format-Parity(1).zip`.
The retained Codex packages and 47/47 Meson results refer to an earlier
revision, not to the present source. The previous Priority 2 report remains
unchanged. This continuation modifies 20 existing files and adds this report.
The Engineering Standards v1.8 document and ABI symbol baselines are unchanged.

## Implemented contracts

- ICO: explicit `compression="dib"` writes one bottom-up 32-bit BGRA DIB with
  a correctly aligned one-bit AND mask. Fully transparent pixels are marked in
  the mask. The existing default still encoder and PNG-backed collections are
  unchanged. Hidden RGB at alpha zero is not guaranteed by external decoders.
- ICNS: exact one-bit `ics#`, `ICN#` and `ich#` image/mask read and write at 16,
  32 and 48 pixels; standalone 32-pixel `ICON` decoding. Legacy RGB entries
  use a matching one-bit mask if no eight-bit mask exists. Duplicate mask
  declarations and incorrect lengths fail. `compression="mono"` rejects
  nonbinary color and alpha instead of quantizing silently. Mini rectangular
  icons and other indexed palettes are not included.
- BMP: explicit `compression="rgb565"` writes a 16-bit BI_BITFIELDS bitmap with
  red, green and blue masks, aligned rows and rounded 5:6:5 sample conversion.
  This is a lossy representation of RGB8 and cannot be selected with
  `lossless=true`. The native writer rejects nonopaque input. Normal alpha
  composition remains the responsibility of the existing export pipeline.
- KTX2: `compression="zlib"` is now available for independent equal-sized
  RGBA8 collections, not only single stills. The writer keeps one compressor
  state and one decoded layer at a time, with the existing 128-layer and
  128 MiB decoded byte limits. Finalization requires exactly the declared
  number of layers. Read-back inflates the whole level and verifies its size,
  checksum, framing and selected layer geometry without repeatedly inflating
  the same level. No new intermediate files or sandbox privileges.
- Worker discovery: new optional capability facts for legacy icon modes,
  RGB565 BMP, and KTX2 collection zlib are validated by Core. The public
  catalog does not expose the new choices when those facts are absent.
  Older workers reject new option tokens instead of silently selecting them.
  Existing tokens, defaults, public ABI entries and worker protocol numbers
  are unchanged. Core and worker should be deployed together.

## Architecture and standards

The existing native adapter and collection writer boundaries are preserved.
The KTX2 streaming compressor owns zlib state, not the output file; the caller
owns file closure and incomplete-output removal. The same implementation is
used for single images and collections. The changes do not introduce an
unnecessary pattern hierarchy. New declarations use structured documentation;
no public symbols were removed and no historical tests were disabled.

## Verification performed on this revision

- 68/68 Python release tests passed (`unittest discover`).
- Declaration documentation passed: Vala 837/837, Python 281/281, native
  headers 215/215, native definitions 538/538 (1,871/1,871).
- Expanded `test-still-variants` compiled with GCC `-Wall -Wextra -Werror`
  and UndefinedBehaviorSanitizer; all assertions passed. It exercised earlier
  PSD/PSB, DDS, ICNS, JP2 extraction and KTX2 tests and the new DIB ICO,
  monochrome ICNS, mask fallback, RGB565 BMP and streamed KTX2 array tests.
  ImageMagick 7 Q16 HDRI and zlib were used. The standalone test linked local
  temporary stubs for uninvoked ASTC functions, as in the previous pass;
  no stubs are included in the source or release ZIP.
- `collection-writer.c` compiled standalone with warnings as errors.
- Python, XML/UI and shell syntax checks passed.
- ZIP integrity and original Unix file modes checked directly. The Git-index
  portion of `check_release_modes.py` could not run because the supplied ZIP
  is not a Git checkout. Both required executable entries were checked.
- Extended public integration cases cover the DIB and RGB565 modes, catalog
  validation, and both uncompressed and compressed KTX2 collections. These
  Vala/worker cases are registered in the existing Meson suite but were not run.
- Complete Meson/Vala/GTK compilation, installed ABI/GIR, Debian package
  construction and installation, and full native qualification: not run.
  The complete dependency/toolchain set is unavailable in this environment.

## Outstanding Priority 2 scope

Priority 2 is still incomplete. Remaining work includes higher-precision JPEG;
additional JPEG 2000 precision/components and JPEG 2000-backed ICNS;
additional TIFF samples/compression; additional BMP and indexed icon variants;
DDS block compression variants, compressed arrays, mipmaps and cubemaps;
KTX/KTX2 other compression schemes, GPU block formats, mipmaps and cubemaps;
HDR texture representations (including ASTC with explicit color contracts);
OpenEXR extra channels and tiled authoring; additional portable-format sample
layouts; and full integrated regression and interoperability qualification.
These limitations are not silently represented as supported modes. The scope
of the original revised Priority 2 has not been reduced to claim completion.
