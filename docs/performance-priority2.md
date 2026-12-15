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

## Status at overlay delivery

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

## Debian 13 target qualification

The supplied overlay matched the working files byte for byte. The three
original blob identities and the forward and reverse patch checks matched.
The baseline builds used the original scalar implementation and unit test
from `f91772d2bf2adbdbe454e0b6920cff9ec957ef2a`. The candidate tone-map
source Git blob is `e81c99f71fa4c2e31ad66dd75624dd66582c8c85`. The
commit that adds this section identifies the complete candidate tree.

The target was Debian 13 on x86-64 WSL2, Linux
`6.18.58.1-microsoft-standard-WSL2`, with an AMD Ryzen 7 7700X, GCC
14.2.0, Clang 19.1.7, GTK 4.18.6 and Meson 1.7.0. The profiler
reported `GskGLRenderer` on `GdkWaylandDisplay`, at scale 1 with a
640 × 480 viewport. The runs used the same settings and worker resource
limits. Meson debug used `-O0` and release used `-O3`.

The 419,436-pixel scalar regression passed with GCC and Clang at
`-O0`, `-O2` and `-O3`. The combined GCC AddressSanitizer and
UndefinedBehaviorSanitizer run passed at `-O1`. The regression checks
the exact original output and retains the invalid-input, strip and
cancellation cases. The production edits are confined to the scalar
implementation. Review confirmed the original shoulder, interior sRGB
curve, neutral-relative reconstruction, rounding and alpha conversion.

### Build, package, and strict qualification

| Check | Target result |
| --- | --- |
| Meson debug and release | All 21 mandatory groups passed in each build. |
| Production and opt-in builds | The normal library, real worker, and profiling executable compiled for both versions and build modes. |
| Strict fixtures | 119 cases across 37 families, including 100 frozen cases, seven additional variants, twelve approved RAW files, and three additional ICC references. |
| Strict release checks | Baseline and candidate each passed 138 independent numerical comparisons and 138 installed GTK presentations, with ABI, sandbox, cancellation, and lifecycle checks passing. |
| Debian packages | Build dependency checks and the binary package build passed. Strict installed qualification passed in the disposable Debian root and `installed-api` passed in QEMU. |
| Public contracts | Exported symbol inventories matched exactly. The SONAME, installed C and Vala consumers, GIR and typelib, read-only properties, and asynchronous loading and cancellation passed. |
| Package inspection | Version 0.1.39 and the existing runtime dependencies were preserved. Packages excluded the profiler and standalone benchmark. |
| Engineering standards | The declaration documentation checker passed. The diff adds no production API, allocation, dependency or framework. |

The matching maximum-size release-gate benchmark used the same
4096 × 4096 TIFF, SHA-256
`a0e7240d6406fd63e2f20c00fb9e50a197b40e4574f3bfa34cca8ccf8eab4b64`.
Baseline measured 3,074.3 ms and 1,001,944 KiB peak consumer RSS.
Candidate measured 2,880.4 ms and 1,001,948 KiB.
The elapsed time was 6.3% lower in this pair of observations.
The maximum-size test includes explicit offscreen rendering and is a
separate workload from the repeated mapped profiles.
The separately installed Debian package measured 2,111.7 ms and
969,784 KiB at maximum size in the disposable Debian root.

The fixture catalog's historical pending-requirement strings remain
intact. The strict run verified the actual pinned RAW assets and
generated fresh independent evidence for KTX, ASTC, Ultra HDR and AVIF
repetition. The qualified catalog SHA-256 was
`790579fcfe4c2a861aad13772f8d3b1f2c2ed6ecbe6758ec50012cd8ac32b6ca`.

### Matched standalone benchmark

