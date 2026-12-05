# Fourth-cycle Priority 2 — HLG-base gain maps

## Scope and compatibility

This update adds `gain-map-hlg-base` and `gain-map-hlg-base-rgb` JPEG XL export representations. Both use a Rec.2020 HLG base with a 1,000-nit reference display and system gamma 1.2, with an SDR alternate rendition and respectively monochrome or RGB backward gain maps. The original four authoring modes and their defaults are preserved. The new modes use the existing gain-map quality, metadata and raster-budget contracts. Unrepresentable samples fail instead of being silently clipped.

The native transfer module owns the inverse HLG display model. The gain-map module owns authoring mathematics; the JPEG XL adapter owns container and color-encoding serialization. JPEG XL HLG decoding now uses a supported explicit source intensity target to derive its display scale and system gamma, with the previous 1,000-nit default when the target is unspecified. Unsupported target/gamma combinations fail validation. No new public GObject properties are required. Worker protocol 15 and the `jxl-gain-map-hlg` capability distinguish the new modes; older workers cannot silently execute them. Existing protocol 14 modes remain available.

## Verification executed

- Python release tests: 68 passed.
- Standalone native reference suites: six passed, compiled with `-Wall -Wextra -Werror` and UndefinedBehaviorSanitizer. Coverage includes HDR transfer and gain-map math, ICC matrix conversion, ICC allocation limits, JPEG XL box framing, HEIF metadata conversion, and APNG sequence metadata.
- New HLG reference coverage: both map types, SDR/HDR reconstruction endpoints, black and near-black, reference white, invalid or nonfinite values, out-of-range colors, and intensity-target scale validation.
- Declaration documentation: Vala 834/834, Python 281/281, native headers 194/194, native implementations 500/500.
- Python syntax (29 files), XML/UI syntax (4 files), shell syntax (2 files) passed.
- The supplied engineering standards v1.8 document is unchanged.

## Qualification outstanding

The codec integration fixtures and worker protocol regression cases are updated but were not run: the local libjxl runtime lacks the required gain-map and compressed ICC symbols, and the complete Meson/Vala/GTK development toolchain is unavailable. Local libheif has neither HEVC nor AV1 encoders. Complete native codec/worker round trips, installed ABI/GIR, package and formatter qualification remain unrun. No dependency backport is supplied by this update.

Arbitrary independently supplied rendition pairs, further ICC authoring and LUT/iccMAX transforms, and additional timed-sequence HDR metadata remain unimplemented. The PNG gain-map proposal does not yet provide an interoperable standardized container definition; no private PNG chunk format is introduced. Priority 2 is therefore not fully complete.
