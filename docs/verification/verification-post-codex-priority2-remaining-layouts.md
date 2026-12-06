# Priority 2 continuation: explicit sample and collection layouts

Input: Majoris-Image 2.0.1 Post-Codex Priority 2 Specialist Codecs.
The existing mandatory dependency contracts, ABI baselines, worker protocol,
security restrictions, and default export selectors are unchanged.

## Implemented

- Signed centered integer JPEG 2000 RGB/gray sample grids, and boxed lossy
  4:2:2/4:2:0 sYCC with independently sized chroma components and odd edges.
- Explicit portable MAXVAL grids, exact neutral gray/alpha tuples and binary
  PAM tuples. Integer grid validation prevents false lossless claims.
- Four legacy ICO and four legacy ICNS collection selectors, combining bounded
  staged encoded icon records with checked directory geometry and masks.
- PQ/HLG gray TIFF profile creation, strict ICC recognition, normalization to
  RGB for transfer decoding and corresponding still/collection selection.
  ICC CICP is not valid in gray profiles; gray profiles use a tabulated kTRC
  and luminance tag. Recognition is limited to the supported curve contract.
- KTX2 outer zlib/Zstandard compression for canonical legacy and advanced
  levels, including generated mips and explicit cube/array/mip collections.
  Selected-level decoding uses bounded streams; output is assembled with
  per-level index offsets rather than decompressing the complete collection.
- Capability negotiation and mandatory new native test registration.

## Executed qualification

- Native final-layout suite built with warnings as errors and UBSan: passed.
  OpenJPEG verifies four component profiles, including signs, sampling geometry
  and precision. Portable tests cover six MAXVAL grids, binary alpha and
  invalid/off-grid rejection. Four ICO directory profiles and duplicate
  rejection pass. Synthetic PQ/HLG ICC profile recognition and corruption
  rejection pass.
- Independent runtime LittleCMS calls generated and serialized real gray ICC
  profiles with the same tabulated curves and luminance; both were recognized.
- Expanded advanced texture native suite built with warnings as errors and
  UBSan: passed. Existing BPTC corpus, 105 advanced collection combinations,
  existing advanced still/mip tests, 20 new advanced outer-compressed array/mip
  combinations and four legacy RGBA8/BC4 generated-mip combinations passed.
  Standalone test linkage used abort-only stubs for uninvoked ASTC and legacy
  BC1–BC3 entry points; these stubs are not shipped.
- Earlier precision-layout native suite passed following the JPEG 2000 changes.
- Python release tests: 68/68 passed. Declaration documentation checker passed.

## Codex verification required

Complete Meson/Vala/C/C++ compilation and all existing unit, integration,
security, extended, release, installed consumer, ABI/GIR and Debian package
checks. In particular, validate public portable/JP2 selectors and decoding,
actual ICO/ICNS staged encoder output including all four ICNS collection
profiles, actual PQ/HLG gray TIFF still/collection export and decode through
Vips/LittleCMS, and KTX2 worker collection and still selector dispatch. Recheck
all previously introduced TurboJPEG, libktx, OpenEXR and ASTC paths. Historical
build-closure artifacts are not evidence of qualification of this revision.

## Remaining implementation gaps

This is a substantial parity continuation, not a claim of complete Priority 2
closure. Arbitrary named OpenEXR channels, overscan outside the display window,
multiresolution tiled output, and raw ASTC HDR/linear profile selection and
configurable LDR encoding are not implemented here. Raw ASTC lacks explicit
profile metadata; an explicit decode policy is needed rather than an ambiguous
HDR inference. Compression optimization and unrestricted external KTX layouts
remain limited. Additional external codec interoperability and all full-build
qualification remain outstanding. The grayscale HDR profile deliberately uses
its exact supported luminance/transfer contract rather than accepting arbitrary
gray HDR profiles. No unsupported feature is advertised as qualified.

Reference: ICC.1:2022, section 9.2.17 (CICP tag applicability),
https://www.color.org/specifications/ICC.1-2022-05.pdf.
