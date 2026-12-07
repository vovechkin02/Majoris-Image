# Priority 3 — native JPEG XL metadata and gain-map raster validation

## Scope

Baseline: `Majoris-Image-2.0.1-Post-Codex-Priority3-Reversible-LUT-Gamut-Closure(1).zip`.
All historical qualification records, Engineering Standards v1.8, prior public
symbols, previous worker versions, dependency requirements, and default
export behavior are retained. Additive ExportOptions properties introduce
worker envelope 22 and the `jxl-tone-metadata` capability. No existing Meson
test target was removed or added; existing suites have new cases.

## Implementation

- JPEG XL still and direct PQ/HLG sequence writers author native minimum
  luminance and tone-mapping threshold metadata, validate ranges and verify
  encoded basic-info fields. The existing intensity target is preserved.
  Positive minimums are lossless-only (32-bit FLOAT for linear stills),
  checked against the input luminance and cannot be rounded upward on
  readback beyond the encoded lower bound. Global animation metadata is
  copied into the final assembly request and not the staging PNG records.
- Floating-point JPEG XL source headers now report the same native fields
  in image metadata as direct stills and sequences. Source metadata is
  distinct from attested decoded color state and CTA content-light values.
- Ultra HDR adapter checks probe/decoded dimensions, packed RGBA type, plane,
  stride, arithmetic extents, finite output, encoder parameters, alpha,
  region allocation and compressed payload bounds. The existing 64 Mi-pixel
  decoded-canvas and 256 MiB publication budgets remain; the compressed
  gain-map input is explicitly bounded to 256 MiB, like JPEG XL gain maps.
- Regression additions exercise analytical PQ/HLG luminance, tone value
  validation, stride/dimension mismatch and overflow, still and animated
  JPEG XL header readback, source metadata inspection, and version-22
  negotiation/downgrade rejection. Existing ABI baseline files are untouched.

## Verification actually performed

Recompiled and ran six standalone native suites with warnings as errors and
UBSan (non-recovering): HDR and gain-map references, custom ICC pair
endpoints, ICC matrix, ICC MPE/PCS, ICC material composition, and HEIF
sample-description metadata. All six exited successfully. Compiled the
sequence writer translation unit with warnings as errors and syntax-only
checking using the locally installed PNG/TIFF/zlib headers, without optional
sequence codec macros. Python release tests: 68/68. Source documentation:
882/882 Vala, 281/281 Python, 366/366 native header and 984/984 native
implementation declarations (2513 total). ZIP integrity and source syntax
checks are recorded at packaging. Historical native build logs are not
current qualification evidence.

The complete native libjxl/libuhdr/iccDEV/libvips/Vala toolchain was not
available locally. New codec round-trip and worker tests are included but
were not executed. Full Meson compilation, all 79 existing targets, installed
ABI/GIR, and Debian package checks must run in the qualified environment.
No dependency substitutes or skipped-test success claims are used.

## Scope boundaries and completion

This pass targets native JPEG XL metadata and the accumulated gain-map
adapter correctness gap. It does not implement arbitrary non-RGB device
sample transport, general sparse ICC intermediate computations, custom
ICC authoring outside the supported libuhdr raw-input gamuts, or general
Glycin decoded-frame ICC attestation. Noninvertible and unidentifiable ICC
profiles remain rejected rather than fabricated or silently approximated.
Material profile processing is bounded by the supported RGB raster contract.
Additional independently produced production fixtures and any further
standardized container metadata require qualification; TIFF static HDR
metadata authoring is not added by this change. Priority 3 full completion
is not established. Run the full build on this consolidated source before
another speculative implementation cycle, and address actual failures first.

Packaging: 29 modified source/document files, one added report,
no removed files; 29 Python, 9 XML/UI and 2 shell files passed syntax checks.
Original ZIP file modes retained.
