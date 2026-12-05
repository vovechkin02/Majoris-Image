# Fourth-cycle Priority 2 — HDR metadata continuation

## Scope and status

Baseline: Majoris-Image 2.0.1, Cycle 4 Priority 2 HDR Representation.
This continuation implements direct HDR still static metadata authoring and
mastering-display retention between PNG and HEIF/HEIC/AVIF. It is a partial
Priority 2 implementation, not a qualified release.

## Implementation

- Share the existing validated mastering-display payload and convert component
  order and integer units at the HEIF adapter boundary. The HEIF adapter uses
  conventional HEVC green/blue/red order. Arbitrary nonconventional source
  ordering cannot be inferred.
- Author mastering-display and integer-nit content-light metadata on the
  native HEIF image; validate the actual reopened output item before publication.
  Unexpected, missing, or changed metadata fails the staged transaction.
- Expose decoded HEIF/AVIF mastering and content-light metadata on the same
  image-details fields as PNG. Retention uses an explicit original still source,
  not a transformed intermediate or an untrusted client-supplied path.
- Preserve valid source mastering metadata while deliberately dropping source
  content-light measurements. Explicit new MaxCLL/MaxFALL values are permitted.
- Keep the existing public export options, native entry point, and worker
  protocol intact. The additive `heif-static-hdr` catalog fact prevents older
  workers from advertising the new modes. The HEIF dependency floor is now
  1.19; the full sequence profile still requires compatible 1.23 APIs.
- Use a focused native adapter instead of duplicating container-specific
  metadata conversions in the Vala host or export engine. The existing native
  writer remains the owner of the staging/read-back contract. No new public
  GObject type or independent metadata framework is introduced.

## Verification

| Check | Result |
|---|---|
| Python release tests | 68/68 passed |
| Declaration documentation | Vala 825/825; Python 281/281; native headers 157/157; native definitions 431/431 |
| Engineering standard | Repository copy byte-identical to supplied v1.8 |
| Native HEIF metadata conversion and attachment | Passed with libheif 1.19.8; C11, warnings treated as errors |
| Native HEIF/AVIF authoring and cross-container retention integration | Tests added, not run |
| Full Meson/Vala/GTK build, native security and installed ABI/GIR suites | Not run |

The local libheif build has neither an HEVC nor an AV1 encoder. A successful
in-memory attachment test does not prove that an encoder writes the requested
container properties. The production read-back check rejects output when these
properties are absent or changed. The full build additionally needs the
required development toolchain and full codec dependency set.

## Outstanding Priority 2 requirements

- Interoperable PNG gain maps: the PNG Third Edition does not define a complete
  gain-map container contract. Track the PNG Fourth Edition specification;
  do not invent a private chunk format or advertise support prematurely.
- JPEG XL gain maps: a libjxl gain-map bundle serialization API is not an HDR
  reconstruction pipeline. Encoding, decoding, reconstruction, and real
  interoperable fixtures remain unimplemented.
- Arbitrary HDR ICC profile interpretation remains unimplemented. Existing
  structured color-profile paths remain unchanged.
- Configurable HLG reference-display peak and gamma remain unimplemented;
  the current output luminance cap is not a reference-display configuration.
- Cross-container metadata beyond direct HDR PNG and HEIF/AVIF stills,
  including per-item/sequence metadata and dynamic metadata, is outstanding.
- Mandatory native compilation, encoder round-trip qualification, ABI/GIR,
  and the outstanding Cycle 4 Priority 1 native release checks remain required.

Specification references: [PNG Third Edition](https://www.w3.org/TR/png-3/),
[PNG gain-map proposal](https://github.com/w3c/png/issues/380),
[libjxl gain-map API](https://github.com/libjxl/libjxl/blob/main/lib/include/jxl/gain_map.h),
[libheif](https://github.com/strukturag/libheif).
