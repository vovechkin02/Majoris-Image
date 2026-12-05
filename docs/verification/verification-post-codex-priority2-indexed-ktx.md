# Post-Codex Priority 2 — exact indexed bitmaps and KTX 1 block compression

## Scope and implementation

Input: `Majoris-Image-2.0.1-Post-Codex-Priority2-Compressed-Textures-JP2-Icons(1).zip`.
The historical Codex 47/47 test logs and binary packages qualify an earlier
revision only. This pass does not claim all still-format variants are complete.

- BMP and ICO now accept `indexed1`, `indexed4`, and `indexed8` still selectors.
  A fixed-size hash table collects exact normalized RGB samples in a bounded
  two-pass row writer. Palette overflow and incompatible alpha fail before
  opening the output. BMP is opaque; ICO supports binary alpha with a one-bit
  AND mask and zero XOR color at transparent pixels. Output uses bottom-up,
  four-byte-aligned rows, explicit palette entries and checked dimensions.
  No automatic quantization is performed. Lossless applies to visible RGB
  and alpha at the normalized sample precision, not hidden transparent RGB.
- KTX 1 accepts explicit sRGB BC1, BC2 and BC3 stills and arrays, reusing the
  existing validated BC encoder and decoder. Only the supported little-endian,
  single-level, single-face 2D profile is accepted. BC1 authoring is opaque;
  BC2 uses four-bit alpha and BC3 interpolates alpha. Lossless requests fail.
  The decoded 128 MiB level budget, metadata bounds and geometry checks remain.
  Compressed layer size and exact full-file length are checked before reading.
  Reference: https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html.
- Additive worker facts gate the new selectors. Existing defaults, public ABI
  baselines, protocol versions, sandbox restrictions and resource limits remain.
  Private format adapters reuse existing functionality rather than introducing
  new public types or unnecessary design-pattern abstractions.

## Verification performed

- Python release tests: 68/68 passed.
- Documentation checker: Vala 837/837, Python 281/281, native headers 226/226,
  native definitions 577/577 (1,921/1,921).
- Expanded native still-variant suite compiled with GCC `-Wall -Wextra -Werror`
  and UndefinedBehaviorSanitizer and passed. Includes six indexed BMP/ICO
  round trips using ImageMagick's reader, binary alpha, odd row widths, palette
  overflow, invalid alpha and bit depth; three KTX BC still and array profiles,
  header checks, different selected layers, odd edge geometry, truncated and
  trailing payload rejection, and the existing still-variant regressions.
  Temporary link stubs for uninvoked ASTC functions were required locally;
  no stubs are shipped. Real ASTC linkage was not tested.
- Native collection writer compiled standalone with warnings as errors.
- Public catalog, worker export and collection integration cases were updated,
  but the complete Meson/Vala/GTK toolchain is unavailable in this environment.
  Full native codec integration, installed ABI/GIR, Debian package rebuild,
  formatter and interoperability qualification were not run. The archived
  previous Codex results do not qualify this revision.
- The existing engineering standards and public ABI baseline files are unchanged.
  ZIP creation preserves all original entry permissions and historical artifacts.

## Remaining Priority 2 work

Higher-precision JPEG; additional JPEG 2000 precision/component layouts;
TIFF sample and compression variants; additional BMP layouts including RLE;
legacy indexed ICNS; DDS BC4–BC7; KTX2 GPU block compression and Basis;
KTX/DDS advanced cubemap and mipmap layouts; explicitly color-managed HDR
GPU textures and ASTC; OpenEXR additional channels and tiled output;
portable-format precision/sample layouts; full integrated qualification.
The new modes do not imply support for these representations.
