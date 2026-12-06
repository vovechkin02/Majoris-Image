# Post-Codex Priority 2: advanced profiles and native EXR preservation

Input: Majoris-Image 2.0.1, Post-Codex Priority 2 Remaining Layouts.

## Implementation

- ASTC: all 14 standardized 2D footprints, explicit sRGB and linear LDR in
  KTX/KTX2, and sRGB or identifiable HDR in raw ASTC. Retains existing KTX2
  HDR profiles. The decoder inspects HDR endpoint modes and FP16 void-extent
  blocks; a raw HDR encoding that would reopen as LDR is rejected. The native
  container writer and existing advanced collection/mip paths share the same
  profile adapter. Raw files have no transfer signaling, so unsignaled LDR
  retains the existing sRGB policy and raw linear authoring is not advertised.
- OpenEXR: `tiled-mipmaps` and `tiled-ripmaps` produce round-down resolution
  hierarchies, using 64-pixel tiles and premultiplied-alpha filtering of the
  linear normalized raster. Generated base images are bounded to 8 Mi pixels.
  Multipart assembly accepts multiresolution parts under its resource limits.
  The `source-channels` native export copies the selected part with original
  channel names, sample types, sampling, overscan and data/display windows,
  including stored tiled levels. It rebuilds the structural header and
  retains color interpretation attributes, not arbitrary descriptive metadata.
  It rejects transforms, raster export, resize, deep parts, incomplete parts
  and excessive channel/sample counts. It cannot create new arbitrary
  auxiliary channels from a normalized RGBA raster.
- BPTC: optional balanced BC6H signed/unsigned strategies compare mode 11
  against mode 10 across all 32 two-subset partitions. Balanced BC7 compares
  mode 6 against mode 5 across four channel rotations. Decoded squared sample
  error determines candidate selection. The earlier fixed-mode encoders and
  default export behavior are unchanged. These are not exhaustive searches of
  every legal BPTC encoder mode or perceptual rate-distortion optimizers.
- Advanced KTX1: recognizes big-endian headers, metadata lengths, level sizes
  and floating-point scalar samples, and the zero mip-count convention for a
  supplied base level. Compressed block payloads are not scalar-byte-swapped.
  Staged collection records must still use the canonical writer byte order.
- New `priority2-advanced-profiles` worker capability gates added selectors;
  existing worker protocol numbers, public ABI baselines, dependencies and
  sandbox contracts are retained. Older workers do not advertise the new
  selectors. Existing native and integration test targets are expanded.

## Verification

Executed on this source revision:

| Check | Result |
| --- | --- |
| Native advanced texture suite, warnings as errors, UBSan | Passed |
| Balanced BPTC comparisons across three containers | 9/9 strictly improved on the fixed-mode encoder for the test image |
| Big-endian KTX1 RGBA16F/RGBA32F sample round trips | 2/2 exact |
| Existing independent BPTC reference corpus | 4,608 blocks passed |
| Existing finite binary16 round trips | 63,488 passed |
| Existing advanced collection combinations | 105 passed, plus 20 existing outer-compressed combinations |
| Existing generated advanced mipmaps | Passed |
| Existing legacy KTX2 compressed mip regressions | Passed |
| ASTC expanded native test source C compilation | Passed (compile-only) |
| Python release unit tests | 68/68 passed |
| Declaration documentation | Vala 864/864, Python 281/281, native headers 288/288, native definitions 765/765 (2,198 total) |
| Python, UI/XML and shell syntax | 29 Python, 4 UI/XML, 2 shell files passed |

The native test uses the actual advanced texture and collection code with
zlib/Zstandard. Temporary abort-only stubs resolve uninvoked ASTC and legacy
BC1–BC3 Magick backend symbols. None of those stubs are in the delivered
archive. No stubs substitute for tested BPTC operations. The ASTC test source
was compiled but its library-backed execution was not performed. The complete
OpenEXR and Vips-backed native tests, Vala worker, public integration, security,
ABI/GIR, packaging and installed consumer checks remain to be run in Codex.
The C++ ASTC/OpenEXR source changes have not been compiled locally. Existing
historical full-build logs remain historical; no claim of a new complete build
is made. The declaration checker establishes documentation coverage, not full
style qualification.

## Codex qualification requirements

Build the complete source using the existing required dependency contract,
including astcenc, OpenEXR, TurboJPEG and libktx. Execute the expanded existing
`test-advanced-texture`, `test-astc-hdr-texture`, `test-exr`,
`test-specialist-codecs` and encoder catalog tests, and the full existing
Meson and release suites. Specifically verify native source-part copying of
UINT auxiliary samples and overscan; actual mip/rip level directories and
samples; all explicit ASTC footprints and transfer profiles; and public worker
selectors and compatibility gates. Fix actual integration defects without
weakening or skipping tests, changing defaults or removing required codecs.

## Remaining scope

The major outstanding advanced profile implementation groups are addressed,
with explicit limitations. Full Priority 2 completion is not yet established:
new arbitrary EXR channel authoring requires a channel-aware input contract;
raw ASTC cannot independently signal linear versus sRGB LDR; unsupported legal
external container variants (including further noncanonical metadata and
storage arrangements) remain to be audited against independent fixtures.
Balanced BPTC encoding uses two modes per codec rather than every possible
mode. Full current-code qualification is still pending. These boundaries are
not represented as complete unrestricted format support.

## Format references

- Khronos KTX 1 and 2 specifications: https://registry.khronos.org/KTX/
- Khronos Data Format Specification: https://registry.khronos.org/DataFormat/
- OpenEXR native interfaces: https://openexr.com/en/latest/ReadingAndWritingImageFiles.html
- ASTC library source and API: https://github.com/ARM-software/astc-encoder

## Archive checks

Retained all 484 original files; 24 modified, one report added,
none removed. Original archive entry permissions, engineering standards,
both public ABI baselines and historical verification evidence are preserved.
Archive integrity and source byte equality checked.
