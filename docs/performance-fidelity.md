# Performance and fidelity closure (0.1.33)

## Implementation

The supplied 0.1.32 source is the implementation baseline. The last recorded
compiled baseline is Codex 0.1.30. Changes are limited to ordinary conversion,
metadata fidelity and existing presentation/measurement infrastructure.

| Area | Change | Invariant |
| --- | --- | --- |
| Canvas | Reuse unchanged tile-grid inventories; missing/center-first deterministic scheduling | One tile in flight, existing 64 MiB payload budget, exact hit testing and revision checks |
| Editable export | Skip unused sidecar staging and avoid redundant settings copy when metadata is removed | Preserve retained ICC when selected, never discard tags requested by a supported output |
| Metadata | Reuse bounded HEIF/AVIF still, JPEG XL and WebP/JPEG XL global readers | No guessed timed-frame tags or unverified ICC state |
| PNG | Single Sub predictor at levels 1–3; no predictor at level 0 | Default level 6 and adaptive higher levels unchanged; identical decoded pixels |
| Profiling | Record worker self-reported high-water RSS and SDR PNG save phase | No changes to sandbox or resource limits; no measurement required for production success |

## Measurement method

Build with `-Dworker_profiling=true` and use the existing matched qualification
and benchmark scripts. `MAJORIS_IMAGE_PROFILE=1` enables client diagnostics.
The worker reports its kernel `VmHWM` after successful operations; the runner
retains the individual readings, maximum completed-worker peak and separate
sampled process-tree high-water observations. Missing completed-worker reports
are represented by an empty list and null maximum, not zero or a pass.
These measurements do not include GPU residency or prove total concurrent RSS.
The SDR PNG write phase includes libvips encoding and writing the encoded file;
editable metadata staging is reported separately. Do not interpret either as
an isolated CPU-only measurement.

Run the current build's large-raster test executable with `--png-levels` for a
6-megapixel deterministic RGBA raster diagnostic at levels 0, 1, 3, 6 and 9.
Use the existing worker and isolated environment, for example from the source
root after building:

```sh
MAJORIS_IMAGE_WORKER="$PWD/build/src/worker/majoris-image-worker" \
MAJORIS_IMAGE_PROFILE=1 \
python3 tests/support/run_isolated.py --repeat 7 \
  "$PWD/build/tests/integration/test-large-mutable-pixels" --png-levels
```

Use the actual configured build directory. Each observation reports encoded
size, elapsed conversion time and a canonical decoded pixel fingerprint.
The diagnostic rejects pixel changes across levels. Compare the default
large-raster benchmarks against the supplied 0.1.32 source on the same host,
with identical toolchain, dependencies, fixture data and benchmark harness.
The earlier 0.1.30 measurements are historical, not matched acceptance.
Repeat the existing raster and canvas benchmarks in separate fresh processes
when timings vary; record medians and variability rather than picking the
fastest run. The optional diagnostic does not change the 39 mandatory
qualification observations or existing acceptance limits.

## Verification and limitations

The source-policy and declaration-documentation checks run locally. Full
Meson compilation, native regressions, real PNG encoding benchmarks, installed
consumer tests and matched performance acceptance require the complete native
toolchain. No measured speedup is claimed for these source changes. The default
PNG compression policy still requires matched performance attribution.
Independent timed-frame ICC and timed HEIF/AVIF descriptive metadata are still
limited. Generic fallback ICC interpretation remains unverified in some cases;
color safeguards are retained. Cross-request reduction caching, other
fallback decoder-session reuse, physical GPU memory and actual application
qualification remain outstanding. Remaining private specialist authoring
paths and the private Core test build described in `authoring-retirement.md`
are not removed by this focused performance pass. All 34 output identities
and the existing public API remain in source.

## 0.1.38 matched performance and consolidation pass

The supplied 0.1.37 source is the implementation baseline. Codex 0.1.34 is
still the last recorded successful native build. Historical results are not
matched qualification for this release.

- Large RGB8/RGBA8 snapshots and nearest-neighbor reductions reuse the
  existing 256-entry sRGB transfer table when at least 256 output pixels
  are required. Small reads retain the direct path. The same float transfer
  function and alpha normalization are used; no rounding or color contract
  changes are intended. The independent direct-pixel regression checks both
  paths on subregions and partial edge blocks.
- Ordinary native texture, ImageMagick raster, high-precision JPEG, and
  non-compacted HDR texture allocations are transferred to the libvips image
  owner with GLib cleanup. This removes one full decoded-raster copy on those
  paths. Compact SDR and opaque HDR texture layouts keep their smaller copy
  instead of retaining the original larger allocation. Derived lazy images
  must retain their source owner; existing native tests now exercise this
  lifetime after releasing the decoded image.
- The canvas maintains a count of dirty tiles in the current inventory.
  Insertions, evictions, writes, successful publication, and resets update
  the count. Repeated invalidation does not count the same tile twice.
  Scheduling no longer scans a clean inventory. Off-inventory writes do not
  request a redraw; new visible tiles use the current buffer revision.
  Center-first selection, one in-flight task, cancellation, revision guards,
  texture budget, and sampling margins remain unchanged.
- Ordinary compression policy validation reuses precision discovery rather
  than querying the same descriptor twice. All existing format identities,
  API symbols and worker limits remain in source.
