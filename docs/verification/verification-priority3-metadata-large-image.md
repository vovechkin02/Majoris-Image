# Priority 3: Metadata and large-image conversion consistency

## Scope and changes

Retain every existing format, codec, ABI baseline, dependency and test registration.
This revision does not add professional metadata editing or specialist authoring.

- APNG/JPEG XL animation export now supports compatible global descriptive tags.
  Privacy policies are explicit and source scopes are checked. The clean staged
  sequence is encoded and verified before metadata-only container insertion.
  Timed HEIF/AVIF sources do not donate unrelated primary-image metadata.
- HEIF/AVIF independent collections carry bounded, filtered item-local EXIF/XMP
  in canonical private staging PNGs. The native writer attaches each payload to
  its own image and verifies exact metadata bytes on reopened items alongside the
  existing color, geometry and depth checks. TIFF page-local behavior is retained.
- The worker advertises an optional sequence descriptive metadata capability;
  old workers cannot silently accept the new source/sequence routing.
- Fallback original-resolution export stages only the selected source rectangle
  before applying remaining geometry. The crop is not applied twice. Existing
  decoder and MIF2 resource limits and ICC verification restrictions remain.

## Verification performed for this revision

- Python release-policy suite: 86/86 passed.
- Declaration documentation: 2,799/2,799 (935 Vala, 338 Python, 418 native headers,
  1,108 native definitions).
- Standalone native metadata carrier suite: passed with warnings as errors and
  undefined-behavior sanitization. Includes canonical staged PNG metadata,
  missing metadata, bad CRC, truncation, existing EXIF geometry and JPEG XL
  byte-preservation regressions. The AV1 item case was skipped because the
  installed libheif lacks an AV1 encoder.
- Native HEIF collection and collection writer translation units: syntax checks
  passed with warnings as errors using the available libheif/libpng headers.
- Added registered integration assertions for APNG privacy, JPEG XL round-trip
  tags, separate HEIF/AVIF item creators, and a Glycin crop from a 16,385-pixel
  wide source. These require the complete target build and have not run here.
- No full native/Vala build or Debian package qualification was performed in this
  environment. The previously successful 89-suite Codex run is historical, not
  evidence for this revision.

## Remaining practical limitations

Global WebP animation metadata, timed HEIF/AVIF track metadata, arbitrary
frame-local metadata, other non-TIFF collection metadata, opaque proprietary
fields and compressed JPEG XL metadata remain subject to existing limitations.
Collection preservation uses a bounded compatible subset rather than promising
retention of all source tags. Full-frame fallback conversion still has the
67,108,863-pixel/16,384-edge transport bounds; the crop optimization does not
make Glycin a region decoder or bypass its input frame limit. Generic unverified
Glycin ICC conversion is still rejected. Full codec and consumer integration
qualification is necessary before considering this revision production-qualified.
