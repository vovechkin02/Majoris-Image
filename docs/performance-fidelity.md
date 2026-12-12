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
