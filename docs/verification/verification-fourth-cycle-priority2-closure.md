# Fourth-cycle Priority 2 — closure assessment and independent rendition pairs

## Implementation and contracts

The new additive Core `EncoderRegistry.encode_gain_map_pair()` method accepts
aligned, immutable SDR/HDR linear RGBA inputs, with 203-nit working white, and
selects an sRGB, PQ or HLG base. The native gain-map math uses a signed
per-channel logarithmic ratio, positive common offset, 16-bit base and map
samples, and distinct rendition headroom. Reference tests verify both endpoints,
including independently changing channels and transitions from black. HLG
uses Rec.2020 with the existing 1,000-nit reference-display contract. Geometry,
alpha, numeric ranges and allocation bounds are validated. The existing six
generated-rendition modes retain their defaults. Two bounded MIF1 inputs are
staged read-only in the existing sandbox; the operation has its own catalog
capability and reuses version 14/15 request validation. Existing destination
publication and cleanup are reused. The native JPEG XL adapter reopens the
result before publication. Its full codec fixture is registered but unrun.

An AVIF timed-sequence content-light writer and read-back check are implemented
for explicit output MaxCLL/MaxFALL, without stale source retention. During local
qualification the two-frame libavif 1.2.1 encode with nonzero CLL crashed at
`avifEncoderFinish()` (also reproduced under AddressSanitizer). The same
sequence with zero CLL succeeded. The new capability is therefore disabled by
default; a separate opt-in build and mandatory regression test are provided.
No supported production configuration is claimed for that metadata path.

## Verification executed

- Python release policy suite: 68 passed.
- Six native standalone suites compiled and passed with warnings treated as
  errors and UndefinedBehaviorSanitizer: HDR transfer and gain-map reference
  mathematics, custom ICC matrix transforms, ICC allocation budget, compressed
  JPEG XL box framing, HEIF metadata conversion, and HDR sequence metadata.
- Actual local AVIF encodes and track decodes passed for ordinary PQ and HLG
  sequences; disabled nonzero CLL authoring rejected before output. Enabled
  CLL authoring failed with the observed libavif crash and is not qualified.
- Declaration documentation: Vala 836/836, Python 281/281, native headers
  203/203, native definitions 509/509.
- The engineering standards v1.8 document is unchanged.

## Priority 2 closure status

| Scope | Status |
| --- | --- |
| Direct PQ/HLG multipage TIFF, configurable HLG reference, structured and custom matrix ICC | Implemented in preceding releases; full native qualification outstanding |
| JPEG XL gain-map read/write, six generated-rendition profiles and independent pairs | Implemented in source, reference math passed; matched libjxl codec and independent interoperability qualification outstanding |
| PNG gain maps | Not implemented; reviewed PNG fourth-edition draft does not define an interoperable gain-map representation |
| HDR ICC | Matrix-shaper paths implemented; arbitrary LUT-based HDR and iccMAX transformations and custom-profile authoring remain unsupported |
| PNG/APNG and HEIF/AVIF still/item metadata | Implemented in source, native reference checks passed; full HEIF/AVIF encoder integration outstanding |
| Timed sequence metadata | APNG implemented; AVIF explicit CLL code is opt-in and blocked by local dependency crash; additional timed-container static/per-frame metadata remains outstanding |
| Dependencies and release | Full build and installed package/ABI/GIR/security/formatter qualification not run |

The environment lacks Meson, Vala, GTK/libvips development dependencies and the
matching libjxl gain-map/ICC bundle API; its package repository was unreachable
when installation was attempted. Local libheif lacks both HEVC and AV1 encoders.
No dependency backport binaries are supplied. Do not interpret the standalone
reference results as full integration qualification. No unsupported capability
is claimed complete, and no private PNG gain-map format is introduced.

Specification references:
- https://www.w3.org/TR/png-4/
- https://github.com/w3c/png/issues/329
- https://www.color.org/iccmax/

**Priority 2 is not fully closed.** The independent pair work is complete at
reference level; the remaining unsupported representations and native release
qualification require further work or external dependencies/specifications.
