# Cycle 3, Priority 7 — Metadata and ICC preservation

Input: `Majoris-Image-2.0.1-Cycle3-Priority6-Large-Image-Sequence-Processing(1).zip`.
Engineering Standards v1.8, existing ABI baseline files and benchmarks are
unchanged. The new opt-in `retain_page_metadata` and `retain_hdr_mastering`
properties are additive and require worker protocol 11. The installed encoder
catalog identifies compatible workers. Existing formats and protocol versions
remain available. No dependency is introduced.

## Scope

Native source RGB ICC conversion retains the original usable profile bytes,
with bounded validation and exact output ICC read-back. Authoritative CICP
signaling is not overridden by conflicting ICC metadata. The existing Glycin
host rejection of unverifiable ICC-converted output remains, and the staged
worker independently enforces that contract. No arbitrary Glycin ICC
conversion is claimed. Native privacy-filtered still exports use the same
bounded metadata adapter as fallback and verify retained values, unexpected
nonstructural EXIF/IPTC/XMP tags, orientation, geometry and ICC identity.
Legacy native preserve behavior outside new explicit policies is unchanged.

The selected TIFF IFD supplies bounded ASCII descriptive fields, rather than
container-wide first-page metadata. The TIFF adapter rejects opaque/custom
metadata for preserve and remove-gps, omits descriptive data for remove-identifying,
and checks the selected output. TIFF assembly carries optional page-local tags
and validates a per-page CRC of approved text and ICC bytes. The old assembly
entry point retains metadata-free behavior. PNG mastering-display retention
copies validated mDCV exactly into newly encoded output without changing any
other chunks, checks CRCs, and does not copy stale source cLLI. The application
can explicitly supply new MaxCLL/MaxFALL. All output is private until existing
publication checks succeed. See `docs/metadata-preservation.md` for contracts.

## Verification performed

| Check | Result |
| --- | --- |
| Existing Python release tests | 68 passed |
| Native TIFF metadata, PNG HDR metadata and reduced/AVIF-enabled sequence writer compilation | Passed with warnings treated as errors |
| Standalone TIFF/PNG assertions | 91 passed |
| Python/XML/UI/shell syntax | 29 / 4 / 2 files passed |
| Vala declaration documentation | 762/762 |
| Python declaration documentation | 280/280 |
| Native header documentation | 137/137 |
| Native definition documentation | 354/354 |
| Full native Meson/Vala/GTK build, native ICC conversion, privacy adapter, full integration, ABI/GIR tests | Not run |

Standalone tests linked production C code with local libtiff, libpng and zlib.
Independent tifffile and Pillow fixtures exercised distinct page creators,
descriptions, ordering and dimensions; exact pixels and ICC bytes; metadata
retention/removal, opaque XMP rejection, invalid selections; and TIFF assembly
with and without retention. Actual PNG pixel streams were independently
constructed and reopened: mastering data was retained byte-for-byte, all
other chunks remained equal, old content-light values were omitted, newly
supplied content-light values survived, and invalid/truncated output was
rejected without replacing it. The 91 assertions are standalone checks, not
91 registered test cases. Sequence writer compilation also passed with AVIF
enabled; the assertions did not execute AVIF encoding.

The existing multipage fixture was edited through libtiff directory rewriting,
retaining both pages' original dimensions, 16-bit sample format and original
pixel strips. Four existing test executables (Core, native imaging, catalog and
worker protocol) were extended. No new Meson test registrations or benchmarks.

## Release blockers and limitations

The full development environment (Meson, valac, GLib, libvips and LittleCMS
headers) is unavailable locally, so actual ICC conversion/write/read-back
through ImageKit, the new worker API and privacy path, and installed ABI/GIR
remain unqualified. Existing unresolved codec dependencies remain. TIFF
retention is deliberately a page-local ASCII subset, not complete arbitrary
EXIF/IPTC/XMP preservation. PNG mastering retention is still-image only;
other HDR static/dynamic metadata and arbitrary per-frame/collection-item
metadata remain outstanding. ICC profiles themselves may carry identifying
information; privacy policies are not a universal scrub of all free text,
embedded ICC information or private ancillary chunks. Do not infer full
metadata parity or full native qualification from these standalone checks.
