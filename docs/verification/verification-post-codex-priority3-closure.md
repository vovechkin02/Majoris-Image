# Priority 3 continuation: independent gain maps, ICC and timed HDR metadata

## Implementation

This revision extends the existing contracts without changing the public ABI or
worker protocol versions. It adds PNG independent rendition-pair export to the
existing pair API (selected by the destination suffix), with explicit capability
negotiation and native validation. Both original renditions use the existing
linear working-light representation and must have matching geometry and alpha.

ICC validation now supports bounded conditional, selection and nested calculator
operations with per-path output/temporary initialization, stack and channel
checks, non-overlapping sub-element storage and fixed instruction/work budgets.
The CMM executes the accepted programs. Explicit reversible matrix connections
and bounded same-grid spectral PCS projection produce private D50 XYZ profiles;
the embedded source profile is not modified. The projection requires sufficient
observer, illuminant and white-point data and validates the adaptation before
using the existing HDR luminance contract. This is not general iccMAX execution.

HEIF generated unfragmented image sequences can retain independent source-frame
mastering metadata and author explicit content-light metadata. The native
sample-table adapter creates a description per picture sample, validates media
extents, preserves encoded media and timing, and rejects unsupported auxiliary
encryption/chunk layouts. The encoder reopens the result and verifies every
frame's metadata before returning success. A failed private output is not
published. Existing no-metadata exports retain their original path.

## Verification performed on this revision

- Five standalone native suites passed with warnings as errors and UBSan:
  HDR representations, ICC matrix, ICC MPE/PCS, PNG gain maps, and HEIF sample
  descriptions. The HEIF standalone suite tests both stco and co64 input;
  it is not a libheif decoder round trip.
- The expanded ICC CMM test translation unit compiled with warnings as errors;
  actual ICC.2 CMM execution requires the full build.
- All 68 Python release tests passed. The declaration checker reports 2,329
  documented declarations (869 Vala, 281 Python, 314 header, 865 native).
- New native and public integration cases are registered for the existing full
  release profile, including conditional/nested CMM execution and actual HEIF
  metadata verification. The expected complete Meson suite is 69 targets.
- Complete Meson/Vala/GTK build, current installed ABI/GIR, Debian packaging,
  patched AVIF sequence dependency, and actual full ICC.2/HEIF worker integration
  have not been executed on this revision. Historical qualification artifacts
  describe earlier source only. No temporary link stubs are shipped or used
  for the above checks.

## Remaining contract boundaries and qualification

This revision is not a certification of all possible ICC.2 and HDR container
features. General spectral chains, wavelength resampling, material/fluorescent
PCS, arbitrary application-supplied dynamic environments and unsupported
calculator elements remain outside the bounded implementation. Gain-map math
spaces require a defined invertible linear basis; arbitrary nonlinear LUT math
spaces are not inferred. Per-frame AVIF metadata beyond the existing global
content-light contract and per-frame APNG metadata beyond its standard global
color/HDR properties are not implemented. The new HEIF path requires a decoder
that honors per-sample visual descriptions (libheif 1.23.7 or a verified
backport); Codex must verify this dependency and the existing AVIF patch. More
independently produced gain-map and ICC fixtures remain desirable. Do not waive
failed or skipped tests to qualify the source.

Specification/implementation references:

- ICC.2:2023: https://www.color.org/specification/ICC.2-2023.pdf
- ICC profile library: https://registry.color.org/profile-library/iccmax-profiles
- libheif visual track metadata handling:
  https://sources.debian.org/src/libheif/1.23.7-2/libheif/sequences/track_visual.cc

## Packaging verification

582 original files retained; 31 modified, 6 added, none removed.
Original ZIP mode bits, engineering standards, public ABI baseline lists and
historical build evidence preserved. Syntax checks: {'shell': 2, 'Python': 29, 'XML/UI': 7}.
