# Fourth-cycle Priority 2: alternate gain-map ICC profiles

## Scope and implementation

Baseline: `Majoris-Image-2.0.1-Cycle4-Priority2-HDR-Renditions-Metadata`.
The existing JPEG XL adapter now decodes compressed alternate ICC profiles
through the standardized libjxl API. It accepts explicit supported HDR CICP
and conventional RGB matrix-shaper profiles without CICP, validates the
colorant matrix, and converts into the alternate linear RGB math space before
applying the gain. It converts custom-space results back to linear working
RGB without gamut clipping. The conventional ICC path only derives linear
colorants; it does not apply the profile's encoded transfer curve to gain-map
samples. Contradictory simultaneous structured/ICC declarations and unsupported
LUT-only profiles are rejected. Existing authored gain maps remain unchanged.

Both compressed and decoded ICC sizes are limited to 16 MiB. The libjxl memory
manager is backed by a private 64 MiB live allocation budget, including
allocation headers, with overflow-safe accounting and C maximum alignment.
The existing worker process isolation and image-size limits remain in force.
The budget does not claim to account for all allocations internal to libjxl or
LittleCMS. The full build link probe now includes both compressed ICC APIs as
well as the three bundle APIs. No public ABI, options, or wire format changes
are introduced.

The codec regression generates alternate matrix ICC bundles and compares HDR
and alpha samples, then checks rejection of a corrupt compressed profile.
The independent matrix tests check forward/inverse conversion without clipping,
in-place operation, singular matrices, and nonfinite values. The independent
budget test checks allocation exhaustion, reuse, alignment, zero-size requests,
and integer overflow.

## Verification performed

| Check | Result |
| --- | --- |
| Python release tests | 68/68 passed |
| Vala declaration documentation | 829/829 |
| Python declaration documentation | 281/281 |
| Native header documentation | 180/180 |
| Native implementation documentation | 485/485 |
| HDR transfer and gain-map reference suite | Passed, UBSan and warnings as errors |
| HDR ICC matrix suite | Passed, UBSan and warnings as errors |
| ICC decoder allocation budget | Passed, UBSan and warnings as errors |
| JPEG XL box framing suite | Passed, UBSan and warnings as errors |
| PQ/HLG APNG metadata and timing suite | Passed, UBSan and warnings as errors; unused codec sections discarded |
| Engineering standards v1.8 | Byte-identical to supplied document |
| JPEG XL alternate ICC codec test | Added, not run |
| Full native build, security integration, ABI/GIR, installed tests | Not run |
| Formatter qualification | Not run |

The environment has libjxl 0.11.1 runtime but no required development headers
or exported gain-map/compressed ICC API symbols. The complete codec/GTK/Vala
build cannot be qualified here. Standalone reference checks do not establish
codec integration correctness. The installed runtime was inspected with
`nm -D`; the required bundle and compressed ICC symbols were absent.

## Outstanding Priority 2 requirements

- Full native JPEG XL gain-map qualification with compatible development and
  runtime packages, independently authored forward/backward fixtures, and
  expanded gain-map authoring beyond the existing bounded forward profile.
- Additional profile types: arbitrary HDR ICC LUT/iccMAX transforms and
  unsupported alternate profiles with SDR CICP or simultaneous custom ICC
  and structured encodings. ICC fallback LUTs must not be interpreted as
  absolute HDR color transforms without a valid luminance/PCS contract.
- Standardized PNG gain maps. The W3C fourth-edition draft was checked; issue
  380 remains a proposal rather than a defined interoperable chunk contract.
  No private PNG representation is introduced or advertised.
- Source mastering retention across additional sequence containers. Existing
  APNG retention and still PNG/HEIF/AVIF metadata paths are unchanged.

This development archive does not mark Priority 2 complete. No dependency
backport or production qualification is claimed.

## Reference contracts

- JPEG XL metadata and compressed ICC API: https://libjxl.readthedocs.io/en/stable/api_metadata.html
- ICC v4 specification: https://www.color.org/v4spec/
- PNG fourth edition draft: https://w3c.github.io/png/
- PNG gain-map proposal: https://github.com/w3c/png/issues/380
