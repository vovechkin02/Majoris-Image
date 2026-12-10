# Historical verification reports

This directory retains the historical reports directly referenced by current
source and guides, together with recent milestones and the original README
appendices. For current capabilities and status, use [format coverage](../format-scope.md),
[release readiness](../RELEASE.md), [public API](../api-2.md), and
[testing](../TESTING.md). Historical results do not qualify the current source.

## Archived evidence

The full pre-cleanup collection of 132 files is preserved byte-for-byte in the
supplementary `Majoris-Image-2.0.1-Historical-Verification-Reports.zip`.
SHA-256: `d97128df87bb71ba3b66c4c1ef0b9553031ac29298e4e5093c82c4962dffa203`.

The production source retains 28 original files (including this updated index);
104 unreferenced historical files have been moved out of the source package.
The supplementary archive contains the original index and all original reports,
including those still referenced by active documentation, to preserve their
historical context. Extract it separately when reviewing older cross-references;
do not add it back to the production source before qualifying that source.
Generated build logs and package binaries remain separate from source inputs.

Historical implementation verification:
[0.1.5 rectangular crop consolidation](verification-0.1.5-rectangular-crop.md).
See also [0.1.6 mutable pixel storage](verification-0.1.6-mutable-pixels.md).
See also [0.1.7 ImageCanvas](verification-0.1.7-image-canvas.md).
See also [0.1.8 native consolidation](verification-0.1.8-native-consolidation.md).
Historical candidate: [0.1.9 production qualification](verification-0.1.9-production.md).
Reference production integration evidence: [Priority 5](verification-final-priority5-production-integration.md).

## Archived-only files

