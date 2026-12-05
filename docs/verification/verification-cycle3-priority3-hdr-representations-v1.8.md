# Third-cycle Priority 3 — HDR representations and static metadata

Base: `Majoris-Image-2.0.1-Cycle3-Priority2-Still-Format-Completion(1).zip`.
Engineering Standards v1.8 is preserved byte for byte.

## Implemented scope

- Direct 16-bit PQ/HLG Rec.2020 JPEG XL still encoder and bounded original-profile
  native still reader; lossless coding applies to quantized samples.
- Direct 16-bit PQ/HLG Rec.2020 TIFF still encoder with ICC v4 CICP signaling,
  scanline writing, straight alpha and none/Deflate/LZW compression; annotated
  decoding uses the common absolute-light conversion path. The ICC matrix/TRC
  fallback is approximate for HLG display rendering without CICP interpretation.
- Explicit reject, clip and compress Rec.2020 gamut/peak policies for direct HDR
  still paths. HLG permits a lower output luminance cap without changing its
  interoperable 1,000-nit display model. The strict legacy C entry points remain.
- PNG 3 mDCV and cLLI authoring from explicit caller values; pre-IDAT bounded
  scanner validates lengths, duplicate chunks and CRCs. PNG writer verifies
  emitted HDR payloads; decoder exposes metadata in `image-details`.
- Additive options, snapshot copying, representation-specific catalog facts,
  version 8 worker negotiation and malformed/downgraded request rejection.
  Unsupported metadata/range/sequence combinations fail explicitly.

## Verification performed

| Check | Result |
| --- | --- |
| Standalone production `hdr-transfer.c` and `hdr-metadata.c` compilation | Passed, C11 with `-Wall -Wextra -Werror` |
| Independent reference transfer, gamut, metadata packing and PNG prefix checks | 78 passed |
| Existing Python release tests | 68 passed |
| Python/XML/UI/shell syntax | 29 / 4 / 2 files passed |
| Vala declaration documentation | 738/738 |
| Python declaration documentation | 278/278 |
| Native header documentation | 86/86 |
| Native definition documentation | 258/258 |
| Engineering standard, ABI baseline files and benchmark sources | Unchanged |
| Complete native build, Vala/GTK integration, JPEG XL/TIFF actual native round trips, installed ABI/GIR | Not run |

Standalone checks link the actual production functions with libm and zlib.
They compare PQ/HLG against independently evaluated equations, exercise explicit
policies and invalid samples, compare mDCV/cLLI payloads against the PNG 3 field
layout, and inspect independently generated real PNGs containing metadata.
Duplicate, truncated, wrong-length, missing-color-signal and invalid-CRC chunks
are rejected. These checks do not execute the new libvips-based encoder paths.

Four existing native test executables are extended: imaging, encoder catalog,
Core API, worker protocol. No new Meson test registration or benchmark is added.
Run the normal Debian 13 full-profile build and tests, including new direct
JPEG XL and TIFF round trips, PNG metadata read-back, and the installed ABI/GIR
checks. The current environment lacks Meson, valac and required libvips/libjxl/
LittleCMS development headers, so no integrated compilation claim is made.

## Remaining work and decisions

The new paths remain bounded to 32 Mi pixels; JPEG XL materializes normalized
samples, TIFF writes scanlines. JPEG XL reading is limited to nonanimated
original-profile RGB(A) Rec.2020/D65 integer PQ/HLG stills. Arbitrary ICC/XYB,
extra channels and premultiplied alpha are not newly supported. Native TIFF/JXL
color and alpha interoperability must be independently qualified on target.
New gamut mapping is deterministic, not a perceptual tone-mapping algorithm.
Static metadata authoring currently supports direct PNG stills; new gain-map
containers (PNG/JPEG XL), HEIF/AVIF/TIFF/JPEG XL static metadata authoring,
source metadata preservation, variable HLG display peak/gamma and direct
transfer-coded multipage TIFF remain outstanding. Existing sequence behavior
is preserved, and new still-only policies are rejected for sequence assembly.
No mandatory dependency is changed; libuhdr packaging and full native release
qualification from earlier priorities are still outstanding.

References: PNG Third Edition, sections 11.3.2.6–8
(https://www.w3.org/TR/png/); ICC v4 specifications
(https://www.color.org/v4spec/); libjxl public encoder/decoder API
(https://github.com/libjxl/libjxl/tree/main/lib/include/jxl).
