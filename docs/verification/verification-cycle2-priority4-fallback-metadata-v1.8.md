# Cycle 2, Priority 4 — Full-resolution fallback and metadata

Base: `Majoris-Image-2.0.1-Cycle2-Priority3-HDR-Encoding(1).zip`.
The supplied v1.8 engineering standard remains byte-identical. No public
API changes, codec dependency changes, new test registrations or benchmark
workloads are introduced.

## Implementation

- The existing Glycin conversion loop supports a private output stream and
  writes MIF2 float32 linear RGBA one row at a time. The maximum conversion
  allocation is one 256 KiB row (plus existing transfer tables); this does
  not eliminate Glycin's own decoded source frame. Legacy MIF1 and public
  PixelBuffer limits remain unchanged. MIF2 has a 1 GiB total file cap,
  67,108,863 pixels and a 16,384-pixel dimension cap. Exact payload length,
  magic and file type are validated before use. libvips maps the private
  staged input; worker address-space and individual codec limits still apply.
- EncoderRegistry owns the private temporary file and original source pin
  through staging and encoding, and reuses existing cancellation, source
  checks, and destination publication. The additive `export-staged` worker
  operation binds the original private source snapshot read-only for metadata.
  Older workers cannot interpret this operation. No extra user directories
  are mounted. The old `export-buffer` path remains available for compatibility.
- Fallback metadata is parsed in the sandbox, not in Core. Supported capture,
  descriptive and GPS EXIF fields and selected XMP/IPTC fields are collected
  within a bounded allowlist. Structural fields, old dimensions, orientation,
  thumbnails and source ICC are not attached. Unsupported retention requests
  fail before publication. SDR JPEG/PNG/TIFF/WebP are the initial metadata
  attachment targets; tags are checked after reopening, together with exact
  output ICC fingerprint and sample layout/geometry. Native export metadata
  handling is not changed. Removal of GPS does not scrub arbitrary free text.
- Detected ICC-converted fallback frames are rejected: Glycin 1 cannot attest
  the output color state. Unknown source color requires an explicit target
  profile; untagged input with readable header retains the existing sRGB
  assumption. A failed color probe now fails the export. This is a safe
  partial implementation of color preservation, not arbitrary ICC retention.
- Direct HDR, gain-map, fixed-profile writer metadata restrictions remain in
  force. Arbitrary private/container metadata and fully streaming source
  decoding are not implemented. The previous libuhdr deployment blocker is
  unchanged. These limitations are explicit in API documentation.

## Checks performed

| Check | Result |
| --- | --- |
| Existing Python release-policy tests | 68 passed |
| Python syntax | 29 files parsed |
| XML/UI syntax | 4 files parsed |
| Shell syntax | 2 files checked |
| Declaration documentation | Vala 614/614; Python 278/278; native headers 61/61; native definitions 170/170 |
| Engineering standard | Byte-identical |
| ABI baseline and benchmark sources | Unchanged |
| Independent APNG fixture inspection | Pillow read three frames, artist and synthetic GPS coordinates |
| Full native compilation, native tests, actual metadata writes, large-image output, resource measurements and compiled ABI | Not run: Meson, valac, GLib/libvips/Glycin/GExiv2 development toolchain unavailable |

Existing native unit and integration executable cases test one-row conversion,
a synthetic frame beyond the 16 Mi-pixel preview ceiling, exact staged samples,
pre-cancellation, sparse mapped input, truncation, legacy transport isolation,
composited APNG metadata preservation and removal, incompatible output
rejection, unchanged source and unchanged previous destination. These tests
are added in source, not claimed as executed. Follow `docs/TESTING.md` on
Debian/Majoris for native qualification before shipping. Do not expand the
benchmark matrix without a demonstrated performance question.
