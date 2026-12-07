# Priority 5: fidelity metadata preservation

Base: Majoris Image 2.0.1 Priority 4 HDR Monitor Presentation. The product
scope remains accurate image display, conversion and basic geometry, not
comprehensive metadata editing. No public API symbols were intentionally
added or removed; native adapter bindings are internal. Legacy explicit
export policies remain available.

## Implementation

- Separate recognized descriptive tags from the freshly encoded raster.
  Omit source geometry, orientation, thumbnail offsets and opaque tags.
- Keep compatible metadata policy for supported HDR still modes. PNG chunk
  and JPEG XL box adapters preserve all existing target bytes except new
  descriptive metadata framing (raw JPEG XL receives a container wrapper).
- Retain EXIF/XMP through direct HDR HEIF/AVIF item APIs, with exact payload
  read-back. Supply filtered EXIF/XMP to SDR HEIF/AVIF savers and verify
  resulting tag values. Ultra HDR JPEG retains EXIF through its encoder API;
  gain-map XMP remains owned by the codec.
- Extract selected HEIF/AVIF item and uncompressed JPEG XL box metadata via
  private PNG surrogates without decoding source pixels. Keep selected TIFF
  page metadata local to that page, including supported TIFF collections.
- Reopen ordinary metadata-edited images and compare decoded raster SHA-256,
  geometry, sample layout, orientation and ICC identity. Keep output in the
  isolated worker until verification and atomic publication succeed.
- Automatically retain valid decoded mastering-display data for supported
  direct HDR still output when compatible metadata is selected. Do not copy
  stale content-light statistics. Existing explicit measurement and privacy
  options remain available.

## Verification performed

- Python release test suite: 68 tests passed.
- Declaration-documentation checker: Vala 899/899, Python 282/282, native
  headers 401/401, native definitions 1067/1067; all documented.
- Standalone native metadata carrier executable compiled with C11,
  `-Wall -Wextra -Werror -fsanitize=undefined` against installed zlib and
  libheif 1.19.8. PNG chunk identity, CRC failure transaction safety,
  JPEG APP1 extraction, duplicate rejection, raw/boxed JPEG XL insertion,
  uncompressed box extraction and surrogate generation passed. Real AV1
  item encode/read-back case skipped because the installed libheif has no
  AV1 encoder. The case is registered in Meson and runs when available.
- Added Vala integration tests for HDR PNG metadata and crop, HDR JPEG XL
  round trip and explicit identifying-metadata removal. These tests and full
  Vala/native integration, installed ABI/GIR and application qualification
  have not been executed on this revision. Historical reports in the source
  archive are not evidence of a successful current-source build.

## Remaining boundaries

Compatible metadata means recognized, supported fields, not arbitrary raw
metadata replication. IPTC is retained on the supported PNG/JPEG/TIFF/WebP
paths, not on all HDR carriers; Ultra HDR JPEG currently retains only EXIF
from the descriptive donor. Compressed JPEG XL descriptive boxes rely on the
installed metadata reader. Arbitrary XMP structures, opaque private data and
maker notes are not guaranteed. Metadata for all frames of animation and all
items of non-TIFF collections is not yet transferred automatically. Unsupported
privacy retention requests fail explicitly. Automatic mastering retention is
limited to verified source payloads and supported direct HDR still carriers;
other static/dynamic HDR metadata remains subject to the carrier contract.
Full codec and GExiv2 behavior, particularly SDR HEIF/AVIF, direct HDR HEIF/AVIF
and Ultra HDR EXIF, needs current-source integration qualification.
