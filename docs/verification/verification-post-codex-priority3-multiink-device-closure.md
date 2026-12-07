# Priority 3 — bounded multi-ink material device transport

## Baseline and scope

Baseline: `Majoris-Image-2.0.1-Post-Codex-Priority3-Material-Device-LUT-Closure(1).zip`.
The existing request-local material visualization API now covers explicitly
profiled, separated multi-ink TIFF input. No new public API or worker protocol
version is required. Historical qualification reports, Engineering Standards
v1.8, public ABI baselines, previous protocol versions and default export
behavior are retained. The native build explicitly requires libtiff >= 4.5
for the bounded TIFF open options (compatible with the Debian 13 target).

## Implementation

- Recognize standardized CMY, 1CLR–FCLR and ICC.2 binary `nc` device
  signatures through the existing 32-channel material-device budget. Keep
  the exact signature through private profile composition, PCS projection
  and CMM construction. A three-channel non-RGB device is not RGB and must
  not acquire RGB CICP signaling. The shared private device-signature helper
  avoids duplicated recognition logic.
- Read original 8/16-bit separated TIFF/BigTIFF device codes using libtiff,
  including lossless strips and tiles, contiguous/separate planes and both
  byte orders. Inspect the original IFD ink, sample-count and alpha tags
  rather than trusting synthesized ExtraSamples declarations. Accept only
  an explicitly declared single unassociated alpha channel. Require
  explicit ink-count and profile agreement. Preserve page selection, original
  orientation and source profile bytes. Enforce 16 Mi-pixel, 128 MiB raster,
  16 MiB profile and 1024-page limits. Reject ambiguous or unsupported layouts.
- Route recognized TIFF material input before generic decoder conversion;
  normalize through the bounded ICC.2 visualization to ordinary working
  RGB and carry alpha separately. Preserve the exact original device
  signature and count in provenance, not as a claim of native multi-ink
  output. Disable generic region decoding of the unconverted device raster.
- Extend material composition and dense/terminal sparse spectral regression
  cases to additional channel counts, including the 32-channel limit.
  The general sparse intermediate representation is deliberately not treated
  as a numerical float vector.

The device signatures follow ICC.2:2023 Table 9 and Table 15; the typed sparse
matrix distinction follows section 11.2.11 of the same specification:
https://www.color.org/specification/ICC.2-2023.pdf

## Verification actually performed

Seven standalone native suites rebuilt with warnings as errors and nonrecovering
UBSan: HDR representations/gain-map arithmetic, custom ICC pair endpoints,
ICC matrix validation, MPE and spectral PCS validation, material profile
composition and original multi-ink TIFF transport, HEIF sample-description
metadata and registered ICC HDR metadata with actual TIFF collection assembly.
All seven exited successfully. The TIFF tests use real libtiff 4.7.0, check
all original samples, distinct pages and orientations, exact profile bytes,
legacy/extended device signatures, alpha and invalid cases. Expected libtiff
warnings about synthesized extra samples do not indicate a sample mismatch.
The native CMM test contains additional full pixel conversion assertions but
its CMM-dependent branch was not executed locally.

Python release tests: 68/68 passed. Source documentation: 882/882 Vala,
281/281 Python, 380/380 native header and 1019/1019 native implementation
declarations (2562 total). No replacement codecs or CMM stubs were used.
The complete Meson/Vala/libvips/iccDEV build toolchain was unavailable locally.
Full material CMM execution, worker request routing, all 81 mandatory test
targets, installed ABI/GIR and Debian package checks remain unqualified for
this revision. Earlier build reports are historical evidence only.

## Remaining boundaries and qualification

Multi-ink transport is implemented for the explicit lossless TIFF device
contract, not arbitrary non-RGB carriers or multi-ink export. Device widths
above 32, associated alpha and unsupported sample layouts remain rejected.
General sparse intermediate computations require typed CMM operations;
terminal projection is supported, arbitrary intermediate operations are not.
Custom ICC gain-map authoring beyond the supported libuhdr raw-input gamuts,
general Glycin decoded-frame ICC attestation, and independently authored
production interoperability fixtures remain outstanding. Noninvertible profiles
must not be silently approximated. Priority 3 full completion is not claimed.
Run the entire current-source qualification suite in one consolidated Codex
pass, including the mandatory material visualization execution target, before
further scope expansion.

Archive: 20 modified, 5 added, none removed. Python, XML/UI and shell syntax checks passed ({'python': 29, 'xml/ui': 4, 'shell': 2}). Original ZIP entry permissions and historical reports are preserved.