The supplied driver used deterministic 4096 × 4096 inputs. Both builds
used GCC 14.2.0 with `-std=c11 -Wall -Wextra -Werror` and the specified
optimization level. Logical CPU 15 was selected using sampled
idle time. At each level, the first pair ran baseline then candidate
and the second reversed the order. Each process measured three runs per
workload after warm-up. Allocation and checksum calculation were outside
the timed stages. The individual timings, visible peaks, full-output
checksums, and process peak RSS are in
[performance-priority2-target.tsv](performance-priority2-target.tsv).

| GCC | Workload | Peak ms before / after | Map ms before / after | Total median ms before / after | Total range ms before / after | Reduction |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| -O0 | sdr | 119.1 / 85.3 | 1004.8 / 829.6 | 1124.4 / 915.3 | 1119.8–1135.5 / 909.8–958.0 | +18.6% |
| -O0 | hdr | 119.4 / 85.6 | 1593.1 / 1415.1 | 1713.0 / 1500.4 | 1696.2–1727.7 / 1491.6–1514.3 | +12.4% |
| -O0 | wide | 119.4 / 85.7 | 1610.2 / 1409.0 | 1729.5 / 1494.9 | 1720.1–1758.2 / 1483.5–1513.0 | +13.6% |
| -O2 | sdr | 101.3 / 30.2 | 635.5 / 595.6 | 736.9 / 625.8 | 736.4–742.6 / 618.9–635.8 | +15.1% |
| -O2 | hdr | 102.0 / 30.2 | 1051.5 / 959.6 | 1153.1 / 990.4 | 1143.3–1160.7 / 987.6–1000.5 | +14.1% |
| -O2 | wide | 102.1 / 30.3 | 1040.1 / 942.7 | 1141.3 / 973.9 | 1138.2–1152.1 / 971.2–977.8 | +14.7% |
| -O3 | sdr | 81.6 / 23.6 | 635.2 / 594.4 | 717.1 / 617.7 | 713.4–722.6 / 615.3–625.7 | +13.9% |
| -O3 | hdr | 82.0 / 23.0 | 1043.9 / 968.5 | 1126.5 / 991.5 | 1122.1–1142.8 / 989.1–1010.0 | +12.0% |
| -O3 | wide | 82.2 / 23.5 | 1050.0 / 942.1 | 1132.5 / 965.5 | 1122.1–1156.8 / 959.1–968.6 | +14.7% |

| O3 HDR pair | First | Baseline ms | Candidate ms |
| ---: | --- | ---: | ---: |
| 1 | candidate | 1132.644 | 993.802 |
| 2 | baseline | 1142.620 | 993.886 |
| 3 | candidate | 1132.310 | 986.464 |
| 4 | baseline | 1130.890 | 991.471 |
| 5 | candidate | 1133.837 | 988.050 |
| 6 | baseline | 1131.893 | 985.289 |
| Median | | 1132.477 | 989.760 |

All 108 standalone observations matched their counterpart's full-output
checksum and visible peak. At `-O3`, the HDR workload was 12.0% faster
in the alternating processes and 12.6% faster in the same-process
comparison. The temporary driver alternated execution order over six
measured pairs after a warm-up. Each pair used one identical input
buffer and verified all 134,217,728 output bytes and the exact visible
peak. The target runs did not reproduce the historical `-O3` HDR
slowdown. Median combined time improved in all nine matched cases.

**Process peak RSS in KiB**

- Baseline 395,376–395,452
- Candidate 395,352–395,396

### Matched GTK profiles

Each profile ran five cycles. Repeated loads and replacements used the
4096 × 4096 TIFF above. The concurrent workload used two 2048 × 2048
loads per cycle, with TIFF SHA-256
`f29683dfdeaf5c60858c4a059ea6433b8da8a209a74a16d3133f1895aa1f3fda`.
The concurrent stage timings span the earliest start through the latest
completion across both views. Response reception is measured from
`response-allocated` to `response-ready`. Ready to paint is measured
from the widget's `ready` event to `painted`.

