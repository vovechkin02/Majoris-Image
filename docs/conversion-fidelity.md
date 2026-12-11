# Conversion fidelity (0.1.23)

The canonical working representation is straight-alpha linear sRGB. HDR-to-SDR
export must not inherit the display or preview gamut. The worker uses the same Reinhard luminance placement for every destination;
matrix gamuts additionally use the shared neutral-axis compression kernel.
The existing CICP paths retain their original numerical coefficients. For Adobe
RGB and ProPhoto RGB, the native adapter derives the colorants and luminance
weights from the actual ICC profile selected by the existing encoder. Compatible
RGB matrix-shaper source-profile requests use the same mechanism. The bounded
ICC parser rejects LUT-based profiles as matrix descriptions. When an actual
RGB source ICC is selected as the SDR output and exposes a usable relative
colorimetric transform, a lazy luminance-only stage leaves extended working
chroma intact. The existing Little CMS output transform performs the actual
LUT conversion and quantizes once to the selected output depth. There is no
intermediate sRGB gamut compression.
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
constraints. HDR collection policies retain their existing range constraints. Automatic SDR
planning for native timed HEIF/AVIF tracks does not infer a shared sRGB gamut
from the selected sample: it chooses the existing common Rec.2020 staging
space when supported. Explicit sRGB requests remain explicit. Compatible source ICC bytes are retained where available;
authoritative CICP uses a matching standard output color space and non-RGB
profiles use the existing RGB conversion policy.

## Limits of verification and supported color interpretation

Glycin 1 cannot attest ICC-converted output. Tagged or unverified-transfer
fallback exports remain rejected at the native staging boundary, even if a
caller selects an explicit destination profile. Untagged formats retain their
documented default interpretation. This is intentionally not a relaxation of
color verification. The previous best-effort description did not reflect the
actual staged-export guard. Native ICC interpretation remains unchanged.

`PixelBuffer.color_provenance` and `MutablePixelBuffer.color_provenance` carry
`PixelColorProvenance` through fallback decoding, bounded crops, oriented
geometry, mutable imports, sampling, snapshots, and in-memory media-frame
rendering. The enum records canonical/caller-declared, assumed sRGB, unknown
and unverified ICC states. Untagged fallback sources with a recognized header
or QOI interpretation keep their documented sRGB assumption. Unverified ICC
pixels can still be displayed and edited, but both explicit and automatic
buffer export are rejected before destination publication. Unknown fallback
color is rejected for source-preserving conversion; explicit output color may
use the documented assumed working space without a verified-source claim.
The most uncertain imported state applies conservatively to the entire mutable
raster and is not erased by editing, cropping, sampling or snapshotting. Raw
bytes deliberately supplied by a caller remain caller-declared canonical data;
this is a fidelity contract, not a cryptographic provenance system. Original
encoded ICC and descriptive metadata are not copied into editable buffers.
Direct and staged worker exports retain their independent source checks.

Arbitrary LUT/device-link profiles do not define a single linear RGB matrix
gamut. The selected relative-colorimetric LUT determines gamut mapping and
may clip or compress colors according to its own authored transform. This is
not a universal perceptual gamut-boundary solver, an arbitrary ICC authoring
API, or a guarantee that every LUT is invertible. Device links or unusable
output transforms are not newly supported. HDR-transfer ICC is not relabeled
as SDR: ordinary source-aware HDR-to-SDR planning still negotiates an SDR
profile. Common Rec.2020 staging for timed sequences and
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

## 0.1.23 qualification

The 0.1.22 source is the baseline. The shared HDR numerical suite now checks
unbounded luminance placement with extended chroma and invalid input. The
existing ICC.1 inverse test includes real SDR LUT output and a wide Adobe RGB
LUT fixture, retaining profile bytes and straight alpha. Decoder integration
checks forced Glycin ICC fallback, direct selected-document rejection,
oriented crops, mutable imports, snapshots, sampled pixels and preservation
of a preexisting destination on rejected export. Explicit sRGB track planning
and conservative automatic Rec.2020 track staging are checked against native
HEIF input. The existing ABI inventory and installed GI checks include the
new enum and read-only properties. These compiled integration changes need
requalification in the full development environment; no physical color or
sequence metadata qualification is inferred from the standalone scalar test.

## Editable source fidelity (0.1.28)

Exact editable snapshots retain compatible SDR RGB ICC bytes independently of
the source file. The destination uses the real retained ICC transform for
source-aware SDR conversion, not a relabeled working raster. Explicit standard
color spaces override the source profile. HDR pixels retain the established
canonical reference-white and automatic output transfer policy. Unverified
Glycin ICC samples still cannot be exported. See [editable metadata](editable-metadata.md).
