# Conversion fidelity (0.1.13)

The component uses one canonical straight-alpha linear sRGB representation.
An HDR-to-SDR export must not inherit the gamut of the display or preview.
The worker uses the existing Reinhard and neutral-axis compression kernel in
its selected destination primaries: CICP 1 (sRGB), 12 (Display P3), or 9
(Rec.2020). It converts the mapped values back to canonical working RGB before
the existing ICC transform. Negative or greater-than-one working coordinates
can represent valid colors in a wider destination gamut; clipping them would
lose those colors. Alpha is unchanged by the mapping. Preview and thumbnail
behavior remains unchanged, as do existing ABI 3 entry points and worker tokens.

For Adobe RGB, ProPhoto and arbitrary ICC output, the existing sRGB tone-mapping
path remains; destination-specific gamut compression for these profiles needs
additional qualification. This does not add creative grading controls.

Glycin 1 does not attest ICC-converted output. The source-preserving conversion
planner rejects an unverified embedded ICC fallback document rather than
claiming that its source colors will be retained. An explicitly selected
output space allows best-effort conversion but does not establish source
fidelity. Untagged formats retain their documented default interpretation.
Native ICC processing remains unchanged.

## Qualification

The required consumer matrix tests the existing 34 output identifiers and
reuses each generated file as an input for PNG conversion. It exercises the
advertised HDR and SDR modes, verifies continuous alpha on compatible still
outputs, and checks wide-gamut tone mapping, high-bit-depth detail, and failure
publication safety. It independently requires the known HDR-capable output
identities. Existing animation, collection, ICC and codec-specific tests remain required;
the SVG/SVGZ and nine licensed RAW fixture tests also exercise typed raster
conversion. Their existing assertions are not weakened.

The synthetic matrix is not exhaustive over all ordered codec pairs, embedded
profile variants, or optional container layouts. Timed HEIF/AVIF descriptive
metadata and independent per-frame color-profile preservation remain limited.
The licensed real-image corpus, physical HDR and performance qualification
are separate release requirements. See [testing](TESTING.md) and
[release readiness](RELEASE.md).
