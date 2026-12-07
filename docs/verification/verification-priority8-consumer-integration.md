# Priority 8 — Consumer integration and release qualification

## Delivered implementation

This revision retains version 2.0.1, ABI 2 and worker protocol 1. It closes
consumer-facing gaps without adding image-editing functionality or new
required runtime dependencies.

- `ImageView` rejects superseded async loads and page requests, including a
  synchronous source replacement or clear in READY/document notifications.
  A stale request never publishes over the next source or reports success.
- Files-style selection checks wait for both the canceled load and the
  thumbnail completion. The Photos-style SDR-copy example uses explicit
  fidelity conversion rather than implicit legacy tone mapping.
- One public Vala workflow runs in the build tree and against installed
  packages. It captures a Media HDR frame and crop, changes the viewer source,
  exports float TIFF, reopens with a two-pixel preview, captures another crop,
  clears the view and exports PQ PNG. It checks full crop geometry, all RGBA
  samples, range, precision, immutable export options, rejection of implicit
  SDR loss, explicit SDR conversion, and preservation of output on cancellation.
  It also indexes the native HDR APNG timing table, captures nonconsecutive
  frames, clears the selector and exports them in selection order as stills.
- The installed Vala/C/GI checks exercise system bindings and libraries rather
  than inherited build-tree overrides. The ABI baseline now also guards the
  indexed preview/timing APIs and selected-document export. The mandatory
  test inventory includes the recent presentation, metadata, crop and timing
  regressions. The qualification reader rejects stale, duplicated, malformed,
  missing, and contradictory test evidence. The full release profile checks
  installed Ultra HDR and runs RAW preflight.
- Licensed real-world corpus qualification is registered for a configured
  release build. The manifest requires camera SDR, phone HDR, wide-gamut,
  transparent and high-precision images with independent expected source
  facts, provenance and SHA-256. It checks original-resolution crop conversion,
  thumbnail generation, HDR/alpha/precision and pixel agreement in the working
  space; it verifies source byte identity. Corpus checks are not an independent
  ICC oracle. See `docs/TESTING.md` for configuration and limitations.

## Checks executed on this source revision

- `python3 -m unittest discover -s tests/release -p 'test_*.py'`: 81 passed,
  including six new release-evidence policy cases and seven new corpus
  preflight policy cases. Corpus unit inputs are synthetic bytes, not actual
  photos or native image conversion results.
- `python3 tests/release/check_source_docs.py`: 914 Vala, 310 Python, 409 native
  header and 1,084 native definition declarations documented (2,717 total).
- Static fixture-index and new Meson registration checks passed. Existing
  historical build and test evidence remains historical; it is not evidence
  of a successful build of this revision.

## Remaining qualification, not claimed as passed

No full compilation, Vala/GTK integration run, installed ABI/GIR execution,
physical-monitor test, measured performance comparison or external-corpus
conversion was performed here. The licensed external image corpus and actual
Photos, Files and Media application repositories were not supplied. The
included consumer workflows exercise their public integration contracts, not
those applications' full implementations. The full release runner now requires
`IMAGEKIT_IMAGE_CORPUS` alongside the existing RAW inputs; ordinary developer
builds do not require either external corpus. Preserve the previously documented
Glycin color-state, metadata carrier, persistent-decoder and compositor limits.
Physical display correctness requires real hardware. Use current-source build
and installed tests plus the matched performance and physical GPU procedures
before declaring the release qualified.