Both builds recorded 256 MiB for the maximum-size native texture payload
and 128 MiB for the SDR fallback. The native GDK texture still shares
the decoded storage. The scalar changes leave the conversion scratch,
texture allocation and paint path intact.

Median full fallback preparation fell 12.8% for repeat and 12.7% for
replacement in debug, and 13.0% and 11.6% in release. Median load to
paint fell 3.1% and 2.9% in debug, and 2.8% and 2.2% in release. The
first-paint RSS increase on cycle 1 was 436,004 KiB for both builds and
both maximum-size scenarios. Most load-to-paint time remained in worker
response reception. The allocator and settled RSS measurements reached
similar plateaus in each matched pair.

All concurrent cycles overlapped both fallbacks. The full fallback
window fell 6.0% in debug and 9.3% in release, with median load to paint
down 1.3% and 1.8%. Concurrent process high-water RSS was about
108 MiB lower in candidate debug and 107 MiB higher in candidate
release. Both higher readings first appeared at the fifth paint.
Concurrent stage-sampled peaks stayed within 1 MiB in each pair, and
settled allocator counters and payload sizes were stable. The transient
high-water variation remains visible in the results.

### Debug repeat

| Metric | Baseline | Candidate |
| --- | ---: | ---: |
| Input ready median ms | 54.05 | 53.74 |
| Response reception median ms | 5,124.65 | 5,120.50 |
| Native texture median ms | 10.36 | 9.24 |
| First fallback pass median ms | 139.23 | 102.22 |
| Second fallback pass median ms | 1,628.97 | 1,439.88 |
| Full fallback median ms | 1,793.06 | 1,562.75 |
| Ready to paint median ms | 296.19 | 286.56 |
| Load to paint median ms | 7,706.6 | 7,465.0 |
| Load to paint ms per cycle | 7,774.0 / 7,679.0 / 7,703.4 / 7,729.7 / 7,706.6 | 7,552.4 / 7,487.9 / 7,416.9 / 7,414.3 / 7,465.0 |
| Ready to first paint RSS delta, cycle 1 KiB | 436,004 | 436,004 |
| Peak RSS KiB | 1,338,144 | 1,337,868 |
| Peak sampled RSS KiB | 1,033,364 | 1,033,388 |
| Settled RSS KiB per cycle | 637708 / 640140 / 640140 / 640140 / 640140 | 637708 / 640164 / 640164 / 640164 / 640164 |
| Settled glibc mapped bytes per cycle | 451088384 / 451088384 / 451088384 / 451088384 / 451088384 | 451088384 / 451088384 / 451088384 / 451088384 / 451088384 |
| Settled glibc arena bytes per cycle | 101328208 / 101320576 / 101320752 / 101320944 / 101321696 | 101330656 / 101322976 / 101323104 / 101323472 / 101323904 |
| Destroyed RSS KiB | 637,476 | 637,500 |

### Debug replace

| Metric | Baseline | Candidate |
| --- | ---: | ---: |
| Input ready median ms | 77.55 | 76.40 |
| Response reception median ms | 5,128.24 | 5,121.18 |
| Native texture median ms | 8.96 | 8.97 |
| First fallback pass median ms | 136.58 | 100.61 |
| Second fallback pass median ms | 1,617.06 | 1,425.84 |
| Full fallback median ms | 1,770.16 | 1,545.70 |
| Ready to paint median ms | 289.02 | 287.13 |
| Load to paint median ms | 7,680.9 | 7,459.4 |
| Load to paint ms per cycle | 7,762.9 / 7,679.7 / 7,646.2 / 7,680.9 / 7,715.3 | 7,486.3 / 7,456.3 / 7,459.4 / 7,414.3 / 7,462.0 |
| Ready to first paint RSS delta, cycle 1 KiB | 436,004 | 436,004 |
| Peak RSS KiB | 1,338,220 | 1,338,308 |
| Peak sampled RSS KiB | 1,033,644 | 1,033,764 |
| Settled RSS KiB per cycle | 1031216 / 1033644 / 1033644 / 1033644 / 1033644 | 1031308 / 1033764 / 1033764 / 1033764 / 1033764 |
| Settled glibc mapped bytes per cycle | 853749760 / 853749760 / 853749760 / 853749760 / 853749760 | 853749760 / 853749760 / 853749760 / 853749760 / 853749760 |
| Settled glibc arena bytes per cycle | 101331280 / 101323504 / 101323680 / 101324112 / 101324528 | 101332704 / 101325136 / 101325024 / 101325360 / 101326000 |
| Destroyed RSS KiB | 637,756 | 637,876 |

