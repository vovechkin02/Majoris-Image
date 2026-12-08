# Stabilization Priority 2 — scope consolidation

## Input and acceptance boundary

The input is `Majoris-Image(20261208-015430).zip`, Codex revision 816ded2.
Its bundled `build-retest-816ded2/tests.log` records 85 successful and three
failed suites of 88. The three residual failures are ICC.2 spectral execution
(CMM initialization status 3), PQ/HLG HEIF sequence metadata (sample 0 decoded
contract mismatch), and Lossless JPEG public export (JPEG XL HDR document
assertion). These are historical results for the input, not results for this
revision. They are not disabled, reclassified, or claimed as fixed here.

The package must retain every implemented viewing and conversion family,
including HDR and complex source interpretation. Scope consolidation does not
remove codecs, dependency requirements, public symbols, protocol capabilities,
or test registrations. Explicit specialist authoring remains compatibility-only
until a deliberately versioned API/protocol migration. Ordinary applications
use the source-aware conversion factory and document/selection exports.

## Implementation

- `EncoderLayouts` centralizes 29 former descriptor methods and two groups
  of explicit sample-layout and compression validation. Both Core and the
  worker compile the same implementation. The existing descriptor is passed
  directly; no new per-image layout instance, interface, or dispatch layer.
- One ASTC footprint list now supplies both raw ASTC and KTX2 HDR selectors.
  Selector order, strings, precision, losslessness and compatibility checks
  are retained. Explicit sample, named channel and collection modes remain
  checked rather than silently ignored.
- `EncoderCatalog` owns validation and description of the existing version-1
  worker capabilities. The facade delegates to it; no new public schema.
- `GainMapPairExporter` and `GainMapPairWriter` isolate independent rendition
  authoring from ordinary source-image conversion. Ordinary gain-map decoding
  and the automatic conversion paths remain in place.
- `ExportTransaction` shares the original C source-protection and atomic
  publication bindings and non-native output limit. The independent pair
  adapter uses the same publication and cleanup contracts as ordinary exports.
- Still export checks share one freshly obtained capability catalog when
  multiple gates apply. The ordinary no-extra-gate path remains query-free;
  collection capability checks reuse a resolved descriptor.
- The scope, architecture, API guide and README distinguish compatibility
  operations from normal controls. The stale README PNG gain-map statement
  is corrected. Historical logs and baseline archives remain in the source
  delivery for traceability, not as current qualification evidence.

## Verification performed

- Python release-policy suite: 81 tests passed.
- Declaration coverage: 921 Vala, 310 Python, 409 native header and 1,094
  native definition declarations, all documented (2,734 total).
- Byte comparison against input: 197 native, decoder, GTK, binding, fixture,
  packaging and top-level build/baseline files identical. The complete
  `EncoderFormat.all()` table is identical (34 IDs); all 15 public
  `EncoderRegistry` declaration signatures are identical. All five test
  registration files are unchanged. Every original regular archive entry
  remains present. The native implementation and dependencies are unchanged.
- Added format inventory/alias and explicit layout contract regressions to
  the already registered worker protocol suite, including mip-chain and
  supercompression selector parsing, Basis suffixes, shared ASTC footprints,
  EXR duplicate channel rejection and portable sample-grid validation.
- Codex's ZIP lacked POSIX executable metadata. The source delivery restores
  executable mode on Debian rules and direct release/support scripts.

## Outstanding qualification

The current Vala compiler and complete target codec toolchain were not
available locally. No new full build, Vala/native integration run, generated
GIR/VAPI or binary ABI comparison is claimed. Run the full registered suite,
headless build, installed consumer checks and Debian packaging in Codex.
The remaining three input regressions still need closure. Native decoding and
encoding implementations are deliberately not rewritten or removed in this
structural revision; doing so without current qualification would risk
withdrawing existing format support. No reduction in installed codec count or
binary size is claimed. Further physical deletion of legacy authoring contracts
requires an explicit migration, rather than silent incompatibility in ABI 2.
