# Post-Codex Priority 2: precision and sample layouts

## Scope

Input: Majoris-Image 2.0.1, Post-Codex Priority 2 Mipmaps and Raster Layouts.
This pass extends existing format adapters and the worker capability contract without
changing existing default exports, public ABI baselines, or sandbox restrictions.

- Reversible JPEG 2000: explicit 8-, 10-, 12-, and 16-bit normalized sample precision;
  boxed RGB, RGBA, grayscale and grayscale-alpha, and raw RGB/grayscale codestreams.
  Raw codestream output does not claim alpha interpretation. Precision inspection
  uses the codestream SIZ marker. Samples are quantized to the selected grid before
  reversible encoding; this is not a promise to preserve arbitrary 16-bit samples
  in a lower-precision output.
- TIFF: explicit 8/16-bit grayscale, grayscale-alpha, separate-plane RGB/RGBA and
  tiled RGB/RGBA still output. Layout options use lossless Deflate. The native
  writer checks the encoded layout, sample type, alpha and supplied ICC bytes.
  The production adapter constructs the appropriate RGB or grayscale ICC profile.
  These selectors do not extend HDR or multipage layout support.
- DDS, KTX and KTX2: automatic mip generation with BC1, BC2, BC3, unsigned BC4/BC5
  and signed BC4/BC5. Color mips retain the existing linear-light alpha-aware
  filtering; data-channel mips use numeric averaging. Existing bounds remain in
  effect. The generated-mip and explicitly supplied collection paths reuse the
  same block encoders.
- Capability negotiation prevents older workers from advertising the new modes.
  Existing public API signatures and historical verification records are retained.
  New catalog and cross-format public integration cases are registered.

## Verification on this revision

| Check | Result |
| --- | --- |
| Native precision/layout suite, warnings as errors and UBSan | Passed: 24 JPEG 2000 container/depth/component combinations and eight TIFF layout/depth combinations |
| Native generated-mipmap suite, warnings as errors and UBSan | Passed: 21 compressed container/profile combinations and three uncompressed profiles |
| Existing texture layouts, BC data textures and KTX2 block-layout suites | Passed with UBSan |
| Python release unit tests | 68/68 passed |
| Declaration documentation | Vala 845/845; Python 281/281; native headers 246/246; native implementations 638/638 |
| Python, XML, UI and shell syntax | Passed (29 Python, 2 XML, 2 UI, 2 shell files) |

The JPEG 2000 tests compare decoded samples using OpenJPEG. TIFF tests compare
sample values and layout tags using libtiff, including partial edge tiles. The
standalone TIFF tests do not supply ICC profiles; the production ICC adapter is
not qualified by those tests. Texture tests use the installed ImageMagick 7.1.2
HDRI backend and actual block encoders. Temporary abort-only link stubs were used
for uninvoked ASTC routines; these are not part of the delivered source.

## Not run / remaining work

Full Meson/Vala/GTK compilation, worker integration, public ABI/GIR qualification,
Debian packaging, extended security tests and formatter qualification were not run.
The available environment lacks the necessary full development toolchain. The
previous Codex 47/47 result applies to its historical baseline, not this revision.

Outstanding implementation includes higher-precision JPEG, further JPEG 2000
sample/component profiles, additional TIFF layouts beyond the implemented SDR
selectors, BC6H/BC7, HDR ASTC, cube arrays, Basis Universal and additional
supercompression combinations, OpenEXR channels/data windows/tiled output, and
remaining portable format variants. Priority 2 is not complete. No unsupported
representation is marked as implemented solely to close the checklist.

The existing engineering standards document is retained unchanged. The declaration
checker establishes documentation coverage, not complete standards qualification.
