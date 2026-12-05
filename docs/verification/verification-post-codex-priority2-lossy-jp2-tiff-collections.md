# Post-Codex Priority 2: irreversible JPEG 2000 and explicit TIFF collections

## Scope and compatibility

Input: Majoris-Image 2.0.1, Post-Codex Priority 2 Cube Arrays and Linear TIFF.

- OpenJPEG: explicit opaque RGB and neutral-gray 8/10/12/16-bit JP2/J2K
  irreversible 9/7 coding with `lossless=false`; quality 1–100 selects a
  20–60 dB target, not a guaranteed fidelity or output size. Alpha layouts
  remain reversible and raw codestreams cannot signal interoperable alpha.
  The earlier reversible native entry points remain wrappers with their
  original behavior. Ordinary baseline exports retain their existing paths.
- TIFF: float32 neutral grayscale and gray-alpha stills, with negative and
  extended-range samples and exact straight alpha (or synthesized 1).
  Non-neutral color, nonfinite samples and invalid alpha are rejected. The
  production color adapter recognizes the linear D50 gray display ICC
  contract without LUT transforms and expands it to neutral linear RGB.
  This is not a general grayscale HDR ICC transformer.
- TIFF collections: four explicit layouts at 8/16-bit SDR or float32 linear
  HDR, Deflate, metadata removal, independent dimensions. The existing IAS1
  staging contract is retained. The native assembler validates per-page
  arrangement and alpha, copies bounded scanlines/planes or 64 x 64 tiles,
  preserves ICC bytes and verifies directory layout/order. The temporary
  staged page is unlinked immediately in the worker-owned output directory.
  The existing float layout limit remains 16 Mi pixels. Transfer-coded
  explicit layouts and descriptive metadata retention with these selectors
  remain unsupported.
- Additive worker facts: `jp2-lossy-precision-layouts`,
  `tiff-linear-gray-layouts`, and `tiff-collection-layouts`. Core rejects
  unavailable variants before staging and filters advertised options for
  older workers. Public GObject APIs, ABI baselines, wire protocol versions,
  existing export defaults, and sandbox restrictions are unchanged.

## Verification on this revision

| Check | Result |
| --- | --- |
| Native precision layout suite | Passed: 24 existing reversible and 16 irreversible JPEG 2000 combinations, existing SDR/float TIFF layouts and new float gray checks |
| Native TIFF collection layout suite | Passed: 12 layout/depth profiles, two pages per profile; exact sample and tag comparisons |
| Native TIFF compression suite | Passed: 15 lossless sample combinations |
| Native HDR sequence metadata suite | Passed: APNG metadata and timing regression, without optional sequence codecs |
| Python release tests | 68/68 passed |
| Declaration documentation | 2,032/2,032 declarations documented |
| Complete Meson/Vala/GTK/worker build | Not run |
| Full native ICC/Vips adapter and new public integration cases | Not run |
| Installed ABI/GIR and Debian qualification | Not run |
| Formatter and Git-index mode checks | Not run |

The four standalone native suites compiled with `-Wall -Wextra -Werror`
and UndefinedBehaviorSanitizer using the available OpenJPEG, libtiff, libpng
and zlib libraries. No link stubs were required. The irreversible JPEG 2000
checks inspect the codestream's wavelet transform and precision and compare
error on a smooth fixture, not a universal error guarantee. TIFF collection
tests use real staged TIFF files and a small synthetic profile-byte marker
to verify transport; the registered full native adapter test uses real
LittleCMS-generated ICC profiles and Vips decoding, and remains unexecuted.
The previous Codex logs and packages are historical, not rebuilt artifacts.
The local full development stack (Vala, GTK, Vips, LittleCMS headers,
OpenEXR and ASTC) is unavailable. Network DNS resolution failed when attempting
upstream access; the available system JPEG library is libjpeg-turbo 2.1.5.

## Outstanding Priority 2 work

Priority 2 is **not fully complete**. The following remain genuine
implementation gaps and must not be advertised as supported:

| Area | Remaining |
| --- | --- |
| JPEG | Higher-precision JPEG encoding/decoding and suitable dependency packaging |
| JPEG 2000 | Signed and subsampled component profiles; additional precision/alpha combinations |
| TIFF | Explicit PQ/HLG sample layouts; additional metadata combinations |
| DDS/KTX/KTX2 | BC6H HDR, BC7, mipmapped cube arrays |
| KTX2 | Basis Universal and supercompressed cube/mip combinations |
| ASTC | HDR encoding/decoding and explicit color contract |
| OpenEXR | Tiled authoring, additional channel layouts and independent data windows |
| Portable formats | Remaining specialized precision/sample variants |
| All modified formats | Full current native/worker/GTK/package qualification |

This pass does not resolve those codecs by replacing them with proprietary
formats, silently reducing precision, dropping tests or declaring unsupported
representations complete. The cumulative changes need a full Codex build
against the real Debian development dependencies before production use.

## Archive and standards

Original 464 files retained; 23 modified and two added (test and report).
Engineering Standards v1.8, both public ABI baselines, dependency packages
and historical verification reports are retained byte-for-byte. Original Unix
permission bits are preserved. Python (29 files), XML/UI (four files), and
shell (two files) syntax checks passed. Declaration checker: 846 Vala,
281 Python, 253 native headers, 652 native definitions, all documented.