- Optional profiling separates mutable snapshot conversion, strip writes, and
  complete staging (`mutable-export-snapshot`, `mutable-export-write`, and
  `mutable-export-staging`). Quantities are payload bytes. Staging includes
  snapshot/write work, so these elapsed phases must not be summed as disjoint
  phases. The worker PNG phase includes encoding and file I/O. Compression
  level 6 and its adaptive filter remain unchanged; no default-compression
  performance improvement is assumed.

### Matched gate

The existing matched collector now requires 41 workloads: the previous 24,
plus nine raster/canvas timings, three independent process peak RSS workloads,
and five PNG-level timings. The same test executables and isolation helpers
are fingerprinted and copied as harness sources to the reference build.
Every PNG sample must retain its full decoded pixel SHA-256 and positive encoded
size; all independent PNG samples must agree on pixels. File sizes are recorded
and compared descriptively, not subject to a newly invented ratio threshold.
The raster regression still verifies two single-job native imports. Worker
memory uses the largest reported completed-worker VmHWM per fresh run;
application/canvas peaks are measured through the last reported phase. These
are separate high-water marks, not concurrent process-tree or GPU memory.
Missing or malformed measurements are not a pass. The existing variability,
relative regression and absolute memory budgets are unchanged.

Use the original 0.1.37 source ZIP as the immediate matched baseline (seven
independent observations per workload is the default). The older 0.1.34
compiled source may also be compared if the identical harness builds against
it; older sources without the required raster/PNG API are not compatible with
this expanded gate. Run from the candidate source root on provisioned Debian:

```sh
python3 tests/release/qualify_matched.py \
  --baseline-archive /path/to/0.1.37-source.zip \
  --source "$PWD" --workdir /tmp/imagekit-matched-038 \
  --output /tmp/imagekit-matched-038.json --samples 7
```

Candidate package qualification still requires the existing 39 phase
observations, distinct from the 41 matched workloads. Source-policy tests
validate synthetic collector and comparison evidence, not real latency.
Full native compilation and matched measurements remain required. Cross-request
reduction caching and broader memory tuning are deferred until profiling
justifies them. Remaining private specialist code, timed metadata limitations,
actual application integration and physical GPU qualification are not resolved
by this pass.


## 0.1.39 to 0.1.41 matched qualification closure

The 0.1.39 Codex archive recorded a diagnostic comparison for 38 of 41
workloads, not formal matched acceptance. The 0.1.40 source is the direct
implementation input for this pass. The four reported blockers are addressed
at source level:

- The baseline preparation and measurement fingerprint share one explicit
  harness file inventory. Preparation synchronizes the Python collector and
  its dependencies, preserves modes, and verifies baseline-side imports.
  A narrowly scoped, opt-in correction for two known historical
  `render-options.vala` hashes is recorded separately from the synchronized
  harness. The current Core includes the same conditional compilation fix;
  the rotation calculation and enabled-Glycin algorithm are unchanged.
- APNG benchmark output identifies each decoded frame's backend. All-frame
  timing and pixel SHA-256 validation remains mandatory. Each native frame
  requires native worker observations, while Glycin frames require advancement
  observations. Missing per-sample events cannot be hidden by a median.
- Viewer measurement records raw VmHWM and RUSAGE_SELF at initial, live,
  settled and final boundaries. Both interfaces use Linux kernel accounting;
  neither provides a perfect independent physical memory measurement. The
  reported peak is the maximum observed eligible kernel reading. A constant
  resource peak that exceeds all post-exec VmHWM samples may have been inherited
  from the launcher and is excluded. Each boundary must be covered by the
  running observed peak, and raw cycle peaks and RSS deltas must agree with
  original observations. Nonmonotonic raw VmHWM is retained, not overwritten.
  Viewer finalization and tiled coverage remain mandatory in every cycle.
- Timed canvas phases wait for tile-publication signals rather than polling on
  a 10 ms timer. The fitted dirty update begins after a fresh GTK paint
  boundary outside its measurement. Existing pixel, sample-step and texture
  budget assertions remain in place. This changes the measurement method,
  so previous canvas timings are not interchangeable with the new harness.

The optional long-cycle diagnosis now runs separately for both compiled
reference and candidate profiles, even if matched acceptance fails. It records
anonymous/file/private RSS categories from `smaps_rollup` where available,
worker/fixture/executable identities, and an optional glibc `malloc_trim(0)`
experiment **after** recording normal final RSS. The experiment cannot alter
mandatory six-cycle measurements. Allocator-reclaimable RSS is not proof of a
leak or of a repaired leak. No production cache policy was changed without
measurement evidence. Physical GPU residency remains a separate qualification.

For the Codex-tested 0.1.39 nested source archive, on a provisioned Debian host:

```sh
python3 tests/release/qualify_matched.py \
  --baseline-archive /path/to/majoris-image-0.1.39-source.zip \
  --repair-disabled-glycin \
  --source "$PWD" \
  --workdir /tmp/imagekit-matched-041 \
  --output /tmp/imagekit-matched-041.json \
  --samples 7 --diagnose-viewer-memory
```

Use a fresh work directory. The earlier 0.1.34 nested archive can also be
prepared with this explicit guard repair. The comparison continues to require
all 41 workloads and unchanged acceptance limits, both Glycin profiles and
matching harness/environment fingerprints. A blocked reference does not
prevent independent candidate qualification. Source-policy and baseline
preparation tests are not native compilation or matched performance evidence.
The full measured comparison, retained-memory root cause, and physical GPU
qualification are outstanding until actual execution.