### Debug concurrent

| Metric | Baseline | Candidate |
| --- | ---: | ---: |
| Input ready median ms | 53.49 | 52.62 |
| Response reception median ms | 1,398.82 | 1,404.63 |
| Native texture median ms | 29.71 | 30.78 |
| First fallback pass median ms | 68.21 | 55.36 |
| Second fallback pass median ms | 437.15 | 407.67 |
| Full fallback median ms | 500.88 | 471.05 |
| Ready to paint median ms | 188.24 | 185.81 |
| Load to paint median ms | 2,248.6 | 2,218.9 |
| Load to paint ms per cycle | 2,309.8 / 2,248.6 / 2,225.0 / 2,238.7 / 2,278.8 | 2,306.3 / 2,202.3 / 2,231.7 / 2,211.6 / 2,218.9 |
| Peak RSS KiB | 768,516 | 658,048 |
| Peak sampled RSS KiB | 616,676 | 615,724 |
| Settled RSS KiB per cycle | 420028 / 420028 / 420052 / 420052 / 420052 | 419096 / 419096 / 419096 / 419100 / 419100 |
| Settled glibc mapped bytes per cycle | 227401728 / 227401728 / 227401728 / 227401728 / 227401728 | 227401728 / 227401728 / 227401728 / 227401728 / 227401728 |
| Settled glibc arena bytes per cycle | 101310944 / 101245424 / 101247872 / 101247840 / 101316320 | 101210640 / 101211872 / 101211808 / 101212736 / 101212432 |
| Destroyed RSS KiB | 417,388 | 416,436 |
| Cycles with two overlapping fallback preparations | 5 | 5 |

### Release repeat

| Metric | Baseline | Candidate |
| --- | ---: | ---: |
| Input ready median ms | 54.32 | 53.58 |
| Response reception median ms | 4,967.13 | 4,957.44 |
| Native texture median ms | 8.76 | 8.93 |
| First fallback pass median ms | 107.49 | 40.66 |
| Second fallback pass median ms | 1,093.66 | 1,003.73 |
| Full fallback median ms | 1,220.76 | 1,062.44 |
| Ready to paint median ms | 327.05 | 288.81 |
| Load to paint median ms | 6,833.2 | 6,641.5 |
| Load to paint ms per cycle | 6,899.2 / 6,833.2 / 6,803.3 / 6,829.1 / 6,857.1 | 6,742.6 / 6,641.5 / 6,634.9 / 6,657.7 / 6,637.5 |
| Ready to first paint RSS delta, cycle 1 KiB | 436,004 | 436,004 |
| Peak RSS KiB | 1,338,164 | 1,338,096 |
| Peak sampled RSS KiB | 1,033,724 | 1,033,480 |
| Settled RSS KiB per cycle | 638080 / 640500 / 640500 / 640500 / 640500 | 637820 / 640256 / 640256 / 640256 / 640256 |
| Settled glibc mapped bytes per cycle | 451088384 / 451088384 / 451088384 / 451088384 / 451088384 | 451088384 / 451088384 / 451088384 / 451088384 / 451088384 |
| Settled glibc arena bytes per cycle | 101328000 / 101327392 / 101320848 / 101320752 / 101321248 | 101325120 / 101324400 / 101317808 / 101317776 / 101318336 |
| Destroyed RSS KiB | 637,836 | 637,592 |

