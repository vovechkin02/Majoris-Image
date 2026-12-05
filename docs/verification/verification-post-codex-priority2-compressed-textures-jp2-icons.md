# Post-Codex Priority 2 — compressed textures and JPEG 2000 icons

## Baseline and scope

Input: `Majoris-Image-2.0.1-Post-Codex-Priority2-Legacy-Variants(1).zip`.
The retained Codex 47/47 Meson results and binary packages describe an earlier
revision. The engineering standards and existing public ABI baselines are
unchanged. This pass does not claim full Priority 2 completion.

## Implemented contracts

- DDS BC2/DXT3: explicit lossy still compression. ImageMagick's requested DXT3
  mode produced DXT5 locally. The adapter therefore validates a BC3 payload,
  preserves its compatible color blocks, writes quantized four-bit alpha
  samples and sets the correct DXT3 FourCC. It rejects unexpected framing.
- DDS BC1/BC2/BC3 arrays: single-mip, single-face DX10 sRGB 2D arrays with
  equal geometry, at most 128 layers and a 128 MiB decoded level budget.
  BC1 requires opaque samples, BC2 uses four-bit alpha, and BC3 interpolated
  alpha. The native array reader validates geometry and exact file size and
  decodes the selected layer, including partial edge blocks. The writer
  assembles validated per-layer payloads. Lossless requests are rejected.
- KTX2 Zstandard: explicit `zstd` still and independent-array output, scheme 2,
  canonical RGBA8 sRGB layout. A bounded compressor streams layers, and the
  decoder verifies complete frame consumption and exact decompressed length
  while retaining only the requested layer. The window is capped at 8 MiB;
  the decoded level is capped at 128 MiB. Authored frames use checksums.
  Existing uncompressed and zlib defaults and contracts are retained.
- ICNS JPEG 2000: modern icon types accept bounded JP2/J2K payloads with
  unsigned full-resolution RGB or grayscale components, up to 16 bits and
  explicit straight alpha when present. The direct OpenJPEG adapter checks
  dimensions and limits entry/ICC sizes. Explicit `jp2` output writes lossless
  boxed RGBA8 at modern square icon sizes, not the legacy 48-pixel size.
  PNG still and collection defaults remain unchanged.
- Build and deployment: OpenJPEG >= 2.5 and Zstandard >= 1.4 are mandatory
  native dependencies. Debian and CI dependency declarations are updated.
  New optional worker facts gate catalog options and compressed collections.
  Existing protocol numbers and public ABI symbols are unchanged.

## Architecture and compatibility

The existing native raster, texture and icon adapters remain the selection
boundaries. Private helper functions own format-specific framing and bounded
codec state. Existing worker isolation, metadata removal, staged output
publication and application-facing APIs are retained. No new public types,
pattern hierarchy, or security exceptions are introduced.

## Verification performed

- Python release tests: 68/68 passed.
- Declaration documentation: Vala 837/837, Python 281/281, native headers
  225/225, native definitions 572/572 (1,915/1,915).
- Expanded native `test-still-variants`: compiled with GCC `-Wall -Wextra
  -Werror` and UndefinedBehaviorSanitizer; all assertions passed. It covers
  BC1/BC2/BC3 stills and arrays, alpha and edge geometry, distinct selected
  layers, lossless JP2 RGBA icons, malformed input, and Zstandard streamed
  stills and arrays, in addition to prior format tests. ImageMagick 7 Q16
  HDRI, OpenJPEG and Zstandard were used. Local temporary link stubs for
  uninvoked ASTC operations were necessary; none are included in the ZIP.
- Native `collection-writer.c` compiled standalone with warnings as errors.
- Public catalog, Core and cross-format regression cases are registered;
  the Vala/worker cases were not run locally.
- Full Meson/Vala/GTK build, real ASTC linkage, installed ABI/GIR, Debian
  packaging, full interoperability and formatter checks: not run. The full
  development toolchain is not available here. Earlier logs are not evidence
  that these updated sources compile or pass all integrated tests.

## Outstanding Priority 2 work

Higher-precision JPEG; JPEG 2000 additional precision and component layouts;
TIFF sample layouts and compression; BMP additional layouts and indexed
ICO/ICNS variants; DDS BC4–BC7 and advanced texture layouts; KTX/KTX2 GPU
block formats, Basis supercompression, cubemaps and mipmaps; explicitly
color-managed HDR GPU textures and ASTC; OpenEXR additional channels and tiled
output; portable-format precision/sample layouts; full integrated qualification.
The new profiles do not imply support for these unimplemented representations.

## Archive checks

26 existing files modified, 3 files added, no files removed.
Python, XML/UI and shell syntax checks passed. Original ZIP Unix modes,
including required executable files, are preserved. Historical packages and
qualification logs are unchanged. Git-index checks were not run.
