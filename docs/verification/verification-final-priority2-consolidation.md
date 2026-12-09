# Priority 2: shared implementation consolidation

## Scope

Baseline: `Majoris-Image-2.0.1-Priority1-Specialist-Retirement(1).zip`.
This change retains all existing format identifiers, native codec dependencies,
ordinary conversion and decoding paths, public ABI baselines, and worker protocol.
It does not restore the retired independent rendition-pair or generated mipmap
operations, or retire additional public contracts.

## Implementation

- Replaced 46 local fixed-width byte-order helpers with seven private inline
  functions in `binary-fields.h`. Call sites retain their original extent checks;
  the scalar helpers do not accept unvalidated buffers. Variable-width and
  format-specific parsing are intentionally left separate.
- Unified bounded in-memory PNG metadata chunk traversal and CRC checking, and
  reused the existing chunk writer for normalized EXIF. The private item
  replacement path now validates streamed CRCs, rejects repeated IHDR, requires
  raster data, and fails atomically on invalid framing. Non-descriptive chunks
  are copied byte-for-byte, without raster decoding or re-encoding.
- Shared IAS1 header and record validation between sequence writing, APNG's
  measurement pass and untimed collection writing. The caller still selects the
  existing frame count, minimum record size, timing and aggregate byte budgets.
  Payload reads, geometry, codec-specific verification and cleanup remain with
  their existing owners. Overflow-safe subtraction guards the aggregate limit.
- Shared staged CICP checks for file and memory inputs; unified accepted and
  advertised sequence SDR profile choices, including the TIFF page exception.
- Encoder lookup now constructs only the requested descriptor rather than all
  34. Enumeration uses the same factory in the existing protocol order. Each
  caller still receives independent descriptors; no shared mutable cache is
  introduced. Native installed decoder discovery remains separate. Raster
  decoder flags are attached directly to their existing 17 catalog rows rather
  than determined through repeated format-name comparisons.

## Source comparison

The original 34 descriptor constructor argument lists match after whitespace
normalization, as do all 17 raster decoder IDs, MIME types and derived flags.
`debian/control`, the top-level Meson definitions and the two public ABI
baseline files are unchanged. No previous source file is removed. Counting
physical lines in C, C++, Vala and headers under `native/` and `src/` gives
54,241 before and 54,106 after, a net reduction of 135 lines including the new
helpers. This is a source-line measurement, not a binary-size or performance
benchmark. A single successful descriptor lookup now creates one descriptor
instead of 34, as established by inspection of the factory.

## Verification in the available environment

All 99 Python release-policy tests passed (`python3 -m unittest discover -s
 tests/release -p 'test_*.py'`). The source documentation checker reports
930/930 Vala declarations, 388/388 Python declarations, 429/429 native header
declarations and 1,069/1,069 native function definitions documented (2,816 total).
`git diff --check` passed.

The following ten standalone native regression executables were compiled with
GCC, warnings as errors and undefined-behavior sanitization and returned zero:

1. Shared binary fields and IAS1 staging (new).
2. Metadata carrier integrity, including the new existing-tag replacement,
   byte-for-byte raster preservation, idempotence and corrupted-CRC transaction.
3. APNG container timing.
4. Bounded ICC curve and calculator validation.
5. HDR ICC matrix colorants.
6. JPEG XL gain-box framing and expansion budget.
7. HEIF independent sequence HDR sample descriptions.
8. HDR display and ISO gain-map references.
9. Custom ICC SDR/PQ/HLG native pair fixture endpoints.
10. ICC.2 material channel composition and TIFF fixture validation.

The metadata carrier executable skipped its AV1 item serialization subcase
because the local libheif has no AV1 encoder. The custom-pair fixture executable
was rerun with the exact Meson-registered gamma/PQ/HLG input paths after an initial
invocation used nonexistent fixture names. The final invocation passed. LibTIFF
emitted expected warnings on the deliberately malformed multi-ink fixture.
Farbfeld and HEIF HDR metadata sources also passed standalone syntax checks.
The icon-container syntax check could not start because MagickWand 7 development
headers are unavailable. No substitute codec stubs were used.

The new standalone staging regression is registered in Meson and mandatory
software qualification. The existing worker protocol inventory test has been
expanded to cover descriptor isolation, alias resolution, field consistency and
invalid identifiers. The complete native/Vala/GTK build, those Vala tests and
Debian package installation have not been executed: the complete target
compiler and codec development stack is absent. The earlier 91-suite Codex
result is historical evidence only and is not qualification of this revision.

## Remaining boundaries

Further consolidation of export transactions, specialized texture hierarchy and
sample-layout authoring, variable-width parsing, and codec-specific sequence
writers requires a separate measured review. Do not merge codec-specific pixel
processing or source-preserving layouts merely to reduce line count. Generic
Glycin ICC verification, broader sequence metadata and very-large full-frame
fallback conversion remain the next fidelity priority. No full-runtime speed or
memory improvement is claimed. The current full formatter toolchain is not
available; full target build and formatting qualification remain outstanding.
