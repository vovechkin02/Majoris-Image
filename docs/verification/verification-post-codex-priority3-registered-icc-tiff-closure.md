# Priority 3 — Registered ICC TIFF HDR metadata closure

## Baseline and scope

Baseline: `Majoris-Image-2.0.1-Post-Codex-Priority3-Native-Tone-Layout-Closure(1).zip`.
This revision implements an outstanding standardized TIFF HDR metadata path and
corrects the JPEG XL tone-metadata protocol regression expectation. Earlier
qualification reports describe their historical source revisions; they are not
qualification evidence for this revision.

## Implementation

- Read and author ICC.1 v4.4 `meta`/`dictType` records for the registered `MDCV`
  and `CLL` metadata names in TIFF embedded profiles. Parse bounded UTF-16BE
  numeric records independently of the process locale, including exponent
  notation. Reject malformed metadata and unsupported or unrepresentable
  chromaticities without inventing private TIFF tags.
- Write and verify direct PQ/HLG TIFF still metadata, including explicit mastering
  display and content-light values, automatic output-light measurement, and
  supported source mastering retention. Grayscale measurements match the encoded
  grayscale channel. Respect the selected compression/layout in retention paths.
- Stage independent metadata in each direct HDR TIFF page, retain the page-local
  ICC profile during final assembly, and verify the resulting profiles. Do not
  carry stale source content-light measurements into newly encoded images.
- Integrate the path with the host registry, encoder validation and worker
  dispatcher. Negotiate the additive `tiff-icc-static-hdr` capability before
  staging. Existing request fields and protocol versions remain intact.
- Correct the existing JPEG XL tone metadata regression's expected underlying
  protocol: explicit PQ JPEG XL requires extended HDR protocol 8 for both still
  and sequence requests, before the version 22 envelope is applied.

The registered mastering representation is restricted to exactly representable
H.273 D65 presets (BT.709/sRGB, Rec.2020 and Display P3). Content-light measurements
are written for the normalized Rec.2020 HDR raster. Linear TIFF and unrelated
metadata dictionaries are not reinterpreted as PQ/HLG mastering metadata.
Reference-white calibration is not inferred from content-light measurements.

## Verification

The new `test-hdr-icc-metadata.c` suite reads a profile generated independently
with the installed LittleCMS runtime (Rec.2020 RGB primaries, D65 white, sampled
4096-point ST 2084 curve, CICP and luminance tags, and LittleCMS dictionary
serialization of `MDCV`, `CLL`, `CRWL` and an unrelated Unicode entry). The binary
fixture is `tests/fixtures/rec2020-pq-icc-metadata.icc`. The suite also exercises
malformed dictionaries and actual libtiff still-layout and multipage assembly
with independent page-local metadata. It uses real libtiff, libpng and zlib.

Passed locally, compiled with `-Wall -Wextra -Werror` and UBSan:

- HDR display and ISO gain-map references.
- Custom ICC gain-map SDR, PQ and HLG endpoints.
- Bounded ICC curve and calculator validation.
- ICC.2 material channel composition.
- HDR ICC matrix colorants and malformed profiles.
- HEIF independent sequence HDR sample descriptions.
- Registered ICC HDR metadata and independent TIFF pages.

All 68 Python release tests passed. Declaration-documentation check passed
(882 Vala, 281 Python, 368 native header and 996 native definition declarations;
2,527 total). The full Meson inventory is expected to contain 80 test targets.
New public still/page metadata, catalog and worker protocol tests are included
but have not been executed against a complete build locally. The complete
native worker, Vala compilation, external CMM and full codec tests, installed
ABI/GIR and Debian qualification remain outstanding. No replacement codec
stubs or weakened regression assertions are included.

## Remaining boundaries

Non-RGB material-device transport and general sparse intermediate ICC.2
execution remain broader architectural work. Arbitrary custom ICC authoring
through the existing libuhdr raw-input interface and general decoded-frame ICC
attestation with the existing Glycin API remain dependency/contract limitations.
Noninvertible LUTs cannot be promised accurate reversible rendition authoring.
Additional independently authored production files and full Codex qualification
are needed before claiming complete Priority 3 release qualification. This
revision does not claim that all conceivable ICC or HDR format extensions are
implemented.

## Specifications

- ICC registered metadata entries: https://registry.color.org/dicttype-metadata/mdcv
  and https://registry.color.org/dicttype-metadata/cll
- ICC v4 specifications: https://www.color.org/v4spec/
