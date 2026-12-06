# Priority 2 continuation: specialist codecs and layouts

## Scope and dependency contract

Input: `Majoris-Image-2.0.1-Post-Codex-Priority2-BPTC-Advanced-Collections(1).zip`.
The user requested source implementation against the intended codec APIs with
Codex responsible for complete compilation and correctness qualification. This
revision adds real codec paths rather than optional disabled placeholders.
Existing public ABI baselines, defaults, sandbox restrictions and protocol
numbers are unchanged. The new worker capability gates additive selectors.

Required build interfaces: TurboJPEG >= 3.1.2 and KTX-Software 4.4.2 (4.x
`ktxBasisParams` API, encoder/transcoder and Zstandard support). The Debian
build dependency `libktx-dev` denotes the Majoris package for upstream libktx;
it is not a claim that this version is available in the stock Debian 13 archive.
Codex must provision the real libraries and matching headers/runtime packages,
including existing astcenc, OpenEXR, Vips and other required dependencies.
Meson requires both new interfaces; do not substitute stubs or disable codecs.

## Implemented source paths

- Native 12-bit DCT JPEG and predictive lossless 8/12/16-bit JPEG; bounded
  extended JPEG reader with original sample precision and ICC extraction.
- KTX2 Basis ETC1S and UASTC encoding/transcoding, UASTC/Zstandard encoding,
  explicit still/array/cubemap/mip geometry, bounded input and level-index
  validation. Output uses the normalized sRGB visual sample contract.
- Tiled EXR RGB(A), exact neutral-gray Y/Y+A, source-window output when the
  data window fits the unchanged display canvas, and tiled multipart copy.
- Generated float16/float32, BC6H, BC7 and HDR ASTC mip chains; legacy RGBA8 and
  BC1–BC5 mipmapped 2D and cube arrays.
- Direct PQ/HLG planar and tiled 16-bit TIFF still and multipage layouts.
- Single-channel float32 grayscale PFM authoring.
- Worker compatibility gates, catalog options, native and public validation
  tests, and mandatory release-test registration.

## Executed checks

- Expanded native advanced texture test executable passed, using GCC
  `-Wall -Wextra -Werror` with UndefinedBehaviorSanitizer. It exercised 15
  new generated profile/container combinations, all prior advanced still and
  collection cases, and the existing BPTC regression corpus. An abort-only
  temporary link stub for uninvoked HDR ASTC routines was used outside the
  repository. No such stub is shipped.
- Existing native JPEG 2000/TIFF precision-layout suite passed with warnings as errors and UBSan.
- Python release suite: 68/68 passed.
- Python, XML, UI and shell syntax checks passed.
- Source declaration documentation: 854 Vala, 281 Python, 275 native headers,
  729 native definitions; all documented (2,139 declarations).
- The full Meson/Vala/GTK/worker build, the specialist-library regression
  executable, updated legacy texture collection suite and public integration
  cases have not been run on this revision. Historical Codex evidence belongs
  to the earlier source. No new ABI, GIR, installed-consumer or package
  qualification is claimed.

## Codex qualification requirements

1. Provision the mandatory library API versions above, including matching
   runtime packages; run a clean full build with the existing configuration.
2. Run the complete Meson suite including the required specialist-codec test,
   advanced texture and legacy collection suites, public worker and catalog
   tests. Verify real 12-bit and lossless JPEG files, external Basis fixtures,
   EXR partial/offset tiles and multipart inputs, PQ/HLG TIFF output and every
   new selector through the worker. Run malformed-input and memory-bound tests.
3. Resolve any compiler/API, packaging, orientation/ICC, interoperability or
   integration issues without suppressing tests, weakening the security
   contract, or changing the public ABI baselines. Run installed ABI/GIR,
   consumers, Debian package and formatting qualification. Replace historical
   qualification artifacts only with actual evidence for the current revision.

## Remaining implementation boundaries

Priority 2 is not fully closed. The source does not yet implement signed and
subsampled JPEG 2000 authoring, arbitrary named EXR channel/overscan and
multi-resolution tile authoring, general advanced BC/float KTX2 supercompression
or legacy supercompressed cube/mip combinations, raw ASTC HDR/linear and
configurable LDR encoding profiles, PQ/HLG grayscale TIFF layouts, additional
portable MAXVAL/tuple variants, or legacy ICO/ICNS collection representations.
BC6H/BC7 compression mode search remains limited to the valid existing encoders.
The new specialist paths also require real dependency and interoperability
qualification; neither the code's presence nor the focused native checks
establish complete correctness. These are explicit remaining scope items, not
features reclassified as complete.

## Upstream API references

- https://github.com/libjpeg-turbo/libjpeg-turbo/tree/3.1.2
- https://github.com/KhronosGroup/KTX-Software/tree/v4.4.2
- https://openexr.com/en/latest/ReadingAndWritingImageFiles.html
- https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html
