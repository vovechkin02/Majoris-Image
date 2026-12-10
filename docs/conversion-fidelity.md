# Conversion fidelity (0.1.17)

The canonical working representation is straight-alpha linear sRGB. HDR-to-SDR
export must not inherit the display or preview gamut. The worker uses the same
Reinhard placement and neutral-axis compression kernel for every destination.
The existing CICP paths retain their original numerical coefficients. For Adobe
RGB and ProPhoto RGB, the native adapter derives the colorants and luminance
weights from the actual ICC profile selected by the existing encoder. Compatible
RGB matrix-shaper source-profile requests use the same mechanism. The bounded
ICC parser rejects LUT-based profiles as matrix descriptions; their existing
conservative sRGB tone-mapping path and ICC encoding contract remain in place.
An untagged source-profile request continues to use sRGB. The encoder and tone
mapper share profile resolution and ownership rules rather than maintaining
separate profile definitions.

The lazy libvips adapter maps in destination linear RGB, then returns extended
canonical working coordinates for the subsequent ICC encoding transform.
Negative or greater-than-one working values can describe valid destination
colors; clipping them before encoding would discard those colors. The original
image, alpha, preview, thumbnail, HDR-preserving export, and worker protocol
remain unchanged. No public mastering or grading controls have been added.

## Independent pages

A typed source-preserving complete conversion to ordinary SDR TIFF now selects
a profile independently for each page, rather than choosing a common Rec.2020
staging gamut for the collection. The worker selects using the actual decoded
page's color facts, not the first page's metadata. The final TIFF directory
assembly already verifies each staged ICC payload by CRC. Metadata removal does
not remove required color signaling. Explicit named output profiles retain
their meaning across every page; fixed sample layouts retain their existing
constraints. HDR collection policies and timed sequence common-gamut contracts
are unchanged. Compatible source ICC bytes are retained where available;
authoritative CICP uses a matching standard output color space and non-RGB
profiles use the existing RGB conversion policy.

## Limits of verification and supported color interpretation

Glycin 1 cannot attest ICC-converted output. Tagged or unverified-transfer
fallback exports remain rejected at the native staging boundary, even if a
caller selects an explicit destination profile. Untagged formats retain their
documented default interpretation. This is intentionally not a relaxation of
color verification. The previous best-effort description did not reflect the
actual staged-export guard. Native ICC interpretation remains unchanged.

Arbitrary LUT/device-link profiles do not define a single linear RGB matrix
gamut. Full destination-aware LUT gamut mapping remains outstanding; they are
not treated as matrix profiles. Common Rec.2020 staging for timed sequences and
non-TIFF collections still has representational limitations. Timed HEIF/AVIF
descriptive metadata retention remains carrier-dependent. No specialist
encoding or metadata authoring options were added to address these limits.

## Qualification

The required consumer matrix tests the existing 34 output identifiers and
reuses each generated file as an input for PNG conversion. It exercises the
advertised HDR and SDR modes, verifies continuous alpha on compatible still
outputs, and checks all five standard destination gamut choices, high-bit-depth detail, and failure
publication safety. It independently requires the known HDR-capable output
identities. Existing animation, collection, ICC and codec-specific tests remain required;
the SVG/SVGZ and nine licensed RAW fixture tests also exercise typed raster
conversion. Their existing assertions are not weakened.

The synthetic matrix is not exhaustive over all ordered codec pairs, embedded
profile variants, or optional container layouts. Timed HEIF/AVIF descriptive
metadata and independent timed-frame color-profile preservation remain limited.
The headless integration suite adds a two-page TIFF with different ICC profiles
and compares the reopened page-local profile digests and pixel values. The
shared worker test exercises named and source-profile matrix gamut mapping,
16-bit output, and unchanged alpha.
The licensed real-image corpus, physical HDR and performance qualification
are separate release requirements. See [testing](TESTING.md) and
[release readiness](RELEASE.md).

## 0.1.17 verification status

The nested source archive from Codex 0.1.16 is the baseline, preserving Unix
permissions. Its recorded 101 Meson tests and 545 required ABI symbols passed
before this change. For 0.1.17, standalone HDR presentation, HDR/gain-map and
ICC-matrix numerical tests passed with GCC warnings treated as errors. The 112
Python source-policy tests and declaration documentation checker passed. The
installed Little CMS runtime also generated Adobe RGB and ProPhoto profiles
whose colorants passed the existing parser and matrix inversion checks. Full
Meson compilation and the new libvips/Vala tests were not run in the local
environment; the required toolchain and development headers are unavailable.
Physical HDR, actual application integration, licensed corpus and matched
performance qualification remain separate release requirements.
