# Fourth-cycle Priority 2 — HDR representation work

Baseline: Cycle 3 Priority 10, version 2.0.1. The supplied v1.8 standard is
byte-identical to the repository copy. No Priority 1 release is assumed.

## Implemented changes

- Extend normalized sequence staging and validation to 16-bit Rec.2020
  PQ/HLG TIFF pages, preserving independent geometry and straight alpha.
  Linear TIFF and descriptive page metadata policies retain their existing
  behavior. Direct HDR still/page metadata retention remains rejected.
- Validate the staged ICC RGB header, bounded tag table and matching CICP,
  then verify a profile checksum for each completed TIFF directory. This
  validates signaling and preservation, not arbitrary ICC profile semantics.
- Allow direct JPEG XL HDR animation requests through the shared validation;
  extend direct-HDR animation/TIFF policies to explicit clipping and gamut
  compression, reference white and the existing HLG peak cap. Do not change
  the interoperable HLG 1000-nit reference display. Extended requests use
  per-frame staging instead of the older APNG range protocol.
- Advertise `extended-sequence-hdr` in the worker facts. Reject incompatible
  older workers before staging. No public GObject method or property changes;
  existing request fields and wire versions are reused.
- Extend structured TIFF/JPEG XL still RGB HDR recognition to BT.709 and
  Display P3 in addition to Rec.2020. Use primary-specific luminance weights
  in the HLG OOTF for supported inputs. Output direct HDR remains Rec.2020.
- Reject nondefault compression selectors for direct JXL/HEIF/AVIF where
  they would otherwise be ignored. The legacy `deflate` default remains a
  compatibility placeholder for those codecs.

## Tests and limits

| Check | Result |
| --- | --- |
| Python release tests | 68 passed |
| Declaration documentation | Vala 823/823; Python 281/281; native headers 150/150; native definitions 419/419 |
| Standalone C compilation (`-Wall -Wextra -Werror`) | HDR transfer, sequence writer, TIFF metadata passed |
| Standalone TIFF behavioral exercise | Six two-page assemblies (PQ/HLG × none/deflate/LZW), six invalid transactions rejected; geometry, ICC and uncompressed/deflate pixel checks passed |
| Standalone HLG reference exercise | Six primary-specific reference/black checks passed |
| Full Vala/Meson/GTK build and integration tests | Not run — required development tools/headers absent |
| Installed ABI/GIR, Debian and physical HDR qualification | Not run |

The standalone TIFF exercise used generated 16-bit RGBA files and ICC tag
fixtures to verify the actual native assembler. It is not a colorimetric
qualification of the production ICC writer. Public API integration regression
cases cover PQ/HLG TIFF collection output and the new worker catalog facts;
these are added but not executed locally. The existing JPEG XL animation
integration regression is retained. Native HLG reference assertions were
extended. No codec dependency or sandbox policy has been removed.

## Remaining Priority 2 work

Priority 2 is **partially implemented**, not complete. PNG Third Edition
has standardized direct HDR but its gain-map container proposal is not a
qualified interoperable profile here. JPEG XL has a standardized `jhgm`
bundle interface in libjxl 0.11, but bundle parsing alone does not reconstruct
ISO 21496-1 pixels or establish correct alternate ICC behavior. Full JPEG XL
bundle read/write and reconstruction, PNG gain maps when interoperable,
arbitrary HDR ICC interpretation, HEIF/AVIF static mastering/content-light
metadata, cross-container HDR metadata preservation, and configurable HLG
reference-display gamma remain open. Existing JPEG/HEIF/AVIF gain-map paths
are unchanged; the required libuhdr packaging and full native qualification
are also open from Priority 1. No unsupported format is newly advertised.

References: [PNG Third Edition](https://www.w3.org/TR/png/),
[PNG gain-map proposal](https://github.com/w3c/png/issues/380),
[libjxl 0.11 gain-map API](https://libjxl.readthedocs.io/en/stable/api_metadata.html),
[ISO 21496-1:2025](https://www.iso.org/standard/86775.html).
