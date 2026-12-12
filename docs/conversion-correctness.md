# Standard conversion correctness

## Source-aware ordinary parameter discovery

The static `ConversionOptions` methods describe possible ordinary choices, while
`FormatRegistry.installed_outputs()` intersects ordinary still precisions and
compression methods with the validated catalog. `ImageConverter` exposes five
synchronous source-aware queries: supported sample depths, compression methods,
compression policies, color spaces, and lossy quality applicability. Each query
copies the supplied options, modifies only the field being investigated, and
invokes the same policy planner as export. The caller's options remain unchanged.
The selected or complete scope affects the result. For example, direct PQ JPEG XL
permits 16-bit output but not 32-bit linear output. No representation selector is
added. The planner checks policy, not installed codec or pixel-level availability;
combine its result with the installed snapshot and use conversion for definitive
validation of pixel values, palette, metadata, gamut and exact sequence timing.

## Positive APNG rational delays

The independent and composited APNG readers retain the original numerator and
normalized nonzero denominator (a source denominator of zero means 100). The
worker raster and selected-frame probe carry these privately. The ordinary public
presentation clock remains rounded to microseconds. For APNG output, the bounded
IAS2 record uses the same 12-byte header and 8-byte per-frame header as IAS1, but
its timing word contains two unsigned 16-bit components. In 0.1.36, IAS1 remained the shared
millisecond contract for GIF, WebP, HEIF, AVIF and JPEG XL writers; the
APNG writer can consume IAS1 millisecond records as exact fractions as well.
The same byte, frame and pixel budgets and source identity checks apply. APNG
output verification compares the encoded numerator and denominator to the staging
record before publication. No user-facing timing authoring is introduced.

For an APNG source handled natively, both the range and selected-frame staging
routes retain the exact positive fraction. For other decoders, APNG conversion
reduces the available integer-microsecond delay exactly and fails if it cannot
fit 16-bit components. For a millisecond-based destination, a known APNG
fraction must be exactly expressible in milliseconds; GIF additionally requires
centisecond multiples. Zero-duration frames remain unsupported. Exact fractions not exposed by fallback decoders remain unavailable; rounded
microseconds are not a substitute for original rational values. The matched library and worker
must be deployed together.

## Qualification

The existing installed conversion matrix checks a fractional APNG source with
1/60-second and 1/2000-second delays, actual output control fields, compression,
reopened pixels and rejection by a millisecond-only writer. It also queries
source-aware JPEG XL precision and ordinary color and quality choices. Protocol
regressions check exact timing records and manifest validation. Installed GI
checks require the new query methods. ABI 4 adds the five ordinary query symbols;
product 0.1.36 uses library 4.2.0. No supported identity or codec dependency is
removed. Remaining Priority 1 specialist implementation cleanup is unchanged.
Full native compilation, candidate qualification, and installed regressions must
be repeated; previous Codex evidence is not evidence for this revision.

## Rational sequence clocks (0.1.42)

Native JPEG XL, HEIF and AVIF selected-frame probes retain positive source
fractions when their reduced components fit signed 32-bit integers. Native
APNG retains its original 16-bit delay fields. The public presentation clock
continues to use rounded microseconds. For JPEG XL, HEIF and AVIF exports,
IAS3 adds a four-byte numerator to the bounded record header; the denominator
and payload length follow. The writer indexes the records without decoding,
negotiates a common exact clock using reduced denominators, and checks the
actual encoded timing before publication. The clock must fit signed 32-bit
and each tick count must fit unsigned 32-bit; existing frame, duration and
payload limits remain. IAS1 remains available for millisecond sequences.
GIF and WebP still require their original integer timing units. Native source
fractions outside transport limits, zero duration, and unrepresentable clocks
fail explicitly. Fallback sources cannot recover an unavailable original clock.

The bounded staging test exercises exact 1/60 and 1/2000 second records,
legacy millisecond clocks, malformed fractions, clock and tick overflow,
truncated records, extra bytes and aggregate budget enforcement. The existing
consumer matrix adds cross-format timing round trips through installed
sequence encoders. Full codec and Vala tests require a provisioned build.
