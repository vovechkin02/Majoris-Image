# Stabilization Priority 6 — measured performance optimization

## Scope and implementation

Input: `Majoris-Image-2.0.1-Stabilization-Priority5-HDR-Presentation(1).zip`.
The product remains a fidelity-first image control, with all viewing and
conversion formats, ABI 2, worker protocol 1, codec dependencies, and existing
regression registrations preserved. No specialist authoring or new dependency
is introduced.

- The shared RGB primary matrix pairs are static immutable tables rather than
  automatic arrays initialized during per-pixel conversions. The coefficients,
  operation order and finite-value validation are unchanged.
- The linear display conversion returns immediately for strictly positive
  in-gamut channels: its former scale would be exactly one. Black, signed zero,
  negative and excessive components retain the original compression path.
- Target-gamut tone mapping calculates compression divisions only when a
  signed chroma excursion can decrease the scale. The sign checks also protect
  against division by zero at extreme finite input values. The same luminance
  curve, coefficients, clamping, float precision and cancellation checks remain.
- Viewport planning converts the exact level to its cache-key string and reads
  the monotonic LRU clock once per plan, rather than once per tile. All entries
  in that viewport share a logical access time; tile identity, center-priority
  ordering, request cancellation and budgets are unchanged.
- Reopening an already-selected native page at its retained preview size reuses
  the immutable document after mandatory source-stamp and cancellation checks.
  Different sizes, other pages and custom backend routes still decode normally.
  No general source freshness or metadata cache has been added.

## Local matched native measurement

The same `tests/benchmarks/benchmark-presentation.c` harness was compiled against
both the exact supplied source and the candidate with GCC 14.2.0, GNU11, `-O2`,
`-Wall -Wextra -Werror`, and no fast-math. The host reports Debian 13 and an AMD
EPYC 9V74 CPU. Both executions ran on the same host, sequentially (baseline
then candidate), using a deterministic 1920×1080 packed float RGBA fixture with
mixed SDR and extended values and independent alpha. Each workload has five
samples; allocation, fixture generation and fingerprinting are outside the
conversion timing. The following medians are milliseconds per full conversion;
positive improvement means lower elapsed time.

| Encoding | Tone placement | Baseline ms | Candidate ms | Change |
| --- | --- | ---: | ---: | ---: |
| PQ HDR | Automatic | 340.7 | 347.8 | -2.1% |
| Linear HDR | Automatic | 109.4 | 56.7 | +48.2% |
| HLG HDR | Automatic | 245.1 | 247.8 | -1.1% |
| Display P3 SDR | Automatic | 104.6 | 70.6 | +32.5% |
| BT.2020 SDR | Automatic | 104.7 | 72.4 | +30.8% |
| HLG SDR | Automatic | 277.6 | 233.7 | +15.8% |
| Display P3 tone-mapped | Automatic | 192.7 | 160.0 | +16.9% |
| Display P3 tone-mapped | Highlights | 167.1 | 155.6 | +6.9% |
| Display P3 tone-mapped | Bright | 176.7 | 164.4 | +7.0% |
| BT.2020 tone-mapped | Automatic | 179.1 | 166.9 | +6.9% |
| BT.2020 tone-mapped | Highlights | 182.3 | 163.6 | +10.2% |
| BT.2020 tone-mapped | Bright | 186.5 | 170.7 | +8.5% |
| HLG tone-mapped | Automatic | 358.8 | 321.6 | +10.4% |
| HLG tone-mapped | Highlights | 345.1 | 325.8 | +5.6% |
| HLG tone-mapped | Bright | 338.6 | 324.1 | +4.3% |

All 15 workload fingerprints match across all five repetitions of each build.
The FNV-1a fingerprint is an output consistency check, not cryptographic proof
of equality. The separate native regression checks exact float byte equality
against the prior scalar calculation on representative samples, including
signed zero, bounded colors, out-of-gamut colors and extreme finite inputs.
The PQ and native HLG measurements show small slowdowns, not demonstrated
improvements. This microbenchmark is not a full application or release
performance pass; the runs were not CPU-pinned or interleaved.

Raw measurements: [baseline](../benchmarks/stabilization-priority6-presentation-baseline.tsv)
and [candidate](../benchmarks/stabilization-priority6-presentation-candidate.tsv).
Each record is `encoding tone sample seconds fingerprint` (numeric encoding
and tone identifiers are in `src/gtk/hdr-presentation.h`).

Source archive SHA-256: `84298b2a45ae65b14e868fb99175737ce766e0ed22f73e0bb7c3c1211f036e32`.
Benchmark source SHA-256: `dd90e129a3ff0beae0db1f6f1374a09f42ab6712ca3ccb87f7893f81a539446d`.

### Reproduction

Extract the supplied baseline into a separate directory; use the same candidate
benchmark source for both builds. With `BASE` and `CURRENT` set to absolute
paths to those two source trees:

```sh
for tree in "$BASE" "$CURRENT"; do
  cc -std=gnu11 -O2 -Wall -Wextra -Werror \
    -I "$tree/native" -I "$tree/src/gtk" \
    "$CURRENT/tests/benchmarks/benchmark-presentation.c" \
    "$tree/src/gtk/hdr-presentation.c" "$tree/native/hdr-transfer.c" \
    -lm -o "$tree/benchmark-presentation-local"
  "$tree/benchmark-presentation-local" > "$tree/presentation.tsv"
done
```

The standalone benchmark is also registered in the Meson performance suite.
The baseline preparation and collector harness hashes include its source;
older performance evidence must not be reused as a matching baseline.

## Resource boundaries and remaining qualification

The last historical `build-retest-816ded2/testlog.txt` 8K viewport result records
737,340 KiB peak host RSS and all 160 shifted tiles rendered and retained.
That result predates the candidate and is not a matched current measurement.
An 8K viewport of full float32 RGBA samples alone occupies about 506 MiB,
without grid overlap, caches, preview, or renderer allocations. This revision
intentionally does not lower texture bit depth, reduce viewport coverage or
change the existing 704 MiB maximum visible-tile and 256 MiB warm-cache policy.
It does not claim an RSS reduction, persistent native sequence sessions or
GPU-memory improvement. Additional changes require representative measurements
rather than a new speculative architecture or silent fidelity loss.

- All 82 Python release policy tests passed locally.
- Declaration documentation checker passed all tracked declarations.
- Native HDR presentation and scalar parity tests passed with UBSan and
  warnings as errors. The existing HDR/ISO gain-map reference suite was also
  compiled and executed with UBSan.
- Current native/GTK/Vala build, headless API and viewport integration tests,
  installed ABI/GI, complete application benchmarks, and physical GPU memory
  tests require the target build environment. No claim is made that the
  historical failures from Stabilization Priority 1 have been eliminated.

Use the existing `qualify_matched.py` procedure for paired end-to-end APNG,
viewer lifecycle, queue cancellation and release performance evidence; run
all performance workloads including thumbnail, 8K viewport and viewer
navigation. Retain current quality and source-validation checks. Mark the
software-side optimizations implemented but the complete performance
qualification pending until matched target runs are recorded.
