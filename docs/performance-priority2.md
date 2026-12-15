# Optimisation Priority 2 — Exact scalar HDR tone mapping

## Scope

Base: `f91772d2bf2adbdbe454e0b6920cff9ec957ef2a`. This implements the
CPU optimisation of the existing two-pass SDR fallback, not Priority 3's
strip allocation changes or Priority 9's renderer investigation. The source
HDR texture, SDR output precision, peak/metadata interpretation, shoulder,
gamut mapping, transfer function, row cancellation, resource limits and
public API remain unchanged. The production header is unchanged. There are no
new production helpers, allocations, dependencies, compiler flags or APIs.
Engineering Standards v1.8 §16.3 governs this exact-output change.

## Changes and invariants

- The measure pass retains finite-sample and alpha validation for every pixel,
  including fully transparent pixels. Visible peak accumulation now uses three
  explicit comparisons against a running peak of at least one. This cannot
  change the maximum or the transactional peak on failure or cancellation.
- The apply pass hoists the image-wide highlight decision. It computes the
  maximum only when the visible peak exceeds one. The shoulder formula and
  mastering-hint normalizer retain their original arithmetic.
- Chroma constraints are needed only for channels outside [0,1]. The neutral
  is clamped to [0,1], so the original difference sign guards are necessarily
  true for those channels. In-gamut pixels avoid the chroma loop entirely.
  The final neutral-relative arithmetic is deliberately retained, even for
  in-gamut pixels, to preserve rounding at 16-bit code boundaries.
- Finite encoded values at or beyond the endpoints return the exact 0/65535
  results without a transfer-function evaluation. The interior still uses the
  original sRGB toe, `pow` and `lround`. Alpha is unchanged. `apply` continues
  to require previously validated immutable rows, as documented by its header.

No approximate lookup table, polynomial, fast-math flag, SIMD-specific path,
new thread, cache, rendering change or alternative colour pipeline is used.

## Verification executed locally

The original `tone-map.c`, `tone-map.h` and unit-test blob hashes match the
GitHub baseline. The extended existing test compares 419,436 deterministic
pixels, channel for channel, with the pre-optimisation scalar formula. It
exercises finite arbitrary float bit patterns, HDR and wide gamut, SDR near
16-bit quantisation boundaries, the transfer toe and highlight knee, extreme
finite values, subnormal values, signed zero, transparent highlights, padded
rows and mastering hints up to DBL_MAX. It adds rejection of nonfinite samples
in each channel, invalid alpha, and mid-image cancellation with an unchanged
peak or untouched subsequent output. The original strip-equivalence and
output-selection tests are retained.

- GCC 14.2.0: standalone unit test passed at `-O0`, `-O2` and `-O3`, with
  `-Wall -Wextra -Werror`.
- Clang: standalone unit test passed at `-O2`, warnings as errors.
- GCC ASan and UBSan: passed together at `-O1` with nonrecovering UBSan.
- Standalone shared-object symbol inventory: all four functions unchanged.
  This does not replace qualification of the installed full library.
- Declaration-documentation checker: 19/19 across all delivered C files.
- Offline reference-tree regressions: 8 documentation, 19 qualification,
  25 fixtures and six Priority 1 evidence tests passed (58/58). All 100
  original encoded fixture cases and references verified. This offline tree
  is not a complete current checkout; the full 119-case corpus is unchanged
  by the overlay and was not requalified locally.
- Patch application and reversal checked on the exact two original blobs.

## Benchmark method

`tests/performance/benchmark-tone-map.c` creates three deterministic 4096 ×
4096 float RGBA workloads: SDR range, HDR highlights and extended gamut.
It warms up each workload once, then reports three separate peak and apply
measurements. Allocation, input generation, warm-up, checksum and I/O are
outside the timed passes. Input and output storage are identical for each
version (256 MiB and 128 MiB). The FNV-1a output checksum is computed over
all 16-bit samples, in defined little-endian order, and is only a secondary
cross-build check; the unit oracle compares bytes directly. GNU time records
process peak RSS, not GTK/worker/GPU memory. Results are synthetic CPU
measurements, not end-to-end ImageView speedups.

The first candidate used a loop of three peak comparisons and per-channel
chroma conditionals. Its initial full run showed a small debug HDR regression
amid timing variability. A 2048 × 2048 screening run showed that explicit peak
comparisons and one in-gamut guard improved all three debug and optimized
workloads. The final source includes these changes; the final full matched
run uses the same benchmark source, host and CPU affinity for both versions.

## Actual matched results

Debian 13 x86-64; GCC 14.2.0 (Debian 14.2.0-19), Intel Xeon Platinum 8573C.
Each process was pinned to logical CPU 2. Baseline first at `-O0` and `-O3`,
candidate first at `-O2`. No fast-math flags. The shared host showed timing
variation; the numbers are local observations, not hardware-independent targets.
The raw [TSV](performance-priority2-benchmarks.tsv) retains every measurement.