### Release replace

| Metric | Baseline | Candidate |
| --- | ---: | ---: |
| Input ready median ms | 75.66 | 77.35 |
| Response reception median ms | 4,958.04 | 4,965.23 |
| Native texture median ms | 8.67 | 8.98 |
| First fallback pass median ms | 106.01 | 40.89 |
| Second fallback pass median ms | 1,080.07 | 1,005.51 |
| Full fallback median ms | 1,206.87 | 1,066.41 |
| Ready to paint median ms | 328.96 | 296.01 |
| Load to paint median ms | 6,833.2 | 6,681.7 |
| Load to paint ms per cycle | 6,814.4 / 6,839.8 / 6,833.5 / 6,833.2 / 6,787.5 | 6,678.0 / 6,704.8 / 6,681.7 / 6,690.5 / 6,677.7 |
| Ready to first paint RSS delta, cycle 1 KiB | 436,004 | 436,004 |
| Peak RSS KiB | 1,338,456 | 1,337,848 |
| Peak sampled RSS KiB | 1,033,568 | 1,033,420 |
| Settled RSS KiB per cycle | 1031108 / 1033568 / 1033568 / 1033568 / 1033568 | 1031000 / 1033420 / 1033420 / 1033420 / 1033420 |
| Settled glibc mapped bytes per cycle | 853749760 / 853749760 / 853749760 / 853749760 / 853749760 | 853749760 / 853749760 / 853749760 / 853749760 / 853749760 |
| Settled glibc arena bytes per cycle | 101330112 / 101329232 / 101322672 / 101322672 / 101323280 | 101326384 / 101325504 / 101318848 / 101319008 / 101319456 |
| Destroyed RSS KiB | 198,060 | 637,532 |

### Release concurrent

| Metric | Baseline | Candidate |
| --- | ---: | ---: |
| Input ready median ms | 51.38 | 54.54 |
| Response reception median ms | 1,323.90 | 1,330.94 |
| Native texture median ms | 26.47 | 24.86 |
| First fallback pass median ms | 55.73 | 46.08 |
| Second fallback pass median ms | 309.78 | 283.20 |
| Full fallback median ms | 362.39 | 328.81 |
| Ready to paint median ms | 194.28 | 185.06 |
| Load to paint median ms | 2,008.3 | 1,972.7 |
| Load to paint ms per cycle | 2,059.9 / 1,970.7 / 2,008.3 / 2,009.2 / 1,999.0 | 2,029.4 / 1,992.7 / 1,972.7 / 1,961.5 / 1,970.7 |
| Peak RSS KiB | 658,688 | 767,752 |
| Peak sampled RSS KiB | 616,136 | 616,052 |
| Settled RSS KiB per cycle | 419508 / 419508 / 419508 / 419512 / 419512 | 419428 / 419428 / 419428 / 419428 / 419428 |
| Settled glibc mapped bytes per cycle | 227401728 / 227401728 / 227401728 / 227401728 / 227401728 | 227401728 / 227401728 / 227401728 / 227401728 / 227401728 |
| Settled glibc arena bytes per cycle | 101293952 / 101227920 / 101228592 / 101228576 / 101228816 | 101291392 / 101225472 / 101226176 / 101226576 / 101291744 |
| Destroyed RSS KiB | 416,848 | 416,764 |
| Cycles with two overlapping fallback preparations | 5 | 5 |

### Evidence and closure

Raw scalar measurements and the paired HDR comparison are in
`build/priority2/`. The same directory contains the four GTK profile
directories, both Meson test logs and both strict evidence directories.
The installed Debian results are in `build/priority2-debian-installed/`
and `build/priority2-autopkgtest/`.

All automated Priority 2 acceptance checks passed. No automated check
remains failed or blocked. Physical HDR display qualification was not
run and remains a separate hardware check.
