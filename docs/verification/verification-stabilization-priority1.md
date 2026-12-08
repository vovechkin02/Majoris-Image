# Stabilization priority 1 — post-Codex regression closure

## Scope and baseline

Source: `Majoris-Image(20261207-204923).zip`. The historical Codex evidence in
`build-retest-91194fc` records successful compilation, 81 of 88 passing test
suites, and a Debian package build blocked by seven test failures. Those logs
refer to the input revision, not this revision.

All existing format families, decoder/encoder routes, codec dependencies,
public ABI 2 symbols, worker protocol 1, and registered test suites are retained.
This stabilization change does not implement new specialist authoring features
or remove existing compatibility interfaces. Viewing and fidelity-preserving
conversion remain the intended product scope.

## Regression changes

| Historical failing suite | Correction | Qualification |
| --- | --- | --- |
| Decoder selection and composited APNG frames | Permit only synthetic one-pixel donor geometry; normalize standard and legacy PNG EXIF carriers before insertion. | Native carrier regression passed; integration rerun required. |
| Lossless JPEG public export | Strip generated EXIF geometry from native donor payloads while keeping descriptive entries and offsets. | Native carrier regression passed; integration rerun required. |
| Native image processing references | Assert `G_IO_ERROR_INVALID_ARGUMENT` for an unsupported JPEG XL depth, retaining all invalid-pixel and failed-write assertions. | Full native rerun required. |
| HDR ICC.1 colorimetric LUT contracts | Extract a raw gain-map codestream from valid JPEG XL container framing, including ordered partial codestreams, in the independent fixture. | Full native rerun required. |
| HDR ICC.2 spectral execution | Correct the emission spectral CLUT flags field and spectral range/grid offsets in parser and fixture. | Standalone MPE regression passed; upstream CMM integration rerun required. |
| Original-resolution crop and geometry fidelity | Use direct floating-point Little CMS color conversion for high-precision RGB input and output, rather than intermediate XYZ conversion; preserve straight alpha and add exact failure diagnostics. | Candidate precision correction; original numerical crop regression and added native precision test must be rerun. |
| PQ and HLG sequence static metadata round trip | Verify the exact independently mapped sample descriptions in the file; check codec-reported metadata for conflicts, retain decoded geometry/precision/timing/alpha checks, and expose the canonical metadata during unedited HEIF playback. Add encode/rewrite/sample diagnostics. | Candidate HEIF correction; actual failing encoder stage is not confirmed, so run the real HEVC sequence regression again. |

The spectral layout follows the upstream ICC reference implementation's
`CIccMpeSpectralCLUT::Read` in `IccProfLib/IccMpeSpectral.cpp`:
https://github.com/InternationalColorConsortium/iccDEV/blob/master/IccProfLib/IccMpeSpectral.cpp.
No upstream code was copied into the implementation.

## Evidence from this revision

- Python release-policy tests: 81 passed, no failures.
- Source declaration documentation: 914/914 Vala, 310/310 Python,
  409/409 native headers, 1094/1094 native definitions.
- Standalone native metadata-carrier regression: passed, compiled with
  `-Wall -Wextra -Werror -fsanitize=undefined`. The existing AV1 HEIF item
  round-trip case was skipped because the local libheif lacks that encoder.
  Added cases verify both TIFF byte orders, retained entries, rejection of
  nonunit dimensions, standard eXIf and legacy tEXt/zTXt carriers, and unchanged
  original PNG chunks.
- Standalone native ICC spectral MPE regression: passed, compiled with
  `-Wall -Wextra -Werror -fsanitize=undefined`.
- The full project was not rebuilt in this environment. The target Vala/GTK,
  libvips, modern libheif sequence, JPEG XL and upstream ICC CMM development
  stack must be used for the remaining tests. No build or packaging success is
  claimed for this revision.

## Required Codex confirmation

Use a fresh build directory and the repository's documented target dependency
stack. Compile the complete project and run the complete Meson test suite,
including all seven historical failures. Run the Debian package build with
its normal tests enabled. Do not alter availability probes, skip failing tests,
relax numeric crop tolerances, or replace failures with historical results.
If a crop regression remains, report the new source range, coordinate, channel,
and expected/rendered/exported values. If the HEIF regression remains, capture
the first codec, sample-description, or decoded-contract diagnostic. Record
fresh evidence separately from the original Codex logs.

Priority 1 source-level regression work is delivered; full regression closure
is not established until all mandatory suites and packaging pass.