- `verification-1.0.1.md`
- `verification-1.1.0.md`
- `verification-1.1.1.md`
- `verification-1.1.2.md`
- `verification-1.1.3.md`
- `verification-1.1.4.md`
- `verification-2.0.0.md`
- `verification-cross-format-export-v1.8.md`
- `verification-cycle2-priority3-hdr-encoding-v1.8.md`
- `verification-cycle2-priority4-fallback-metadata-v1.8.md`
- `verification-cycle2-priority5-crop-completion-v1.8.md`
- `verification-cycle2-priority6-frame-selector-v1.8.md`
- `verification-cycle2-priority7-sequence-encoding-v1.8.md`
- `verification-cycle2-priority8-incremental-sequences-v1.8.md`
- `verification-cycle2-priority9-media-interoperability-v1.8.md`
- `verification-cycle3-priority10-image-media-boundary-v1.8.md`
- `verification-cycle3-priority3-hdr-representations-v1.8.md`
- `verification-cycle3-priority4-animation-codecs-v1.8.md`
- `verification-cycle3-priority5-image-collections-v1.8.md`
- `verification-cycle3-priority6-large-image-sequences-v1.8.md`
- `verification-cycle3-priority7-metadata-icc-v1.8.md`
- `verification-cycle3-priority8-hdr-presentation-v1.8.md`
- `verification-cycle3-priority9-editing-navigation-v1.8.md`
- `verification-documentation-v1.8.md`
- `verification-encoder-capabilities-v1.8.md`
- `verification-export-policies-v1.8.md`
- `verification-export-transfer.md`
- `verification-final-performance-v1.8.md`
- `verification-fourth-cycle-priority2-alternate-icc.md`
- `verification-fourth-cycle-priority2-closure.md`
- `verification-fourth-cycle-priority2-gain-map-authoring.md`
- `verification-fourth-cycle-priority2-hdr-continuation.md`
- `verification-fourth-cycle-priority2-hdr-gain-map-hlg.md`
- `verification-fourth-cycle-priority2-hdr-interoperability.md`
- `verification-fourth-cycle-priority2-hdr-item-metadata.md`
- `verification-fourth-cycle-priority2-hdr-renditions.md`
- `verification-fourth-cycle-priority2-hdr.md`
- `verification-fourth-cycle-priority2-hlg-base.md`
- `verification-image-control-scope.md`
- `verification-memory-high-water-v1.8.md`
- `verification-memory-investigation-v1.8.md`
- `verification-native-memory.md`
- `verification-performance-evidence-v1.8.md`
- `verification-performance-gates-v1.8.md`
- `verification-performance-next-pass-v1.8.md`
- `verification-performance-qualification-v1.8.md`
- `verification-post-codex-format-coverage.md`
- `verification-post-codex-priority1.md`
- `verification-post-codex-priority2-advanced-hdr-textures.md`
- `verification-post-codex-priority2-advanced-profiles.md`
- `verification-post-codex-priority2-bc-data-tiff.md`
- `verification-post-codex-priority2-bptc-advanced-collections.md`
- `verification-post-codex-priority2-compressed-layouts-indexed-icns.md`
- `verification-post-codex-priority2-compressed-textures-jp2-icons.md`
- `verification-post-codex-priority2-cube-arrays-linear-tiff.md`
- `verification-post-codex-priority2-indexed-ktx.md`
- `verification-post-codex-priority2-legacy-variants.md`
- `verification-post-codex-priority2-lossy-jp2-tiff-collections.md`
- `verification-post-codex-priority2-mipmaps-raster-layouts.md`
- `verification-post-codex-priority2-parity-closure.md`
- `verification-post-codex-priority2-precision-layouts.md`
- `verification-post-codex-priority2-remaining-layouts.md`
- `verification-post-codex-priority2-rle-ktx2.md`
- `verification-post-codex-priority2-still-formats.md`
- `verification-post-codex-priority2-texture-layouts.md`
- `verification-post-codex-priority3-closure.md`
- `verification-post-codex-priority3-correctness-metadata.md`
- `verification-post-codex-priority3-cross-carrier-closure.md`
- `verification-post-codex-priority3-custom-hdr-icc-white-luminance.md`
- `verification-post-codex-priority3-gain-map-icc-metadata.md`
- `verification-post-codex-priority3-hdr-color.md`
- `verification-post-codex-priority3-material-device-lut-closure.md`
- `verification-post-codex-priority3-material-icc-provenance.md`
- `verification-post-codex-priority3-multiink-device-closure.md`
- `verification-post-codex-priority3-native-tone-layout-closure.md`
- `verification-post-codex-priority3-registered-icc-tiff-closure.md`
- `verification-post-codex-priority3-regression-closure.md`
- `verification-post-codex-priority3-reversible-lut-wide-gamut.md`
- `verification-post-codex-priority3-sparse-environment-wide-gamut.md`
- `verification-post-codex-priority3-spectral-lut-collections.md`
- `verification-priority1-wide-gamut-sequences.md`
- `verification-priority2-fidelity-export.md`
- `verification-priority3-color-hdr-correctness.md`
- `verification-priority3-metadata-large-image.md`
- `verification-priority4-selected-image-export-v1.8.md`
- `verification-priority4-target-qualification.md`
- `verification-priority5-crop-view-v1.8.md`
- `verification-priority5-metadata-preservation.md`
- `verification-priority5-release-cleanup.md`
- `verification-priority6-frame-selector-v1.8.md`
- `verification-priority7-animation-export-v1.8.md`
- `verification-priority8-consumer-integration.md`
- `verification-release-2.0-diagnostics.txt`
- `verification-second-cycle-priority2-formats-v1.8.md`
- `verification-source-precision-and-report-evidence-v1.8.md`
- `verification-stabilization-priority1.md`
- `verification-stabilization-priority2.md`
- `verification-stabilization-priority3.md`
- `verification-stabilization-priority4.md`
- `verification-stabilization-priority5.md`
- `verification-stabilization-priority7.md`
- `verification-standardization.md`
- `verification-structure-2.0.1.md`
- `verification-third-cycle-priority2-still-formats-v1.8.md`
