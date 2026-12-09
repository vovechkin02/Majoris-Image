# Majoris-Image 0.1.5 — rectangular crop consolidation

## Implementation boundary

Priority 6 adds the headless immutable `ImageCrop`, typed `CropRotation` and
`CropGuide`, and `ImageCropView.capture_crop()`. A snapshot retains the selected
source document and exact pixel rectangle independently of the viewer, and
uses the existing source-verified render and protected encoder paths. Exact
pixel materialization checks the immutable-buffer limits and returned dimensions.
The crop converter delegates to the same snapshot. Page navigation retains the
old selection until publication of a replacement; constrained new selections
anchor at the drag origin. No new native production implementation, worker
protocol, codec dependency or specialist authoring API is introduced.

Legacy straightening, trim and media crop functions remain for ABI 2, not as
part of the new ordinary rectangular API. A texture-only preview does not
provide an exportable source. Exact pixels remain bounded to 16,384 pixels per
edge and 16,777,216 total pixels; direct export has its own codec/worker limits.

## Observed checks

- Python release-policy tests: 105 passed.
- Source declaration documentation: 1058/1058 Vala, 398/398 Python,
  436/436 native header declarations, 1080/1080 native definitions documented.
  This is a presence check, not a guarantee of documentation quality.
- All 473 original archive files retained, including all original native,
  VAPI, worker and thumbnail files; original file permissions preserved.
- All 34 existing output identities retained. No codec runtime verification
  is implied by retention of the source files.

## Required target qualification

Meson and valac are unavailable in the editing environment. Full compilation,
new crop/GTK integration tests, ABI comparison, package installation, real
codec fidelity and physical HDR display qualification have not been run. The
required target dependency configuration is unchanged. Existing codec and
source-verification constraints continue to apply; no unconditional support for
unrepresentable outputs is claimed.
