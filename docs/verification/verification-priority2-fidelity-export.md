# Priority 2: automatic fidelity-preserving conversion

## Implementation

This revision builds on the image-control scope cleanup. It introduces the
`ExportOptions.for_conversion()` factory and the source-aware
`EncoderRegistry.plan_conversion()` API. Existing properties, their default
values, and existing public symbols are retained. The registry resolves a
private snapshot before dispatch to the existing isolated encoder and preserves
the pinned-source and atomic-publication contracts. The policy covers ordinary
stills, selected frames/pages, crop recipes, media frame stills, and existing
sequence export paths. It does not introduce comprehensive editing tools.

The compatible metadata adapter verifies supported descriptive tag retention
and output geometry/color identity. The Rec.2020 SDR profile implements the
inverse BT.2020 OETF. Native HDR writers retain their existing color signaling
and their metadata restrictions. Exact ICC handling, arbitrary source HDR
metadata, SDR sequence wide-gamut staging, and physical HDR presentation remain
subject to the separate correctness and qualification priorities. Strict
unsupported requests fail rather than publishing a mislabeled image.

## Checks executed for this revision

- Python release unit tests: 68 passed.
- Source declaration documentation: Vala 885/885, Python 281/281, native
  headers 380/380, native definitions 1019/1019.
- Existing Core ABI symbol baseline: no removals; two additive public symbols.
- LittleCMS parametric curve evaluation: ten inverse BT.2020 transfer samples
  checked against the reference equation through the installed runtime library.

## New integration scenarios (not executed in this environment)

The existing full-resolution cross-format test now exercises HDR PNG encoding,
HDR source planning, JPEG gain-map selection, HEIF/AVIF direct PQ planning,
floating-point HDR TIFF crop export, alpha fidelity, atomic rejection of HDR to
SDR-only output, explicit SDR WebP conversion, and unchanged caller options.
The JPEG integration scenario also covers compatible EXIF retention after a
cross-format crop. Full compilation and native test execution require the Vala,
Meson and native development dependencies, which are unavailable here. The
bundled build directories and previous verification reports are historical;
they are not evidence of a passing build of this revision.
