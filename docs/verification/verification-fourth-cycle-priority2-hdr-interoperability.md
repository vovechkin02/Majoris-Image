# Fourth-cycle Priority 2 — HDR interoperability continuation

Baseline: Cycle 4 Priority 2 HDR GainMap HLG archive. Engineering standards:
v1.8, retained byte-for-byte. This is a development increment, not a qualified
release or a claim of complete Priority 2 closure.

## Implementation

- JPEG XL gain-map box reader accepts a unique ordinary or Brotli-compressed
  `jhgm` box; bounded framing, expansion, duplicate and truncation checks run
  before bundle parsing. Compressed input and output each have a 32 MiB limit.
  The full reconstruction still depends on the existing libjxl bundle API.
- Native direct PQ/HLG APNG assembly accepts explicit global mastering and
  content-light metadata, emits standard chunks and validates their exact
  payloads and CRCs before publication. The worker catalog adds
  `apng-static-hdr`; older workers cannot silently ignore the request. Source
  mastering retention is not enabled for sequences, nor is content light
  automatically recalculated or copied. Other sequence codecs reject these
  options.
- Original RGB PNG and JPEG XL profiles with explicit HDR CICP transfer and
  unspecified primaries can use a validated ICC matrix-colorant transform.
  D50 PCS colorants are adapted to D65 linear working RGB without clipping;
  HLG requires explicit Bradford D65 adaptation and uses derived luminance
  weights. Arbitrary LUT, implicit HDR transfer, and non-D65 HLG profiles
  remain outside this contract.
- No public GObject API or existing request protocol number is changed. The
  capability fact is additive. Brotli is declared in build dependencies.

## Verification performed

- Python release tests: 68/68 passed.
- Native standalone tests, compiled with warnings as errors and UBSan:
  compressed JPEG XL box framing and expansion limits; PQ/HLG APNG metadata
  round trips; HDR ICC matrix colorants and malformed profiles; existing HDR
  display and ISO gain-map reference tests. All four executables passed.
- Declaration documentation scan: 829 Vala, 281 Python, 171 native headers,
  470 native definitions, all documented by the repository checker.
- Python AST, XML/UI and shell syntax checks passed. Engineering standards
  file matches the supplied v1.8 document exactly.
- Full Meson, Vala, libvips/GTK worker compilation, integration suite,
  installed ABI/GIR, package and native JPEG XL gain-map qualification:
  not run (required development toolchain and bundle symbols unavailable).
  Formatting tool checks not run (clang-format, Meson formatter unavailable).

## Remaining limitations and release gates

The local libjxl 0.11.1 runtime does not export the required gain-map bundle
symbols. A compatible libjxl backport and independent codec interoperability
fixtures are required. Alternate ICC and backward gain maps are still not
supported. PNG gain-map standardization remains a proposal, so no proprietary
PNG extension is emitted or advertised. Full arbitrary LUT-based HDR ICC
conversion, per-frame metadata, automatic sequence mastering retention, and
static metadata for additional sequence containers are still outstanding.

References: https://www.w3.org/TR/png/ ; https://github.com/w3c/png/issues/430 ;
https://github.com/libjxl/libjxl/releases ; https://www.color.org/v4spec/