| Flags | Workload | Peak ms before → after | Mapping ms before → after | Combined ms before → after | Combined reduction |
| --- | --- | ---: | ---: | ---: | ---: |
| `-O0` | sdr | 359.0 → 199.8 | 2138.7 → 1632.6 | 2511.9 → 1823.1 | +27.4% |
| `-O0` | hdr | 278.3 → 160.2 | 3211.5 → 2522.3 | 3482.5 → 2685.8 | +22.9% |
| `-O0` | wide | 278.0 → 162.5 | 3023.0 → 2649.6 | 3301.0 → 2824.5 | +14.4% |
| `-O2` | sdr | 213.3 → 87.8 | 1291.0 → 1327.6 | 1509.1 → 1407.0 | +6.8% |
| `-O2` | hdr | 211.8 → 71.5 | 2091.9 → 1980.1 | 2304.5 → 2079.5 | +9.8% |
| `-O2` | wide | 208.6 → 74.9 | 2116.7 → 1860.2 | 2335.4 → 1933.1 | +17.2% |
| `-O3` | sdr | 188.1 → 76.5 | 1293.7 → 1303.9 | 1506.6 → 1393.3 | +7.5% |
| `-O3` | hdr | 178.0 → 90.8 | 2199.3 → 2542.0 | 2377.3 → 2632.7 | -10.7% |
| `-O3` | wide | 170.3 → 68.7 | 2112.2 → 1887.8 | 2282.5 → 1959.3 | +14.2% |

Each cell is a median of three observations. The combined value is the
median of the per-trial sum, not the sum of the separate medians. All 27
baseline/candidate pairs matched the peak and output checksum. Peak reduction
was faster in all nine configurations. Combined processing improved in eight
of nine separate-process configurations. The `-O2` SDR mapping-only median
was 2.8% slower; the combined pass was 6.8% faster. The `-O3` HDR separate
process result was 10.7% slower overall, with a wide timing spread. It is
retained rather than omitted.

### Follow-up paired HDR verification

To investigate the `-O3` HDR variance, a temporary local comparison driver
linked the original functions under renamed symbols alongside the candidate
and reused the same 4096 × 4096 input. It warmed both implementations and
alternated execution order across four measured pairs, with separate output
buffers. All four pairs and the warm-up matched the peak and the full 128 MiB
output byte for byte. The temporary driver is not a new production or test
framework. The matched single-implementation benchmark is included for
repeatable target comparisons.

Paired combined medians: **2600.8 ms baseline, 2148.2 ms candidate (17.4% reduction)**.
All individual paired results are in the same TSV. The separate-process HDR
slowdown was not reproduced in this alternating comparison; target repeat
measurements remain required before claiming a universal gain.

| Flags | Baseline peak RSS (KiB) | Candidate peak RSS (KiB) |
| --- | ---: | ---: |
| `-O0` | 393,984 | 393,984 |
| `-O2` | 394,112 | 393,984 |
| `-O3` | 393,984 | 393,856 |

Standalone peak RSS was effectively unchanged. These figures include the
benchmark pixel arrays, not GTK renderer allocations. No reduction in the
Priority 1 first-paint memory cost is claimed.

## Reproduce on the target

Use the qualified Debian SDK environment and a clean checkout containing
this overlay. The benchmark does not require GTK or the large fixtures.
Use a single quiet CPU where practical, repeat in alternate order, and
retain complete output.

```sh
mkdir -p build/tone-bench
git show f91772d2bf2adbdbe454e0b6920cff9ec957ef2a:src/gtk/tone-map.c \
  > build/tone-bench/baseline.c
for opt in 0 2 3; do
  for variant in baseline candidate; do
    source=src/gtk/tone-map.c
    if [ "$variant" = baseline ]; then
      source=build/tone-bench/baseline.c
    fi
    cc -std=c11 -O"$opt" -Wall -Wextra -Werror -Isrc/gtk \
      tests/performance/benchmark-tone-map.c "$source" -lm \
      -o "build/tone-bench/$variant-O$opt"
    /usr/bin/time -f %M -o "build/tone-bench/$variant-O$opt.rss" \
      "build/tone-bench/$variant-O$opt" \
      > "build/tone-bench/$variant-O$opt.tsv"
  done
  cut -f1,2,5,6 "build/tone-bench/baseline-O$opt.tsv" > build/tone-bench/base-check
  cut -f1,2,5,6 "build/tone-bench/candidate-O$opt.tsv" > build/tone-bench/new-check
  cmp build/tone-bench/base-check build/tone-bench/new-check || exit 1
done
```

Recompile normal debug and release Meson builds, run the existing `SDR
fallback numerical fidelity` test and run all 21 mandatory groups. Reuse
Priority 1 profiling on both baseline and candidate with the same renderer,
backend, input hash and build flags; do not interpret the standalone gain as
a gain in total load-to-paint time. Retain the actual profile logs. Then run
the strict installed qualification with the unchanged expanded catalog:

```sh
meson compile -C build profile-hdr-memory majoris-image-decode
meson test -C build --print-errorlogs
xvfb-run -a python3 -B tests/performance/profile_memory.py \
  --build-dir build --evidence-dir build/memory-priority2
xvfb-run -a python3 -B tests/release/check_qualification.py \
  --catalog tests/fixtures-qualified/catalog.json \
  --evidence-dir build/priority2-release-evidence
```

## Completion status

The measured scalar optimisation, exact-output regressions and reusable
benchmark are implemented. Product version 0.1.39 and ABI remain unchanged;
only `tone-map.c` and its existing unit test are modified. No fixture is
replaced and no mandatory test group is added. Full GTK/Meson, installed
138-selection numerical/presentation tests, sandbox, Debian binary packages
and physical display tests were not run here: Meson, Vala and GTK4 SDK are
unavailable, and direct Git clone fails DNS resolution. These target checks
remain mandatory, not successful skips. Do not relax reference tolerances,
change colour algorithms or begin strip-allocation or renderer changes in
this priority.
