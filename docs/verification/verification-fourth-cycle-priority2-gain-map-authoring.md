# Fourth-cycle Priority 2: JPEG XL gain-map authoring profiles

## Implementation

Baseline: `Majoris-Image-2.0.1-Cycle4-Priority2-HDR-Item-Metadata`.
The existing `gain-map` export representation continues to author an SDR
base with a monochrome forward gain map. Three explicitly selected JPEG XL
representations extend that contract: `gain-map-hdr-base` (PQ base with a
monochrome backward map), `gain-map-rgb` (SDR base with an RGB forward map),
and `gain-map-hdr-base-rgb` (PQ base with an RGB backward map).

The new authoring math shares the existing PQ transfer implementation and
uses bounded, finite linear RGB values, a 203-nit reference white, and a
10,000-nit ceiling. The RGB profile applies the shoulder independently to
channels; it is not an arbitrary caller-supplied pair of renditions. The
monochrome profile retains the legacy shared-peak shoulder. The metadata
serializer declares the correct rendition direction and component count;
legacy forward monochrome serialization remains unchanged. Both direction
endpoints are tested independently of the codec. The public decoder still
selects the higher rendition, rather than exposing a display-selection API.

The JPEG XL adapter writes a lossless 16-bit base and a one- or three-channel
16-bit gain map. Alpha belongs to the base. The aggregate raster allocation
is limited to 160 MiB, retaining the previous worst-case bound, and the
16-Mi-pixel dimension budget remains in force. This means RGB gain maps can
reach the aggregate allocation limit before the pixel limit. Existing
publication, sandbox and validation contracts remain in place.

The host checks the new `jxl-gain-map-profiles` capability before staging.
Worker protocol 14 is required for the new modes, with the existing HLG
recipe version restrictions preserved. New modes are restricted to JPEG XL
still and media-frame exports with the existing gain-map export policy.
The existing public Vala properties and legacy protocol behavior remain
unchanged. Private native entry points are additive. No new architecture
hierarchy or unrelated formatting refactor is introduced.

## Verification performed

| Check | Result |
| --- | --- |
| Python release tests | 68/68 passed |
| Vala declaration documentation | 833/833 |
| Python declaration documentation | 281/281 |
| Native header documentation | 190/190 |
| Native implementation documentation | 494/494 |
| HDR transfer and gain-map reference suite | Passed, warnings as errors and UBSan |
| HDR ICC matrix suite | Passed, warnings as errors and UBSan |
| ICC allocation-budget suite | Passed, warnings as errors and UBSan |
| JPEG XL box framing suite | Passed, warnings as errors and UBSan |
| HEIF metadata unit suite | Passed, warnings as errors and UBSan |
| APNG metadata/timing suite | Passed, warnings as errors and UBSan; unused sections discarded |
| Python, XML/UI, shell syntax | Passed (29 Python, 4 XML/UI, 2 shell files) |
| Engineering standards v1.8 | Byte-identical to supplied document |
| JPEG XL codec round trips | Extended tests, not run |
| Vala worker protocol and catalog integration | Extended tests, not run |
| Complete Meson/Vala/GTK build, installed ABI/GIR, formatter and packaging qualification | Not run |

The reference authoring suite checks all four rendition profiles at both
reconstruction endpoints, including black, near-black, saturated highlights,
maximum luminance, invalid inputs, exact metadata length and legacy metadata
compatibility. This verifies the reference mathematics, not codec integration.
Codec tests additionally check base transfer signaling, gain-map component
count, alternate transfer and headroom, reconstructed HDR and alpha. The
installed libjxl 0.11.1 lacks the gain-map bundle and compressed ICC API
symbols, and the matching development headers and full Vala/Meson toolchain
are unavailable. The integrated codec and worker changes have not been
compiled here. No dependency backport is included. The local libheif also
has neither an HEVC nor an AV1 encoder.

## Remaining Priority 2 requirements

- Native qualification of the four JPEG XL authoring profiles against a
  compatible libjxl package, external fixtures and independent decoders.
  General authoring of arbitrary rendition pairs and HLG-base or arbitrary
  alternate ICC profiles is not provided by these fixed profiles.
- Arbitrary HDR LUT and iccMAX color transformations, including absolute
  luminance and profile-connection-space semantics, remain unimplemented.
- PNG gain maps remain outside the current interoperable PNG specification;
  the fourth-edition editor's draft does not define them and issue 380
  remains open. No private PNG chunks are introduced.
- Static HDR metadata for additional timed sequence containers and general
  per-frame metadata remain unimplemented. This change does not expand
  timed-sequence metadata beyond the preceding releases.
- Compatible Debian dependency packages, encoder plugins, full integration
  build and installed qualification are still required.

Priority 2 is not fully complete. This archive is development source, not a
qualified production release. Declaration documentation coverage does not
establish compliance with every engineering standard.

References: https://w3c.github.io/png/ ; https://github.com/w3c/png/issues/380 ;
https://github.com/libjxl/libjxl ; https://www.color.org/specifications/ .
